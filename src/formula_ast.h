#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <huxerui/color.h>
#include <huxerui/formula/document.h>

namespace huxerui::formula {
namespace detail {

enum class MathAtomKind : std::uint8_t {
  Ord,
  Op,
  Bin,
  Rel,
  Open,
  Close,
  Punct,
  Inner,
};

enum class MathFontVariant : std::uint8_t {
  Default,
  Normal,
  Italic,
  Bold,
  BoldItalic,
  Blackboard,
  Calligraphic,
  Fraktur,
  SansSerif,
  SansBold,
  Monospace,
};

enum class TeXStyleLevel : std::uint8_t {
  Display,
  Text,
  Script,
  ScriptScript,
};

enum class LimitsMode : std::uint8_t {
  Auto,
  Limits,
  NoLimits,
};

enum class DelimSizeLevel : std::uint8_t {
  Auto,
  Big1,
  Big2,
  Big3,
  Big4,
};

enum class ColumnAlign : std::uint8_t {
  Left,
  Center,
  Right,
};

enum class OverUnderKind : std::uint8_t {
  Overline,
  Underline,
  Overbrace,
  Underbrace,
  Overset,
  Underset,
  OverArrowRight,
  OverArrowLeft,
  OverArrowBoth,
};

enum class MathNodeKind : std::uint8_t {
  Sequence,
  Symbol,
  TextRun,
  Script,
  Fraction,
  Radical,
  Delimited,
  Accent,
  OverUnder,
  Matrix,
  Space,
  StyleChange,
  ColorGroup,
  Boxed,
  Phantom,
  ErrorToken,
};

struct MathNode {
  MathNodeKind kind = MathNodeKind::Sequence;
  MathAtomKind atom_kind = MathAtomKind::Ord;
  MathFontVariant font_variant = MathFontVariant::Default;
  char32_t codepoint = 0;
  std::string text;
  std::vector<MathNode> children;

  bool is_large_op = false;
  bool movable_limits = false;
  LimitsMode limits_mode = LimitsMode::Auto;

  bool has_rule = true;
  float rule_thickness = -1.0F;
  char32_t left_delim = 0;
  char32_t right_delim = 0;
  DelimSizeLevel delim_size = DelimSizeLevel::Auto;

  std::optional<TeXStyleLevel> style_override;
  bool accent_stretchy = false;
  bool accent_below = false;
  OverUnderKind over_under_kind = OverUnderKind::Overline;

  std::vector<std::vector<MathNode>> matrix_rows;
  std::vector<ColumnAlign> column_aligns;
  bool matrix_compact = false;

  float space_em = 0.0F;
  Color color{};
  bool phantom_horizontal = true;
  bool phantom_vertical = true;
  bool text_bold = false;
  bool text_italic = false;
  bool text_monospace = false;

  std::size_t diagnostic_index = 0;
};

} // namespace detail

struct FormulaDocument::Storage {
  std::string source;
  FormulaSyntax syntax = FormulaSyntax::TeX;
  detail::MathNode root;
  std::vector<FormulaDiagnostic> diagnostics;
};

namespace detail {

struct DocumentAccess {
  using StoragePtr = std::shared_ptr<const FormulaDocument::Storage>;

  static const FormulaDocument::Storage& Get(const FormulaDocument& doc) noexcept {
    return *doc.storage_;
  }
  static const StoragePtr& Shared(const FormulaDocument& doc) noexcept {
    return doc.storage_;
  }
};

} // namespace detail
} // namespace huxerui::formula
