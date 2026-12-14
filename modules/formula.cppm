module;

#include <huxerui/formula.h>

export module huxerui.formula;

export import huxerui;

export namespace huxerui::formula {
  using huxerui::formula::DisplayFormula;
  using huxerui::formula::Formula;
  using huxerui::formula::FormulaBaselineKey;
  using huxerui::formula::FormulaCache;
  using huxerui::formula::FormulaDiagnostic;
  using huxerui::formula::FormulaDisplayMode;
  using huxerui::formula::FormulaDocument;
  using huxerui::formula::FormulaErrorCode;
  using huxerui::formula::FormulaErrorMode;
  using huxerui::formula::FormulaExportError;
  using huxerui::formula::FormulaLayout;
  using huxerui::formula::FormulaLayoutOptions;
  using huxerui::formula::FormulaMetrics;
  using huxerui::formula::FormulaOverflow;
  using huxerui::formula::FormulaParseOptions;
  using huxerui::formula::FormulaSourceRange;
  using huxerui::formula::FormulaStyle;
  using huxerui::formula::FormulaSyntax;
  using huxerui::formula::InlineFormula;
  using huxerui::formula::MathFont;
  using huxerui::formula::MeasureFormula;
  using huxerui::formula::ParseFormula;
  using huxerui::formula::TryParseFormula;
  using huxerui::formula::TypesetFormula;
}
