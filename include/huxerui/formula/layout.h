#pragma once

/// @file
/// @brief OpenType MATH font loading, box typesetting, baseline measurement, caching, and vector/bitmap export.
///
/// Include <huxerui/formula/layout.h> (or <huxerui/formula.h>) and link HuxerUI::Formula to measure
/// mathematical formulas, paint them into a PaintContext or Drawing, or export VectorAsset and Bitmap outputs.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <huxerui/bitmap.h>
#include <huxerui/color.h>
#include <huxerui/data.h>
#include <huxerui/file.h>
#include <huxerui/formula/document.h>
#include <huxerui/geometry.h>
#include <huxerui/paint.h>
#include <huxerui/resource.h>
#include <huxerui/text.h>
#include <huxerui/vector.h>

namespace huxerui::formula {

namespace detail {
struct FontAccess;
struct LayoutAccess;
} // namespace detail

/// @brief Visual strategy applied when a FormulaDocument contains parse diagnostics.
enum class FormulaErrorMode : std::uint8_t {
  /// Displays the original formula source in a monospace fallback run (recommended for streaming chat).
  FallbackSource,
  /// Typesets valid subtrees and highlights invalid tokens or unknown commands using error_color.
  HighlightErrors,
  /// Produces an empty visual box so the caller can render custom error UI from Diagnostics().
  Empty,
};

/// @brief Reason why exporting a FormulaLayout to a pure VectorAsset did not succeed.
enum class FormulaExportError : std::uint8_t {
  /// The layout has no drawable geometry or zero dimensions.
  EmptyLayout,
  /// The layout relies on platform text fallback runs (such as CJK inside \text{...}) without vector fallback faces.
  RequiresTextRenderer,
  /// Resulting geometry was not representable as a positive finite VectorAsset view box.
  InvalidGeometry,
};

/// @brief Immutable, thread-safe OpenType MATH font handle used by the typesetting engine.
///
/// Copies share parsed table and glyph-outline caches. Use MathFont::Default() for the embedded
/// Latin Modern Math face, or load any standard OpenType MATH font (such as STIX Two Math, Cambria Math,
/// or Fira Math) from bytes, files, or packaged resources.
/// @code{.cpp}
/// using namespace huxerui::formula;
/// MathFont font = MathFont::Default();
/// auto custom = MathFont::FromFile(huxerui::File("/path/to/STIXTwoMath-Regular.otf"));
/// @endcode
class MathFont final {
public:
  MathFont() = default;
  MathFont(const MathFont&) = default;
  MathFont& operator=(const MathFont&) = default;
  MathFont(MathFont&&) noexcept = default;
  MathFont& operator=(MathFont&&) noexcept = default;
  ~MathFont() = default;

  /// @brief Returns the built-in default OpenType MATH font (Latin Modern Math v1.959).
  ///
  /// When built with HUXERUI_FORMULA_EMBED_DEFAULT_FONT=OFF, returns an empty handle (HasValue() == false).
  /// @return Process-shared immutable MathFont handle.
  static MathFont Default();

  /// @brief Parses an OpenType (.otf) or TrueType (.ttf) font buffer containing glyph outlines.
  ///
  /// Safe to call on worker threads without an active HuxerUI Runtime. Fonts with an OpenType MATH
  /// table use its exact typographic constants, variants, and assemblies; fonts without a MATH table
  /// synthesize conservative TeX defaults from head/hhea metrics.
  /// @param data Owned complete static single-face OpenType or TrueType font bytes.
  /// @return Success with a validated MathFont handle, or Failure with an explanatory message.
  static Result<MathFont, std::string> FromBytes(Bytes data);

  /// @brief Synchronously reads and parses an OpenType or TrueType font file from disk.
  /// @param file Readable local font file.
  /// @return Success with a validated MathFont handle, or Failure with an I/O or format error message.
  static Result<MathFont, std::string> FromFile(const File& file);

  /// @brief Loads and parses a packaged raw font resource through the active Runtime's Resources service.
  ///
  /// Must be called on the application thread while a Runtime is active.
  /// @param resource Packaged RawResource pointing to an OpenType or TrueType font file.
  /// @return Success with a validated MathFont handle, or Failure with a resource or format error message.
  static Result<MathFont, std::string> FromResource(RawResource resource);

  /// @brief Attaches an optional static TTF/OTF outline fallback face for non-math glyphs such as CJK text.
  ///
  /// Fallback faces are searched in registration order when a glyph is absent from the primary math font,
  /// enabling pure VectorAsset export even for formulas containing \text{...} prose.
  /// @param font_bytes Complete static single-face TTF or OTF font bytes.
  /// @return A new MathFont handle sharing the primary face plus the appended fallback face, or Failure if invalid.
  Result<MathFont, std::string> WithVectorFallback(Bytes font_bytes) const;

  /// @brief Reports whether this handle references a loaded font face.
  /// @return True when font tables and glyph outlines are available, otherwise false.
  bool HasValue() const noexcept;

  /// @brief Returns the font family name extracted from the OpenType name table.
  /// @return Borrowed UTF-8 family name, or an empty view for an empty handle.
  std::string_view FamilyName() const noexcept;

  bool operator==(const MathFont&) const noexcept = default;

private:
  struct Data;
  explicit MathFont(std::shared_ptr<const Data> data);

  std::shared_ptr<const Data> data_;

  friend struct detail::FontAccess;
};

/// @brief Baseline-relative formula geometry in logical device-independent pixels (DIPs).
///
/// Uses HuxerUI's downward-positive Y axis: ascent extends upward from the baseline and descent
/// extends downward from the baseline. The baseline offset equals ascent plus top padding.
struct FormulaMetrics {
  /// Total logical outer box extent {width, height}, including configured padding.
  Size size{};
  /// Non-negative distance from the top edge to the typographic baseline (includes top padding).
  float ascent = 0.0F;
  /// Non-negative distance from the typographic baseline to the bottom edge (includes bottom padding).
  float descent = 0.0F;
  /// Offset from the top edge to the text baseline, matching TextLayoutMetrics::first_baseline semantics.
  float baseline = 0.0F;
  /// Height of the mathematical axis (fraction bar and '=' center) above the text baseline.
  float math_axis = 0.0F;
  /// Conservative painted ink bounds in local coordinates relative to the layout's top-left origin.
  Rect ink_bounds{};

  /// @brief Converts these metrics into a HuxerUI TextInlineObject for baseline-aligned paragraph embedding.
  /// @param offset Paragraph-local UTF-16 offset of the U+FFFC placeholder in AttributedText.
  /// @return A TextInlineObject carrying this formula's width, ascent, and descent.
  TextInlineObject ToTextInlineObject(TextOffset offset) const noexcept {
    return TextInlineObject{
        .offset = offset,
        .width = size.width,
        .ascent = ascent,
        .descent = descent,
    };
  }

  bool operator==(const FormulaMetrics&) const = default;
};

/// @brief Complete appearance and measurement configuration for one typesetting pass.
///
/// font_size must be finite and positive, padding edges must be finite and non-negative, and color
/// channels must be finite and within [0, 1]. Invalid values throw std::invalid_argument from TypesetFormula().
struct FormulaLayoutOptions {
  /// Inline (\textstyle) or Display (\displaystyle) typesetting mode.
  FormulaDisplayMode mode = FormulaDisplayMode::Inline;
  /// Base mathematical font size in logical DIPs; must be finite and strictly positive.
  float font_size = 16.0F;
  /// Primary foreground ink color for glyphs, rules, and delimiters.
  Color foreground = Color::Rgb(31, 35, 40);
  /// Highlight color used for error spans when error_mode is FormulaErrorMode::HighlightErrors.
  Color error_color = Color::Rgb(207, 34, 46);
  /// Non-negative logical padding added around the typeset formula box.
  EdgeInsets padding{};
  /// OpenType MATH font supplying constants, variants, assemblies, and glyph outlines.
  MathFont math_font = MathFont::Default();
  /// Platform text font used for \text{...} and characters missing from math_font (such as CJK).
  Font text_font = Font::System(16.0F);
  /// Direction and locale hints forwarded to platform text fallback runs.
  TextShapingOptions shaping{};
  /// Rendering strategy applied when the input FormulaDocument has diagnostics.
  FormulaErrorMode error_mode = FormulaErrorMode::FallbackSource;

  bool operator==(const FormulaLayoutOptions&) const = default;
};

/// @brief Immutable, thread-safe typeset mathematical formula ready for measurement, painting, and export.
///
/// Construct via TypesetFormula() or FormulaCache::Typeset(). The layout retains vector paths,
/// rules, and optional platform text fallback runs so painting across frames performs no reparsing
/// or re-typesetting.
/// @code{.cpp}
/// using namespace huxerui::formula;
/// const FormulaDocument doc = ParseFormula("e^{i\\pi} + 1 = 0");
/// const FormulaLayout layout = TypesetFormula(doc, {.mode = FormulaDisplayMode::Display, .font_size = 22.0F});
/// auto vector_asset = layout.ToVectorAsset();
/// auto bitmap = layout.RenderBitmap(2.0F);
/// @endcode
class FormulaLayout final {
public:
  /// @brief Constructs an empty layout with zero dimensions.
  FormulaLayout();
  FormulaLayout(const FormulaLayout&) = default;
  FormulaLayout& operator=(const FormulaLayout&) = default;
  FormulaLayout(FormulaLayout&&) noexcept = default;
  FormulaLayout& operator=(FormulaLayout&&) noexcept = default;
  ~FormulaLayout() = default;

  /// @brief Reports whether this layout contains no drawable commands or has zero extent.
  /// @return True when nothing will be painted, otherwise false.
  bool IsEmpty() const noexcept;

  /// @brief Returns the parsed FormulaDocument snapshot from which this layout was built.
  /// @return Borrowed reference valid while any copy of this layout remains alive.
  const FormulaDocument& Document() const noexcept;

  /// @brief Returns the complete baseline and bounding-box metrics for this layout.
  /// @return Borrowed FormulaMetrics in logical DIPs.
  const FormulaMetrics& Metrics() const noexcept;

  /// @brief Returns the logical outer extent of this layout.
  /// @return Size {width, height} in logical DIPs.
  Size MeasuredSize() const noexcept {
    return Metrics().size;
  }

  /// @brief Returns the distance from the layout's top edge to its typographic baseline.
  /// @return Baseline offset in logical DIPs.
  float Baseline() const noexcept {
    return Metrics().baseline;
  }

  /// @brief Reports whether painting relies on platform text runs (for example CJK inside \text{...}).
  /// @return True if one or more runs require PaintContext::DrawTextRun, otherwise false.
  bool HasFallbackTextRuns() const noexcept;

  /// @brief Paints this typeset formula into an active HuxerUI PaintContext.
  ///
  /// Draws vector glyph outlines, rules, and any fallback text runs relative to origin in local DIPs.
  /// @param context Active PaintContext recording into a Canvas or Drawing.
  /// @param origin Top-left placement offset in the context's local logical coordinates.
  /// @throws std::invalid_argument If origin contains non-finite coordinates.
  void Paint(PaintContext& context, Point origin = {}) const;

  /// @brief Records this layout into a standalone platform-neutral HuxerUI Drawing.
  /// @param background Optional solid fill painted behind the layout bounds before drawing the formula.
  /// @return A finished Drawing whose bounds cover MeasuredSize().
  /// @throws std::invalid_argument If background contains invalid color channels.
  Drawing ToDrawing(std::optional<Color> background = {}) const;

  /// @brief Exports pure vector geometry as an immutable HuxerUI VectorAsset.
  ///
  /// Ideal for Lib-RichEditor's CustomBlockGraphic and InlineObjectGraphic as well as resolution-independent
  /// Image views. Fails with FormulaExportError::RequiresTextRenderer when platform text fallback runs are
  /// present without an outline fallback font attached via MathFont::WithVectorFallback().
  /// @return Success containing a VectorAsset matching MeasuredSize(), or Failure explaining why export failed.
  Result<VectorAsset, FormulaExportError> ToVectorAsset() const;

  /// @brief Renders this layout into an immutable high-DPI RGBA8 Bitmap.
  ///
  /// Uses Drawing::RenderBitmap() internally; follow its thread requirements (Android and Web require
  /// the application thread).
  /// @param scale Finite positive pixels per DIP (for example 2.0F for Retina / 2x output).
  /// @param background Optional opaque or translucent background fill; omitted renders onto transparent pixels.
  /// @return Success containing the rendered Bitmap, or a HuxerUI SnapshotError if the backend cannot render.
  /// @throws std::invalid_argument If scale is non-finite/non-positive or background channels are invalid.
  Result<Bitmap, SnapshotError> RenderBitmap(float scale = 2.0F, std::optional<Color> background = {}) const;

  bool operator==(const FormulaLayout&) const noexcept = default;

private:
  struct Data;
  explicit FormulaLayout(std::shared_ptr<const Data> data);

  std::shared_ptr<const Data> data_;

  friend struct detail::LayoutAccess;
  friend FormulaLayout TypesetFormula(const FormulaDocument&, const FormulaLayoutOptions&, TextMeasurer*);
};

/// @brief Typesets a parsed FormulaDocument into an immutable FormulaLayout.
///
/// Safe to invoke on worker threads when measurer is nullptr: all OpenType MATH symbols, fractions,
/// roots, delimiters, scripts, and matrices are measured exactly from the font tables without touching
/// platform UI services. Supplying a UI-thread TextMeasurer refines widths of platform fallback text runs.
/// @param document Parsed formula snapshot.
/// @param options Display mode, font size, colors, fonts, padding, and error presentation settings.
/// @param measurer Optional HuxerUI TextMeasurer borrowed for the duration of this call.
/// @return An immutable FormulaLayout ready for measurement, painting, and export.
/// @throws std::invalid_argument If options contain invalid numeric geometry or color channels.
FormulaLayout TypesetFormula(const FormulaDocument& document,
                             const FormulaLayoutOptions& options = {},
                             TextMeasurer* measurer = nullptr);

/// @brief Measures a parsed FormulaDocument without requiring the caller to retain the layout.
/// @param document Parsed formula snapshot.
/// @param options Display mode, font size, colors, fonts, padding, and error presentation settings.
/// @param measurer Optional HuxerUI TextMeasurer borrowed for the duration of this call.
/// @return Baseline-relative FormulaMetrics in logical DIPs.
/// @throws std::invalid_argument If options contain invalid numeric geometry or color channels.
FormulaMetrics MeasureFormula(const FormulaDocument& document,
                              const FormulaLayoutOptions& options = {},
                              TextMeasurer* measurer = nullptr);

/// @brief Thread-safe bounded LRU cache for parsed FormulaDocument and typeset FormulaLayout objects.
///
/// Share one FormulaCache through FormulaStyle::cache or Formula::Cache() in streaming chat views
/// (Lib-AgentKit), virtualized Markdown lists (Lib-Markdown), and rich editors (Lib-RichEditor) to
/// avoid redundant parsing and typesetting across recompositions.
/// @code{.cpp}
/// auto cache = std::make_shared<huxerui::formula::FormulaCache>();
/// const auto layout = cache->ParseAndTypeset("\\int_0^\\infty e^{-x^2}\\,dx = \\frac{\\sqrt{\\pi}}{2}");
/// @endcode
class FormulaCache final {
public:
  /// @brief Capacity bounds for a FormulaCache instance.
  struct Limits {
    /// Maximum cached FormulaDocument entries; must be positive.
    std::size_t max_documents = 256;
    /// Maximum cached FormulaLayout entries; must be positive.
    std::size_t max_layouts = 512;

    bool operator==(const Limits&) const = default;
  };

  /// @brief Creates an empty thread-safe LRU cache with default entry limits.
  FormulaCache();

  /// @brief Creates an empty thread-safe LRU cache with the supplied entry limits.
  /// @param limits Maximum number of retained documents and layouts.
  /// @throws std::invalid_argument If either limit is zero.
  explicit FormulaCache(Limits limits);
  ~FormulaCache();
  FormulaCache(const FormulaCache&) = delete;
  FormulaCache& operator=(const FormulaCache&) = delete;

  /// @brief Returns a cached FormulaDocument or parses and inserts a new snapshot.
  /// @param source UTF-8 formula source without delimiters.
  /// @param options Parsing configuration contributing to the cache key.
  /// @return Immutable FormulaDocument snapshot.
  /// @throws std::invalid_argument If options are invalid.
  FormulaDocument Parse(std::string_view source, const FormulaParseOptions& options = {});

  /// @brief Returns a cached FormulaLayout or typesets and inserts a new layout.
  /// @param document Parsed document snapshot whose identity contributes to the cache key.
  /// @param options Layout configuration contributing to the cache key.
  /// @param measurer Optional TextMeasurer used on cache misses for platform fallback text runs.
  /// @return Immutable FormulaLayout.
  /// @throws std::invalid_argument If options are invalid.
  FormulaLayout Typeset(const FormulaDocument& document,
                        const FormulaLayoutOptions& options = {},
                        TextMeasurer* measurer = nullptr);

  /// @brief Combines Parse() and Typeset() using both cache tiers in one call.
  /// @param source UTF-8 formula source without delimiters.
  /// @param parse_options Parsing configuration.
  /// @param layout_options Typesetting configuration.
  /// @param measurer Optional TextMeasurer used on cache misses for platform fallback text runs.
  /// @return Immutable FormulaLayout.
  /// @throws std::invalid_argument If parse_options or layout_options are invalid.
  FormulaLayout ParseAndTypeset(std::string_view source,
                                const FormulaParseOptions& parse_options = {},
                                const FormulaLayoutOptions& layout_options = {},
                                TextMeasurer* measurer = nullptr);

  /// @brief Removes all cached documents and layouts without invalidating handles already returned to callers.
  void Clear();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace huxerui::formula
