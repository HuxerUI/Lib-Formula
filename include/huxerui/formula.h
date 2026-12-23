#pragma once

/// @file
/// @brief Umbrella header for Lib-Formula: TeX parsing, layout/export APIs, theme styling, and declarative Formula View.
///
/// Include <huxerui/formula.h> and link HuxerUI::Formula to render native mathematical formulas across all
/// HuxerUI platforms without a WebView. No application installation hook is required.

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

#include <huxerui/color.h>
#include <huxerui/environment.h>
#include <huxerui/formula/document.h>
#include <huxerui/formula/layout.h>
#include <huxerui/geometry.h>
#include <huxerui/layout.h>
#include <huxerui/resource.h>
#include <huxerui/theme.h>
#include <huxerui/view.h>

namespace huxerui::formula {

/// @brief Overflow strategy applied when a Display formula is wider than its parent's available width.
enum class FormulaOverflow : std::uint8_t {
  /// Wraps wide display formulas in a horizontal ScrollView (default for Display mode).
  HorizontalScroll,
  /// Uniformly scales the formula down to fit within the available width without clipping.
  ScaleDown,
  /// Clips horizontal overflow to the available width at native scale.
  Clip,
};

/// @brief Typed layout metadata key publishing a Formula view's resolved baseline offset in DIPs.
///
/// Custom inline or row layouts can read node.LayoutValue<FormulaBaselineKey>() to align neighboring
/// Formula and Text nodes along a shared typographic baseline.
struct FormulaBaselineKey {
  using Value = float;
};

/// @brief Environment-backed default appearance and caching policy for Formula views.
///
/// Satisfies huxerui::EnvironmentValue so applications can configure formula typography globally via
/// ThemeDefinition::Set(FormulaStyle{...}) or locally via ProvideEnvironment(FormulaStyle{...}, subtree).
/// Omitted colors, sizes, and text families resolve dynamically from the active ThemeSpec.
/// @code{.cpp}
/// using namespace huxerui;
/// ThemeDefinition theme = HuxerThemeDefinition();
/// theme.Set(formula::FormulaStyle{
///     .display_overflow = formula::FormulaOverflow::ScaleDown,
///     .cache = std::make_shared<formula::FormulaCache>(),
/// });
/// @endcode
struct FormulaStyle {
  /// Explicit ink color; omitted resolves dynamically to ThemeSpec::colors.on_surface.
  std::optional<Color> color{};
  /// Explicit error highlight color; omitted resolves dynamically to ThemeSpec::colors.error.
  std::optional<Color> error_color{};
  /// Optional background color applied to Display formulas; omitted leaves the background transparent.
  std::optional<Color> display_background{};
  /// Corner radius in logical DIPs for Display formula backgrounds; must be finite and non-negative.
  float display_corner_radius = 6.0F;
  /// Base font size for Inline formulas in DIPs; omitted resolves to ThemeSpec::typography.body_large.
  std::optional<float> inline_font_size{};
  /// Base font size for Display formulas in DIPs; omitted resolves to ThemeSpec::typography.body_large * 1.125F.
  std::optional<float> display_font_size{};
  /// Logical padding around Inline formulas; edges must be finite and non-negative.
  EdgeInsets inline_padding{};
  /// Logical padding around Display formulas; edges must be finite and non-negative.
  EdgeInsets display_padding = EdgeInsets::Symmetric(8.0F, 6.0F);
  /// Horizontal placement of a Display formula when narrower than its parent container.
  HorizontalAlignment display_alignment = HorizontalAlignment::Center;
  /// Overflow handling when a Display formula exceeds its parent width.
  FormulaOverflow display_overflow = FormulaOverflow::HorizontalScroll;
  /// Strategy used when the parsed formula contains diagnostics.
  FormulaErrorMode error_mode = FormulaErrorMode::FallbackSource;
  /// OpenType MATH font used for typesetting.
  MathFont math_font = MathFont::Default();
  /// Fallback text family for \text{...} and non-math characters; omitted resolves to ThemeSpec::typography.family.
  std::optional<FontFamily> text_family{};
  /// Optional shared LRU cache reused by Formula views reading this style from Environment.
  std::shared_ptr<FormulaCache> cache{};

  /// @brief Returns the baseline FormulaStyle used when no override is present in Environment.
  /// @return Default-initialized FormulaStyle inheriting colors and sizes from the active ThemeSpec.
  static FormulaStyle Default();

  /// @brief Resolves a concrete FormulaStyle snapshot from an explicit HuxerUI ThemeSpec.
  /// @param theme Active light or dark theme specification.
  /// @return A FormulaStyle populated with the theme's foreground, error color, typography sizes, and font family.
  static FormulaStyle FromTheme(const ThemeSpec& theme);

  bool operator==(const FormulaStyle&) const = default;
};

namespace detail {
struct FormulaConfig;
} // namespace detail

/// @brief Declarative, theme-aware native mathematical formula View rendered via HuxerUI Canvas/Drawing.
///
/// Automatically adapts foreground, error color, and font sizing to HuxerTheme, HuxerDarkTheme, MaterialTheme,
/// and MaterialDarkTheme switches. Configure Formula-specific fluent methods before calling View::With() or
/// View::Key().
/// @code{.cpp}
/// using namespace huxerui;
/// namespace formula = huxerui::formula;
///
/// View card = Column {
///     formula::DisplayFormula("\\int_{-\\infty}^{\\infty} e^{-x^2}\\,dx = \\sqrt{\\pi}")
///         .Overflow(formula::FormulaOverflow::HorizontalScroll),
///     formula::InlineFormula("E = mc^2").FontSize(16.0F),
/// }.With(Spacing(8.0F));
/// @endcode
class Formula final : public View {
public:
  /// @brief Creates a Formula view from UTF-8 TeX source without surrounding $ or $$ delimiters.
  /// @param tex UTF-8 mathematical formula source.
  /// @param mode Inline (\textstyle) or Display (\displaystyle) presentation mode.
  explicit Formula(std::string_view tex, FormulaDisplayMode mode = FormulaDisplayMode::Inline);

  /// @brief Creates a Formula view from a pre-parsed immutable FormulaDocument snapshot.
  /// @param document Pre-parsed formula document retained across recompositions.
  /// @param mode Inline (\textstyle) or Display (\displaystyle) presentation mode.
  explicit Formula(FormulaDocument document, FormulaDisplayMode mode = FormulaDisplayMode::Inline);

  /// @brief Creates a Formula view directly from a pre-typeset FormulaLayout.
  ///
  /// The layout's measured geometry and colors are painted as recorded without re-typesetting.
  /// @param layout Pre-typeset immutable formula layout.
  explicit Formula(FormulaLayout layout);

  /// @brief Selects Inline or Display typesetting mode for this formula declaration.
  /// @param mode Target display mode.
  /// @return Updated Formula declaration for fluent chaining.
  Formula Mode(FormulaDisplayMode mode) &&;

  /// @brief Shorthand for Mode(FormulaDisplayMode::Inline).
  /// @return Updated Formula declaration for fluent chaining.
  Formula Inline() &&;

  /// @brief Shorthand for Mode(FormulaDisplayMode::Display).
  /// @return Updated Formula declaration for fluent chaining.
  Formula Display() &&;

  /// @brief Overrides the base mathematical font size in logical DIPs.
  /// @param size Finite strictly positive font size in DIPs.
  /// @return Updated Formula declaration for fluent chaining.
  /// @throws std::invalid_argument If size is non-finite or not strictly positive.
  Formula FontSize(float size) &&;

  /// @brief Overrides the foreground ink color, taking precedence over Environment and ThemeSpec.
  /// @param foreground Valid RGBA color with finite channels in [0, 1].
  /// @return Updated Formula declaration for fluent chaining.
  /// @throws std::invalid_argument If any color channel is invalid.
  Formula Color(huxerui::Color foreground) &&;

  /// @brief Sets an explicit background color behind the formula box.
  /// @param background Valid RGBA color with finite channels in [0, 1].
  /// @return Updated Formula declaration for fluent chaining.
  /// @throws std::invalid_argument If any color channel is invalid.
  Formula Background(huxerui::Color background) &&;

  /// @brief Overrides logical padding around the typeset formula box.
  /// @param padding Finite non-negative edge insets in logical DIPs.
  /// @return Updated Formula declaration for fluent chaining.
  /// @throws std::invalid_argument If any edge is negative or non-finite.
  Formula Padding(EdgeInsets padding) &&;

  /// @brief Overrides horizontal alignment within a wider parent container in Display mode.
  /// @param alignment Horizontal alignment policy.
  /// @return Updated Formula declaration for fluent chaining.
  Formula Align(HorizontalAlignment alignment) &&;

  /// @brief Selects how wide Display formulas respond to narrow parent constraints.
  /// @param overflow HorizontalScroll, ScaleDown, or Clip.
  /// @return Updated Formula declaration for fluent chaining.
  Formula Overflow(FormulaOverflow overflow) &&;

  /// @brief Overrides the visual error-handling mode when parsing emits diagnostics.
  /// @param mode FallbackSource, HighlightErrors, or Empty.
  /// @return Updated Formula declaration for fluent chaining.
  Formula ErrorMode(FormulaErrorMode mode) &&;

  /// @brief Supplies custom parser options (such as macros or strict limits) for source-backed Formula views.
  /// @param options Parse configuration applied before typesetting.
  /// @return Updated Formula declaration for fluent chaining.
  /// @throws std::invalid_argument If any safety limit in options is zero.
  Formula ParseWith(FormulaParseOptions options) &&;

  /// @brief Overrides the OpenType MATH font used to typeset this formula.
  /// @param font Loaded MathFont handle.
  /// @return Updated Formula declaration for fluent chaining.
  Formula Font(MathFont font) &&;

  /// @brief Replaces the inherited Environment FormulaStyle for this single Formula declaration.
  /// @param style Complete FormulaStyle snapshot; explicit fluent overrides still take precedence.
  /// @return Updated Formula declaration for fluent chaining.
  Formula Style(FormulaStyle style) &&;

  /// @brief Attaches a shared FormulaCache used to memoize parsing and typesetting for this view.
  /// @param cache Thread-safe FormulaCache instance, or nullptr to disable caching for this view.
  /// @return Updated Formula declaration for fluent chaining.
  Formula Cache(std::shared_ptr<FormulaCache> cache) &&;

  /// @brief Overrides the accessible label exposed to assistive technologies.
  ///
  /// When omitted, Formula automatically publishes FormulaDocument::PlainText() (or the source TeX)
  /// as its semantic label.
  /// @param label Literal text or localized StringResource describing the formula.
  /// @return Updated Formula declaration for fluent chaining.
  Formula SemanticLabel(StringVariant label) &&;

private:
  explicit Formula(std::shared_ptr<const detail::FormulaConfig> config);

  template <class Function> Formula Change(Function&& update);

  std::shared_ptr<const detail::FormulaConfig> config_;
};

/// @brief Convenience factory creating an Inline (\textstyle) Formula view from UTF-8 TeX source.
/// @param tex UTF-8 mathematical formula without surrounding $ delimiters.
/// @return Formula view configured in FormulaDisplayMode::Inline.
inline Formula InlineFormula(std::string_view tex) {
  return Formula(tex, FormulaDisplayMode::Inline);
}

/// @brief Convenience factory creating a Display (\displaystyle) Formula view from UTF-8 TeX source.
/// @param tex UTF-8 mathematical formula without surrounding $$ delimiters.
/// @return Formula view configured in FormulaDisplayMode::Display.
inline Formula DisplayFormula(std::string_view tex) {
  return Formula(tex, FormulaDisplayMode::Display);
}

} // namespace huxerui::formula
