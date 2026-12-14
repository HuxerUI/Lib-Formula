#include <huxerui/formula/layout.h>

#include <algorithm>
#include <cmath>
#include <list>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "formula_ast.h"
#include "opentype_math.h"
#include "tex_symbols.h"

namespace huxerui::formula {

namespace {

using detail::ColumnAlign;
using detail::DelimSizeLevel;
using detail::DocumentAccess;
using detail::FontAccess;
using detail::GlyphAssembly;
using detail::GlyphConstruction;
using detail::GlyphMetrics;
using detail::GlyphOutline;
using detail::LimitsMode;
using detail::MathAtomKind;
using detail::MathConstants;
using detail::MathFontVariant;
using detail::MathNode;
using detail::MathNodeKind;
using detail::OpenTypeFace;
using detail::OverUnderKind;
using detail::TeXStyleLevel;

bool IsValidChannel(float v) noexcept {
  return std::isfinite(v) && v >= 0.0F && v <= 1.0F;
}

void ValidateColor(const Color& c, const char* label) {
  if (!IsValidChannel(c.red) || !IsValidChannel(c.green) || !IsValidChannel(c.blue) || !IsValidChannel(c.alpha)) {
    throw std::invalid_argument(std::string(label) + " contains invalid RGBA channels");
  }
}

void ValidateEdgeInsets(const EdgeInsets& insets) {
  if (!std::isfinite(insets.top) || insets.top < 0.0F || !std::isfinite(insets.right) || insets.right < 0.0F ||
      !std::isfinite(insets.bottom) || insets.bottom < 0.0F || !std::isfinite(insets.left) || insets.left < 0.0F) {
    throw std::invalid_argument("Padding edges must be finite and non-negative");
  }
}

void ValidateLayoutOptions(const FormulaLayoutOptions& options) {
  if (options.mode != FormulaDisplayMode::Inline && options.mode != FormulaDisplayMode::Display) {
    throw std::invalid_argument("Invalid FormulaDisplayMode value");
  }
  if (options.error_mode != FormulaErrorMode::FallbackSource &&
      options.error_mode != FormulaErrorMode::HighlightErrors && options.error_mode != FormulaErrorMode::Empty) {
    throw std::invalid_argument("Invalid FormulaErrorMode value");
  }
  if (!std::isfinite(options.font_size) || options.font_size <= 0.0F) {
    throw std::invalid_argument("FormulaLayoutOptions::font_size must be finite and strictly positive");
  }
  ValidateColor(options.foreground, "FormulaLayoutOptions::foreground");
  ValidateColor(options.error_color, "FormulaLayoutOptions::error_color");
  ValidateEdgeInsets(options.padding);
}

struct PathDraw {
  Path path;
  Color color{};
  Rect bounds{};
};

struct RuleDraw {
  Rect rect{};
  Color color{};
};

struct FallbackTextDraw {
  TextRun run;
};

struct LayoutBox {
  float width = 0.0F;
  float ascent = 0.0F;
  float descent = 0.0F;
  float italic_correction = 0.0F;
  std::optional<float> top_accent_x;
  MathAtomKind atom_kind = MathAtomKind::Ord;

  struct PlacedPath {
    std::shared_ptr<const OpenTypeFace> face;
    std::shared_ptr<const GlyphOutline> outline;
    Point baseline_pos{};
    float font_size = 0.0F;
    Color color{};
  };

  struct PlacedRule {
    Rect rect{};
    Color color{};
  };

  struct PlacedText {
    Point baseline_pos{};
    Rect bounds{};
    std::string text;
    TextStyle style;
    TextShapingOptions shaping;
  };

  std::vector<PlacedPath> paths;
  std::vector<PlacedRule> rules;
  std::vector<PlacedText> texts;

  void AppendChild(const LayoutBox& child, float dx, float dy) {
    for (const auto& p : child.paths) {
      PlacedPath moved = p;
      moved.baseline_pos.x += dx;
      moved.baseline_pos.y += dy;
      paths.push_back(std::move(moved));
    }
    for (const auto& r : child.rules) {
      PlacedRule moved = r;
      moved.rect.x += dx;
      moved.rect.y += dy;
      rules.push_back(std::move(moved));
    }
    for (const auto& t : child.texts) {
      PlacedText moved = t;
      moved.baseline_pos.x += dx;
      moved.baseline_pos.y += dy;
      moved.bounds.x += dx;
      moved.bounds.y += dy;
      texts.push_back(std::move(moved));
    }
  }
};

struct RenderStyleContext {
  TeXStyleLevel level = TeXStyleLevel::Text;
  bool cramped = false;
  Color color{};
};

TeXStyleLevel ScriptStyle(TeXStyleLevel level) noexcept {
  if (level == TeXStyleLevel::Display || level == TeXStyleLevel::Text) {
    return TeXStyleLevel::Script;
  }
  return TeXStyleLevel::ScriptScript;
}

TeXStyleLevel FractionChildStyle(TeXStyleLevel level) noexcept {
  if (level == TeXStyleLevel::Display) return TeXStyleLevel::Text;
  if (level == TeXStyleLevel::Text) return TeXStyleLevel::Script;
  return TeXStyleLevel::ScriptScript;
}

float StyleScale(const MathConstants& k, TeXStyleLevel level) noexcept {
  switch (level) {
    case TeXStyleLevel::Display:
    case TeXStyleLevel::Text:
      return 1.0F;
    case TeXStyleLevel::Script:
      return k.script_scale;
    case TeXStyleLevel::ScriptScript:
      return k.script_script_scale;
  }
  return 1.0F;
}

float InterAtomSpaceMu(MathAtomKind left, MathAtomKind right, TeXStyleLevel level) noexcept {
  const bool script = (level == TeXStyleLevel::Script || level == TeXStyleLevel::ScriptScript);
  auto non_script = [script](float mu) { return script ? 0.0F : mu; };

  switch (left) {
    case MathAtomKind::Ord:
      switch (right) {
        case MathAtomKind::Op: return 3.0F;
        case MathAtomKind::Bin: return non_script(4.0F);
        case MathAtomKind::Rel: return non_script(5.0F);
        case MathAtomKind::Inner: return non_script(3.0F);
        default: return 0.0F;
      }
    case MathAtomKind::Op:
      switch (right) {
        case MathAtomKind::Ord: return 3.0F;
        case MathAtomKind::Op: return 3.0F;
        case MathAtomKind::Rel: return non_script(5.0F);
        case MathAtomKind::Inner: return non_script(3.0F);
        default: return 0.0F;
      }
    case MathAtomKind::Bin:
      switch (right) {
        case MathAtomKind::Ord:
        case MathAtomKind::Op:
        case MathAtomKind::Open:
        case MathAtomKind::Inner:
          return non_script(4.0F);
        default:
          return 0.0F;
      }
    case MathAtomKind::Rel:
      switch (right) {
        case MathAtomKind::Ord:
        case MathAtomKind::Op:
        case MathAtomKind::Open:
        case MathAtomKind::Inner:
          return non_script(5.0F);
        default:
          return 0.0F;
      }
    case MathAtomKind::Open:
      return 0.0F;
    case MathAtomKind::Close:
      switch (right) {
        case MathAtomKind::Op: return 3.0F;
        case MathAtomKind::Bin: return non_script(4.0F);
        case MathAtomKind::Rel: return non_script(5.0F);
        case MathAtomKind::Inner: return non_script(3.0F);
        default: return 0.0F;
      }
    case MathAtomKind::Punct:
      switch (right) {
        case MathAtomKind::Ord:
        case MathAtomKind::Op:
        case MathAtomKind::Rel:
        case MathAtomKind::Open:
        case MathAtomKind::Close:
        case MathAtomKind::Punct:
        case MathAtomKind::Inner:
          return non_script(3.0F);
        default:
          return 0.0F;
      }
    case MathAtomKind::Inner:
      switch (right) {
        case MathAtomKind::Ord: return non_script(3.0F);
        case MathAtomKind::Op: return 3.0F;
        case MathAtomKind::Bin: return non_script(4.0F);
        case MathAtomKind::Rel: return non_script(5.0F);
        case MathAtomKind::Open: return non_script(3.0F);
        case MathAtomKind::Punct: return non_script(3.0F);
        case MathAtomKind::Inner: return non_script(3.0F);
        default: return 0.0F;
      }
  }
  return 0.0F;
}

bool IsWideUnicode(char32_t cp) noexcept {
  return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
         (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE10 && cp <= 0xFE6F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
         (cp >= 0x20000 && cp <= 0x3FFFF);
}

class BoxTypesetter final {
public:
  BoxTypesetter(const FormulaLayoutOptions& options, TextMeasurer* measurer)
      : options_(options),
        primary_(FontAccess::Primary(options.math_font)),
        fallbacks_(FontAccess::Fallbacks(options.math_font)),
        measurer_(measurer) {
    if (primary_) {
      constants_ = primary_->Constants();
    }
  }

  LayoutBox LayoutFallbackSource(std::string_view source, Color color) {
    Font mono = Font::Monospace(options_.font_size * 0.9F);
    return MakePlatformTextBox(std::string(source), mono, color, MathAtomKind::Ord);
  }

  LayoutBox TypesetNode(const MathNode& node, const RenderStyleContext& ctx) {
    switch (node.kind) {
      case MathNodeKind::Sequence:
        return TypesetSequence(node.children, ctx);
      case MathNodeKind::Symbol:
        return TypesetSymbol(node, ctx);
      case MathNodeKind::TextRun:
        return TypesetTextRun(node, ctx);
      case MathNodeKind::Script:
        return TypesetScript(node, ctx);
      case MathNodeKind::Fraction:
        return TypesetFraction(node, ctx);
      case MathNodeKind::Radical:
        return TypesetRadical(node, ctx);
      case MathNodeKind::Delimited:
        return TypesetDelimited(node, ctx);
      case MathNodeKind::Accent:
        return TypesetAccent(node, ctx);
      case MathNodeKind::OverUnder:
        return TypesetOverUnder(node, ctx);
      case MathNodeKind::Matrix:
        return TypesetMatrix(node, ctx);
      case MathNodeKind::Space: {
        LayoutBox b;
        b.width = node.space_em * FontSizeFor(ctx.level);
        return b;
      }
      case MathNodeKind::StyleChange:
        return LayoutBox{};
      case MathNodeKind::ColorGroup: {
        RenderStyleContext child_ctx = ctx;
        child_ctx.color = node.color;
        return TypesetSequence(node.children, child_ctx);
      }
      case MathNodeKind::Boxed:
        return TypesetBoxed(node, ctx);
      case MathNodeKind::Phantom:
        return TypesetPhantom(node, ctx);
      case MathNodeKind::ErrorToken:
        return TypesetErrorToken(node, ctx);
    }
    return LayoutBox{};
  }

  const MathConstants& Constants() const noexcept { return constants_; }

private:
  float FontSizeFor(TeXStyleLevel level) const noexcept {
    return options_.font_size * StyleScale(constants_, level);
  }

  std::pair<std::shared_ptr<const OpenTypeFace>, std::uint16_t> ResolveGlyph(char32_t cp) const noexcept {
    if (primary_) {
      if (const std::uint16_t gid = primary_->LookupGlyph(cp); gid != 0) {
        return {primary_, gid};
      }
    }
    for (const auto& fb : fallbacks_) {
      if (const std::uint16_t gid = fb->LookupGlyph(cp); gid != 0) {
        return {fb, gid};
      }
    }
    return {nullptr, 0};
  }

  LayoutBox MakeGlyphBox(const std::shared_ptr<const OpenTypeFace>& face, std::uint16_t gid, float font_size,
                         Color color, MathAtomKind atom_kind) const {
    LayoutBox box;
    box.atom_kind = atom_kind;
    if (!face || gid == 0) {
      return box;
    }
    const GlyphMetrics gm = face->GetGlyphMetrics(gid);
    const auto outline = face->GetGlyphOutline(gid);
    box.width = gm.advance_em * font_size;
    box.ascent = gm.ascent_em * font_size;
    box.descent = gm.descent_em * font_size;
    box.italic_correction = gm.italic_correction_em * font_size;
    if (gm.top_accent_em) {
      box.top_accent_x = (*gm.top_accent_em) * font_size;
    }
    if (outline && outline->has_ink) {
      box.paths.push_back({face, outline, {0.0F, 0.0F}, font_size, color});
    }
    return box;
  }

  LayoutBox MakePlatformTextBox(std::string text, const Font& font, Color color, MathAtomKind atom_kind) const {
    LayoutBox box;
    box.atom_kind = atom_kind;
    if (text.empty()) {
      return box;
    }
    const TextStyle style{font, color, TextDecoration::None};
    if (measurer_ != nullptr) {
      const TextRunMetrics rm = measurer_->MeasureRun(text, style, options_.shaping);
      box.width = std::max(0.0F, rm.advance);
      box.ascent = std::max(0.0F, std::max(rm.font_metrics.ascent, -rm.visual_bounds.y));
      box.descent =
          std::max(0.0F, std::max(rm.font_metrics.descent, rm.visual_bounds.y + rm.visual_bounds.height));
      const Rect bounds{
          std::min(0.0F, rm.visual_bounds.x),
          -box.ascent,
          std::max(box.width, rm.visual_bounds.x + rm.visual_bounds.width) - std::min(0.0F, rm.visual_bounds.x),
          box.ascent + box.descent,
      };
      box.texts.push_back({{0.0F, 0.0F}, bounds, std::move(text), style, options_.shaping});
      return box;
    }

    float estimated_w = 0.0F;
    std::size_t pos = 0;
    char32_t cp = 0;
    while (detail::DecodeUtf8(text, pos, cp)) {
      if (cp == ' ') {
        estimated_w += font.Size() * 0.30F;
      } else if (IsWideUnicode(cp)) {
        estimated_w += font.Size() * 1.00F;
      } else {
        estimated_w += font.Size() * 0.56F;
      }
    }
    box.width = std::max(estimated_w, font.Size() * 0.3F);
    box.ascent = font.Size() * 0.80F;
    box.descent = font.Size() * 0.22F;
    const Rect bounds{0.0F, -box.ascent, box.width, box.ascent + box.descent};
    box.texts.push_back({{0.0F, 0.0F}, bounds, std::move(text), style, options_.shaping});
    return box;
  }

  LayoutBox TypesetSequence(const std::vector<MathNode>& children, const RenderStyleContext& ctx) {
    LayoutBox result;
    RenderStyleContext active = ctx;
    std::vector<LayoutBox> items;
    items.reserve(children.size());

    for (const auto& child : children) {
      if (child.kind == MathNodeKind::StyleChange && child.style_override) {
        active.level = *child.style_override;
        continue;
      }
      LayoutBox box = TypesetNode(child, active);
      if (child.kind == MathNodeKind::Symbol || child.kind == MathNodeKind::Script ||
          child.kind == MathNodeKind::Delimited || child.kind == MathNodeKind::Matrix ||
          child.kind == MathNodeKind::TextRun || child.kind == MathNodeKind::OverUnder) {
        box.atom_kind = child.atom_kind;
      }
      items.push_back(std::move(box));
    }

    for (std::size_t i = 0; i < items.size(); ++i) {
      if (items[i].atom_kind == MathAtomKind::Bin) {
        const bool no_prev = (i == 0);
        const bool prev_forces_unary =
            !no_prev && (items[i - 1].atom_kind == MathAtomKind::Bin || items[i - 1].atom_kind == MathAtomKind::Op ||
                         items[i - 1].atom_kind == MathAtomKind::Rel || items[i - 1].atom_kind == MathAtomKind::Open ||
                         items[i - 1].atom_kind == MathAtomKind::Punct);
        const bool next_forces_unary =
            (i + 1 >= items.size()) || items[i + 1].atom_kind == MathAtomKind::Rel ||
            items[i + 1].atom_kind == MathAtomKind::Close || items[i + 1].atom_kind == MathAtomKind::Punct;
        if (no_prev || prev_forces_unary || next_forces_unary) {
          items[i].atom_kind = MathAtomKind::Ord;
        }
      }
    }

    const float mu_px = FontSizeFor(active.level) / 18.0F;
    float x = 0.0F;
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (i > 0) {
        const float mu = InterAtomSpaceMu(items[i - 1].atom_kind, items[i].atom_kind, active.level);
        x += mu * mu_px;
      }
      result.AppendChild(items[i], x, 0.0F);
      x += items[i].width;
      result.ascent = std::max(result.ascent, items[i].ascent);
      result.descent = std::max(result.descent, items[i].descent);
    }
    result.width = std::max(0.0F, x);
    if (!items.empty()) {
      result.italic_correction = items.back().italic_correction;
      if (items.size() == 1) {
        result.top_accent_x = items.front().top_accent_x;
        result.atom_kind = items.front().atom_kind;
      }
    }
    return result;
  }

  LayoutBox TypesetSymbol(const MathNode& node, const RenderStyleContext& ctx) {
    const float fsize = FontSizeFor(ctx.level);
    const char32_t mapped = detail::MapMathVariantCodepoint(node.codepoint, node.font_variant);
    auto [face, gid] = ResolveGlyph(mapped);
    if (gid == 0 && mapped != node.codepoint) {
      std::tie(face, gid) = ResolveGlyph(node.codepoint);
    }
    if (gid == 0) {
      std::string utf8;
      detail::AppendUtf8(utf8, node.codepoint);
      Font fb_font = options_.text_font.WithSize(fsize);
      return MakePlatformTextBox(std::move(utf8), fb_font, ctx.color, node.atom_kind);
    }

    if (node.is_large_op && ctx.level == TeXStyleLevel::Display && face) {
      if (const auto* vc = face->VerticalConstruction(gid)) {
        const float min_h = constants_.display_operator_min_height * fsize;
        std::uint16_t chosen = gid;
        for (const auto& var : vc->variants) {
          chosen = var.glyph_id;
          if (var.advance_em * fsize >= min_h) {
            break;
          }
        }
        LayoutBox op_box = MakeGlyphBox(face, chosen, fsize, ctx.color, node.atom_kind);
        const float axis = constants_.axis_height * fsize;
        const float half = 0.5F * (op_box.ascent + op_box.descent);
        const float dy = half - op_box.ascent + axis;
        LayoutBox centered;
        centered.width = op_box.width;
        centered.ascent = std::max(0.0F, op_box.ascent + dy);
        centered.descent = std::max(0.0F, op_box.descent - dy);
        centered.italic_correction = op_box.italic_correction;
        centered.atom_kind = node.atom_kind;
        centered.AppendChild(op_box, 0.0F, -dy);
        return centered;
      }
    }

    return MakeGlyphBox(face, gid, fsize, ctx.color, node.atom_kind);
  }

  LayoutBox TypesetTextRun(const MathNode& node, const RenderStyleContext& ctx) {
    const float fsize = FontSizeFor(ctx.level);
    if (node.text.empty()) {
      return LayoutBox{};
    }

    bool all_in_vector_font = true;
    std::vector<std::tuple<std::shared_ptr<const OpenTypeFace>, std::uint16_t, char32_t>> resolved;
    std::size_t pos = 0;
    char32_t cp = 0;
    const MathFontVariant variant = node.text_monospace
                                        ? MathFontVariant::Monospace
                                        : (node.text_bold ? MathFontVariant::Bold
                                                          : (node.text_italic ? MathFontVariant::Italic
                                                                              : MathFontVariant::Normal));
    while (detail::DecodeUtf8(node.text, pos, cp)) {
      if (cp == ' ') {
        resolved.emplace_back(nullptr, 0, cp);
        continue;
      }
      const char32_t mapped = detail::MapMathVariantCodepoint(cp, variant);
      auto [face, gid] = ResolveGlyph(mapped);
      if (gid == 0 && mapped != cp) {
        std::tie(face, gid) = ResolveGlyph(cp);
      }
      if (gid == 0) {
        all_in_vector_font = false;
        break;
      }
      resolved.emplace_back(std::move(face), gid, cp);
    }

    if (all_in_vector_font && primary_) {
      LayoutBox box;
      box.atom_kind = node.atom_kind;
      float x = 0.0F;
      for (const auto& [face, gid, ch] : resolved) {
        if (ch == ' ') {
          x += fsize * 0.30F;
          continue;
        }
        LayoutBox g = MakeGlyphBox(face, gid, fsize, ctx.color, MathAtomKind::Ord);
        box.AppendChild(g, x, 0.0F);
        x += g.width;
        box.ascent = std::max(box.ascent, g.ascent);
        box.descent = std::max(box.descent, g.descent);
      }
      box.width = x;
      return box;
    }

    Font fb_font = node.text_monospace ? Font::Monospace(fsize) : options_.text_font.WithSize(fsize);
    if (node.text_bold) fb_font = fb_font.WithWeight(FontWeight::Bold);
    if (node.text_italic) fb_font = fb_font.WithSlant(FontSlant::Italic);
    return MakePlatformTextBox(node.text, fb_font, ctx.color, node.atom_kind);
  }

  LayoutBox TypesetScript(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.size() < 3) {
      return LayoutBox{};
    }
    const bool has_sup = node.has_rule;
    const bool has_sub = node.accent_stretchy;
    const float fsize = FontSizeFor(ctx.level);

    LayoutBox base = TypesetNode(node.children[0], ctx);
    RenderStyleContext sup_ctx = ctx;
    sup_ctx.level = ScriptStyle(ctx.level);
    RenderStyleContext sub_ctx = ctx;
    sub_ctx.level = ScriptStyle(ctx.level);
    sub_ctx.cramped = true;

    LayoutBox sup = has_sup ? TypesetNode(node.children[1], sup_ctx) : LayoutBox{};
    LayoutBox sub = has_sub ? TypesetNode(node.children[2], sub_ctx) : LayoutBox{};

    const bool use_limits =
        (node.limits_mode == LimitsMode::Limits) ||
        (node.limits_mode == LimitsMode::Auto && node.movable_limits && ctx.level == TeXStyleLevel::Display);

    if (use_limits) {
      LayoutBox out;
      out.atom_kind = node.atom_kind;
      const float ic = base.italic_correction;
      const float max_w = std::max({base.width, sup.width, sub.width});
      const float base_x = 0.5F * (max_w - base.width);
      out.AppendChild(base, base_x, 0.0F);
      out.ascent = base.ascent;
      out.descent = base.descent;
      out.width = max_w;

      if (has_sup) {
        const float gap = std::max(constants_.upper_limit_gap_min * fsize,
                                   constants_.upper_limit_baseline_rise_min * fsize - sup.descent);
        const float sup_baseline_y = -(base.ascent + gap + sup.descent);
        const float sup_x = 0.5F * (max_w - sup.width) + 0.5F * ic;
        out.AppendChild(sup, sup_x, sup_baseline_y);
        out.ascent = std::max(out.ascent, -sup_baseline_y + sup.ascent);
        out.width = std::max(out.width, sup_x + sup.width);
      }
      if (has_sub) {
        const float gap = std::max(constants_.lower_limit_gap_min * fsize,
                                   constants_.lower_limit_baseline_drop_min * fsize - sub.ascent);
        const float sub_baseline_y = base.descent + gap + sub.ascent;
        const float sub_x = std::max(0.0F, 0.5F * (max_w - sub.width) - 0.5F * ic);
        out.AppendChild(sub, sub_x, sub_baseline_y);
        out.descent = std::max(out.descent, sub_baseline_y + sub.descent);
        out.width = std::max(out.width, sub_x + sub.width);
      }
      return out;
    }

    float sup_shift = 0.0F;
    float sub_shift = 0.0F;
    const float base_sup_drop = std::max(0.0F, base.ascent - constants_.superscript_baseline_drop_max * fsize);
    const float base_sub_drop = base.descent + constants_.subscript_baseline_drop_min * fsize;

    if (has_sup) {
      const float min_shift =
          (ctx.cramped ? constants_.superscript_shift_up_cramped : constants_.superscript_shift_up) * fsize;
      sup_shift = std::max({min_shift, base_sup_drop, sup.descent + constants_.superscript_bottom_min * fsize});
    }
    if (has_sub) {
      sub_shift =
          std::max({constants_.subscript_shift_down * fsize, base_sub_drop,
                    sub.ascent - constants_.subscript_top_max * fsize});
    }
    if (has_sup && has_sub) {
      const float gap = (sup_shift - sup.descent) - (sub.ascent - sub_shift);
      const float min_gap = constants_.sub_superscript_gap_min * fsize;
      if (gap < min_gap) {
        sub_shift += (min_gap - gap);
        const float psi = constants_.superscript_bottom_max_with_subscript * fsize - (sup_shift - sup.descent);
        if (psi > 0.0F) {
          sup_shift += psi;
          sub_shift -= psi;
        }
      }
    }

    LayoutBox out;
    out.atom_kind = node.atom_kind;
    out.AppendChild(base, 0.0F, 0.0F);
    out.ascent = base.ascent;
    out.descent = base.descent;

    const float sup_x = base.width + base.italic_correction;
    const float sub_x = base.width;
    float right_edge = base.width;

    if (has_sup) {
      out.AppendChild(sup, sup_x, -sup_shift);
      out.ascent = std::max(out.ascent, sup_shift + sup.ascent);
      out.descent = std::max(out.descent, sup.descent - sup_shift);
      right_edge = std::max(right_edge, sup_x + sup.width);
    }
    if (has_sub) {
      out.AppendChild(sub, sub_x, sub_shift);
      out.ascent = std::max(out.ascent, sub.ascent - sub_shift);
      out.descent = std::max(out.descent, sub_shift + sub.descent);
      right_edge = std::max(right_edge, sub_x + sub.width);
    }
    out.width = right_edge + constants_.space_after_script * fsize;
    return out;
  }

  LayoutBox TypesetFraction(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.size() < 2) {
      return LayoutBox{};
    }
    RenderStyleContext active = ctx;
    if (node.style_override) {
      active.level = *node.style_override;
    }
    const bool is_display = (active.level == TeXStyleLevel::Display);
    const float fsize = FontSizeFor(active.level);

    RenderStyleContext num_ctx = active;
    num_ctx.level = FractionChildStyle(active.level);
    RenderStyleContext den_ctx = active;
    den_ctx.level = FractionChildStyle(active.level);
    den_ctx.cramped = true;

    LayoutBox numer = TypesetNode(node.children[0], num_ctx);
    LayoutBox denom = TypesetNode(node.children[1], den_ctx);

    const float axis = constants_.axis_height * fsize;
    const float content_w = std::max(numer.width, denom.width);
    const float rule_t = node.has_rule ? constants_.fraction_rule_thickness * fsize : 0.0F;
    const float pad_x = fsize * 0.12F;

    float num_shift = 0.0F;
    float den_shift = 0.0F;
    if (node.has_rule) {
      num_shift =
          (is_display ? constants_.fraction_numerator_display_style_shift_up : constants_.fraction_numerator_shift_up) *
          fsize;
      den_shift = (is_display ? constants_.fraction_denominator_display_style_shift_down
                              : constants_.fraction_denominator_shift_down) *
                  fsize;
      const float min_num_gap =
          (is_display ? constants_.fraction_num_display_style_gap_min : constants_.fraction_numerator_gap_min) * fsize;
      const float min_den_gap =
          (is_display ? constants_.fraction_denom_display_style_gap_min : constants_.fraction_denominator_gap_min) *
          fsize;

      const float rule_top = axis + 0.5F * rule_t;
      const float rule_bot = axis - 0.5F * rule_t;
      num_shift = std::max(num_shift, rule_top + min_num_gap + numer.descent);
      den_shift = std::max(den_shift, den_shift);
      den_shift = std::max(den_shift, denom.ascent + min_den_gap - rule_bot);
    } else {
      num_shift =
          (is_display ? constants_.stack_top_display_style_shift_up : constants_.stack_top_shift_up) * fsize;
      den_shift =
          (is_display ? constants_.stack_bottom_display_style_shift_down : constants_.stack_bottom_shift_down) * fsize;
      const float min_gap = (is_display ? constants_.stack_display_style_gap_min : constants_.stack_gap_min) * fsize;
      const float gap = (num_shift - numer.descent) - (denom.ascent - den_shift);
      if (gap < min_gap) {
        const float delta = 0.5F * (min_gap - gap);
        num_shift += delta;
        den_shift += delta;
      }
    }

    LayoutBox frac;
    frac.atom_kind = MathAtomKind::Inner;
    frac.width = content_w + 2.0F * pad_x;
    frac.ascent = std::max(num_shift + numer.ascent, axis + 0.5F * rule_t);
    frac.descent = std::max(den_shift + denom.descent, std::max(0.0F, 0.5F * rule_t - axis));

    frac.AppendChild(numer, pad_x + 0.5F * (content_w - numer.width), -num_shift);
    frac.AppendChild(denom, pad_x + 0.5F * (content_w - denom.width), den_shift);

    if (node.has_rule) {
      frac.rules.push_back({{pad_x * 0.5F, -(axis + 0.5F * rule_t), content_w + pad_x, rule_t}, active.color});
    }

    if (node.left_delim != 0 || node.right_delim != 0) {
      return WrapWithDelimiters(frac, node.left_delim, node.right_delim, DelimSizeLevel::Auto, active);
    }
    return frac;
  }

  LayoutBox BuildVerticalDelim(char32_t cp, float target_height, float fsize, Color color,
                               MathAtomKind atom_kind) const {
    if (cp == 0) {
      return LayoutBox{};
    }
    auto [face, gid] = ResolveGlyph(cp);
    if (!face || gid == 0) {
      return LayoutBox{};
    }

    const GlyphConstruction* vc = face->VerticalConstruction(gid);
    if (!vc) {
      return MakeGlyphBox(face, gid, fsize, color, atom_kind);
    }

    for (const auto& var : vc->variants) {
      if (var.advance_em * fsize >= target_height) {
        return MakeGlyphBox(face, var.glyph_id, fsize, color, atom_kind);
      }
    }

    if (vc->assembly && !vc->assembly->parts.empty()) {
      const auto& parts = vc->assembly->parts;
      const float min_overlap = constants_.min_connector_overlap * fsize;

      auto total_height_for_repeats = [&](int repeats) -> float {
        std::vector<const detail::GlyphAssemblyPart*> seq;
        for (const auto& p : parts) {
          if (p.is_extender) {
            for (int r = 0; r < repeats; ++r) seq.push_back(&p);
          } else {
            seq.push_back(&p);
          }
        }
        if (seq.empty()) return 0.0F;
        float h = seq[0]->full_advance_em * fsize;
        for (std::size_t i = 1; i < seq.size(); ++i) {
          const float overlap =
              std::min({seq[i - 1]->end_connector_em * fsize, seq[i]->start_connector_em * fsize, min_overlap});
          h += std::max(0.0F, seq[i]->full_advance_em * fsize - overlap);
        }
        return h;
      };

      int repeats = 1;
      while (repeats < 64 && total_height_for_repeats(repeats) < target_height) {
        ++repeats;
      }

      std::vector<const detail::GlyphAssemblyPart*> seq;
      for (const auto& p : parts) {
        if (p.is_extender) {
          for (int r = 0; r < repeats; ++r) seq.push_back(&p);
        } else {
          seq.push_back(&p);
        }
      }

      LayoutBox assembled;
      assembled.atom_kind = atom_kind;
      float cur_y = 0.0F;
      for (std::size_t i = 0; i < seq.size(); ++i) {
        if (i > 0) {
          const float max_ov = std::min(seq[i - 1]->end_connector_em * fsize, seq[i]->start_connector_em * fsize);
          const float ov = std::max(min_overlap, max_ov * 0.5F);
          cur_y -= std::min(max_ov, ov);
        }
        LayoutBox part_box = MakeGlyphBox(face, seq[i]->glyph_id, fsize, color, atom_kind);
        assembled.AppendChild(part_box, 0.0F, -(cur_y + part_box.descent));
        assembled.width = std::max(assembled.width, part_box.width);
        cur_y += seq[i]->full_advance_em * fsize;
      }
      assembled.ascent = cur_y;
      assembled.descent = 0.0F;
      return assembled;
    }

    if (!vc->variants.empty()) {
      return MakeGlyphBox(face, vc->variants.back().glyph_id, fsize, color, atom_kind);
    }
    return MakeGlyphBox(face, gid, fsize, color, atom_kind);
  }

  LayoutBox BuildHorizontalStretchy(char32_t cp, float target_width, float fsize, Color color) const {
    auto [face, gid] = ResolveGlyph(cp);
    if (!face || gid == 0) {
      return LayoutBox{};
    }
    const GlyphConstruction* hc = face->HorizontalConstruction(gid);
    if (!hc) {
      return MakeGlyphBox(face, gid, fsize, color, MathAtomKind::Ord);
    }

    for (const auto& var : hc->variants) {
      if (var.advance_em * fsize >= target_width) {
        return MakeGlyphBox(face, var.glyph_id, fsize, color, MathAtomKind::Ord);
      }
    }

    if (hc->assembly && !hc->assembly->parts.empty()) {
      const auto& parts = hc->assembly->parts;
      const float min_overlap = constants_.min_connector_overlap * fsize;

      auto total_w_for_repeats = [&](int repeats) -> float {
        std::vector<const detail::GlyphAssemblyPart*> seq;
        for (const auto& p : parts) {
          if (p.is_extender) {
            for (int r = 0; r < repeats; ++r) seq.push_back(&p);
          } else {
            seq.push_back(&p);
          }
        }
        if (seq.empty()) return 0.0F;
        float w = seq[0]->full_advance_em * fsize;
        for (std::size_t i = 1; i < seq.size(); ++i) {
          const float overlap =
              std::min({seq[i - 1]->end_connector_em * fsize, seq[i]->start_connector_em * fsize, min_overlap});
          w += std::max(0.0F, seq[i]->full_advance_em * fsize - overlap);
        }
        return w;
      };

      int repeats = 1;
      while (repeats < 64 && total_w_for_repeats(repeats) < target_width) {
        ++repeats;
      }

      std::vector<const detail::GlyphAssemblyPart*> seq;
      for (const auto& p : parts) {
        if (p.is_extender) {
          for (int r = 0; r < repeats; ++r) seq.push_back(&p);
        } else {
          seq.push_back(&p);
        }
      }

      LayoutBox assembled;
      float cur_x = 0.0F;
      for (std::size_t i = 0; i < seq.size(); ++i) {
        if (i > 0) {
          const float max_ov = std::min(seq[i - 1]->end_connector_em * fsize, seq[i]->start_connector_em * fsize);
          cur_x -= std::min(max_ov, std::max(min_overlap, max_ov * 0.5F));
        }
        LayoutBox part_box = MakeGlyphBox(face, seq[i]->glyph_id, fsize, color, MathAtomKind::Ord);
        assembled.AppendChild(part_box, cur_x, 0.0F);
        assembled.ascent = std::max(assembled.ascent, part_box.ascent);
        assembled.descent = std::max(assembled.descent, part_box.descent);
        cur_x += seq[i]->full_advance_em * fsize;
      }
      assembled.width = cur_x;
      return assembled;
    }

    if (!hc->variants.empty()) {
      return MakeGlyphBox(face, hc->variants.back().glyph_id, fsize, color, MathAtomKind::Ord);
    }
    return MakeGlyphBox(face, gid, fsize, color, MathAtomKind::Ord);
  }

  LayoutBox CenterOnAxis(const LayoutBox& box, float axis) const {
    const float total_h = box.ascent + box.descent;
    const float desired_ascent = 0.5F * total_h + axis;
    const float dy = desired_ascent - box.ascent;
    LayoutBox out;
    out.width = box.width;
    out.ascent = std::max(0.0F, desired_ascent);
    out.descent = std::max(0.0F, total_h - desired_ascent);
    out.atom_kind = box.atom_kind;
    out.AppendChild(box, 0.0F, -dy);
    return out;
  }

  LayoutBox WrapWithDelimiters(const LayoutBox& body, char32_t left_cp, char32_t right_cp, DelimSizeLevel size_level,
                               const RenderStyleContext& ctx) const {
    const float fsize = FontSizeFor(ctx.level);
    const float axis = constants_.axis_height * fsize;

    float target_h = 0.0F;
    switch (size_level) {
      case DelimSizeLevel::Big1: target_h = fsize * 1.2F; break;
      case DelimSizeLevel::Big2: target_h = fsize * 1.8F; break;
      case DelimSizeLevel::Big3: target_h = fsize * 2.4F; break;
      case DelimSizeLevel::Big4: target_h = fsize * 3.0F; break;
      case DelimSizeLevel::Auto: {
        const float delta = std::max(body.ascent - axis, body.descent + axis);
        target_h = std::max(2.0F * delta * 0.92F, fsize * 1.0F);
        break;
      }
    }

    LayoutBox out;
    out.atom_kind = MathAtomKind::Inner;
    float x = 0.0F;
    if (left_cp != 0) {
      LayoutBox lbox = CenterOnAxis(BuildVerticalDelim(left_cp, target_h, fsize, ctx.color, MathAtomKind::Open), axis);
      out.AppendChild(lbox, x, 0.0F);
      x += lbox.width;
      out.ascent = std::max(out.ascent, lbox.ascent);
      out.descent = std::max(out.descent, lbox.descent);
    }

    out.AppendChild(body, x, 0.0F);
    x += body.width;
    out.ascent = std::max(out.ascent, body.ascent);
    out.descent = std::max(out.descent, body.descent);

    if (right_cp != 0) {
      LayoutBox rbox =
          CenterOnAxis(BuildVerticalDelim(right_cp, target_h, fsize, ctx.color, MathAtomKind::Close), axis);
      out.AppendChild(rbox, x, 0.0F);
      x += rbox.width;
      out.ascent = std::max(out.ascent, rbox.ascent);
      out.descent = std::max(out.descent, rbox.descent);
    }
    out.width = x;
    return out;
  }

  LayoutBox TypesetDelimited(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.empty()) {
      const float fsize = FontSizeFor(ctx.level);
      const float axis = constants_.axis_height * fsize;
      float target_h = fsize * 1.2F;
      if (node.delim_size == DelimSizeLevel::Big2) target_h = fsize * 1.8F;
      else if (node.delim_size == DelimSizeLevel::Big3) target_h = fsize * 2.4F;
      else if (node.delim_size == DelimSizeLevel::Big4) target_h = fsize * 3.0F;
      return CenterOnAxis(BuildVerticalDelim(node.left_delim, target_h, fsize, ctx.color, node.atom_kind), axis);
    }
    LayoutBox body = TypesetNode(node.children[0], ctx);
    return WrapWithDelimiters(body, node.left_delim, node.right_delim, node.delim_size, ctx);
  }

  LayoutBox TypesetRadical(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.empty()) {
      return LayoutBox{};
    }
    const float fsize = FontSizeFor(ctx.level);
    RenderStyleContext inner_ctx = ctx;
    inner_ctx.cramped = true;
    LayoutBox radicand = TypesetNode(node.children[0], inner_ctx);

    const float rule_t = constants_.radical_rule_thickness * fsize;
    const float vgap =
        (ctx.level == TeXStyleLevel::Display ? constants_.radical_display_style_vertical_gap
                                             : constants_.radical_vertical_gap) *
        fsize;
    const float extra_asc = constants_.radical_extra_ascender * fsize;
    const float min_h = radicand.ascent + radicand.descent + vgap + rule_t;

    LayoutBox surd = BuildVerticalDelim(0x221A, min_h, fsize, ctx.color, MathAtomKind::Ord);
    const float surd_h = surd.ascent + surd.descent;
    const float bar_top_from_baseline = radicand.ascent + vgap + rule_t;
    const float surd_dy = bar_top_from_baseline - surd.ascent;
    const float surd_bottom = std::max(radicand.descent, surd_h - bar_top_from_baseline);

    LayoutBox out;
    out.atom_kind = MathAtomKind::Ord;

    float x = 0.0F;
    if (node.children.size() >= 2) {
      RenderStyleContext deg_ctx = ctx;
      deg_ctx.level = TeXStyleLevel::ScriptScript;
      LayoutBox deg = TypesetNode(node.children[1], deg_ctx);
      const float kern_before = constants_.radical_kern_before_degree * fsize;
      const float kern_after = constants_.radical_kern_after_degree * fsize;
      const float raise = constants_.radical_degree_bottom_raise_percent * (bar_top_from_baseline + surd_bottom);
      const float deg_baseline_y = surd_bottom - raise - deg.descent;
      const float deg_x = std::max(0.0F, kern_before);
      out.AppendChild(deg, deg_x, deg_baseline_y);
      out.ascent = std::max(out.ascent, -deg_baseline_y + deg.ascent);
      out.descent = std::max(out.descent, deg_baseline_y + deg.descent);
      x = std::max(0.0F, deg_x + deg.width + kern_after);
    }

    out.AppendChild(surd, x, -surd_dy);
    const float rad_x = x + surd.width;
    out.AppendChild(radicand, rad_x, 0.0F);
    out.rules.push_back({{rad_x - fsize * 0.02F, -bar_top_from_baseline, radicand.width + fsize * 0.08F, rule_t},
                         ctx.color});

    out.width = rad_x + radicand.width + fsize * 0.08F;
    out.ascent = std::max(out.ascent, bar_top_from_baseline + extra_asc);
    out.descent = std::max(out.descent, surd_bottom);
    return out;
  }

  LayoutBox TypesetAccent(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.empty()) {
      return LayoutBox{};
    }
    const float fsize = FontSizeFor(ctx.level);
    RenderStyleContext inner_ctx = ctx;
    inner_ctx.cramped = true;
    LayoutBox body = TypesetNode(node.children[0], inner_ctx);

    LayoutBox acc = node.accent_stretchy ? BuildHorizontalStretchy(node.codepoint, body.width, fsize, ctx.color)
                                         : MakeGlyphBox(ResolveGlyph(node.codepoint).first,
                                                        ResolveGlyph(node.codepoint).second, fsize, ctx.color,
                                                        MathAtomKind::Ord);
    const float base_attach = body.top_accent_x.value_or(0.5F * body.width);
    const float acc_attach = acc.top_accent_x.value_or(0.5F * acc.width);
    const float delta = std::min(body.ascent, constants_.accent_base_height * fsize);
    const float shift_up = std::max(body.ascent - delta, body.ascent - acc.ascent + fsize * 0.18F);

    LayoutBox out;
    out.atom_kind = body.atom_kind;
    const float acc_x = base_attach - acc_attach;
    const float left_shift = std::max(0.0F, -acc_x);

    out.AppendChild(body, left_shift, 0.0F);
    out.AppendChild(acc, left_shift + acc_x, -shift_up);
    out.width = std::max(left_shift + body.width, left_shift + acc_x + acc.width);
    out.ascent = std::max(body.ascent, shift_up + acc.ascent);
    out.descent = body.descent;
    return out;
  }

  LayoutBox TypesetOverUnder(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.empty()) {
      return LayoutBox{};
    }
    const float fsize = FontSizeFor(ctx.level);

    if (node.over_under_kind == OverUnderKind::Overline || node.over_under_kind == OverUnderKind::Underline) {
      RenderStyleContext inner = ctx;
      if (node.over_under_kind == OverUnderKind::Overline) inner.cramped = true;
      LayoutBox body = TypesetNode(node.children[0], inner);
      LayoutBox out = body;
      if (node.over_under_kind == OverUnderKind::Overline) {
        const float gap = constants_.overbar_vertical_gap * fsize;
        const float t = constants_.overbar_rule_thickness * fsize;
        const float top = body.ascent + gap + t;
        out.rules.push_back({{0.0F, -top, body.width, t}, ctx.color});
        out.ascent = top + constants_.overbar_extra_ascender * fsize;
      } else {
        const float gap = constants_.underbar_vertical_gap * fsize;
        const float t = constants_.underbar_rule_thickness * fsize;
        const float y = body.descent + gap;
        out.rules.push_back({{0.0F, y, body.width, t}, ctx.color});
        out.descent = y + t + constants_.underbar_extra_descender * fsize;
      }
      return out;
    }

    if (node.over_under_kind == OverUnderKind::Overbrace || node.over_under_kind == OverUnderKind::Underbrace) {
      LayoutBox body = TypesetNode(node.children[0], ctx);
      const char32_t brace_cp = (node.over_under_kind == OverUnderKind::Overbrace) ? 0x23DE : 0x23DF;
      LayoutBox brace = BuildHorizontalStretchy(brace_cp, body.width, fsize, ctx.color);
      const float max_w = std::max(body.width, brace.width);
      const float gap = fsize * 0.10F;
      LayoutBox out;
      out.atom_kind = MathAtomKind::Op;
      out.width = max_w;
      out.AppendChild(body, 0.5F * (max_w - body.width), 0.0F);
      out.ascent = body.ascent;
      out.descent = body.descent;
      if (node.over_under_kind == OverUnderKind::Overbrace) {
        const float y = -(body.ascent + gap + brace.descent);
        out.AppendChild(brace, 0.5F * (max_w - brace.width), y);
        out.ascent = std::max(out.ascent, -y + brace.ascent);
      } else {
        const float y = body.descent + gap + brace.ascent;
        out.AppendChild(brace, 0.5F * (max_w - brace.width), y);
        out.descent = std::max(out.descent, y + brace.descent);
      }
      return out;
    }

    if (node.over_under_kind == OverUnderKind::Overset || node.over_under_kind == OverUnderKind::Underset) {
      LayoutBox base = TypesetNode(node.children[0], ctx);
      RenderStyleContext ann_ctx = ctx;
      ann_ctx.level = ScriptStyle(ctx.level);
      LayoutBox ann = node.children.size() >= 2 ? TypesetNode(node.children[1], ann_ctx) : LayoutBox{};
      const float max_w = std::max(base.width, ann.width);
      const float gap = fsize * 0.14F;
      LayoutBox out;
      out.atom_kind = node.atom_kind;
      out.width = max_w;
      out.AppendChild(base, 0.5F * (max_w - base.width), 0.0F);
      out.ascent = base.ascent;
      out.descent = base.descent;
      if (node.over_under_kind == OverUnderKind::Overset) {
        const float y = -(base.ascent + gap + ann.descent);
        out.AppendChild(ann, 0.5F * (max_w - ann.width), y);
        out.ascent = std::max(out.ascent, -y + ann.ascent);
      } else {
        const float y = base.descent + gap + ann.ascent;
        out.AppendChild(ann, 0.5F * (max_w - ann.width), y);
        out.descent = std::max(out.descent, y + ann.descent);
      }
      return out;
    }

    const char32_t arrow_cp = (node.over_under_kind == OverUnderKind::OverArrowLeft)
                                  ? 0x2190
                                  : ((node.over_under_kind == OverUnderKind::OverArrowBoth) ? 0x2194 : 0x2192);
    if (node.atom_kind == MathAtomKind::Rel) {
      RenderStyleContext label_ctx = ctx;
      label_ctx.level = ScriptStyle(ctx.level);
      LayoutBox above = TypesetNode(node.children[0], label_ctx);
      LayoutBox below = node.children.size() >= 2 ? TypesetNode(node.children[1], label_ctx) : LayoutBox{};
      const float target_w = std::max({above.width, below.width, fsize * 1.1F}) + fsize * 0.5F;
      LayoutBox arrow = BuildHorizontalStretchy(arrow_cp, target_w, fsize, ctx.color);
      const float max_w = std::max({arrow.width, above.width, below.width});
      LayoutBox out;
      out.atom_kind = MathAtomKind::Rel;
      out.width = max_w;
      out.AppendChild(arrow, 0.5F * (max_w - arrow.width), 0.0F);
      out.ascent = arrow.ascent;
      out.descent = arrow.descent;
      if (above.width > 0.0F || above.ascent > 0.0F) {
        const float y = -(arrow.ascent + fsize * 0.10F + above.descent);
        out.AppendChild(above, 0.5F * (max_w - above.width), y);
        out.ascent = std::max(out.ascent, -y + above.ascent);
      }
      if (below.width > 0.0F || below.ascent > 0.0F) {
        const float y = arrow.descent + fsize * 0.10F + below.ascent;
        out.AppendChild(below, 0.5F * (max_w - below.width), y);
        out.descent = std::max(out.descent, y + below.descent);
      }
      return out;
    }

    LayoutBox body = TypesetNode(node.children[0], ctx);
    LayoutBox arrow = BuildHorizontalStretchy(arrow_cp, body.width, fsize * 0.85F, ctx.color);
    const float max_w = std::max(body.width, arrow.width);
    const float gap = fsize * 0.08F;
    const float y = -(body.ascent + gap + arrow.descent);
    LayoutBox out;
    out.atom_kind = MathAtomKind::Ord;
    out.width = max_w;
    out.AppendChild(body, 0.5F * (max_w - body.width), 0.0F);
    out.AppendChild(arrow, 0.5F * (max_w - arrow.width), y);
    out.ascent = std::max(body.ascent, -y + arrow.ascent);
    out.descent = body.descent;
    return out;
  }

  LayoutBox TypesetMatrix(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.matrix_rows.empty()) {
      return LayoutBox{};
    }
    RenderStyleContext cell_ctx = ctx;
    if (node.matrix_compact) {
      cell_ctx.level = TeXStyleLevel::Script;
    } else if (ctx.level == TeXStyleLevel::Display && node.left_delim != 0) {
      cell_ctx.level = TeXStyleLevel::Text;
    }
    const float fsize = FontSizeFor(cell_ctx.level);

    const std::size_t num_rows = node.matrix_rows.size();
    std::size_t num_cols = 0;
    for (const auto& row : node.matrix_rows) {
      num_cols = std::max(num_cols, row.size());
    }
    if (num_cols == 0) {
      return LayoutBox{};
    }

    std::vector<std::vector<LayoutBox>> cells(num_rows);
    std::vector<float> col_widths(num_cols, 0.0F);
    std::vector<float> row_ascents(num_rows, fsize * 0.70F);
    std::vector<float> row_descents(num_rows, fsize * 0.25F);

    for (std::size_t r = 0; r < num_rows; ++r) {
      cells[r].resize(num_cols);
      for (std::size_t c = 0; c < node.matrix_rows[r].size(); ++c) {
        cells[r][c] = TypesetNode(node.matrix_rows[r][c], cell_ctx);
        col_widths[c] = std::max(col_widths[c], cells[r][c].width);
        row_ascents[r] = std::max(row_ascents[r], cells[r][c].ascent);
        row_descents[r] = std::max(row_descents[r], cells[r][c].descent);
      }
    }

    const float col_gap = fsize * (node.matrix_compact ? 0.45F : 0.85F);
    const float row_gap = fsize * (node.matrix_compact ? 0.20F : 0.35F);

    float total_w = 0.0F;
    for (std::size_t c = 0; c < num_cols; ++c) {
      if (c > 0) total_w += col_gap;
      total_w += col_widths[c];
    }

    float total_h = 0.0F;
    for (std::size_t r = 0; r < num_rows; ++r) {
      if (r > 0) total_h += row_gap;
      total_h += row_ascents[r] + row_descents[r];
    }

    const float axis = constants_.axis_height * FontSizeFor(ctx.level);
    const float top_y = -(0.5F * total_h + axis);

    LayoutBox grid;
    grid.width = total_w;
    grid.ascent = std::max(0.0F, -top_y);
    grid.descent = std::max(0.0F, total_h + top_y);
    grid.atom_kind = MathAtomKind::Inner;

    float cur_y = top_y;
    for (std::size_t r = 0; r < num_rows; ++r) {
      const float baseline_y = cur_y + row_ascents[r];
      float cur_x = 0.0F;
      for (std::size_t c = 0; c < num_cols; ++c) {
        ColumnAlign align = ColumnAlign::Center;
        if (!node.column_aligns.empty()) {
          align = node.column_aligns[c % node.column_aligns.size()];
        }
        float dx = cur_x;
        if (align == ColumnAlign::Center) {
          dx += 0.5F * (col_widths[c] - cells[r][c].width);
        } else if (align == ColumnAlign::Right) {
          dx += (col_widths[c] - cells[r][c].width);
        }
        grid.AppendChild(cells[r][c], dx, baseline_y);
        cur_x += col_widths[c] + col_gap;
      }
      cur_y += row_ascents[r] + row_descents[r] + row_gap;
    }

    if (node.left_delim != 0 || node.right_delim != 0) {
      return WrapWithDelimiters(grid, node.left_delim, node.right_delim, DelimSizeLevel::Auto, ctx);
    }
    return grid;
  }

  LayoutBox TypesetBoxed(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.empty()) {
      return LayoutBox{};
    }
    const float fsize = FontSizeFor(ctx.level);
    LayoutBox inner = TypesetNode(node.children[0], ctx);
    const float pad = fsize * 0.22F;
    const float stroke = std::max(1.0F, constants_.fraction_rule_thickness * fsize);

    LayoutBox out;
    out.width = inner.width + 2.0F * (pad + stroke);
    out.ascent = inner.ascent + pad + stroke;
    out.descent = inner.descent + pad + stroke;
    out.atom_kind = MathAtomKind::Ord;
    out.AppendChild(inner, pad + stroke, 0.0F);

    const float top = -out.ascent;
    const float total_h = out.ascent + out.descent;
    out.rules.push_back({{0.0F, top, out.width, stroke}, ctx.color});
    out.rules.push_back({{0.0F, top + total_h - stroke, out.width, stroke}, ctx.color});
    out.rules.push_back({{0.0F, top, stroke, total_h}, ctx.color});
    out.rules.push_back({{out.width - stroke, top, stroke, total_h}, ctx.color});
    return out;
  }

  LayoutBox TypesetPhantom(const MathNode& node, const RenderStyleContext& ctx) {
    if (node.children.empty()) {
      return LayoutBox{};
    }
    LayoutBox inner = TypesetNode(node.children[0], ctx);
    LayoutBox out;
    out.width = node.phantom_horizontal ? inner.width : 0.0F;
    out.ascent = node.phantom_vertical ? inner.ascent : 0.0F;
    out.descent = node.phantom_vertical ? inner.descent : 0.0F;
    return out;
  }

  LayoutBox TypesetErrorToken(const MathNode& node, const RenderStyleContext& ctx) {
    const float fsize = FontSizeFor(ctx.level);
    Font mono = Font::Monospace(fsize * 0.9F);
    return MakePlatformTextBox(node.text, mono, options_.error_color, MathAtomKind::Ord);
  }

  const FormulaLayoutOptions& options_;
  std::shared_ptr<const OpenTypeFace> primary_;
  const std::vector<std::shared_ptr<const OpenTypeFace>>& fallbacks_;
  TextMeasurer* measurer_ = nullptr;
  MathConstants constants_{};
};

} // namespace

struct FormulaLayout::Data {
  FormulaDocument document;
  FormulaMetrics metrics{};
  std::vector<PathDraw> paths;
  std::vector<RuleDraw> rules;
  std::vector<FallbackTextDraw> texts;
};

namespace {

void ExpandBounds(Rect& dst, bool& has_bounds, const Rect& src) noexcept {
  if (src.IsEmpty()) return;
  if (!has_bounds) {
    dst = src;
    has_bounds = true;
    return;
  }
  const float x0 = std::min(dst.x, src.x);
  const float y0 = std::min(dst.y, src.y);
  const float x1 = std::max(dst.x + dst.width, src.x + src.width);
  const float y1 = std::max(dst.y + dst.height, src.y + src.height);
  dst = {x0, y0, x1 - x0, y1 - y0};
}

} // namespace

FormulaLayout::FormulaLayout() : data_([]() {
  static const auto kEmpty = std::make_shared<FormulaLayout::Data>();
  return kEmpty;
}()) {}

FormulaLayout::FormulaLayout(std::shared_ptr<const Data> data)
    : data_(data ? std::move(data) : FormulaLayout().data_) {}

bool FormulaLayout::IsEmpty() const noexcept {
  return data_->paths.empty() && data_->rules.empty() && data_->texts.empty();
}

const FormulaDocument& FormulaLayout::Document() const noexcept {
  return data_->document;
}

const FormulaMetrics& FormulaLayout::Metrics() const noexcept {
  return data_->metrics;
}

bool FormulaLayout::HasFallbackTextRuns() const noexcept {
  return !data_->texts.empty();
}

void FormulaLayout::Paint(PaintContext& context, Point origin) const {
  if (!std::isfinite(origin.x) || !std::isfinite(origin.y)) {
    throw std::invalid_argument("FormulaLayout::Paint origin must be finite");
  }
  if (IsEmpty()) {
    return;
  }

  const bool translate = (origin.x != 0.0F || origin.y != 0.0F);
  if (translate) {
    context.PushTransform(Transform2D{.translate_x = origin.x, .translate_y = origin.y});
  }

  for (const auto& p : data_->paths) {
    context.FillPath(p.path, p.color);
  }
  for (const auto& r : data_->rules) {
    context.DrawRect(r.rect, r.color);
  }
  if (!data_->texts.empty()) {
    std::vector<TextRun> runs;
    runs.reserve(data_->texts.size());
    for (const auto& t : data_->texts) {
      runs.push_back(t.run);
    }
    context.DrawTextRuns(std::move(runs));
  }

  if (translate) {
    context.PopTransform();
  }
}

Drawing FormulaLayout::ToDrawing(std::optional<Color> background) const {
  if (background) {
    ValidateColor(*background, "background");
  }
  const Size size = data_->metrics.size;
  Drawing drawing;
  PaintContext context(drawing, {0.0F, 0.0F, std::max(0.0F, size.width), std::max(0.0F, size.height)});
  if (background && size.width > 0.0F && size.height > 0.0F) {
    context.DrawRect({0.0F, 0.0F, size.width, size.height}, *background);
  }
  Paint(context, {0.0F, 0.0F});
  context.Finish();
  return drawing;
}

Result<VectorAsset, FormulaExportError> FormulaLayout::ToVectorAsset() const {
  const Size size = data_->metrics.size;
  if (IsEmpty() || size.width <= 0.0F || size.height <= 0.0F) {
    return Result<VectorAsset, FormulaExportError>::Failure(FormulaExportError::EmptyLayout);
  }
  if (HasFallbackTextRuns()) {
    return Result<VectorAsset, FormulaExportError>::Failure(FormulaExportError::RequiresTextRenderer);
  }
  if (!std::isfinite(size.width) || !std::isfinite(size.height)) {
    return Result<VectorAsset, FormulaExportError>::Failure(FormulaExportError::InvalidGeometry);
  }
  VectorAsset asset = VectorAsset::Create(size, [&](VectorBuilder& builder) {
    for (const auto& p : data_->paths) {
      builder.FillPath(p.path, p.color);
    }
    for (const auto& r : data_->rules) {
      if (!r.rect.IsEmpty()) {
        builder.FillPath(Path::RoundedRect(r.rect, CornerRadii{0.0F}), r.color);
      }
    }
  });
  return Result<VectorAsset, FormulaExportError>::Success(std::move(asset));
}

Result<Bitmap, SnapshotError> FormulaLayout::RenderBitmap(float scale, std::optional<Color> background) const {
  if (!std::isfinite(scale) || scale <= 0.0F) {
    throw std::invalid_argument("FormulaLayout::RenderBitmap scale must be finite and strictly positive");
  }
  if (background) {
    ValidateColor(*background, "background");
  }
  const Size size = data_->metrics.size;
  if (IsEmpty() || size.width <= 0.0F || size.height <= 0.0F) {
    return Result<Bitmap, SnapshotError>::Failure(SnapshotError::Unavailable);
  }
  return ToDrawing(background).RenderBitmap(size, scale);
}

FormulaLayout TypesetFormula(const FormulaDocument& document, const FormulaLayoutOptions& options,
                             TextMeasurer* measurer) {
  ValidateLayoutOptions(options);

  auto out = std::make_shared<FormulaLayout::Data>();
  out->document = document;

  const auto& storage = DocumentAccess::Get(document);
  BoxTypesetter engine(options, measurer);

  LayoutBox root_box;
  if (!document.IsValid()) {
    if (options.error_mode == FormulaErrorMode::Empty) {
      return FormulaLayout(std::move(out));
    }
    if (options.error_mode == FormulaErrorMode::FallbackSource) {
      root_box = engine.LayoutFallbackSource(storage.source, options.foreground);
    } else {
      RenderStyleContext ctx;
      ctx.level = (options.mode == FormulaDisplayMode::Display) ? TeXStyleLevel::Display : TeXStyleLevel::Text;
      ctx.color = options.foreground;
      root_box = engine.TypesetNode(storage.root, ctx);
      if (root_box.paths.empty() && root_box.rules.empty() && root_box.texts.empty() && !storage.source.empty()) {
        root_box = engine.LayoutFallbackSource(storage.source, options.error_color);
      }
    }
  } else {
    RenderStyleContext ctx;
    ctx.level = (options.mode == FormulaDisplayMode::Display) ? TeXStyleLevel::Display : TeXStyleLevel::Text;
    ctx.color = options.foreground;
    root_box = engine.TypesetNode(storage.root, ctx);
  }

  const float offset_x = options.padding.left;
  const float baseline = options.padding.top + root_box.ascent;
  const float total_w = options.padding.left + root_box.width + options.padding.right;
  const float total_h = options.padding.top + root_box.ascent + root_box.descent + options.padding.bottom;

  bool has_ink = false;
  Rect ink{};

  out->paths.reserve(root_box.paths.size());
  for (const auto& p : root_box.paths) {
    const Point origin{offset_x + p.baseline_pos.x, baseline + p.baseline_pos.y};
    Path scaled = p.face->BuildScaledPath(*p.outline, p.font_size, origin);
    if (!scaled.IsEmpty()) {
      const Rect b = scaled.Bounds();
      ExpandBounds(ink, has_ink, b);
      out->paths.push_back({std::move(scaled), p.color, b});
    }
  }

  out->rules.reserve(root_box.rules.size());
  for (const auto& r : root_box.rules) {
    Rect moved{offset_x + r.rect.x, baseline + r.rect.y, r.rect.width, r.rect.height};
    ExpandBounds(ink, has_ink, moved);
    out->rules.push_back({moved, r.color});
  }

  out->texts.reserve(root_box.texts.size());
  for (const auto& t : root_box.texts) {
    TextRun run;
    run.bounds = {offset_x + t.bounds.x, baseline + t.bounds.y, t.bounds.width, t.bounds.height};
    run.baseline_origin = {offset_x + t.baseline_pos.x, baseline + t.baseline_pos.y};
    run.text = t.text;
    run.style = t.style;
    run.shaping = t.shaping;
    ExpandBounds(ink, has_ink, run.bounds);
    out->texts.push_back({std::move(run)});
  }

  out->metrics.size = {std::max(0.0F, total_w), std::max(0.0F, total_h)};
  out->metrics.ascent = std::max(0.0F, baseline);
  out->metrics.descent = std::max(0.0F, root_box.descent + options.padding.bottom);
  out->metrics.baseline = out->metrics.ascent;
  out->metrics.math_axis = engine.Constants().axis_height * options.font_size;
  out->metrics.ink_bounds = has_ink ? ink : Rect{};

  return FormulaLayout(std::move(out));
}

FormulaMetrics MeasureFormula(const FormulaDocument& document, const FormulaLayoutOptions& options,
                              TextMeasurer* measurer) {
  return TypesetFormula(document, options, measurer).Metrics();
}

namespace {

void HashCombine(std::size_t& seed, std::size_t v) noexcept {
  seed ^= v + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2);
}

struct DocCacheKey {
  std::string source;
  FormulaParseOptions options;

  bool operator==(const DocCacheKey&) const = default;
};

struct DocCacheKeyHash {
  std::size_t operator()(const DocCacheKey& key) const noexcept {
    std::size_t h = std::hash<std::string>{}(key.source);
    HashCombine(h, static_cast<std::size_t>(key.options.syntax));
    HashCombine(h, static_cast<std::size_t>(key.options.strict));
    HashCombine(h, static_cast<std::size_t>(key.options.allow_color));
    HashCombine(h, key.options.max_input_bytes);
    HashCombine(h, key.options.max_nesting);
    HashCombine(h, key.options.max_nodes);
    HashCombine(h, key.options.max_macro_expansions);
    HashCombine(h, key.options.macros.size());
    return h;
  }
};

struct LayoutCacheKey {
  DocumentAccess::StoragePtr doc_storage;
  FormulaLayoutOptions options;
  bool with_measurer = false;

  bool operator==(const LayoutCacheKey&) const = default;
};

struct LayoutCacheKeyHash {
  std::size_t operator()(const LayoutCacheKey& key) const noexcept {
    std::size_t h = std::hash<const void*>{}(key.doc_storage.get());
    HashCombine(h, static_cast<std::size_t>(key.options.mode));
    HashCombine(h, std::hash<float>{}(key.options.font_size));
    HashCombine(h, std::hash<float>{}(key.options.foreground.red));
    HashCombine(h, std::hash<float>{}(key.options.foreground.green));
    HashCombine(h, std::hash<float>{}(key.options.foreground.blue));
    HashCombine(h, std::hash<float>{}(key.options.foreground.alpha));
    HashCombine(h, static_cast<std::size_t>(key.options.error_mode));
    HashCombine(h, std::hash<const void*>{}(FontAccess::Identity(key.options.math_font)));
    HashCombine(h, static_cast<std::size_t>(key.with_measurer));
    return h;
  }
};

template <class Key, class Value, class Hash>
class LruTable final {
public:
  explicit LruTable(std::size_t capacity) : capacity_(capacity) {}

  std::optional<Value> Get(const Key& key) {
    const auto it = index_.find(key);
    if (it == index_.end()) {
      return std::nullopt;
    }
    order_.splice(order_.begin(), order_, it->second);
    return it->second->second;
  }

  void Put(Key key, Value value) {
    if (const auto it = index_.find(key); it != index_.end()) {
      it->second->second = std::move(value);
      order_.splice(order_.begin(), order_, it->second);
      return;
    }
    if (order_.size() >= capacity_) {
      index_.erase(order_.back().first);
      order_.pop_back();
    }
    order_.emplace_front(std::move(key), std::move(value));
    index_[order_.front().first] = order_.begin();
  }

  void Clear() {
    index_.clear();
    order_.clear();
  }

private:
  std::size_t capacity_;
  std::list<std::pair<Key, Value>> order_;
  std::unordered_map<Key, typename std::list<std::pair<Key, Value>>::iterator, Hash> index_;
};

} // namespace

struct FormulaCache::Impl {
  explicit Impl(Limits limits) : docs(limits.max_documents), layouts(limits.max_layouts) {}

  std::mutex mutex;
  LruTable<DocCacheKey, FormulaDocument, DocCacheKeyHash> docs;
  LruTable<LayoutCacheKey, FormulaLayout, LayoutCacheKeyHash> layouts;
};

FormulaCache::FormulaCache() : FormulaCache(Limits{}) {}

FormulaCache::FormulaCache(Limits limits) {
  if (limits.max_documents == 0 || limits.max_layouts == 0) {
    throw std::invalid_argument("FormulaCache limits must be strictly positive");
  }
  impl_ = std::make_unique<Impl>(limits);
}

FormulaCache::~FormulaCache() = default;

FormulaDocument FormulaCache::Parse(std::string_view source, const FormulaParseOptions& options) {
  DocCacheKey key{std::string(source), options};
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (auto cached = impl_->docs.Get(key)) {
      return *cached;
    }
  }
  FormulaDocument parsed = ParseFormula(source, options);
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->docs.Put(std::move(key), parsed);
  }
  return parsed;
}

FormulaLayout FormulaCache::Typeset(const FormulaDocument& document, const FormulaLayoutOptions& options,
                                    TextMeasurer* measurer) {
  LayoutCacheKey key{DocumentAccess::Shared(document), options, measurer != nullptr};
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (auto cached = impl_->layouts.Get(key)) {
      return *cached;
    }
  }
  FormulaLayout layout = TypesetFormula(document, options, measurer);
  {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->layouts.Put(std::move(key), layout);
  }
  return layout;
}

FormulaLayout FormulaCache::ParseAndTypeset(std::string_view source, const FormulaParseOptions& parse_options,
                                            const FormulaLayoutOptions& layout_options, TextMeasurer* measurer) {
  FormulaDocument doc = Parse(source, parse_options);
  return Typeset(doc, layout_options, measurer);
}

void FormulaCache::Clear() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->docs.Clear();
  impl_->layouts.Clear();
}

} // namespace huxerui::formula
