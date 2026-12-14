#pragma once

/// @file
/// @brief Pure C++20 TeX mathematical formula parser, diagnostics, and immutable document snapshots.
///
/// Include <huxerui/formula/document.h> and link HuxerUI::Formula when only parsing, validation,
/// or plain-text extraction is needed. Include <huxerui/formula.h> for layout, vector/bitmap export,
/// and the declarative Formula view.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <huxerui/data.h>

namespace huxerui::formula {

namespace detail {
struct DocumentAccess;
} // namespace detail

/// @brief Input grammar supported by the formula parser.
enum class FormulaSyntax : std::uint8_t {
  /// LaTeX and KaTeX-compatible mathematical TeX syntax.
  TeX,
};

/// @brief Typographic presentation mode controlling sizing and operator limit placement.
enum class FormulaDisplayMode : std::uint8_t {
  /// Compact inline math (\textstyle, corresponding to $...$) suitable for embedding in text lines.
  Inline,
  /// Block display math (\displaystyle, corresponding to $$...$$) with full-size fractions and limits.
  Display,
};

/// @brief Machine-readable category for a formula parsing diagnostic.
enum class FormulaErrorCode : std::uint8_t {
  /// Input contains invalid UTF-8 byte sequences or embedded NUL bytes.
  InvalidUtf8,
  /// Input byte count exceeded FormulaParseOptions::max_input_bytes.
  InputTooLarge,
  /// Group, script, or environment nesting exceeded FormulaParseOptions::max_nesting.
  NestingTooDeep,
  /// Constructed AST node count exceeded FormulaParseOptions::max_nodes.
  NodeLimitExceeded,
  /// Macro expansion count exceeded FormulaParseOptions::max_macro_expansions.
  MacroExpansionLimitExceeded,
  /// Input ended while an argument, group, or environment was still open.
  UnexpectedEndOfInput,
  /// Encountered a token that is not valid in the current grammatical position.
  UnexpectedToken,
  /// Encountered an unmatched \left/\right delimiter or mismatched braces.
  UnmatchedDelimiter,
  /// Encountered a \begin{...} / \end{...} mismatch or unknown environment.
  UnmatchedEnvironment,
  /// Encountered an unrecognized TeX control sequence.
  UnknownCommand,
  /// A command or operator required an argument that was omitted.
  MissingArgument,
  /// A command argument had an invalid value (such as a malformed color or column spec).
  InvalidArgument,
};

/// @brief Half-open UTF-8 byte interval [begin, end) inside the exact input string supplied to the parser.
struct FormulaSourceRange {
  /// Inclusive starting byte offset.
  std::size_t begin = 0;
  /// Exclusive ending byte offset; equal to begin for a zero-width location.
  std::size_t end = 0;

  bool operator==(const FormulaSourceRange&) const = default;
};

/// @brief A non-fatal or fatal issue reported while parsing a formula source string.
struct FormulaDiagnostic {
  /// Portable category suitable for programmatic error handling.
  FormulaErrorCode code = FormulaErrorCode::UnexpectedToken;
  /// UTF-8 byte range in the original input associated with this diagnostic.
  FormulaSourceRange range{};
  /// Human-readable description of the diagnostic.
  std::string message;

  bool operator==(const FormulaDiagnostic&) const = default;
};

/// @brief Configuration and safety limits governing synchronous formula parsing.
///
/// All numeric limits must be strictly positive. Passing a zero limit throws std::invalid_argument
/// from ParseFormula() or TryParseFormula().
/// @code{.cpp}
/// using namespace huxerui::formula;
/// FormulaParseOptions options;
/// options.macros.emplace("\\R", "\\mathbb{R}");
/// FormulaDocument doc = ParseFormula("\\forall x \\in \\R, x^2 \\ge 0", options);
/// @endcode
struct FormulaParseOptions {
  /// Input grammar to parse.
  FormulaSyntax syntax = FormulaSyntax::TeX;
  /// When true, unrecognized commands and partial constructs fail TryParseFormula().
  /// When false, diagnostics are recorded while preserving a best-effort AST for streaming UIs.
  bool strict = false;
  /// Permits \color and \textcolor directives in the formula source.
  bool allow_color = true;
  /// Optional zero-argument macro replacements keyed by command name (with or without leading '\\').
  std::unordered_map<std::string, std::string> macros;
  /// Maximum accepted UTF-8 input length in bytes; must be positive.
  std::size_t max_input_bytes = 64 * 1024;
  /// Maximum permitted structural nesting depth; must be positive.
  std::size_t max_nesting = 64;
  /// Maximum number of AST nodes produced during one parse; must be positive.
  std::size_t max_nodes = 4096;
  /// Maximum number of macro expansion steps allowed during one parse; must be positive.
  std::size_t max_macro_expansions = 1024;

  bool operator==(const FormulaParseOptions&) const = default;
};

/// @brief Immutable, cheaply copied, thread-safe parsed mathematical formula snapshot.
///
/// Copies share underlying storage and compare by snapshot identity, matching HuxerUI's document
/// snapshot convention. Retain a FormulaDocument in application state or a FormulaCache to avoid
/// reparsing unchanged formulas across UI recompositions.
/// @code{.cpp}
/// using namespace huxerui::formula;
/// const FormulaDocument doc = ParseFormula("\\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}");
/// if (doc.IsValid()) {
///   const std::string accessible = doc.PlainText();
/// }
/// @endcode
class FormulaDocument final {
public:
  /// @brief Constructs a valid empty document with no tokens and no diagnostics.
  FormulaDocument();
  FormulaDocument(const FormulaDocument&) = default;
  FormulaDocument& operator=(const FormulaDocument&) = default;
  FormulaDocument(FormulaDocument&&) noexcept = default;
  FormulaDocument& operator=(FormulaDocument&&) noexcept = default;
  ~FormulaDocument() = default;

  /// @brief Returns the original UTF-8 formula source retained by this snapshot.
  /// @return Borrowed view valid while any copy of this snapshot remains alive.
  std::string_view Source() const noexcept;

  /// @brief Returns the grammar used when parsing this document.
  /// @return The FormulaSyntax value configured at parse time.
  FormulaSyntax Syntax() const noexcept;

  /// @brief Reports whether the formula contains no renderable content.
  /// @return True when the parsed AST has no visible nodes, otherwise false.
  bool IsEmpty() const noexcept;

  /// @brief Reports whether parsing finished with zero diagnostics.
  /// @return True when Diagnostics() is empty, otherwise false.
  bool IsValid() const noexcept;

  /// @brief Returns all diagnostics emitted while parsing this formula.
  /// @return Borrowed span valid while any copy of this snapshot remains alive.
  std::span<const FormulaDiagnostic> Diagnostics() const noexcept;

  /// @brief Produces a readable UTF-8 plain-text approximation for accessibility and copy fallback.
  /// @return Owned UTF-8 string representing the formula's logical text content.
  std::string PlainText() const;

  bool operator==(const FormulaDocument&) const noexcept = default;

private:
  struct Storage;
  explicit FormulaDocument(std::shared_ptr<const Storage> storage);

  std::shared_ptr<const Storage> storage_;

  friend struct detail::DocumentAccess;
  friend FormulaDocument ParseFormula(std::string_view, const FormulaParseOptions&);
  friend Result<FormulaDocument, FormulaDiagnostic> TryParseFormula(std::string_view, const FormulaParseOptions&);
};

/// @brief Parses a formula string with fault-tolerant recovery suitable for live and streaming UIs.
///
/// Syntax errors, unknown commands, invalid UTF-8, and resource-limit violations are recorded in
/// FormulaDocument::Diagnostics() rather than thrown, allowing callers to display partial output
/// or a graceful fallback without interrupting UI composition.
/// @param source UTF-8 mathematical formula without surrounding $ or $$ delimiters.
/// @param options Parser grammar, macro table, and safety limits.
/// @return An immutable FormulaDocument snapshot retaining the source, AST, and any diagnostics.
/// @throws std::invalid_argument If any safety limit in options is zero or syntax is invalid.
/// @code{.cpp}
/// const auto doc = huxerui::formula::ParseFormula("\\sum_{i=1}^{n} i = \\frac{n(n+1)}{2}");
/// @endcode
FormulaDocument ParseFormula(std::string_view source, const FormulaParseOptions& options = {});

/// @brief Strictly parses a formula string and returns either a valid document or the first diagnostic.
/// @param source UTF-8 mathematical formula without surrounding $ or $$ delimiters.
/// @param options Parser grammar, macro table, and safety limits.
/// @return Success containing a valid FormulaDocument when no diagnostics occur, or Failure with the first diagnostic.
/// @throws std::invalid_argument If any safety limit in options is zero or syntax is invalid.
/// @code{.cpp}
/// auto result = huxerui::formula::TryParseFormula("x^2 + y^2 = r^2");
/// if (result.Succeeded()) {
///   const auto& doc = result.Value();
/// }
/// @endcode
Result<FormulaDocument, FormulaDiagnostic> TryParseFormula(std::string_view source,
                                                           const FormulaParseOptions& options = {});

} // namespace huxerui::formula
