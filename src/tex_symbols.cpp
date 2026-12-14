#include "tex_symbols.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <unordered_map>

namespace huxerui::formula::detail {

namespace {

const std::unordered_map<std::string_view, TeXSymbolEntry>& SymbolTable() {
  static const std::unordered_map<std::string_view, TeXSymbolEntry> kTable = {
      {"alpha", {0x03B1, MathAtomKind::Ord, false, false}},
      {"beta", {0x03B2, MathAtomKind::Ord, false, false}},
      {"gamma", {0x03B3, MathAtomKind::Ord, false, false}},
      {"delta", {0x03B4, MathAtomKind::Ord, false, false}},
      {"epsilon", {0x03F5, MathAtomKind::Ord, false, false}},
      {"varepsilon", {0x03B5, MathAtomKind::Ord, false, false}},
      {"zeta", {0x03B6, MathAtomKind::Ord, false, false}},
      {"eta", {0x03B7, MathAtomKind::Ord, false, false}},
      {"theta", {0x03B8, MathAtomKind::Ord, false, false}},
      {"vartheta", {0x03D1, MathAtomKind::Ord, false, false}},
      {"iota", {0x03B9, MathAtomKind::Ord, false, false}},
      {"kappa", {0x03BA, MathAtomKind::Ord, false, false}},
      {"varkappa", {0x03F0, MathAtomKind::Ord, false, false}},
      {"lambda", {0x03BB, MathAtomKind::Ord, false, false}},
      {"mu", {0x03BC, MathAtomKind::Ord, false, false}},
      {"nu", {0x03BD, MathAtomKind::Ord, false, false}},
      {"xi", {0x03BE, MathAtomKind::Ord, false, false}},
      {"omicron", {0x03BF, MathAtomKind::Ord, false, false}},
      {"pi", {0x03C0, MathAtomKind::Ord, false, false}},
      {"varpi", {0x03D6, MathAtomKind::Ord, false, false}},
      {"rho", {0x03C1, MathAtomKind::Ord, false, false}},
      {"varrho", {0x03F1, MathAtomKind::Ord, false, false}},
      {"sigma", {0x03C3, MathAtomKind::Ord, false, false}},
      {"varsigma", {0x03C2, MathAtomKind::Ord, false, false}},
      {"tau", {0x03C4, MathAtomKind::Ord, false, false}},
      {"upsilon", {0x03C5, MathAtomKind::Ord, false, false}},
      {"phi", {0x03D5, MathAtomKind::Ord, false, false}},
      {"varphi", {0x03C6, MathAtomKind::Ord, false, false}},
      {"chi", {0x03C7, MathAtomKind::Ord, false, false}},
      {"psi", {0x03C8, MathAtomKind::Ord, false, false}},
      {"omega", {0x03C9, MathAtomKind::Ord, false, false}},

      {"Gamma", {0x0393, MathAtomKind::Ord, false, false}},
      {"Delta", {0x0394, MathAtomKind::Ord, false, false}},
      {"Theta", {0x0398, MathAtomKind::Ord, false, false}},
      {"Lambda", {0x039B, MathAtomKind::Ord, false, false}},
      {"Xi", {0x039E, MathAtomKind::Ord, false, false}},
      {"Pi", {0x03A0, MathAtomKind::Ord, false, false}},
      {"Sigma", {0x03A3, MathAtomKind::Ord, false, false}},
      {"Upsilon", {0x03A5, MathAtomKind::Ord, false, false}},
      {"Phi", {0x03A6, MathAtomKind::Ord, false, false}},
      {"Psi", {0x03A8, MathAtomKind::Ord, false, false}},
      {"Omega", {0x03A9, MathAtomKind::Ord, false, false}},

      {"sum", {0x2211, MathAtomKind::Op, true, true}},
      {"prod", {0x220F, MathAtomKind::Op, true, true}},
      {"coprod", {0x2210, MathAtomKind::Op, true, true}},
      {"int", {0x222B, MathAtomKind::Op, true, false}},
      {"iint", {0x222C, MathAtomKind::Op, true, false}},
      {"iiint", {0x222D, MathAtomKind::Op, true, false}},
      {"oint", {0x222E, MathAtomKind::Op, true, false}},
      {"oiint", {0x222F, MathAtomKind::Op, true, false}},
      {"bigcap", {0x22C2, MathAtomKind::Op, true, true}},
      {"bigcup", {0x22C3, MathAtomKind::Op, true, true}},
      {"bigsqcup", {0x2A06, MathAtomKind::Op, true, true}},
      {"bigvee", {0x22C1, MathAtomKind::Op, true, true}},
      {"bigwedge", {0x22C0, MathAtomKind::Op, true, true}},
      {"bigodot", {0x2A00, MathAtomKind::Op, true, true}},
      {"bigoplus", {0x2A01, MathAtomKind::Op, true, true}},
      {"bigotimes", {0x2A02, MathAtomKind::Op, true, true}},
      {"biguplus", {0x2A04, MathAtomKind::Op, true, true}},

      {"pm", {0x00B1, MathAtomKind::Bin, false, false}},
      {"mp", {0x2213, MathAtomKind::Bin, false, false}},
      {"times", {0x00D7, MathAtomKind::Bin, false, false}},
      {"div", {0x00F7, MathAtomKind::Bin, false, false}},
      {"cdot", {0x22C5, MathAtomKind::Bin, false, false}},
      {"ast", {0x2217, MathAtomKind::Bin, false, false}},
      {"star", {0x22C6, MathAtomKind::Bin, false, false}},
      {"circ", {0x2218, MathAtomKind::Bin, false, false}},
      {"bullet", {0x2219, MathAtomKind::Bin, false, false}},
      {"oplus", {0x2295, MathAtomKind::Bin, false, false}},
      {"ominus", {0x2296, MathAtomKind::Bin, false, false}},
      {"otimes", {0x2297, MathAtomKind::Bin, false, false}},
      {"oslash", {0x2298, MathAtomKind::Bin, false, false}},
      {"odot", {0x2299, MathAtomKind::Bin, false, false}},
      {"cap", {0x2229, MathAtomKind::Bin, false, false}},
      {"cup", {0x222A, MathAtomKind::Bin, false, false}},
      {"uplus", {0x228E, MathAtomKind::Bin, false, false}},
      {"sqcap", {0x2293, MathAtomKind::Bin, false, false}},
      {"sqcup", {0x2294, MathAtomKind::Bin, false, false}},
      {"wedge", {0x2227, MathAtomKind::Bin, false, false}},
      {"land", {0x2227, MathAtomKind::Bin, false, false}},
      {"vee", {0x2228, MathAtomKind::Bin, false, false}},
      {"lor", {0x2228, MathAtomKind::Bin, false, false}},
      {"setminus", {0x2216, MathAtomKind::Bin, false, false}},
      {"wr", {0x2240, MathAtomKind::Bin, false, false}},
      {"diamond", {0x22C4, MathAtomKind::Bin, false, false}},
      {"bigtriangleup", {0x25B3, MathAtomKind::Bin, false, false}},
      {"bigtriangledown", {0x25BD, MathAtomKind::Bin, false, false}},
      {"triangleleft", {0x25C3, MathAtomKind::Bin, false, false}},
      {"triangleright", {0x25B9, MathAtomKind::Bin, false, false}},
      {"dagger", {0x2020, MathAtomKind::Bin, false, false}},
      {"ddagger", {0x2021, MathAtomKind::Bin, false, false}},
      {"amalg", {0x2A3F, MathAtomKind::Bin, false, false}},

      {"le", {0x2264, MathAtomKind::Rel, false, false}},
      {"leq", {0x2264, MathAtomKind::Rel, false, false}},
      {"leqslant", {0x2A7D, MathAtomKind::Rel, false, false}},
      {"ge", {0x2265, MathAtomKind::Rel, false, false}},
      {"geq", {0x2265, MathAtomKind::Rel, false, false}},
      {"geqslant", {0x2A7E, MathAtomKind::Rel, false, false}},
      {"ne", {0x2260, MathAtomKind::Rel, false, false}},
      {"neq", {0x2260, MathAtomKind::Rel, false, false}},
      {"equiv", {0x2261, MathAtomKind::Rel, false, false}},
      {"approx", {0x2248, MathAtomKind::Rel, false, false}},
      {"sim", {0x223C, MathAtomKind::Rel, false, false}},
      {"simeq", {0x2243, MathAtomKind::Rel, false, false}},
      {"cong", {0x2245, MathAtomKind::Rel, false, false}},
      {"propto", {0x221D, MathAtomKind::Rel, false, false}},
      {"ll", {0x226A, MathAtomKind::Rel, false, false}},
      {"gg", {0x226B, MathAtomKind::Rel, false, false}},
      {"prec", {0x227A, MathAtomKind::Rel, false, false}},
      {"succ", {0x227B, MathAtomKind::Rel, false, false}},
      {"preceq", {0x2AAF, MathAtomKind::Rel, false, false}},
      {"succeq", {0x2AB0, MathAtomKind::Rel, false, false}},
      {"subset", {0x2282, MathAtomKind::Rel, false, false}},
      {"supset", {0x2283, MathAtomKind::Rel, false, false}},
      {"subseteq", {0x2286, MathAtomKind::Rel, false, false}},
      {"supseteq", {0x2287, MathAtomKind::Rel, false, false}},
      {"subsetneq", {0x228A, MathAtomKind::Rel, false, false}},
      {"supsetneq", {0x228B, MathAtomKind::Rel, false, false}},
      {"sqsubseteq", {0x2291, MathAtomKind::Rel, false, false}},
      {"sqsupseteq", {0x2292, MathAtomKind::Rel, false, false}},
      {"in", {0x2208, MathAtomKind::Rel, false, false}},
      {"ni", {0x220B, MathAtomKind::Rel, false, false}},
      {"notin", {0x2209, MathAtomKind::Rel, false, false}},
      {"vdash", {0x22A2, MathAtomKind::Rel, false, false}},
      {"dashv", {0x22A3, MathAtomKind::Rel, false, false}},
      {"models", {0x22A8, MathAtomKind::Rel, false, false}},
      {"perp", {0x22A5, MathAtomKind::Rel, false, false}},
      {"parallel", {0x2225, MathAtomKind::Rel, false, false}},
      {"mid", {0x2223, MathAtomKind::Rel, false, false}},
      {"nmid", {0x2224, MathAtomKind::Rel, false, false}},
      {"asymp", {0x224D, MathAtomKind::Rel, false, false}},
      {"doteq", {0x2250, MathAtomKind::Rel, false, false}},
      {"triangleq", {0x225C, MathAtomKind::Rel, false, false}},
      {"coloneqq", {0x2254, MathAtomKind::Rel, false, false}},
      {"eqqcolon", {0x2255, MathAtomKind::Rel, false, false}},
      {"bowtie", {0x22C8, MathAtomKind::Rel, false, false}},
      {"smile", {0x2323, MathAtomKind::Rel, false, false}},
      {"frown", {0x2322, MathAtomKind::Rel, false, false}},

      {"to", {0x2192, MathAtomKind::Rel, false, false}},
      {"rightarrow", {0x2192, MathAtomKind::Rel, false, false}},
      {"leftarrow", {0x2190, MathAtomKind::Rel, false, false}},
      {"gets", {0x2190, MathAtomKind::Rel, false, false}},
      {"leftrightarrow", {0x2194, MathAtomKind::Rel, false, false}},
      {"Rightarrow", {0x21D2, MathAtomKind::Rel, false, false}},
      {"Leftarrow", {0x21D0, MathAtomKind::Rel, false, false}},
      {"Leftrightarrow", {0x21D4, MathAtomKind::Rel, false, false}},
      {"implies", {0x27F9, MathAtomKind::Rel, false, false}},
      {"impliedby", {0x27F8, MathAtomKind::Rel, false, false}},
      {"iff", {0x27FA, MathAtomKind::Rel, false, false}},
      {"mapsto", {0x21A6, MathAtomKind::Rel, false, false}},
      {"longmapsto", {0x27FC, MathAtomKind::Rel, false, false}},
      {"longrightarrow", {0x27F6, MathAtomKind::Rel, false, false}},
      {"longleftarrow", {0x27F5, MathAtomKind::Rel, false, false}},
      {"longleftrightarrow", {0x27F7, MathAtomKind::Rel, false, false}},
      {"Longrightarrow", {0x27F9, MathAtomKind::Rel, false, false}},
      {"Longleftarrow", {0x27F8, MathAtomKind::Rel, false, false}},
      {"Longleftrightarrow", {0x27FA, MathAtomKind::Rel, false, false}},
      {"uparrow", {0x2191, MathAtomKind::Rel, false, false}},
      {"downarrow", {0x2193, MathAtomKind::Rel, false, false}},
      {"updownarrow", {0x2195, MathAtomKind::Rel, false, false}},
      {"Uparrow", {0x21D1, MathAtomKind::Rel, false, false}},
      {"Downarrow", {0x21D3, MathAtomKind::Rel, false, false}},
      {"Updownarrow", {0x21D5, MathAtomKind::Rel, false, false}},
      {"nearrow", {0x2197, MathAtomKind::Rel, false, false}},
      {"searrow", {0x2198, MathAtomKind::Rel, false, false}},
      {"swarrow", {0x2199, MathAtomKind::Rel, false, false}},
      {"nwarrow", {0x2196, MathAtomKind::Rel, false, false}},
      {"hookrightarrow", {0x21AA, MathAtomKind::Rel, false, false}},
      {"hookleftarrow", {0x21A9, MathAtomKind::Rel, false, false}},
      {"rightharpoonup", {0x21C0, MathAtomKind::Rel, false, false}},
      {"rightharpoondown", {0x21C1, MathAtomKind::Rel, false, false}},
      {"leftharpoonup", {0x21BC, MathAtomKind::Rel, false, false}},
      {"leftharpoondown", {0x21BD, MathAtomKind::Rel, false, false}},
      {"rightleftharpoons", {0x21CC, MathAtomKind::Rel, false, false}},

      {"infty", {0x221E, MathAtomKind::Ord, false, false}},
      {"partial", {0x2202, MathAtomKind::Ord, false, false}},
      {"nabla", {0x2207, MathAtomKind::Ord, false, false}},
      {"forall", {0x2200, MathAtomKind::Ord, false, false}},
      {"exists", {0x2203, MathAtomKind::Ord, false, false}},
      {"nexists", {0x2204, MathAtomKind::Ord, false, false}},
      {"emptyset", {0x2205, MathAtomKind::Ord, false, false}},
      {"varnothing", {0x2205, MathAtomKind::Ord, false, false}},
      {"neg", {0x00AC, MathAtomKind::Ord, false, false}},
      {"lnot", {0x00AC, MathAtomKind::Ord, false, false}},
      {"aleph", {0x2135, MathAtomKind::Ord, false, false}},
      {"hbar", {0x210F, MathAtomKind::Ord, false, false}},
      {"hslash", {0x210F, MathAtomKind::Ord, false, false}},
      {"imath", {0x0131, MathAtomKind::Ord, false, false}},
      {"jmath", {0x0237, MathAtomKind::Ord, false, false}},
      {"ell", {0x2113, MathAtomKind::Ord, false, false}},
      {"wp", {0x2118, MathAtomKind::Ord, false, false}},
      {"Re", {0x211C, MathAtomKind::Ord, false, false}},
      {"Im", {0x2111, MathAtomKind::Ord, false, false}},
      {"angle", {0x2220, MathAtomKind::Ord, false, false}},
      {"measuredangle", {0x2221, MathAtomKind::Ord, false, false}},
      {"triangle", {0x25B3, MathAtomKind::Ord, false, false}},
      {"square", {0x25A1, MathAtomKind::Ord, false, false}},
      {"blacksquare", {0x25A0, MathAtomKind::Ord, false, false}},
      {"dots", {0x2026, MathAtomKind::Inner, false, false}},
      {"ldots", {0x2026, MathAtomKind::Inner, false, false}},
      {"cdots", {0x22EF, MathAtomKind::Inner, false, false}},
      {"vdots", {0x22EE, MathAtomKind::Ord, false, false}},
      {"ddots", {0x22F1, MathAtomKind::Ord, false, false}},
      {"prime", {0x2032, MathAtomKind::Ord, false, false}},
      {"backprime", {0x2035, MathAtomKind::Ord, false, false}},
      {"degree", {0x00B0, MathAtomKind::Ord, false, false}},
      {"top", {0x22A4, MathAtomKind::Ord, false, false}},
      {"bot", {0x22A5, MathAtomKind::Ord, false, false}},
      {"therefore", {0x2234, MathAtomKind::Rel, false, false}},
      {"because", {0x2235, MathAtomKind::Rel, false, false}},
      {"surd", {0x221A, MathAtomKind::Ord, false, false}},
      {"flat", {0x266D, MathAtomKind::Ord, false, false}},
      {"natural", {0x266E, MathAtomKind::Ord, false, false}},
      {"sharp", {0x266F, MathAtomKind::Ord, false, false}},
      {"clubsuit", {0x2663, MathAtomKind::Ord, false, false}},
      {"diamondsuit", {0x2662, MathAtomKind::Ord, false, false}},
      {"heartsuit", {0x2661, MathAtomKind::Ord, false, false}},
      {"spadesuit", {0x2660, MathAtomKind::Ord, false, false}},
      {"checkmark", {0x2713, MathAtomKind::Ord, false, false}},
      {"colon", {0x003A, MathAtomKind::Punct, false, false}},

      {"{", {0x007B, MathAtomKind::Open, false, false}},
      {"}", {0x007D, MathAtomKind::Close, false, false}},
      {"lbrace", {0x007B, MathAtomKind::Open, false, false}},
      {"rbrace", {0x007D, MathAtomKind::Close, false, false}},
      {"lbrack", {0x005B, MathAtomKind::Open, false, false}},
      {"rbrack", {0x005D, MathAtomKind::Close, false, false}},
      {"langle", {0x27E8, MathAtomKind::Open, false, false}},
      {"rangle", {0x27E9, MathAtomKind::Close, false, false}},
      {"lfloor", {0x230A, MathAtomKind::Open, false, false}},
      {"rfloor", {0x230B, MathAtomKind::Close, false, false}},
      {"lceil", {0x2308, MathAtomKind::Open, false, false}},
      {"rceil", {0x2309, MathAtomKind::Close, false, false}},
      {"lvert", {0x007C, MathAtomKind::Open, false, false}},
      {"rvert", {0x007C, MathAtomKind::Close, false, false}},
      {"lVert", {0x2016, MathAtomKind::Open, false, false}},
      {"rVert", {0x2016, MathAtomKind::Close, false, false}},
      {"vert", {0x007C, MathAtomKind::Ord, false, false}},
      {"Vert", {0x2016, MathAtomKind::Ord, false, false}},
      {"|", {0x2016, MathAtomKind::Ord, false, false}},
      {"backslash", {0x005C, MathAtomKind::Ord, false, false}},
      {"%", {0x0025, MathAtomKind::Ord, false, false}},
      {"#", {0x0023, MathAtomKind::Ord, false, false}},
      {"$", {0x0024, MathAtomKind::Ord, false, false}},
      {"&", {0x0026, MathAtomKind::Ord, false, false}},
      {"_", {0x005F, MathAtomKind::Ord, false, false}},
  };
  return kTable;
}

const std::unordered_map<std::string_view, TeXAccentEntry>& AccentTable() {
  static const std::unordered_map<std::string_view, TeXAccentEntry> kTable = {
      {"hat", {0x0302, false, false}},
      {"widehat", {0x0302, true, false}},
      {"tilde", {0x0303, false, false}},
      {"widetilde", {0x0303, true, false}},
      {"bar", {0x0304, false, false}},
      {"vec", {0x20D7, false, false}},
      {"dot", {0x0307, false, false}},
      {"ddot", {0x0308, false, false}},
      {"dddot", {0x20DB, false, false}},
      {"acute", {0x0301, false, false}},
      {"grave", {0x0300, false, false}},
      {"breve", {0x0306, false, false}},
      {"check", {0x030C, false, false}},
      {"mathring", {0x030A, false, false}},
  };
  return kTable;
}

const std::unordered_map<std::string_view, TeXOperatorEntry>& OperatorTable() {
  static const std::unordered_map<std::string_view, TeXOperatorEntry> kTable = {
      {"sin", {"sin", false}},
      {"cos", {"cos", false}},
      {"tan", {"tan", false}},
      {"cot", {"cot", false}},
      {"sec", {"sec", false}},
      {"csc", {"csc", false}},
      {"arcsin", {"arcsin", false}},
      {"arccos", {"arccos", false}},
      {"arctan", {"arctan", false}},
      {"sinh", {"sinh", false}},
      {"cosh", {"cosh", false}},
      {"tanh", {"tanh", false}},
      {"coth", {"coth", false}},
      {"exp", {"exp", false}},
      {"ln", {"ln", false}},
      {"log", {"log", false}},
      {"lg", {"lg", false}},
      {"arg", {"arg", false}},
      {"deg", {"deg", false}},
      {"dim", {"dim", false}},
      {"hom", {"hom", false}},
      {"ker", {"ker", false}},
      {"mod", {"mod", false}},
      {"bmod", {"mod", false}},
      {"det", {"det", true}},
      {"gcd", {"gcd", true}},
      {"inf", {"inf", true}},
      {"lim", {"lim", true}},
      {"liminf", {"lim inf", true}},
      {"limsup", {"lim sup", true}},
      {"max", {"max", true}},
      {"min", {"min", true}},
      {"Pr", {"Pr", true}},
      {"sup", {"sup", true}},
      {"argmin", {"arg min", true}},
      {"argmax", {"arg max", true}},
  };
  return kTable;
}

int HexDigit(char c) noexcept {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

} // namespace

std::optional<TeXSymbolEntry> LookupTeXSymbol(std::string_view command) noexcept {
  const auto& table = SymbolTable();
  const auto it = table.find(command);
  if (it == table.end()) {
    return std::nullopt;
  }
  return it->second;
}

std::optional<TeXAccentEntry> LookupTeXAccent(std::string_view command) noexcept {
  const auto& table = AccentTable();
  const auto it = table.find(command);
  if (it == table.end()) {
    return std::nullopt;
  }
  return it->second;
}

std::optional<TeXOperatorEntry> LookupTeXOperator(std::string_view command) noexcept {
  const auto& table = OperatorTable();
  const auto it = table.find(command);
  if (it == table.end()) {
    return std::nullopt;
  }
  return it->second;
}

std::optional<char32_t> LookupTeXDelimiter(std::string_view token) noexcept {
  if (token == ".") return 0;
  if (token == "(") return 0x0028;
  if (token == ")") return 0x0029;
  if (token == "[") return 0x005B;
  if (token == "]") return 0x005D;
  if (token == "|") return 0x007C;
  if (token == "/") return 0x002F;
  if (token == "\\{" || token == "\\lbrace") return 0x007B;
  if (token == "\\}" || token == "\\rbrace") return 0x007D;
  if (token == "\\lbrack") return 0x005B;
  if (token == "\\rbrack") return 0x005D;
  if (token == "\\langle" || token == "<") return 0x27E8;
  if (token == "\\rangle" || token == ">") return 0x27E9;
  if (token == "\\lfloor") return 0x230A;
  if (token == "\\rfloor") return 0x230B;
  if (token == "\\lceil") return 0x2308;
  if (token == "\\rceil") return 0x2309;
  if (token == "\\|" || token == "\\Vert" || token == "\\lVert" || token == "\\rVert") return 0x2016;
  if (token == "\\vert" || token == "\\lvert" || token == "\\rvert") return 0x007C;
  if (token == "\\backslash") return 0x005C;
  if (token == "\\uparrow") return 0x2191;
  if (token == "\\downarrow") return 0x2193;
  if (token == "\\updownarrow") return 0x2195;
  if (token == "\\Uparrow") return 0x21D1;
  if (token == "\\Downarrow") return 0x21D3;
  if (token == "\\Updownarrow") return 0x21D5;
  return std::nullopt;
}

std::optional<float> LookupTeXSpaceEm(std::string_view command) noexcept {
  if (command == "," || command == "thinspace") return 3.0F / 18.0F;
  if (command == ":" || command == ">" || command == "medspace") return 4.0F / 18.0F;
  if (command == ";" || command == "thickspace") return 5.0F / 18.0F;
  if (command == "!") return -3.0F / 18.0F;
  if (command == " " || command == "enspace") return 0.5F;
  if (command == "quad") return 1.0F;
  if (command == "qquad") return 2.0F;
  return std::nullopt;
}

std::optional<Color> ParseTeXColor(std::string_view spec) noexcept {
  while (!spec.empty() && std::isspace(static_cast<unsigned char>(spec.front()))) {
    spec.remove_prefix(1);
  }
  while (!spec.empty() && std::isspace(static_cast<unsigned char>(spec.back()))) {
    spec.remove_suffix(1);
  }
  if (spec.empty()) {
    return std::nullopt;
  }

  if (spec.front() == '#') {
    const std::string_view hex = spec.substr(1);
    if (hex.size() == 3) {
      const int r = HexDigit(hex[0]);
      const int g = HexDigit(hex[1]);
      const int b = HexDigit(hex[2]);
      if (r < 0 || g < 0 || b < 0) return std::nullopt;
      return Color::Rgb(static_cast<std::uint8_t>(r * 17), static_cast<std::uint8_t>(g * 17),
                        static_cast<std::uint8_t>(b * 17));
    }
    if (hex.size() == 6) {
      const int r1 = HexDigit(hex[0]);
      const int r2 = HexDigit(hex[1]);
      const int g1 = HexDigit(hex[2]);
      const int g2 = HexDigit(hex[3]);
      const int b1 = HexDigit(hex[4]);
      const int b2 = HexDigit(hex[5]);
      if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) return std::nullopt;
      return Color::Rgb(static_cast<std::uint8_t>((r1 << 4) | r2), static_cast<std::uint8_t>((g1 << 4) | g2),
                        static_cast<std::uint8_t>((b1 << 4) | b2));
    }
    return std::nullopt;
  }

  std::string lower;
  lower.reserve(spec.size());
  for (char ch : spec) {
    lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }

  static const std::unordered_map<std::string_view, Color> kNamed = {
      {"black", Color::Rgb(0, 0, 0)},
      {"white", Color::Rgb(255, 255, 255)},
      {"red", Color::Rgb(207, 34, 46)},
      {"green", Color::Rgb(26, 127, 55)},
      {"blue", Color::Rgb(9, 105, 218)},
      {"cyan", Color::Rgb(0, 155, 190)},
      {"magenta", Color::Rgb(191, 57, 137)},
      {"yellow", Color::Rgb(191, 135, 0)},
      {"orange", Color::Rgb(217, 119, 6)},
      {"purple", Color::Rgb(130, 80, 223)},
      {"violet", Color::Rgb(124, 58, 237)},
      {"teal", Color::Rgb(13, 148, 136)},
      {"brown", Color::Rgb(146, 64, 14)},
      {"pink", Color::Rgb(219, 39, 119)},
      {"gray", Color::Rgb(110, 119, 129)},
      {"grey", Color::Rgb(110, 119, 129)},
      {"darkgray", Color::Rgb(64, 64, 64)},
      {"lightgray", Color::Rgb(180, 180, 180)},
  };
  const auto it = kNamed.find(lower);
  if (it == kNamed.end()) {
    return std::nullopt;
  }
  return it->second;
}

char32_t MapMathVariantCodepoint(char32_t cp, MathFontVariant variant) noexcept {
  if (variant == MathFontVariant::Default) {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
      variant = MathFontVariant::Italic;
    } else if (cp >= 0x03B1 && cp <= 0x03C9) {
      variant = MathFontVariant::Italic;
    } else if (cp == 0x03B5 || cp == 0x03D1 || cp == 0x03F0 || cp == 0x03D5 || cp == 0x03F1 || cp == 0x03D6 ||
               cp == 0x03F5) {
      variant = MathFontVariant::Italic;
    } else {
      return cp;
    }
  }

  if (variant == MathFontVariant::Normal) {
    return cp;
  }

  const bool is_upper = cp >= 'A' && cp <= 'Z';
  const bool is_lower = cp >= 'a' && cp <= 'z';
  const bool is_digit = cp >= '0' && cp <= '9';

  switch (variant) {
    case MathFontVariant::Italic:
      if (is_upper) return 0x1D434 + (cp - 'A');
      if (is_lower) {
        if (cp == 'h') return 0x210E;
        return 0x1D44E + (cp - 'a');
      }
      if (cp >= 0x0391 && cp <= 0x03A9) return 0x1D6E2 + (cp - 0x0391);
      if (cp >= 0x03B1 && cp <= 0x03C9) return 0x1D6FC + (cp - 0x03B1);
      if (cp == 0x03F5) return 0x1D716;
      if (cp == 0x03D1) return 0x1D717;
      if (cp == 0x03F0) return 0x1D718;
      if (cp == 0x03D5) return 0x1D719;
      if (cp == 0x03F1) return 0x1D71A;
      if (cp == 0x03D6) return 0x1D71B;
      return cp;

    case MathFontVariant::Bold:
      if (is_upper) return 0x1D400 + (cp - 'A');
      if (is_lower) return 0x1D41A + (cp - 'a');
      if (is_digit) return 0x1D7CE + (cp - '0');
      if (cp >= 0x0391 && cp <= 0x03A9) return 0x1D6A8 + (cp - 0x0391);
      if (cp >= 0x03B1 && cp <= 0x03C9) return 0x1D6C2 + (cp - 0x03B1);
      return cp;

    case MathFontVariant::BoldItalic:
      if (is_upper) return 0x1D468 + (cp - 'A');
      if (is_lower) return 0x1D482 + (cp - 'a');
      if (cp >= 0x0391 && cp <= 0x03A9) return 0x1D71C + (cp - 0x0391);
      if (cp >= 0x03B1 && cp <= 0x03C9) return 0x1D736 + (cp - 0x03B1);
      return cp;

    case MathFontVariant::Blackboard:
      if (is_upper) {
        switch (cp) {
          case 'C': return 0x2102;
          case 'H': return 0x210D;
          case 'N': return 0x2115;
          case 'P': return 0x2119;
          case 'Q': return 0x211A;
          case 'R': return 0x211D;
          case 'Z': return 0x2124;
          default: return 0x1D538 + (cp - 'A');
        }
      }
      if (is_lower) return 0x1D552 + (cp - 'a');
      if (is_digit) return 0x1D7D8 + (cp - '0');
      return cp;

    case MathFontVariant::Calligraphic:
      if (is_upper) {
        switch (cp) {
          case 'B': return 0x212C;
          case 'E': return 0x2130;
          case 'F': return 0x2131;
          case 'H': return 0x210B;
          case 'I': return 0x2110;
          case 'L': return 0x2112;
          case 'M': return 0x2133;
          case 'R': return 0x211B;
          default: return 0x1D49C + (cp - 'A');
        }
      }
      if (is_lower) {
        switch (cp) {
          case 'e': return 0x212F;
          case 'g': return 0x210A;
          case 'o': return 0x2134;
          default: return 0x1D4B6 + (cp - 'a');
        }
      }
      return cp;

    case MathFontVariant::Fraktur:
      if (is_upper) {
        switch (cp) {
          case 'C': return 0x212D;
          case 'H': return 0x210C;
          case 'I': return 0x2111;
          case 'R': return 0x211C;
          case 'Z': return 0x2128;
          default: return 0x1D504 + (cp - 'A');
        }
      }
      if (is_lower) return 0x1D51E + (cp - 'a');
      return cp;

    case MathFontVariant::SansSerif:
      if (is_upper) return 0x1D5A0 + (cp - 'A');
      if (is_lower) return 0x1D5BA + (cp - 'a');
      if (is_digit) return 0x1D7E2 + (cp - '0');
      return cp;

    case MathFontVariant::SansBold:
      if (is_upper) return 0x1D5D4 + (cp - 'A');
      if (is_lower) return 0x1D5EE + (cp - 'a');
      if (is_digit) return 0x1D7EC + (cp - '0');
      return cp;

    case MathFontVariant::Monospace:
      if (is_upper) return 0x1D670 + (cp - 'A');
      if (is_lower) return 0x1D68A + (cp - 'a');
      if (is_digit) return 0x1D7F6 + (cp - '0');
      return cp;

    default:
      return cp;
  }
}

MathAtomKind ClassifyCharAtom(char32_t cp) noexcept {
  switch (cp) {
    case '+':
    case '-':
    case 0x2212:
    case '*':
      return MathAtomKind::Bin;
    case '=':
    case '<':
    case '>':
    case ':':
      return MathAtomKind::Rel;
    case '(':
    case '[':
    case '{':
      return MathAtomKind::Open;
    case ')':
    case ']':
    case '}':
      return MathAtomKind::Close;
    case ',':
    case ';':
      return MathAtomKind::Punct;
    default:
      return MathAtomKind::Ord;
  }
}

bool DecodeUtf8(std::string_view input, std::size_t& offset, char32_t& out_cp) noexcept {
  if (offset >= input.size()) {
    return false;
  }
  const auto b0 = static_cast<unsigned char>(input[offset]);
  if (b0 == 0) {
    return false;
  }
  if (b0 < 0x80) {
    out_cp = b0;
    offset += 1;
    return true;
  }
  if ((b0 & 0xE0) == 0xC0) {
    if (offset + 1 >= input.size()) return false;
    const auto b1 = static_cast<unsigned char>(input[offset + 1]);
    if ((b1 & 0xC0) != 0x80) return false;
    const char32_t cp = (static_cast<char32_t>(b0 & 0x1F) << 6) | static_cast<char32_t>(b1 & 0x3F);
    if (cp < 0x80) return false;
    out_cp = cp;
    offset += 2;
    return true;
  }
  if ((b0 & 0xF0) == 0xE0) {
    if (offset + 2 >= input.size()) return false;
    const auto b1 = static_cast<unsigned char>(input[offset + 1]);
    const auto b2 = static_cast<unsigned char>(input[offset + 2]);
    if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) return false;
    const char32_t cp = (static_cast<char32_t>(b0 & 0x0F) << 12) | (static_cast<char32_t>(b1 & 0x3F) << 6) |
                        static_cast<char32_t>(b2 & 0x3F);
    if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    out_cp = cp;
    offset += 3;
    return true;
  }
  if ((b0 & 0xF8) == 0xF0) {
    if (offset + 3 >= input.size()) return false;
    const auto b1 = static_cast<unsigned char>(input[offset + 1]);
    const auto b2 = static_cast<unsigned char>(input[offset + 2]);
    const auto b3 = static_cast<unsigned char>(input[offset + 3]);
    if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) return false;
    const char32_t cp = (static_cast<char32_t>(b0 & 0x07) << 18) | (static_cast<char32_t>(b1 & 0x3F) << 12) |
                        (static_cast<char32_t>(b2 & 0x3F) << 6) | static_cast<char32_t>(b3 & 0x3F);
    if (cp < 0x10000 || cp > 0x10FFFF) return false;
    out_cp = cp;
    offset += 4;
    return true;
  }
  return false;
}

bool ValidateUtf8(std::string_view input) noexcept {
  std::size_t pos = 0;
  char32_t cp = 0;
  while (pos < input.size()) {
    if (!DecodeUtf8(input, pos, cp)) {
      return false;
    }
  }
  return true;
}

void AppendUtf8(std::string& out, char32_t cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

} // namespace huxerui::formula::detail
