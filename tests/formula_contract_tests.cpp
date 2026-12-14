#include <huxerui/formula.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/val.h>
#endif

#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace huxerui;
namespace formula = huxerui::formula;

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

template <class Fn> void ExpectInvalidArgument(Fn&& fn, const char* message) {
  bool threw = false;
  try {
    fn();
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  Check(threw, message);
}

void TestDefaultMathFont() {
  const auto font = formula::MathFont::Default();
  Check(font.HasValue(), "Default Latin Modern Math font should be embedded and valid");
  Check(!font.FamilyName().empty(), "Default font family name should be non-empty");
  Check(font == formula::MathFont::Default(), "Default MathFont handles should share identity");

  const auto empty_res = formula::MathFont::FromBytes({});
  Check(!empty_res.Succeeded(), "Empty bytes should fail MathFont::FromBytes");

  const auto bogus = formula::MathFont::FromBytes({std::byte{0x00}, std::byte{0x01}, std::byte{0x02}});
  Check(!bogus.Succeeded(), "Truncated bytes should fail MathFont::FromBytes");

  const auto empty_fallback = font.WithVectorFallback({});
  Check(!empty_fallback.Succeeded(), "Empty fallback bytes should fail WithVectorFallback");

  const formula::MathFont uninitialized;
  Check(!uninitialized.HasValue(), "Default-constructed MathFont should be empty");
  Check(uninitialized.FamilyName().empty(), "Empty MathFont should report empty family name");
}

void TestParsingValidConstructs() {
  const std::vector<std::string> samples = {
      "E = mc^2",
      "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}",
      "\\sqrt[3]{x^2 + y^2}",
      "\\sum_{i=1}^{n} i = \\frac{n(n+1)}{2}",
      "\\int_{-\\infty}^{\\infty} e^{-x^2}\\,dx = \\sqrt{\\pi}",
      "\\left(\\frac{a}{b}\\right) + \\Big[ x \\Big]",
      "\\hat{x} + \\widehat{xyz} + \\tilde{a} + \\vec{v} + \\overline{AB} + \\underline{CD}",
      "\\overbrace{a+b+c}^{3} + \\underbrace{x+y}_{2}",
      "\\overset{?}{=} \\underset{x \\to 0}{\\lim} \\xrightarrow[n\\to\\infty]{a.s.}",
      "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}",
      "\\begin{bmatrix} 1 & 0 \\\\ 0 & 1 \\end{bmatrix}",
      "\\begin{cases} x & x \\ge 0 \\\\ -x & x < 0 \\end{cases}",
      "\\begin{aligned} a &= b + c \\\\ d &= e \\end{aligned}",
      "\\mathbb{R} \\cup \\mathcal{L} \\cup \\mathfrak{g} \\cup \\mathbf{x}",
      "\\binom{n}{k} + {a \\over b} + {n \\choose k}",
      "f'(x) + f''(x) + \\sin(x) + \\operatorname*{arg\\,max}_x f(x)",
      "\\textcolor{red}{a} + \\textcolor{#1F6FEB}{b} + \\boxed{E = mc^2}",
      "\\phantom{xxx} + a \\, b \\; c \\quad d \\qquad e",
  };

  for (const auto& tex : samples) {
    const auto strict_res = formula::TryParseFormula(tex);
    if (!strict_res.Succeeded()) {
      throw std::runtime_error("Expected valid TeX to parse cleanly: " + tex + " -> " + strict_res.Error().message);
    }
    const auto& doc = strict_res.Value();
    Check(doc.IsValid(), "Parsed document should be valid");
    Check(doc.Source() == tex, "Document should retain exact original source");
    Check(!doc.IsEmpty(), "Non-empty TeX should yield non-empty document");
    Check(doc.Syntax() == formula::FormulaSyntax::TeX, "Syntax should match TeX");
    Check(!doc.PlainText().empty(), "PlainText should be populated for valid formulas");
  }

  const formula::FormulaDocument empty_doc;
  Check(empty_doc.IsEmpty(), "Default FormulaDocument should be empty");
  Check(empty_doc.IsValid(), "Default FormulaDocument should be valid");
}

void TestMacrosAndErrorHandling() {
  formula::FormulaParseOptions macro_opts;
  macro_opts.macros.emplace("\\R", "\\mathbb{R}");
  macro_opts.macros.emplace("N", "\\mathbb{N}");
  const auto macro_doc = formula::TryParseFormula("\\forall x \\in \\R, n \\in \\N", macro_opts);
  Check(macro_doc.Succeeded(), "Custom macros should expand cleanly");

  formula::FormulaParseOptions recursive_opts;
  recursive_opts.macros.emplace("\\loop", "\\loop");
  recursive_opts.max_macro_expansions = 8;
  const auto loop_doc = formula::ParseFormula("\\loop", recursive_opts);
  Check(!loop_doc.IsValid(), "Recursive macro should trigger expansion limit diagnostic");
  Check(loop_doc.Diagnostics().front().code == formula::FormulaErrorCode::MacroExpansionLimitExceeded,
        "Expected MacroExpansionLimitExceeded diagnostic");

  const auto invalid_utf8 = formula::ParseFormula(std::string_view("\xFF\xFE", 2));
  Check(!invalid_utf8.IsValid(), "Invalid UTF-8 should produce diagnostic");
  Check(invalid_utf8.Diagnostics().front().code == formula::FormulaErrorCode::InvalidUtf8,
        "Expected InvalidUtf8 diagnostic");

  formula::FormulaParseOptions tiny_bytes;
  tiny_bytes.max_input_bytes = 4;
  const auto too_large = formula::ParseFormula("a + b + c", tiny_bytes);
  Check(!too_large.IsValid() && too_large.Diagnostics().front().code == formula::FormulaErrorCode::InputTooLarge,
        "Expected InputTooLarge diagnostic");

  formula::FormulaParseOptions tiny_depth;
  tiny_depth.max_nesting = 3;
  const auto too_deep = formula::ParseFormula("{{{{{x}}}}}", tiny_depth);
  Check(!too_deep.IsValid() && too_deep.Diagnostics().front().code == formula::FormulaErrorCode::NestingTooDeep,
        "Expected NestingTooDeep diagnostic");

  const auto partial_stream = formula::ParseFormula("\\frac{1}{2");
  Check(!partial_stream.IsValid(), "Unclosed streaming formula should report diagnostic without throwing");

  const auto unknown_cmd = formula::TryParseFormula("\\notarealcommand + x");
  Check(!unknown_cmd.Succeeded() && unknown_cmd.Error().code == formula::FormulaErrorCode::UnknownCommand,
        "Unknown TeX command should report UnknownCommand");

  ExpectInvalidArgument(
      [] {
        formula::FormulaParseOptions bad;
        bad.max_nodes = 0;
        formula::ParseFormula("x", bad);
      },
      "Zero max_nodes should throw std::invalid_argument");
}

void TestTypesettingMetricsAndBaseline() {
  const auto doc = formula::ParseFormula("\\sum_{i=1}^{n} \\frac{1}{i^2} = \\frac{\\pi^2}{6}");
  const auto inline_layout = formula::TypesetFormula(doc, {.mode = formula::FormulaDisplayMode::Inline, .font_size = 16.0F});
  const auto display_layout =
      formula::TypesetFormula(doc, {.mode = formula::FormulaDisplayMode::Display, .font_size = 16.0F});

  Check(!inline_layout.IsEmpty(), "Inline layout should have drawable content");
  Check(!display_layout.IsEmpty(), "Display layout should have drawable content");
  Check(!inline_layout.HasFallbackTextRuns(), "Pure math should render purely via vector paths");
  Check(!display_layout.HasFallbackTextRuns(), "Pure math display should render purely via vector paths");

  const auto& im = inline_layout.Metrics();
  const auto& dm = display_layout.Metrics();
  Check(im.size.width > 0.0F && im.size.height > 0.0F, "Inline metrics must be positive");
  Check(dm.size.width > 0.0F && dm.size.height > 0.0F, "Display metrics must be positive");
  Check(dm.size.height > im.size.height, "Display sum+fraction should be taller than inline");
  Check(std::fabs(im.baseline - im.ascent) < 0.001F, "Baseline must equal ascent");
  Check(std::fabs((im.ascent + im.descent) - im.size.height) < 0.01F, "Height must equal ascent + descent");
  Check(im.math_axis > 0.0F && im.math_axis < im.ascent, "Math axis should sit above baseline within ascent");

  const TextInlineObject inline_obj = im.ToTextInlineObject(4);
  Check(inline_obj.offset == 4 && inline_obj.width == im.size.width && inline_obj.ascent == im.ascent &&
            inline_obj.descent == im.descent,
        "ToTextInlineObject should map baseline metrics exactly");

  const auto scaled_metrics =
      formula::MeasureFormula(doc, {.mode = formula::FormulaDisplayMode::Inline, .font_size = 32.0F});
  Check(scaled_metrics.size.width > im.size.width * 1.8F, "Doubling font_size should scale width proportionally");

  const auto padded = formula::MeasureFormula(
      doc, {.mode = formula::FormulaDisplayMode::Inline, .font_size = 16.0F, .padding = EdgeInsets{4.0F, 6.0F, 8.0F, 10.0F}});
  Check(std::fabs(padded.size.width - (im.size.width + 16.0F)) < 0.02F, "Horizontal padding should expand width");
  Check(std::fabs(padded.baseline - (im.baseline + 4.0F)) < 0.02F, "Top padding should shift baseline");

  ExpectInvalidArgument(
      [&] { formula::TypesetFormula(doc, {.font_size = 0.0F}); },
      "Zero font_size should throw std::invalid_argument");
  ExpectInvalidArgument(
      [&] { formula::TypesetFormula(doc, {.font_size = std::numeric_limits<float>::quiet_NaN()}); },
      "NaN font_size should throw std::invalid_argument");
  ExpectInvalidArgument(
      [&] { formula::TypesetFormula(doc, {.padding = EdgeInsets{-1.0F, 0.0F, 0.0F, 0.0F}}); },
      "Negative padding should throw std::invalid_argument");
}

void TestCjkFallbackAndErrorModes() {
  const auto cjk_doc = formula::ParseFormula("\\text{\xE6\x80\xBB\xE5\x92\x8C} = \\sum_{i=1}^n x_i");
  Check(cjk_doc.IsValid(), "CJK inside \\text{} should parse cleanly");

  const auto cjk_layout = formula::TypesetFormula(cjk_doc, {.mode = formula::FormulaDisplayMode::Display, .font_size = 18.0F});
  Check(!cjk_layout.IsEmpty(), "CJK formula layout should not be empty");
  Check(cjk_layout.HasFallbackTextRuns(), "CJK inside \\text{} should trigger platform text fallback run");
  const auto vec_res = cjk_layout.ToVectorAsset();
  Check(!vec_res.Succeeded() && vec_res.Error() == formula::FormulaExportError::RequiresTextRenderer,
        "Formula with platform text fallback runs should return RequiresTextRenderer from ToVectorAsset");

  const auto broken = formula::ParseFormula("\\frac{1}{\\unknowncmd");
  Check(!broken.IsValid(), "Malformed streaming formula should have diagnostics");

  const auto fb_layout = formula::TypesetFormula(broken, {.error_mode = formula::FormulaErrorMode::FallbackSource});
  Check(!fb_layout.IsEmpty() && fb_layout.HasFallbackTextRuns(), "FallbackSource should render monospace fallback run");

  const auto hi_layout = formula::TypesetFormula(broken, {.error_mode = formula::FormulaErrorMode::HighlightErrors});
  Check(!hi_layout.IsEmpty(), "HighlightErrors should render partial formula plus highlighted error token");

  const auto empty_err = formula::TypesetFormula(broken, {.error_mode = formula::FormulaErrorMode::Empty});
  Check(empty_err.IsEmpty(), "FormulaErrorMode::Empty should produce an empty layout on errors");
}

void TestVectorDrawingAndBitmapExport() {
  const auto doc = formula::ParseFormula("\\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}");
  const auto layout = formula::TypesetFormula(doc, {.mode = formula::FormulaDisplayMode::Display,
                                                    .font_size = 24.0F,
                                                    .foreground = Color::Rgb(15, 23, 42),
                                                    .padding = EdgeInsets::All(4.0F)});

  const auto vec = layout.ToVectorAsset();
  Check(vec.Succeeded(), "Pure math formula should export to VectorAsset");
  Check(vec.Value().HasValue(), "Exported VectorAsset should have recorded geometry");
  Check(std::fabs(vec.Value().IntrinsicSize().width - layout.MeasuredSize().width) < 0.01F,
        "VectorAsset intrinsic width should match FormulaLayout width");

  const Drawing drawing = layout.ToDrawing(Color::White());
  Check(!drawing.Commands().empty(), "ToDrawing should record paint commands");

  bool can_render_bitmap = true;
#if defined(__EMSCRIPTEN__)
  can_render_bitmap = !emscripten::val::global("document").isUndefined();
#endif
  if (can_render_bitmap) {
    const auto bmp_res = layout.RenderBitmap(2.0F, Color::White());
    if (bmp_res.Succeeded()) {
      const Bitmap& bmp = bmp_res.Value();
      Check(bmp.HasValue(), "Rendered Bitmap should contain pixel storage");
      Check(bmp.PixelWidth() >= static_cast<std::uint32_t>(layout.MeasuredSize().width * 1.5F),
            "2x Bitmap pixel width should reflect requested scale");
      const auto pixels = bmp.Pixels();
      bool has_dark_ink = false;
      for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
        const auto r = static_cast<unsigned char>(pixels[i]);
        const auto g = static_cast<unsigned char>(pixels[i + 1]);
        const auto b = static_cast<unsigned char>(pixels[i + 2]);
        if (r < 200 || g < 200 || b < 200) {
          has_dark_ink = true;
          break;
        }
      }
      Check(has_dark_ink, "Rendered Bitmap should contain visible formula ink pixels");
    }
  }

  ExpectInvalidArgument(
      [&] {
        const auto bad_bmp = layout.RenderBitmap(0.0F);
        Check(!bad_bmp.Succeeded(), "Expected exception before returning");
      },
      "Zero bitmap scale should throw std::invalid_argument");
}

void TestCacheAndThreadSafety() {
  formula::FormulaCache cache({.max_documents = 4, .max_layouts = 4});
  const auto d1 = cache.Parse("x^2 + y^2 = z^2");
  const auto d2 = cache.Parse("x^2 + y^2 = z^2");
  Check(d1 == d2, "Cache hit should return identical FormulaDocument snapshot");

  const auto l1 = cache.Typeset(d1, {.font_size = 18.0F});
  const auto l2 = cache.Typeset(d2, {.font_size = 18.0F});
  Check(l1 == l2, "Cache hit should return identical FormulaLayout snapshot");

  cache.Clear();
  const auto d3 = cache.Parse("x^2 + y^2 = z^2");
  Check(!(d3 == d1), "Cache Clear() should evict previous snapshots");

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
  std::vector<std::thread> workers;
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([&cache, t] {
      for (int i = 0; i < 20; ++i) {
        const std::string expr = "\\frac{x^{" + std::to_string(i % 5) + "} + " + std::to_string(t) + "}{2}";
        const auto layout = cache.ParseAndTypeset(expr, {}, {.font_size = 16.0F});
        Check(!layout.IsEmpty(), "Concurrent worker typesetting should succeed");
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }
#endif
}

} // namespace

int main() {
  try {
    TestDefaultMathFont();
    TestParsingValidConstructs();
    TestMacrosAndErrorHandling();
    TestTypesettingMetricsAndBaseline();
    TestCjkFallbackAndErrorModes();
    TestVectorDrawingAndBitmapExport();
    TestCacheAndThreadSafety();
    std::cout << "Lib-Formula contract tests passed.\n";
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "Lib-Formula contract test failed: " << ex.what() << "\n";
    return 1;
  }
}
