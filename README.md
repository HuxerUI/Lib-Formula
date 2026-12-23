# Lib-Formula

Lib-Formula is a pure C++20 native mathematical formula typesetting and vector rendering library for
[HuxerUI](https://github.com/HuxerUI/HuxerUI). It parses TeX/LaTeX mathematical expressions, lays out formulas using
OpenType `MATH` table metrics and TeX box rules, and renders natively across all six HuxerUI platforms through
`Canvas`, `Drawing`, `VectorAsset`, and `Bitmap` with zero WebView dependency. Applications link `HuxerUI::Formula`
and use the `huxerui::formula` namespace.

## Showcase

These six expressions use `DisplayFormula` at the same font size. Compare the placement of limits,
the size of the delimiters, and the spacing inside nested fractions.

| Gaussian integral | Exponential series |
| :---: | :---: |
| ![Integral of e to the negative x squared over the real line equals the square root of pi](docs/showcase/gaussian.png) | ![Power series for the exponential function](docs/showcase/series.png) |

| Rotation matrix | Piecewise function |
| :---: | :---: |
| ![Two-dimensional rotation matrix for angle theta](docs/showcase/rotation.png) | ![Absolute value defined separately for nonnegative and negative inputs](docs/showcase/piecewise.png) |

| Quadratic formula | Continued fraction |
| :---: | :---: |
| ![The two roots of a quadratic equation](docs/showcase/quadratic.png) | ![Golden ratio expressed as a continued fraction](docs/showcase/fraction.png) |

## Integration

Use CMake 3.20 or later with an installed HuxerUI SDK (`find_package(HuxerUI CONFIG REQUIRED)`), or use `mcpp`
with C++23 modules. No application installation hook is required.

### CMake (Git tag)

Set `LIB_FORMULA_TAG` to a published [Lib-Formula Git tag](https://github.com/HuxerUI/Lib-Formula/tags). Add this
call after creating your application target with `huxerui_add_app(...)`.

```cmake
huxerui_use_library(my_app
    TARGET HuxerUI::Formula
    URL "https://github.com/HuxerUI/Lib-Formula.git"
    TAG "${LIB_FORMULA_TAG}"
)
```

### CMake (Git commit)

To pin a specific revision before or between tagged releases, pass the full 40-character commit SHA.

```cmake
huxerui_use_library(my_app
    TARGET HuxerUI::Formula
    URL "https://github.com/HuxerUI/Lib-Formula.git"
    COMMIT "<full-commit-sha>"
)
```

### mcpp (C++23 modules)

Declare the package dependency in `mcpp.toml`:

```toml
[dependencies]
huxerui.formula = "0.1.0"
```

Import the module alongside `huxerui`:

```cpp
import huxerui;
import huxerui.formula;
```

## Quick start

Include `<huxerui/formula.h>` to render inline and display formulas directly inside HuxerUI compositions:

```cpp
#include <huxerui/formula.h>
#include <huxerui/huxerui.h>

using namespace huxerui;
namespace formula = huxerui::formula;

[[huxerui::composable]]
View EquationCard() {
    auto cache = UseState(std::make_shared<formula::FormulaCache>());

    return Column {
        formula::DisplayFormula("\\int_{-\\infty}^{\\infty} e^{-x^2}\\,dx = \\sqrt{\\pi}")
            .FontSize(22.0F)
            .Overflow(formula::FormulaOverflow::HorizontalScroll)
            .Cache(cache.Get()),
        Row {
            Text("Euler's identity: "),
            formula::InlineFormula("e^{i\\pi} + 1 = 0").Cache(cache.Get()),
        }.With(CrossAlign(CrossAxisAlignment::Center)),
    }.With(Spacing(12.0F), Padding(16.0F));
}
```

### Theme styling and Environment overrides

`Formula` reads `ThemeSpec` and `FormulaStyle` from the active composition `Environment`, adapting ink and error
colors automatically to `HuxerTheme`, `HuxerDarkTheme`, `MaterialTheme`, and `MaterialDarkTheme`. Override defaults
globally or per subtree with `ThemeDefinition::Set()` or `ProvideEnvironment()`:

```cpp
ThemeDefinition theme = HuxerThemeDefinition();
theme.Set(formula::FormulaStyle{
    .display_overflow = formula::FormulaOverflow::ScaleDown,
    .error_mode = formula::FormulaErrorMode::FallbackSource,
    .cache = std::make_shared<formula::FormulaCache>(),
});
```

### Ecosystem integration (`Lib-Markdown`, `Lib-RichEditor`, `Lib-AgentKit`)

- **`Lib-Markdown` / `Lib-AgentKit`**: Supply `MarkdownOptions::standalone_math_renderer` returning
  `formula::Formula(node.text, mode).Cache(cache)` for streaming-safe display formulas without reparsing unchanged blocks.
- **`Lib-RichEditor`**: Use `TypesetFormula()` inside `RunWorker()` to produce `FormulaMetrics` (`width`, `ascent`,
  `descent`) and `FormulaLayout::ToVectorAsset()` for `CustomBlockExtension` and `InlineObjectExtension`, or call
  `FormulaMetrics::ToTextInlineObject(offset)` for `AttributedText::WithInlineObjects()`.

### Vector, Drawing, and Bitmap export

```cpp
const auto doc = formula::ParseFormula("x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}");
const auto layout = formula::TypesetFormula(doc, {
    .mode = formula::FormulaDisplayMode::Display,
    .font_size = 24.0F,
    .foreground = Color::Rgb(15, 23, 42),
});

auto vector_asset = layout.ToVectorAsset();
Drawing drawing = layout.ToDrawing(Color::White());
auto bitmap = layout.RenderBitmap(2.0F, Color::White());
```

## Headers and API overview

| Header | Contents |
| --- | --- |
| [`<huxerui/formula.h>`](include/huxerui/formula.h) | Umbrella header exposing parsing, layout/export, `FormulaStyle`, `FormulaOverflow`, `FormulaBaselineKey`, `Formula`, `InlineFormula()`, and `DisplayFormula()`. |
| [`<huxerui/formula/document.h>`](include/huxerui/formula/document.h) | Parser-only API (`FormulaDocument`, `FormulaParseOptions`, `FormulaDiagnostic`, `FormulaErrorCode`, `ParseFormula()`, `TryParseFormula()`). |
| [`<huxerui/formula/layout.h>`](include/huxerui/formula/layout.h) | Font and typesetting API (`MathFont`, `FormulaMetrics`, `FormulaLayoutOptions`, `FormulaLayout`, `FormulaCache`, `TypesetFormula()`, `MeasureFormula()`). |

## Supported TeX subset

- Symbols, Greek letters, binary/relational operators, arrows, delimiters, and named operators (`\sin`, `\lim`, `\operatorname`, `\operatorname*`)
- Scripts, primes (`f''(x)`), `\limits` / `\nolimits`, fractions (`\frac`, `\dfrac`, `\tfrac`, `\cfrac`, `\binom`, `\over`, `\choose`, `\atop`)
- Radicals with optional degree (`\sqrt[n]{x}`), auto-sizing `\left...\right`, `\big` / `\Big` / `\bigg` / `\Bigg`
- Accents and decorations (`\hat`, `\widehat`, `\tilde`, `\widetilde`, `\bar`, `\vec`, `\dot`, `\ddot`, `\overline`, `\underline`, `\overbrace`, `\underbrace`, `\overset`, `\underset`, `\xrightarrow`, `\xleftarrow`)
- Matrices and alignment environments (`matrix`, `pmatrix`, `bmatrix`, `Bmatrix`, `vmatrix`, `Vmatrix`, `smallmatrix`, `cases`, `rcases`, `aligned`, `align`, `gathered`, `array`)
- Mathematical alphabets (`\mathbb`, `\mathcal`, `\mathfrak`, `\mathbf`, `\mathrm`, `\mathit`, `\mathsf`, `\mathtt`, `\boldsymbol`), `\text{...}` (including CJK fallback), `\color` / `\textcolor`, `\boxed`, `\phantom`, spacing commands, and custom zero-argument macros

## Mathematical fonts and fallback strategy

- **Default embedded font**: Lib-Formula embeds unmodified **Latin Modern Math v1.959** (GUST Font License) as read-only
  static bytes so all six platforms share identical glyph outlines and OpenType `MATH` metrics with zero runtime file
  deployment. Pass `-DHUXERUI_FORMULA_EMBED_DEFAULT_FONT=OFF` to omit the embedded font when supplying your own face.
- **Custom OpenType `MATH` fonts**: Load STIX Two Math, Cambria Math, Fira Math, or any static `.otf`/`.ttf` face via
  `MathFont::FromBytes()`, `MathFont::FromFile()`, or `MathFont::FromResource()`.
- **Non-math & CJK text fallback**: Characters inside `\text{...}` (or absent from the math font's `cmap`, such as CJK
  ideographs) automatically fall back to `PaintContext::DrawTextRun` using `FormulaLayoutOptions::text_font`. Attach a
  static fallback font face via `MathFont::WithVectorFallback()` if pure `VectorAsset` export is also required for those runs.

## Platform support

Lib-Formula is written entirely in standard C++20 on top of HuxerUI's cross-platform vector, paint, and view APIs,
with no platform-specific native dependencies or WebView requirements.

| Platform | CMake (`HuxerUI::Formula`) | mcpp (`huxerui.formula`) | Automated tests |
| --- | --- | --- | --- |
| Windows | Supported | Supported | Contract and UI (`UiTest`) suites via `ctest` |
| Linux | Supported | Supported | Contract and UI (`UiTest`) suites via `ctest` |
| macOS | Supported | Supported | Contract and UI (`UiTest`) suites via `ctest` |
| Android | Supported | Supported | Cross-compiled native contract and UI (`UiTest`) binaries via `tests/run_android_tests.py` |
| iOS | Supported | Supported | Cross-compiled simulator contract and UI (`UiTest`) binaries via `tests/run_ios_tests.sh` |
| Web (Emscripten) | Supported | Supported | Compiled WASM contract and UI (`UiTest`) suites via Node.js (`ctest`) and `tests/web_tests.html` |

## Preview and tests

Run the cross-platform [preview app](examples/preview) from the repository root on any platform supported by your SDK:

```sh
cd examples/preview
huxerui run windows
```

### Running the test suite

Desktop hosts (Windows, Linux, macOS):

```sh
cmake -S . -B build/tests -G Ninja \
    -DHUXERUI_HOME=/path/to/huxerui-sdk \
    -DHUXERUI_FORMULA_BUILD_TESTS=ON \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
```

Web (Emscripten):

```sh
emcmake cmake -S . -B build/web-tests -G Ninja \
    -DHUXERUI_HOME=/path/to/huxerui-sdk \
    -DHUXERUI_FORMULA_BUILD_TESTS=ON \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/web-tests
ctest --test-dir build/web-tests --output-on-failure
```

Android and iOS: configure with the Android NDK or iOS Simulator CMake toolchain and `-DHUXERUI_FORMULA_BUILD_TESTS=ON`,
then run `python tests/run_android_tests.py --build-dir <dir>` or `bash tests/run_ios_tests.sh <dir>`.

## License

Lib-Formula is distributed under the [MIT License](LICENSE). Third-party font notices are documented in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
