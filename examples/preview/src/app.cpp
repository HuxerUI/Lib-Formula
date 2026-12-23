#include <huxerui/formula.h>
#include <huxerui/huxerui.h>

#include <memory>
#include <string>

using namespace huxerui;
namespace formula = huxerui::formula;

namespace {

[[huxerui::composable]] View PreviewContent() {
  auto dark_mode = UseState(false);
  auto input = UseState(TextEditingValue::FromText(
      "\\int_{-\\infty}^{\\infty} e^{-x^2}\\,dx = \\sqrt{\\pi}"));
  auto cache = UseState(std::make_shared<formula::FormulaCache>());

  View body = ScrollView(
      Column{
          Row{
              Text("Lib-Formula Preview", TextRole::Title),
              Spacer(),
              Switch(dark_mode.Get()).OnChanged([dark_mode](bool value) { dark_mode = value; }),
              Text("Dark"),
          }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Center)),
          TextField(input)
              .Label("Live TeX Formula")
              .OnChanged([input](const TextEditingValue& next) { input = next; }),
          formula::DisplayFormula(input.Get().text)
              .FontSize(22.0F)
              .ErrorMode(formula::FormulaErrorMode::HighlightErrors)
              .Cache(cache.Get()),
          formula::DisplayFormula("x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}").Cache(cache.Get()),
          formula::DisplayFormula(
              "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix} \\begin{pmatrix} x \\\\ y \\end{pmatrix} = "
              "\\begin{cases} ax + by \\\\ cx + dy \\end{cases}")
              .Cache(cache.Get()),
          formula::DisplayFormula("\\text{Accuracy} = \\frac{\\text{TP} + \\text{TN}}{N}").Cache(cache.Get()),
      }.With(Padding(16.0F), Spacing(14.0F), CrossAlign(CrossAxisAlignment::Stretch)));

  if (dark_mode.Get()) {
    return HuxerDarkTheme{std::move(body)};
  }
  return HuxerTheme{std::move(body)};
}

} // namespace

View App() {
  return PreviewContent();
}

const Application application{App};
