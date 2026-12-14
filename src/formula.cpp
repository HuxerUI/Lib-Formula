#include <huxerui/formula.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#include <huxerui/environment.h>
#include <huxerui/huxerui.h>
#include <huxerui/modifier.h>
#include <huxerui/scroll.h>
#include <huxerui/semantics.h>

namespace huxerui::formula {

namespace detail {

struct FormulaConfig {
  std::variant<std::string, FormulaDocument, FormulaLayout> source;
  FormulaDisplayMode mode = FormulaDisplayMode::Inline;
  std::optional<FormulaStyle> style_override{};
  std::optional<float> font_size_override{};
  std::optional<huxerui::Color> color_override{};
  std::optional<huxerui::Color> background_override{};
  std::optional<EdgeInsets> padding_override{};
  std::optional<HorizontalAlignment> align_override{};
  std::optional<FormulaOverflow> overflow_override{};
  std::optional<FormulaErrorMode> error_mode_override{};
  std::optional<FormulaParseOptions> parse_options_override{};
  std::optional<MathFont> math_font_override{};
  std::optional<std::shared_ptr<FormulaCache>> cache_override{};
  std::optional<StringVariant> semantic_label{};
};

namespace {

bool ValidChannel(float v) noexcept {
  return std::isfinite(v) && v >= 0.0F && v <= 1.0F;
}

void ValidateColorArg(const Color& c, const char* name) {
  if (!ValidChannel(c.red) || !ValidChannel(c.green) || !ValidChannel(c.blue) || !ValidChannel(c.alpha)) {
    throw std::invalid_argument(std::string(name) + " requires finite RGBA channels in [0, 1]");
  }
}

void ValidateInsetsArg(const EdgeInsets& p, const char* name) {
  if (!std::isfinite(p.top) || p.top < 0.0F || !std::isfinite(p.right) || p.right < 0.0F ||
      !std::isfinite(p.bottom) || p.bottom < 0.0F || !std::isfinite(p.left) || p.left < 0.0F) {
    throw std::invalid_argument(std::string(name) + " requires finite non-negative insets");
  }
}

struct IntrinsicFormulaSizeKey {
  using Value = Size;
};

struct FormulaOverflowKey {
  using Value = FormulaOverflow;
};

struct FormulaAlignKey {
  using Value = HorizontalAlignment;
};

struct FormulaDisplayFlagKey {
  using Value = bool;
};

class FormulaContainerLayout final : public Layout<FormulaContainerLayout> {
public:
  using Layout::Layout;

  static LayoutResult Measure(LayoutContext& context, ViewNode& node, Constraints constraints) {
    LayoutResult result;
    if (node.ChildCount() == 0) {
      return result.SetSize(constraints.Constrain({0.0F, 0.0F}));
    }

    ViewNode& child = node.ChildAt(0);
    const Size intrinsic = node.LayoutValueOr<IntrinsicFormulaSizeKey>(Size{0.0F, 0.0F});
    const bool is_display = node.LayoutValueOr<FormulaDisplayFlagKey>(false);
    const FormulaOverflow overflow = node.LayoutValueOr<FormulaOverflowKey>(FormulaOverflow::HorizontalScroll);
    const HorizontalAlignment align = node.LayoutValueOr<FormulaAlignKey>(HorizontalAlignment::Center);

    Size target = intrinsic;
    if (is_display && constraints.HasBoundedWidth() && intrinsic.width > constraints.max_width &&
        constraints.max_width > 0.0F) {
      if (overflow == FormulaOverflow::ScaleDown) {
        const float scale = constraints.max_width / intrinsic.width;
        target = {constraints.max_width, intrinsic.height * scale};
      } else {
        target = {constraints.max_width, intrinsic.height};
      }
    }

    const Constraints child_constraints{
        target.width,
        target.width,
        target.height,
        target.height,
    };
    const Size child_size = context.Measure(child, child_constraints);

    Size outer = child_size;
    if (is_display && constraints.HasBoundedWidth()) {
      outer.width = std::max(child_size.width, constraints.max_width);
    }
    outer = constraints.Constrain(outer);

    float dx = 0.0F;
    if (outer.width > child_size.width) {
      if (align == HorizontalAlignment::Center) {
        dx = 0.5F * (outer.width - child_size.width);
      } else if (align == HorizontalAlignment::End) {
        dx = outer.width - child_size.width;
      }
    }
    result.Place(child, {dx, 0.0F});
    return result.SetSize(outer);
  }
};

[[huxerui::composable]] View BuildFormulaView(std::shared_ptr<const FormulaConfig> config) {
  const auto& theme = UseTheme();
  const FormulaStyle base_style = config->style_override ? *config->style_override : UseEnvironment<FormulaStyle>();

  TextMeasurer* measurer = nullptr;
  try {
    measurer = &UseTextMeasurer();
  } catch (...) {
    measurer = nullptr;
  }

  std::string locale_tag;
  try {
    locale_tag = std::string(UseEnvironment<Locale>().LanguageTag());
  } catch (...) {
    locale_tag.clear();
  }

  const bool is_display = (config->mode == FormulaDisplayMode::Display);
  const float default_size =
      is_display ? (base_style.display_font_size ? *base_style.display_font_size
                                                 : theme.typography.body_large * 1.125F)
                 : (base_style.inline_font_size ? *base_style.inline_font_size : theme.typography.body_large);
  const float font_size = config->font_size_override ? *config->font_size_override : default_size;
  const Color foreground =
      config->color_override ? *config->color_override : (base_style.color ? *base_style.color : theme.colors.on_surface);
  const Color error_color = base_style.error_color ? *base_style.error_color : theme.colors.error;
  const EdgeInsets padding = config->padding_override
                                 ? *config->padding_override
                                 : (is_display ? base_style.display_padding : base_style.inline_padding);
  const std::optional<Color> background =
      config->background_override ? config->background_override
                                  : (is_display ? base_style.display_background : std::nullopt);
  const HorizontalAlignment alignment = config->align_override ? *config->align_override : base_style.display_alignment;
  const FormulaOverflow overflow = config->overflow_override ? *config->overflow_override : base_style.display_overflow;
  const FormulaErrorMode error_mode =
      config->error_mode_override ? *config->error_mode_override : base_style.error_mode;
  const MathFont math_font = config->math_font_override ? *config->math_font_override : base_style.math_font;
  const FontFamily text_family = base_style.text_family ? *base_style.text_family : theme.typography.family;
  const std::shared_ptr<FormulaCache> cache = config->cache_override ? *config->cache_override : base_style.cache;
  const FormulaParseOptions parse_options =
      config->parse_options_override ? *config->parse_options_override : FormulaParseOptions{};

  FormulaLayout layout;
  if (const auto* pre_layout = std::get_if<FormulaLayout>(&config->source)) {
    layout = *pre_layout;
  } else {
    FormulaLayoutOptions layout_opts{
        .mode = config->mode,
        .font_size = font_size,
        .foreground = foreground,
        .error_color = error_color,
        .padding = padding,
        .math_font = math_font,
        .text_font = Font::FromFamily(text_family, font_size),
        .shaping = TextShapingOptions{.locale = locale_tag},
        .error_mode = error_mode,
    };

    if (const auto* tex = std::get_if<std::string>(&config->source)) {
      if (cache) {
        layout = cache->ParseAndTypeset(*tex, parse_options, layout_opts, measurer);
      } else {
        layout = TypesetFormula(ParseFormula(*tex, parse_options), layout_opts, measurer);
      }
    } else if (const auto* doc = std::get_if<FormulaDocument>(&config->source)) {
      if (cache) {
        layout = cache->Typeset(*doc, layout_opts, measurer);
      } else {
        layout = TypesetFormula(*doc, layout_opts, measurer);
      }
    }
  }

  const FormulaMetrics metrics = layout.Metrics();
  const Size intrinsic{std::max(1.0F, metrics.size.width), std::max(1.0F, metrics.size.height)};
  const bool scale_down = is_display && overflow == FormulaOverflow::ScaleDown;

  View painted = Canvas([layout, intrinsic, scale_down](PaintContext& paint, Size size) {
    if (layout.IsEmpty() || size.width <= 0.0F || size.height <= 0.0F) {
      return;
    }
    paint.PushClip({0.0F, 0.0F, size.width, size.height});
    if (scale_down && intrinsic.width > 0.0F && size.width < intrinsic.width) {
      const float s = size.width / intrinsic.width;
      paint.PushTransform(Transform2D{.m11 = s, .m22 = s});
      layout.Paint(paint, {0.0F, 0.0F});
      paint.PopTransform();
    } else {
      layout.Paint(paint, {0.0F, 0.0F});
    }
    paint.PopClip();
  }).With(Frame{.width = intrinsic.width, .height = intrinsic.height});

  View content = std::move(painted);
  if (is_display && overflow == FormulaOverflow::HorizontalScroll) {
    content = ScrollView(std::move(content)).ScrollAxis(Axis::Horizontal);
  }

  View container = FormulaContainerLayout{std::move(content)}
                       .LayoutValue<IntrinsicFormulaSizeKey>(intrinsic)
                       .LayoutValue<FormulaDisplayFlagKey>(is_display)
                       .LayoutValue<FormulaOverflowKey>(overflow)
                       .LayoutValue<FormulaAlignKey>(alignment)
                       .LayoutValue<FormulaBaselineKey>(metrics.baseline);

  if (background) {
    const float radius = is_display ? std::max(0.0F, base_style.display_corner_radius) : 0.0F;
    container = std::move(container).With(huxerui::Background(*background), CornerRadius(radius));
  }

  StringVariant label;
  if (config->semantic_label) {
    label = *config->semantic_label;
  } else {
    std::string plain = layout.Document().PlainText();
    if (plain.empty()) {
      plain = std::string(layout.Document().Source());
    }
    label = std::move(plain);
  }

  return std::move(container).With(Semantics{.role = SemanticRole::Image, .label = std::move(label)});
}

} // namespace
} // namespace detail

FormulaStyle FormulaStyle::Default() {
  return {};
}

FormulaStyle FormulaStyle::FromTheme(const ThemeSpec& theme) {
  FormulaStyle style;
  style.color = theme.colors.on_surface;
  style.error_color = theme.colors.error;
  style.inline_font_size = theme.typography.body_large;
  style.display_font_size = theme.typography.body_large * 1.125F;
  style.text_family = theme.typography.family;
  return style;
}

Formula::Formula(std::shared_ptr<const detail::FormulaConfig> config)
    : View(detail::BuildFormulaView(config)), config_(std::move(config)) {}

Formula::Formula(std::string_view tex, FormulaDisplayMode mode)
    : Formula(std::make_shared<const detail::FormulaConfig>(detail::FormulaConfig{
          .source = std::string(tex),
          .mode = mode,
      })) {}

Formula::Formula(FormulaDocument document, FormulaDisplayMode mode)
    : Formula(std::make_shared<const detail::FormulaConfig>(detail::FormulaConfig{
          .source = std::move(document),
          .mode = mode,
      })) {}

Formula::Formula(FormulaLayout layout)
    : Formula(std::make_shared<const detail::FormulaConfig>(detail::FormulaConfig{
          .source = std::move(layout),
          .mode = FormulaDisplayMode::Inline,
      })) {}

template <class Function> Formula Formula::Change(Function&& update) {
  auto next = std::make_shared<detail::FormulaConfig>(*config_);
  update(*next);
  config_ = next;
  View::operator=(detail::BuildFormulaView(next));
  return std::move(*this);
}

Formula Formula::Mode(FormulaDisplayMode mode) && {
  if (mode != FormulaDisplayMode::Inline && mode != FormulaDisplayMode::Display) {
    throw std::invalid_argument("Invalid FormulaDisplayMode value");
  }
  return Change([&](detail::FormulaConfig& cfg) { cfg.mode = mode; });
}

Formula Formula::Inline() && {
  return std::move(*this).Mode(FormulaDisplayMode::Inline);
}

Formula Formula::Display() && {
  return std::move(*this).Mode(FormulaDisplayMode::Display);
}

Formula Formula::FontSize(float size) && {
  if (!std::isfinite(size) || size <= 0.0F) {
    throw std::invalid_argument("Formula::FontSize() requires a finite strictly positive value");
  }
  return Change([&](detail::FormulaConfig& cfg) { cfg.font_size_override = size; });
}

Formula Formula::Color(huxerui::Color foreground) && {
  detail::ValidateColorArg(foreground, "Formula::Color()");
  return Change([&](detail::FormulaConfig& cfg) { cfg.color_override = foreground; });
}

Formula Formula::Background(huxerui::Color background) && {
  detail::ValidateColorArg(background, "Formula::Background()");
  return Change([&](detail::FormulaConfig& cfg) { cfg.background_override = background; });
}

Formula Formula::Padding(EdgeInsets padding) && {
  detail::ValidateInsetsArg(padding, "Formula::Padding()");
  return Change([&](detail::FormulaConfig& cfg) { cfg.padding_override = padding; });
}

Formula Formula::Align(HorizontalAlignment alignment) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.align_override = alignment; });
}

Formula Formula::Overflow(FormulaOverflow overflow) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.overflow_override = overflow; });
}

Formula Formula::ErrorMode(FormulaErrorMode mode) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.error_mode_override = mode; });
}

Formula Formula::ParseWith(FormulaParseOptions options) && {
  if (options.max_input_bytes == 0 || options.max_nesting == 0 || options.max_nodes == 0 ||
      options.max_macro_expansions == 0) {
    throw std::invalid_argument("FormulaParseOptions limits must be strictly positive");
  }
  return Change([&](detail::FormulaConfig& cfg) { cfg.parse_options_override = std::move(options); });
}

Formula Formula::Font(MathFont font) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.math_font_override = std::move(font); });
}

Formula Formula::Style(FormulaStyle style) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.style_override = std::move(style); });
}

Formula Formula::Cache(std::shared_ptr<FormulaCache> cache) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.cache_override = std::move(cache); });
}

Formula Formula::SemanticLabel(StringVariant label) && {
  return Change([&](detail::FormulaConfig& cfg) { cfg.semantic_label = std::move(label); });
}

} // namespace huxerui::formula
