#include <huxerui/formula.h>
#include <huxerui/huxerui.h>
#include <huxerui/testing/ui_test.h>

#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using namespace huxerui;
using huxerui::testing::UiSelector;
using huxerui::testing::UiSemanticSelector;
using huxerui::testing::UiTest;
using huxerui::testing::UiTestOptions;
namespace formula = huxerui::formula;

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

UiTestOptions DefaultViewport() {
  UiTestOptions options;
  options.viewport = {640.0F, 480.0F};
  return options;
}

void TestThemeAdaptationSnapshots() {
  const auto light_root = []() -> View {
    return HuxerTheme{
        Column{
            formula::DisplayFormula("e^{i\\pi} + 1 = 0").Key("euler"),
        }.With(CrossAlign(CrossAxisAlignment::Start)),
    };
  };
  const auto dark_root = []() -> View {
    return HuxerDarkTheme{
        Column{
            formula::DisplayFormula("e^{i\\pi} + 1 = 0").Key("euler"),
        }.With(CrossAlign(CrossAxisAlignment::Start)),
    };
  };

  const Application app_light(light_root, {.show_debug_overlay = false});
  const Application app_dark(dark_root, {.show_debug_overlay = false});
  UiTest ui_light(app_light, DefaultViewport());
  UiTest ui_dark(app_dark, DefaultViewport());

  const auto snap_light = ui_light.CaptureSnapshot();
  const auto snap_dark = ui_dark.CaptureSnapshot();
  Check(snap_light != snap_dark, "Formula view should adapt ink color between light and dark themes");
}

void TestEnvironmentStyleAndFluentOverrides() {
  const auto root = []() -> View {
    static const auto kCache = std::make_shared<formula::FormulaCache>();
    return MaterialTheme{
        ProvideEnvironment(
            formula::FormulaStyle{
                .color = Color::Rgb(16, 124, 16),
                .inline_font_size = 20.0F,
                .cache = kCache,
            },
            Column{
                formula::InlineFormula("a^2 + b^2 = c^2").Key("env_formula"),
                formula::InlineFormula("a^2 + b^2 = c^2").FontSize(36.0F).Key("large_formula"),
                formula::DisplayFormula("\\frac{1}{2}").Background(Color::Rgb(240, 244, 248)).Key("bg_formula"),
            }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Start))),
    };
  };

  const Application app(root, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());

  const auto env_info = ui.Find(UiSelector::Key("env_formula")).One();
  const auto large_info = ui.Find(UiSelector::Key("large_formula")).One();
  Check(env_info.size.width > 10.0F && env_info.size.height > 10.0F, "Formula should measure positive layout size");
  Check(large_info.size.width > env_info.size.width * 1.4F,
        "Fluent FontSize() override should enlarge measured Formula width");
  Check(large_info.size.height > env_info.size.height * 1.4F,
        "Fluent FontSize() override should enlarge measured Formula height");
}

void TestDisplayOverflowModes() {
  const auto root = []() -> View {
    const std::string wide_tex =
        "a_1 + a_2 + a_3 + a_4 + a_5 + a_6 + a_7 + a_8 + a_9 + a_{10} + a_{11} + a_{12} + a_{13} + a_{14} + a_{15}";
    return HuxerTheme{
        Column{
            formula::DisplayFormula(wide_tex)
                .Overflow(formula::FormulaOverflow::ScaleDown)
                .Key("scaled")
                .With(Frame{.width = 180.0F}),
            formula::DisplayFormula(wide_tex)
                .Overflow(formula::FormulaOverflow::HorizontalScroll)
                .Key("scrolled")
                .With(Frame{.width = 180.0F}),
            formula::DisplayFormula(wide_tex)
                .Overflow(formula::FormulaOverflow::Clip)
                .Key("clipped")
                .With(Frame{.width = 180.0F}),
        }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Start)),
    };
  };

  const Application app(root, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());

  const auto scaled = ui.Find(UiSelector::Key("scaled")).One();
  const auto scrolled = ui.Find(UiSelector::Key("scrolled")).One();
  const auto clipped = ui.Find(UiSelector::Key("clipped")).One();
  Check(scaled.size.width <= 180.5F, "ScaleDown DisplayFormula should fit bounded width");
  Check(scrolled.size.width <= 180.5F, "HorizontalScroll DisplayFormula should fit bounded width");
  Check(clipped.size.width <= 180.5F, "Clip DisplayFormula should fit bounded width");
  Check(scaled.size.height < clipped.size.height, "ScaleDown should proportionally shrink height for wide formulas");
}

void TestStreamingErrorsAndSemantics() {
  const auto root = []() -> View {
    return HuxerTheme{
        Column{
            formula::InlineFormula("\\frac{1}{2")
                .ErrorMode(formula::FormulaErrorMode::FallbackSource)
                .SemanticLabel("Partial fraction")
                .Key("partial"),
            formula::InlineFormula("\\unknownmacro + x")
                .ErrorMode(formula::FormulaErrorMode::HighlightErrors)
                .Key("highlighted"),
            formula::InlineFormula("x^2 + 1").Key("valid_sem"),
        }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Start)),
    };
  };

  const Application app(root, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());

  const auto partial_sem = ui.FindSemantics(UiSemanticSelector::Label("Partial fraction")).One();
  Check(partial_sem.role == SemanticRole::Image, "Formula should expose Image semantic role");
  const auto highlighted = ui.Find(UiSelector::Key("highlighted")).One();
  Check(highlighted.size.width > 5.0F && highlighted.size.height > 5.0F,
        "HighlightErrors should lay out without throwing during composition");
}

} // namespace

int main() {
  try {
    TestThemeAdaptationSnapshots();
    TestEnvironmentStyleAndFluentOverrides();
    TestDisplayOverflowModes();
    TestStreamingErrorsAndSemantics();
    std::cout << "Lib-Formula UI tests passed.\n";
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "Lib-Formula UI test failed: " << ex.what() << "\n";
    return 1;
  }
}
