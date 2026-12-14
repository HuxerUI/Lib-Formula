#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <huxerui/color.h>

#include "formula_ast.h"

namespace huxerui::formula::detail {

struct TeXSymbolEntry {
  char32_t codepoint = 0;
  MathAtomKind atom = MathAtomKind::Ord;
  bool is_large_op = false;
  bool movable_limits = false;
};

struct TeXAccentEntry {
  char32_t codepoint = 0;
  bool stretchy = false;
  bool below = false;
};

struct TeXOperatorEntry {
  std::string_view display;
  bool movable_limits = false;
};

std::optional<TeXSymbolEntry> LookupTeXSymbol(std::string_view command) noexcept;
std::optional<TeXAccentEntry> LookupTeXAccent(std::string_view command) noexcept;
std::optional<TeXOperatorEntry> LookupTeXOperator(std::string_view command) noexcept;
std::optional<char32_t> LookupTeXDelimiter(std::string_view token) noexcept;
std::optional<float> LookupTeXSpaceEm(std::string_view command) noexcept;
std::optional<Color> ParseTeXColor(std::string_view spec) noexcept;

char32_t MapMathVariantCodepoint(char32_t cp, MathFontVariant variant) noexcept;
MathAtomKind ClassifyCharAtom(char32_t cp) noexcept;

bool DecodeUtf8(std::string_view input, std::size_t& offset, char32_t& out_cp) noexcept;
bool ValidateUtf8(std::string_view input) noexcept;
void AppendUtf8(std::string& out, char32_t cp);

} // namespace huxerui::formula::detail
