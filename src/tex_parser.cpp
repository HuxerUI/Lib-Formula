#include <huxerui/formula/document.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formula_ast.h"
#include "tex_symbols.h"

namespace huxerui::formula {

namespace {

using detail::ColumnAlign;
using detail::DelimSizeLevel;
using detail::LimitsMode;
using detail::MathAtomKind;
using detail::MathFontVariant;
using detail::MathNode;
using detail::MathNodeKind;
using detail::OverUnderKind;
using detail::TeXStyleLevel;

bool IsAsciiAlpha(char ch) noexcept {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

struct InputFrame {
  std::string buffer;
  std::size_t pos = 0;
  std::size_t origin_begin = 0;
  std::size_t origin_end = 0;
  bool is_macro = false;
};

class TeXParser final {
public:
  TeXParser(std::string_view source, const FormulaParseOptions& options)
      : source_(source), options_(options) {
    InputFrame root;
    root.buffer.assign(source);
    frames_.push_back(std::move(root));
  }

  MathNode ParseRoot() {
    MathNode root;
    root.kind = MathNodeKind::Sequence;
    ParseSequence(root.children, StopCondition::EndOfInput, MathFontVariant::Default);
    return root;
  }

  std::vector<FormulaDiagnostic> TakeDiagnostics() {
    return std::move(diagnostics_);
  }

private:
  enum class StopCondition : std::uint8_t {
    EndOfInput,
    CloseBrace,
    RightCommand,
    EndEnvironment,
    MatrixCell,
  };

  bool IsAtEnd() noexcept {
    PruneFinishedFrames();
    return frames_.empty();
  }

  void PruneFinishedFrames() noexcept {
    while (!frames_.empty() && frames_.back().pos >= frames_.back().buffer.size()) {
      frames_.pop_back();
    }
  }

  char PeekChar() noexcept {
    PruneFinishedFrames();
    if (frames_.empty()) {
      return '\0';
    }
    return frames_.back().buffer[frames_.back().pos];
  }

  std::size_t CurrentSourceOffset() noexcept {
    PruneFinishedFrames();
    if (frames_.empty()) {
      return source_.size();
    }
    const auto& frame = frames_.back();
    return frame.is_macro ? frame.origin_begin : frame.pos;
  }

  void AdvanceBytes(std::size_t count) noexcept {
    if (!frames_.empty()) {
      frames_.back().pos = std::min(frames_.back().buffer.size(), frames_.back().pos + count);
    }
  }

  void SkipWhitespaceAndComments() noexcept {
    while (!IsAtEnd()) {
      const char ch = PeekChar();
      if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
        AdvanceBytes(1);
        continue;
      }
      if (ch == '%') {
        AdvanceBytes(1);
        while (!IsAtEnd() && PeekChar() != '\n') {
          AdvanceBytes(1);
        }
        continue;
      }
      break;
    }
  }

  bool CountNode(std::size_t begin_offset) {
    if (node_count_ >= options_.max_nodes) {
      if (!node_limit_reported_) {
        node_limit_reported_ = true;
        AddDiagnostic(FormulaErrorCode::NodeLimitExceeded, begin_offset, CurrentSourceOffset(),
                      "Formula AST node count exceeded FormulaParseOptions::max_nodes");
      }
      return false;
    }
    ++node_count_;
    return true;
  }

  bool EnterNesting(std::size_t begin_offset) {
    if (nesting_depth_ >= options_.max_nesting) {
      AddDiagnostic(FormulaErrorCode::NestingTooDeep, begin_offset, CurrentSourceOffset(),
                    "Formula nesting depth exceeded FormulaParseOptions::max_nesting");
      return false;
    }
    ++nesting_depth_;
    return true;
  }

  void LeaveNesting() noexcept {
    if (nesting_depth_ > 0) {
      --nesting_depth_;
    }
  }

  std::size_t AddDiagnostic(FormulaErrorCode code, std::size_t begin, std::size_t end, std::string message) {
    const std::size_t clamped_begin = std::min(begin, source_.size());
    const std::size_t clamped_end = std::clamp(end, clamped_begin, source_.size());
    diagnostics_.push_back(FormulaDiagnostic{
        .code = code,
        .range = {clamped_begin, clamped_end},
        .message = std::move(message),
    });
    return diagnostics_.size() - 1;
  }

  std::string PeekCommandName() noexcept {
    PruneFinishedFrames();
    if (frames_.empty()) {
      return {};
    }
    const auto& buf = frames_.back().buffer;
    std::size_t p = frames_.back().pos;
    if (p >= buf.size() || buf[p] != '\\') {
      return {};
    }
    ++p;
    if (p >= buf.size()) {
      return {};
    }
    if (!IsAsciiAlpha(buf[p])) {
      return std::string(1, buf[p]);
    }
    const std::size_t start = p;
    while (p < buf.size() && IsAsciiAlpha(buf[p])) {
      ++p;
    }
    return buf.substr(start, p - start);
  }

  std::string ReadCommandName() {
    AdvanceBytes(1);
    if (frames_.empty() || frames_.back().pos >= frames_.back().buffer.size()) {
      return {};
    }
    const char first = frames_.back().buffer[frames_.back().pos];
    if (!IsAsciiAlpha(first)) {
      AdvanceBytes(1);
      return std::string(1, first);
    }
    std::string name;
    while (frames_.back().pos < frames_.back().buffer.size() &&
           IsAsciiAlpha(frames_.back().buffer[frames_.back().pos])) {
      name.push_back(frames_.back().buffer[frames_.back().pos]);
      AdvanceBytes(1);
    }
    return name;
  }

  bool TryExpandUserMacro(const std::string& name, std::size_t begin_offset, std::size_t end_offset) {
    if (options_.macros.empty()) {
      return false;
    }
    const std::string with_slash = "\\" + name;
    auto it = options_.macros.find(with_slash);
    if (it == options_.macros.end()) {
      it = options_.macros.find(name);
    }
    if (it == options_.macros.end()) {
      return false;
    }
    if (macro_expansions_ >= options_.max_macro_expansions) {
      AddDiagnostic(FormulaErrorCode::MacroExpansionLimitExceeded, begin_offset, end_offset,
                    "Macro expansion count exceeded FormulaParseOptions::max_macro_expansions");
      return true;
    }
    ++macro_expansions_;
    InputFrame frame;
    frame.buffer = it->second;
    frame.origin_begin = begin_offset;
    frame.origin_end = end_offset;
    frame.is_macro = true;
    frames_.push_back(std::move(frame));
    return true;
  }

  std::string ReadRawBraceText(std::size_t begin_offset, bool& ok) {
    SkipWhitespaceAndComments();
    if (IsAtEnd()) {
      ok = false;
      AddDiagnostic(FormulaErrorCode::MissingArgument, begin_offset, CurrentSourceOffset(),
                    "Expected braced text argument");
      return {};
    }
    if (PeekChar() != '{') {
      ok = true;
      char32_t cp = 0;
      auto& frame = frames_.back();
      std::size_t pos = frame.pos;
      if (detail::DecodeUtf8(frame.buffer, pos, cp)) {
        std::string single = frame.buffer.substr(frame.pos, pos - frame.pos);
        frame.pos = pos;
        return single;
      }
      AdvanceBytes(1);
      return {};
    }

    AdvanceBytes(1);
    std::string text;
    int depth = 1;
    while (!IsAtEnd() && depth > 0) {
      const char ch = PeekChar();
      if (ch == '\\') {
        AdvanceBytes(1);
        if (!IsAtEnd()) {
          const char next = PeekChar();
          if (next == '{' || next == '}' || next == '%' || next == '#' || next == '$' || next == '&' || next == '_' ||
              next == ' ') {
            text.push_back(next);
            AdvanceBytes(1);
          } else if (next == '\\') {
            text.push_back('\\');
            AdvanceBytes(1);
          } else {
            text.push_back('\\');
          }
        }
        continue;
      }
      if (ch == '{') {
        ++depth;
        AdvanceBytes(1);
        continue;
      }
      if (ch == '}') {
        --depth;
        AdvanceBytes(1);
        continue;
      }
      text.push_back(ch);
      AdvanceBytes(1);
    }
    if (depth != 0) {
      ok = false;
      AddDiagnostic(FormulaErrorCode::UnexpectedEndOfInput, begin_offset, CurrentSourceOffset(),
                    "Unterminated braced argument");
      return text;
    }
    ok = true;
    return text;
  }

  std::optional<MathNode> ReadOptionalBracketArg(MathFontVariant variant) {
    SkipWhitespaceAndComments();
    if (IsAtEnd() || PeekChar() != '[') {
      return std::nullopt;
    }
    const std::size_t begin = CurrentSourceOffset();
    if (!EnterNesting(begin)) {
      return std::nullopt;
    }
    AdvanceBytes(1);
    MathNode seq;
    seq.kind = MathNodeKind::Sequence;
    while (!IsAtEnd() && !node_limit_reported_) {
      SkipWhitespaceAndComments();
      if (IsAtEnd()) {
        AddDiagnostic(FormulaErrorCode::UnexpectedEndOfInput, begin, CurrentSourceOffset(),
                      "Unterminated optional [...] argument");
        break;
      }
      if (PeekChar() == ']') {
        AdvanceBytes(1);
        break;
      }
      if (auto item = ParseAtomWithScripts(variant)) {
        seq.children.push_back(std::move(*item));
      }
    }
    LeaveNesting();
    return seq;
  }

  MathNode ReadRequiredArg(MathFontVariant variant, std::size_t cmd_begin) {
    SkipWhitespaceAndComments();
    if (IsAtEnd()) {
      AddDiagnostic(FormulaErrorCode::MissingArgument, cmd_begin, CurrentSourceOffset(),
                    "Missing required command argument");
      MathNode empty;
      empty.kind = MathNodeKind::Sequence;
      return empty;
    }
    if (PeekChar() == '{') {
      return ParseGroup(variant);
    }
    if (auto atom = ParseSingleAtom(variant)) {
      return std::move(*atom);
    }
    MathNode empty;
    empty.kind = MathNodeKind::Sequence;
    return empty;
  }

  MathNode ParseGroup(MathFontVariant variant) {
    const std::size_t begin = CurrentSourceOffset();
    MathNode seq;
    seq.kind = MathNodeKind::Sequence;
    if (!EnterNesting(begin)) {
      AdvanceBytes(1);
      return seq;
    }
    AdvanceBytes(1);
    const bool closed = ParseSequence(seq.children, StopCondition::CloseBrace, variant);
    if (!closed) {
      AddDiagnostic(FormulaErrorCode::UnexpectedEndOfInput, begin, CurrentSourceOffset(),
                    "Unclosed '{' group");
    }
    LeaveNesting();
    return seq;
  }

  std::optional<char32_t> ReadDelimiter(std::size_t cmd_begin) {
    SkipWhitespaceAndComments();
    if (IsAtEnd()) {
      AddDiagnostic(FormulaErrorCode::MissingArgument, cmd_begin, CurrentSourceOffset(),
                    "Expected delimiter after sizing command");
      return std::nullopt;
    }
    if (PeekChar() == '\\') {
      const std::size_t tok_begin = CurrentSourceOffset();
      const std::string name = ReadCommandName();
      const std::string full = "\\" + name;
      if (auto delim = detail::LookupTeXDelimiter(full)) {
        return delim;
      }
      AddDiagnostic(FormulaErrorCode::InvalidArgument, tok_begin, CurrentSourceOffset(),
                    "Unsupported delimiter: " + full);
      return std::nullopt;
    }
    const std::size_t tok_begin = CurrentSourceOffset();
    const char ch = PeekChar();
    AdvanceBytes(1);
    const std::string single(1, ch);
    if (auto delim = detail::LookupTeXDelimiter(single)) {
      return delim;
    }
    AddDiagnostic(FormulaErrorCode::InvalidArgument, tok_begin, CurrentSourceOffset(),
                  "Unsupported delimiter: " + single);
    return std::nullopt;
  }

  bool ParseSequence(std::vector<MathNode>& out, StopCondition stop, MathFontVariant variant) {
    MathFontVariant active_variant = variant;
    while (!IsAtEnd() && !node_limit_reported_) {
      SkipWhitespaceAndComments();
      if (IsAtEnd()) {
        return stop == StopCondition::EndOfInput;
      }
      const char ch = PeekChar();
      if (ch == '}') {
        if (stop == StopCondition::CloseBrace) {
          AdvanceBytes(1);
          return true;
        }
        const std::size_t err_begin = CurrentSourceOffset();
        AdvanceBytes(1);
        const std::size_t diag_idx = AddDiagnostic(FormulaErrorCode::UnmatchedDelimiter, err_begin,
                                                   CurrentSourceOffset(), "Unexpected closing '}'");
        if (CountNode(err_begin)) {
          MathNode err;
          err.kind = MathNodeKind::ErrorToken;
          err.text = "}";
          err.diagnostic_index = diag_idx;
          out.push_back(std::move(err));
        }
        continue;
      }
      if (stop == StopCondition::MatrixCell && ch == '&') {
        return true;
      }
      if (ch == '\\') {
        const std::size_t cmd_begin = CurrentSourceOffset();
        const std::string cmd = PeekCommandName();

        if (cmd == "right") {
          ReadCommandName();
          if (stop == StopCondition::RightCommand) {
            return true;
          }
          AddDiagnostic(FormulaErrorCode::UnmatchedDelimiter, cmd_begin, CurrentSourceOffset(),
                        "\\right without matching \\left");
          continue;
        }
        if (cmd == "end") {
          if (stop == StopCondition::EndEnvironment || stop == StopCondition::MatrixCell) {
            return true;
          }
          ReadCommandName();
          bool ok = false;
          const std::string env_name = ReadRawBraceText(cmd_begin, ok);
          AddDiagnostic(FormulaErrorCode::UnmatchedEnvironment, cmd_begin, CurrentSourceOffset(),
                        "\\end{" + env_name + "} without matching \\begin");
          continue;
        }
        if (cmd == "\\" || cmd == "cr") {
          if (stop == StopCondition::MatrixCell) {
            return true;
          }
          ReadCommandName();
          continue;
        }
        if (cmd == "over" || cmd == "atop" || cmd == "choose") {
          ReadCommandName();
          if (!CountNode(cmd_begin)) {
            continue;
          }
          MathNode numer;
          numer.kind = MathNodeKind::Sequence;
          numer.children = std::move(out);
          out.clear();

          MathNode denom;
          denom.kind = MathNodeKind::Sequence;
          const bool ended = ParseSequence(denom.children, stop, active_variant);

          MathNode frac;
          frac.kind = MathNodeKind::Fraction;
          frac.has_rule = (cmd == "over");
          if (cmd == "choose") {
            frac.left_delim = 0x0028;
            frac.right_delim = 0x0029;
          }
          frac.children.push_back(std::move(numer));
          frac.children.push_back(std::move(denom));
          out.push_back(std::move(frac));
          return ended;
        }

        if (cmd == "rm" || cmd == "bf" || cmd == "it" || cmd == "sf" || cmd == "tt") {
          ReadCommandName();
          if (cmd == "rm") active_variant = MathFontVariant::Normal;
          else if (cmd == "bf") active_variant = MathFontVariant::Bold;
          else if (cmd == "it") active_variant = MathFontVariant::Italic;
          else if (cmd == "sf") active_variant = MathFontVariant::SansSerif;
          else active_variant = MathFontVariant::Monospace;
          continue;
        }
      }

      if (auto item = ParseAtomWithScripts(active_variant)) {
        out.push_back(std::move(*item));
      }
    }
    return stop == StopCondition::EndOfInput;
  }

  std::optional<MathNode> ParseAtomWithScripts(MathFontVariant variant) {
    SkipWhitespaceAndComments();
    if (IsAtEnd()) {
      return std::nullopt;
    }

    const std::size_t begin = CurrentSourceOffset();
    std::optional<MathNode> base;
    if (PeekChar() == '^' || PeekChar() == '_') {
      MathNode empty_base;
      empty_base.kind = MathNodeKind::Sequence;
      base = std::move(empty_base);
    } else {
      base = ParseSingleAtom(variant);
    }
    if (!base) {
      return std::nullopt;
    }

    std::optional<MathNode> sup;
    std::optional<MathNode> sub;
    LimitsMode limits_mode = base->limits_mode;

    while (!IsAtEnd() && !node_limit_reported_) {
      SkipWhitespaceAndComments();
      if (IsAtEnd()) {
        break;
      }
      const char ch = PeekChar();
      if (ch == '\'') {
        std::size_t prime_count = 0;
        while (!IsAtEnd() && PeekChar() == '\'') {
          AdvanceBytes(1);
          ++prime_count;
        }
        MathNode primes;
        primes.kind = MathNodeKind::Sequence;
        for (std::size_t i = 0; i < prime_count; ++i) {
          MathNode p;
          p.kind = MathNodeKind::Symbol;
          p.codepoint = 0x2032;
          p.atom_kind = MathAtomKind::Ord;
          primes.children.push_back(std::move(p));
        }
        if (sup) {
          MathNode combined;
          combined.kind = MathNodeKind::Sequence;
          combined.children.push_back(std::move(*sup));
          combined.children.push_back(std::move(primes));
          sup = std::move(combined);
        } else {
          sup = std::move(primes);
        }
        continue;
      }
      if (ch == '^') {
        const std::size_t op_begin = CurrentSourceOffset();
        AdvanceBytes(1);
        MathNode arg = ReadRequiredArg(variant, op_begin);
        if (sup) {
          AddDiagnostic(FormulaErrorCode::UnexpectedToken, op_begin, CurrentSourceOffset(),
                        "Double superscript");
        }
        sup = std::move(arg);
        continue;
      }
      if (ch == '_') {
        const std::size_t op_begin = CurrentSourceOffset();
        AdvanceBytes(1);
        MathNode arg = ReadRequiredArg(variant, op_begin);
        if (sub) {
          AddDiagnostic(FormulaErrorCode::UnexpectedToken, op_begin, CurrentSourceOffset(),
                        "Double subscript");
        }
        sub = std::move(arg);
        continue;
      }
      if (ch == '\\') {
        const std::string cmd = PeekCommandName();
        if (cmd == "limits") {
          ReadCommandName();
          limits_mode = LimitsMode::Limits;
          continue;
        }
        if (cmd == "nolimits") {
          ReadCommandName();
          limits_mode = LimitsMode::NoLimits;
          continue;
        }
      }
      break;
    }

    if (!sup && !sub) {
      base->limits_mode = limits_mode;
      return base;
    }

    if (!CountNode(begin)) {
      return base;
    }

    MathNode script;
    script.kind = MathNodeKind::Script;
    script.atom_kind = base->atom_kind;
    script.is_large_op = base->is_large_op;
    script.movable_limits = base->movable_limits;
    script.limits_mode = limits_mode;
    script.children.reserve(3);
    script.children.push_back(std::move(*base));
    if (sup) {
      script.children.push_back(std::move(*sup));
    } else {
      MathNode absent;
      absent.kind = MathNodeKind::Sequence;
      script.children.push_back(std::move(absent));
    }
    if (sub) {
      script.children.push_back(std::move(*sub));
    } else {
      MathNode absent;
      absent.kind = MathNodeKind::Sequence;
      script.children.push_back(std::move(absent));
    }
    script.has_rule = sup.has_value();
    script.accent_stretchy = sub.has_value();
    return script;
  }

  std::optional<MathNode> ParseSingleAtom(MathFontVariant variant) {
    SkipWhitespaceAndComments();
    if (IsAtEnd()) {
      return std::nullopt;
    }
    const std::size_t begin = CurrentSourceOffset();
    const char ch = PeekChar();

    if (ch == '{') {
      return ParseGroup(variant);
    }

    if (ch == '\\') {
      return ParseCommand(variant);
    }

    if (ch == '~') {
      AdvanceBytes(1);
      if (!CountNode(begin)) return std::nullopt;
      MathNode sp;
      sp.kind = MathNodeKind::Space;
      sp.space_em = 0.333F;
      return sp;
    }

    if (ch == '&') {
      AdvanceBytes(1);
      AddDiagnostic(FormulaErrorCode::UnexpectedToken, begin, CurrentSourceOffset(),
                    "Alignment tab '&' outside matrix or alignment environment");
      return std::nullopt;
    }

    auto& frame = frames_.back();
    std::size_t next_pos = frame.pos;
    char32_t cp = 0;
    if (!detail::DecodeUtf8(frame.buffer, next_pos, cp)) {
      AdvanceBytes(1);
      AddDiagnostic(FormulaErrorCode::InvalidUtf8, begin, CurrentSourceOffset(),
                    "Invalid UTF-8 byte sequence");
      return std::nullopt;
    }
    frame.pos = next_pos;

    if (!CountNode(begin)) {
      return std::nullopt;
    }

    if (cp == '-') {
      cp = 0x2212;
    } else if (cp == '*') {
      cp = 0x2217;
    }

    MathNode sym;
    sym.kind = MathNodeKind::Symbol;
    sym.codepoint = cp;
    sym.atom_kind = detail::ClassifyCharAtom(cp);
    sym.font_variant = variant;
    return sym;
  }

  std::optional<MathNode> ParseCommand(MathFontVariant variant) {
    const std::size_t begin = CurrentSourceOffset();
    const std::string cmd = ReadCommandName();
    const std::size_t end = CurrentSourceOffset();

    if (cmd.empty()) {
      AddDiagnostic(FormulaErrorCode::UnexpectedEndOfInput, begin, end, "Trailing backslash");
      return std::nullopt;
    }

    if (TryExpandUserMacro(cmd, begin, end)) {
      return ParseSingleAtom(variant);
    }

    if (cmd == "frac" || cmd == "dfrac" || cmd == "tfrac" || cmd == "cfrac" || cmd == "binom" || cmd == "dbinom" ||
        cmd == "tbinom") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode numer = ReadRequiredArg(variant, begin);
      MathNode denom = ReadRequiredArg(variant, begin);
      LeaveNesting();

      MathNode frac;
      frac.kind = MathNodeKind::Fraction;
      frac.has_rule = (cmd == "frac" || cmd == "dfrac" || cmd == "tfrac" || cmd == "cfrac");
      if (cmd == "binom" || cmd == "dbinom" || cmd == "tbinom") {
        frac.left_delim = 0x0028;
        frac.right_delim = 0x0029;
      }
      if (cmd == "dfrac" || cmd == "cfrac" || cmd == "dbinom") {
        frac.style_override = TeXStyleLevel::Display;
      } else if (cmd == "tfrac" || cmd == "tbinom") {
        frac.style_override = TeXStyleLevel::Text;
      }
      frac.children.push_back(std::move(numer));
      frac.children.push_back(std::move(denom));
      return frac;
    }

    if (cmd == "sqrt") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      auto degree = ReadOptionalBracketArg(variant);
      MathNode radicand = ReadRequiredArg(variant, begin);
      LeaveNesting();

      MathNode rad;
      rad.kind = MathNodeKind::Radical;
      rad.children.push_back(std::move(radicand));
      if (degree) {
        rad.children.push_back(std::move(*degree));
      }
      return rad;
    }

    if (cmd == "left") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      const auto left_delim = ReadDelimiter(begin);
      MathNode body;
      body.kind = MathNodeKind::Sequence;
      const bool matched = ParseSequence(body.children, StopCondition::RightCommand, variant);
      char32_t right_delim = 0;
      if (matched) {
        if (auto right = ReadDelimiter(begin)) {
          right_delim = *right;
        }
      } else {
        AddDiagnostic(FormulaErrorCode::UnmatchedDelimiter, begin, CurrentSourceOffset(),
                      "Missing matching \\right delimiter");
      }
      LeaveNesting();

      MathNode delim;
      delim.kind = MathNodeKind::Delimited;
      delim.atom_kind = MathAtomKind::Inner;
      delim.left_delim = left_delim.value_or(0);
      delim.right_delim = right_delim;
      delim.delim_size = DelimSizeLevel::Auto;
      delim.children.push_back(std::move(body));
      return delim;
    }

    if (cmd == "big" || cmd == "bigl" || cmd == "bigr" || cmd == "bigm" || cmd == "Big" || cmd == "Bigl" ||
        cmd == "Bigr" || cmd == "Bigm" || cmd == "bigg" || cmd == "biggl" || cmd == "biggr" || cmd == "biggm" ||
        cmd == "Bigg" || cmd == "Biggl" || cmd == "Biggr" || cmd == "Biggm") {
      if (!CountNode(begin)) return std::nullopt;
      const auto d = ReadDelimiter(begin);
      MathNode node;
      node.kind = MathNodeKind::Delimited;
      node.left_delim = d.value_or(0);
      node.right_delim = 0;
      if (cmd.starts_with("Bigg")) {
        node.delim_size = DelimSizeLevel::Big4;
      } else if (cmd.starts_with("bigg")) {
        node.delim_size = DelimSizeLevel::Big3;
      } else if (cmd.starts_with("Big")) {
        node.delim_size = DelimSizeLevel::Big2;
      } else {
        node.delim_size = DelimSizeLevel::Big1;
      }
      if (cmd.ends_with('l')) {
        node.atom_kind = MathAtomKind::Open;
      } else if (cmd.ends_with('r')) {
        node.atom_kind = MathAtomKind::Close;
      } else if (cmd.ends_with('m')) {
        node.atom_kind = MathAtomKind::Rel;
      } else {
        node.atom_kind = MathAtomKind::Ord;
      }
      return node;
    }

    if (cmd == "middle") {
      if (!CountNode(begin)) return std::nullopt;
      const auto d = ReadDelimiter(begin);
      MathNode sym;
      sym.kind = MathNodeKind::Symbol;
      sym.codepoint = d.value_or(0x007C);
      sym.atom_kind = MathAtomKind::Rel;
      return sym;
    }

    if (cmd == "begin") {
      return ParseEnvironment(begin, variant);
    }

    if (cmd == "text" || cmd == "textrm" || cmd == "textbf" || cmd == "textit" || cmd == "texttt" || cmd == "mbox" ||
        cmd == "hbox" || cmd == "operatorname") {
      if (!CountNode(begin)) return std::nullopt;
      bool movable = false;
      if (cmd == "operatorname") {
        SkipWhitespaceAndComments();
        if (!IsAtEnd() && PeekChar() == '*') {
          AdvanceBytes(1);
          movable = true;
        }
      }
      bool ok = false;
      std::string text = ReadRawBraceText(begin, ok);
      MathNode run;
      run.kind = MathNodeKind::TextRun;
      run.text = std::move(text);
      run.atom_kind = (cmd == "operatorname") ? MathAtomKind::Op : MathAtomKind::Ord;
      run.movable_limits = movable;
      run.text_bold = (cmd == "textbf");
      run.text_italic = (cmd == "textit");
      run.text_monospace = (cmd == "texttt");
      return run;
    }

    if (cmd == "mathrm" || cmd == "mathbf" || cmd == "mathit" || cmd == "mathbb" || cmd == "mathcal" ||
        cmd == "mathfrak" || cmd == "mathsf" || cmd == "mathtt" || cmd == "boldsymbol" || cmd == "bm" ||
        cmd == "symbf" || cmd == "textnormal") {
      if (!EnterNesting(begin)) return std::nullopt;
      MathFontVariant next_variant = MathFontVariant::Normal;
      if (cmd == "mathbf" || cmd == "symbf") next_variant = MathFontVariant::Bold;
      else if (cmd == "mathit") next_variant = MathFontVariant::Italic;
      else if (cmd == "mathbb") next_variant = MathFontVariant::Blackboard;
      else if (cmd == "mathcal") next_variant = MathFontVariant::Calligraphic;
      else if (cmd == "mathfrak") next_variant = MathFontVariant::Fraktur;
      else if (cmd == "mathsf") next_variant = MathFontVariant::SansSerif;
      else if (cmd == "mathtt") next_variant = MathFontVariant::Monospace;
      else if (cmd == "boldsymbol" || cmd == "bm") next_variant = MathFontVariant::BoldItalic;
      MathNode arg = ReadRequiredArg(next_variant, begin);
      LeaveNesting();
      return arg;
    }

    if (cmd == "overline" || cmd == "underline" || cmd == "overbrace" || cmd == "underbrace" ||
        cmd == "overrightarrow" || cmd == "overleftarrow" || cmd == "overleftrightarrow") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode body = ReadRequiredArg(variant, begin);
      LeaveNesting();
      MathNode node;
      node.kind = MathNodeKind::OverUnder;
      if (cmd == "overline") node.over_under_kind = OverUnderKind::Overline;
      else if (cmd == "underline") node.over_under_kind = OverUnderKind::Underline;
      else if (cmd == "overbrace") node.over_under_kind = OverUnderKind::Overbrace;
      else if (cmd == "underbrace") node.over_under_kind = OverUnderKind::Underbrace;
      else if (cmd == "overrightarrow") node.over_under_kind = OverUnderKind::OverArrowRight;
      else if (cmd == "overleftarrow") node.over_under_kind = OverUnderKind::OverArrowLeft;
      else node.over_under_kind = OverUnderKind::OverArrowBoth;
      node.children.push_back(std::move(body));
      return node;
    }

    if (cmd == "overset" || cmd == "underset" || cmd == "stackrel") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode annotation = ReadRequiredArg(variant, begin);
      MathNode base = ReadRequiredArg(variant, begin);
      LeaveNesting();
      MathNode node;
      node.kind = MathNodeKind::OverUnder;
      node.over_under_kind = (cmd == "underset") ? OverUnderKind::Underset : OverUnderKind::Overset;
      node.atom_kind = base.atom_kind;
      node.children.push_back(std::move(base));
      node.children.push_back(std::move(annotation));
      return node;
    }

    if (cmd == "xrightarrow" || cmd == "xleftarrow") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      auto below = ReadOptionalBracketArg(variant);
      MathNode above = ReadRequiredArg(variant, begin);
      LeaveNesting();

      MathNode arrow;
      arrow.kind = MathNodeKind::OverUnder;
      arrow.atom_kind = MathAtomKind::Rel;
      arrow.over_under_kind =
          (cmd == "xrightarrow") ? OverUnderKind::OverArrowRight : OverUnderKind::OverArrowLeft;
      arrow.children.push_back(std::move(above));
      if (below) {
        arrow.children.push_back(std::move(*below));
      }
      return arrow;
    }

    if (auto accent = detail::LookupTeXAccent(cmd)) {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode body = ReadRequiredArg(variant, begin);
      LeaveNesting();
      MathNode node;
      node.kind = MathNodeKind::Accent;
      node.codepoint = accent->codepoint;
      node.accent_stretchy = accent->stretchy;
      node.accent_below = accent->below;
      node.children.push_back(std::move(body));
      return node;
    }

    if (cmd == "displaystyle" || cmd == "textstyle" || cmd == "scriptstyle" || cmd == "scriptscriptstyle") {
      if (!CountNode(begin)) return std::nullopt;
      MathNode node;
      node.kind = MathNodeKind::StyleChange;
      if (cmd == "displaystyle") node.style_override = TeXStyleLevel::Display;
      else if (cmd == "textstyle") node.style_override = TeXStyleLevel::Text;
      else if (cmd == "scriptstyle") node.style_override = TeXStyleLevel::Script;
      else node.style_override = TeXStyleLevel::ScriptScript;
      return node;
    }

    if (cmd == "color" || cmd == "textcolor") {
      if (!CountNode(begin)) return std::nullopt;
      bool ok = false;
      const std::string spec = ReadRawBraceText(begin, ok);
      const auto parsed = detail::ParseTeXColor(spec);
      if (!parsed) {
        AddDiagnostic(FormulaErrorCode::InvalidArgument, begin, CurrentSourceOffset(),
                      "Invalid color specification: " + spec);
      }
      if (cmd == "textcolor") {
        if (!EnterNesting(begin)) return std::nullopt;
        MathNode body = ReadRequiredArg(variant, begin);
        LeaveNesting();
        if (!options_.allow_color || !parsed) {
          return body;
        }
        MathNode group;
        group.kind = MathNodeKind::ColorGroup;
        group.color = *parsed;
        group.children.push_back(std::move(body));
        return group;
      }
      if (!options_.allow_color || !parsed) {
        return std::nullopt;
      }
      MathNode rest;
      rest.kind = MathNodeKind::Sequence;
      if (!EnterNesting(begin)) return std::nullopt;
      ParseSequence(rest.children, StopCondition::CloseBrace, variant);
      LeaveNesting();
      MathNode group;
      group.kind = MathNodeKind::ColorGroup;
      group.color = *parsed;
      group.children.push_back(std::move(rest));
      return group;
    }

    if (cmd == "boxed") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode body = ReadRequiredArg(variant, begin);
      LeaveNesting();
      MathNode node;
      node.kind = MathNodeKind::Boxed;
      node.children.push_back(std::move(body));
      return node;
    }

    if (cmd == "phantom" || cmd == "hphantom" || cmd == "vphantom") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode body = ReadRequiredArg(variant, begin);
      LeaveNesting();
      MathNode node;
      node.kind = MathNodeKind::Phantom;
      node.phantom_horizontal = (cmd != "vphantom");
      node.phantom_vertical = (cmd != "hphantom");
      node.children.push_back(std::move(body));
      return node;
    }

    if (cmd == "kern" || cmd == "hspace" || cmd == "mkern") {
      if (!CountNode(begin)) return std::nullopt;
      bool ok = false;
      const std::string dim = ReadRawBraceText(begin, ok);
      float em = ParseDimensionEm(dim);
      MathNode sp;
      sp.kind = MathNodeKind::Space;
      sp.space_em = em;
      return sp;
    }

    if (auto space_em = detail::LookupTeXSpaceEm(cmd)) {
      if (!CountNode(begin)) return std::nullopt;
      MathNode sp;
      sp.kind = MathNodeKind::Space;
      sp.space_em = *space_em;
      return sp;
    }

    if (cmd == "not") {
      if (!CountNode(begin)) return std::nullopt;
      auto next = ParseSingleAtom(variant);
      if (next && next->kind == MathNodeKind::Symbol) {
        if (next->codepoint == '=') {
          next->codepoint = 0x2260;
          return next;
        }
        if (next->codepoint == 0x2208) {
          next->codepoint = 0x2209;
          return next;
        }
        if (next->codepoint == 0x2261) {
          next->codepoint = 0x2262;
          return next;
        }
        if (next->codepoint == 0x2282) {
          next->codepoint = 0x2284;
          return next;
        }
      }
      return next;
    }

    if (cmd == "mathord" || cmd == "mathop" || cmd == "mathbin" || cmd == "mathrel" || cmd == "mathopen" ||
        cmd == "mathclose" || cmd == "mathpunct" || cmd == "mathinner") {
      if (!EnterNesting(begin)) return std::nullopt;
      MathNode arg = ReadRequiredArg(variant, begin);
      LeaveNesting();
      if (cmd == "mathord") arg.atom_kind = MathAtomKind::Ord;
      else if (cmd == "mathop") arg.atom_kind = MathAtomKind::Op;
      else if (cmd == "mathbin") arg.atom_kind = MathAtomKind::Bin;
      else if (cmd == "mathrel") arg.atom_kind = MathAtomKind::Rel;
      else if (cmd == "mathopen") arg.atom_kind = MathAtomKind::Open;
      else if (cmd == "mathclose") arg.atom_kind = MathAtomKind::Close;
      else if (cmd == "mathpunct") arg.atom_kind = MathAtomKind::Punct;
      else arg.atom_kind = MathAtomKind::Inner;
      return arg;
    }

    if (cmd == "pmod") {
      if (!CountNode(begin) || !EnterNesting(begin)) return std::nullopt;
      MathNode arg = ReadRequiredArg(variant, begin);
      LeaveNesting();
      MathNode seq;
      seq.kind = MathNodeKind::Sequence;
      MathNode sp;
      sp.kind = MathNodeKind::Space;
      sp.space_em = 0.5F;
      seq.children.push_back(sp);

      MathNode open;
      open.kind = MathNodeKind::Symbol;
      open.codepoint = '(';
      open.atom_kind = MathAtomKind::Open;
      seq.children.push_back(open);

      MathNode op;
      op.kind = MathNodeKind::TextRun;
      op.text = "mod ";
      op.atom_kind = MathAtomKind::Op;
      seq.children.push_back(std::move(op));
      seq.children.push_back(std::move(arg));

      MathNode close;
      close.kind = MathNodeKind::Symbol;
      close.codepoint = ')';
      close.atom_kind = MathAtomKind::Close;
      seq.children.push_back(close);
      return seq;
    }

    if (auto op = detail::LookupTeXOperator(cmd)) {
      if (!CountNode(begin)) return std::nullopt;
      MathNode run;
      run.kind = MathNodeKind::TextRun;
      run.text = std::string(op->display);
      run.atom_kind = MathAtomKind::Op;
      run.movable_limits = op->movable_limits;
      return run;
    }

    if (auto sym = detail::LookupTeXSymbol(cmd)) {
      if (!CountNode(begin)) return std::nullopt;
      MathNode node;
      node.kind = MathNodeKind::Symbol;
      node.codepoint = sym->codepoint;
      node.atom_kind = sym->atom;
      node.is_large_op = sym->is_large_op;
      node.movable_limits = sym->movable_limits;
      node.font_variant = variant;
      return node;
    }

    if (cmd == "tag" || cmd == "label" || cmd == "nonumber" || cmd == "notag") {
      if (cmd == "tag" || cmd == "label") {
        bool ok = false;
        ReadRawBraceText(begin, ok);
      }
      return std::nullopt;
    }

    const std::size_t diag_idx = AddDiagnostic(FormulaErrorCode::UnknownCommand, begin, end,
                                               "Unknown TeX command: \\" + cmd);
    if (!CountNode(begin)) return std::nullopt;
    MathNode err;
    err.kind = MathNodeKind::ErrorToken;
    err.text = "\\" + cmd;
    err.diagnostic_index = diag_idx;
    return err;
  }

  std::optional<MathNode> ParseEnvironment(std::size_t begin, MathFontVariant variant) {
    bool name_ok = false;
    const std::string env = ReadRawBraceText(begin, name_ok);
    if (!name_ok || env.empty()) {
      return std::nullopt;
    }
    if (!CountNode(begin) || !EnterNesting(begin)) {
      return std::nullopt;
    }

    MathNode mat;
    mat.kind = MathNodeKind::Matrix;
    mat.atom_kind = MathAtomKind::Inner;

    bool known = true;
    if (env == "matrix") {
      mat.left_delim = 0;
      mat.right_delim = 0;
    } else if (env == "pmatrix") {
      mat.left_delim = 0x0028;
      mat.right_delim = 0x0029;
    } else if (env == "bmatrix") {
      mat.left_delim = 0x005B;
      mat.right_delim = 0x005D;
    } else if (env == "Bmatrix") {
      mat.left_delim = 0x007B;
      mat.right_delim = 0x007D;
    } else if (env == "vmatrix") {
      mat.left_delim = 0x007C;
      mat.right_delim = 0x007C;
    } else if (env == "Vmatrix") {
      mat.left_delim = 0x2016;
      mat.right_delim = 0x2016;
    } else if (env == "smallmatrix") {
      mat.matrix_compact = true;
    } else if (env == "cases" || env == "dcases") {
      mat.left_delim = 0x007B;
      mat.right_delim = 0;
      mat.column_aligns = {ColumnAlign::Left, ColumnAlign::Left};
    } else if (env == "rcases") {
      mat.left_delim = 0;
      mat.right_delim = 0x007D;
      mat.column_aligns = {ColumnAlign::Left, ColumnAlign::Left};
    } else if (env == "aligned" || env == "align" || env == "align*" || env == "split") {
      mat.column_aligns = {ColumnAlign::Right, ColumnAlign::Left, ColumnAlign::Right, ColumnAlign::Left};
    } else if (env == "gathered" || env == "gather" || env == "gather*" || env == "equation" || env == "equation*") {
      mat.column_aligns = {ColumnAlign::Center};
    } else if (env == "array") {
      bool spec_ok = false;
      const std::string colspec = ReadRawBraceText(begin, spec_ok);
      for (char ch : colspec) {
        if (ch == 'l') mat.column_aligns.push_back(ColumnAlign::Left);
        else if (ch == 'c') mat.column_aligns.push_back(ColumnAlign::Center);
        else if (ch == 'r') mat.column_aligns.push_back(ColumnAlign::Right);
      }
      if (mat.column_aligns.empty()) {
        mat.column_aligns.push_back(ColumnAlign::Center);
      }
    } else {
      known = false;
      AddDiagnostic(FormulaErrorCode::UnmatchedEnvironment, begin, CurrentSourceOffset(),
                    "Unsupported environment: " + env);
    }

    std::vector<MathNode> current_row;
    bool closed_properly = false;
    while (!IsAtEnd() && !node_limit_reported_) {
      MathNode cell;
      cell.kind = MathNodeKind::Sequence;
      ParseSequence(cell.children, StopCondition::MatrixCell, variant);
      current_row.push_back(std::move(cell));

      SkipWhitespaceAndComments();
      if (IsAtEnd()) {
        break;
      }
      if (PeekChar() == '&') {
        AdvanceBytes(1);
        continue;
      }
      if (PeekChar() == '\\') {
        const std::size_t cmd_begin = CurrentSourceOffset();
        const std::string cmd = ReadCommandName();
        if (cmd == "\\" || cmd == "cr") {
          ReadOptionalBracketArg(variant);
          mat.matrix_rows.push_back(std::move(current_row));
          current_row.clear();
          continue;
        }
        if (cmd == "end") {
          bool end_ok = false;
          const std::string end_env = ReadRawBraceText(cmd_begin, end_ok);
          if (end_env != env) {
            AddDiagnostic(FormulaErrorCode::UnmatchedEnvironment, cmd_begin, CurrentSourceOffset(),
                          "Mismatched \\end{" + end_env + "} for \\begin{" + env + "}");
          }
          closed_properly = true;
          break;
        }
      }
    }

    if (!current_row.empty()) {
      const bool non_empty_cell = std::any_of(current_row.begin(), current_row.end(), [](const MathNode& c) {
        return !c.children.empty();
      });
      if (non_empty_cell || mat.matrix_rows.empty()) {
        mat.matrix_rows.push_back(std::move(current_row));
      }
    }

    if (!closed_properly) {
      AddDiagnostic(FormulaErrorCode::UnexpectedEndOfInput, begin, CurrentSourceOffset(),
                    "Missing \\end{" + env + "}");
    }

    LeaveNesting();
    if (!known && mat.matrix_rows.empty()) {
      return std::nullopt;
    }
    return mat;
  }

  static float ParseDimensionEm(std::string_view dim) noexcept {
    while (!dim.empty() && std::isspace(static_cast<unsigned char>(dim.front()))) {
      dim.remove_prefix(1);
    }
    while (!dim.empty() && std::isspace(static_cast<unsigned char>(dim.back()))) {
      dim.remove_suffix(1);
    }
    if (dim.empty()) return 0.0F;
    double value = 0.0;
    std::size_t idx = 0;
    bool neg = false;
    if (dim[idx] == '-' || dim[idx] == '+') {
      neg = (dim[idx] == '-');
      ++idx;
    }
    bool has_digit = false;
    while (idx < dim.size() && std::isdigit(static_cast<unsigned char>(dim[idx]))) {
      value = value * 10.0 + (dim[idx] - '0');
      ++idx;
      has_digit = true;
    }
    if (idx < dim.size() && dim[idx] == '.') {
      ++idx;
      double frac = 0.1;
      while (idx < dim.size() && std::isdigit(static_cast<unsigned char>(dim[idx]))) {
        value += (dim[idx] - '0') * frac;
        frac *= 0.1;
        ++idx;
        has_digit = true;
      }
    }
    if (!has_digit) return 0.0F;
    if (neg) value = -value;
    const std::string_view unit = dim.substr(idx);
    if (unit == "em") return static_cast<float>(std::clamp(value, -10.0, 20.0));
    if (unit == "mu") return static_cast<float>(std::clamp(value / 18.0, -10.0, 20.0));
    if (unit == "pt") return static_cast<float>(std::clamp(value / 10.0, -10.0, 20.0));
    if (unit == "px") return static_cast<float>(std::clamp(value / 16.0, -10.0, 20.0));
    if (unit == "ex") return static_cast<float>(std::clamp(value * 0.45, -10.0, 20.0));
    return static_cast<float>(std::clamp(value, -10.0, 20.0));
  }

  std::string_view source_;
  const FormulaParseOptions& options_;
  std::vector<InputFrame> frames_;
  std::vector<FormulaDiagnostic> diagnostics_;
  std::size_t nesting_depth_ = 0;
  std::size_t node_count_ = 0;
  std::size_t macro_expansions_ = 0;
  bool node_limit_reported_ = false;
};

void ValidateParseOptions(const FormulaParseOptions& options) {
  if (options.syntax != FormulaSyntax::TeX) {
    throw std::invalid_argument("Unsupported FormulaSyntax value");
  }
  if (options.max_input_bytes == 0 || options.max_nesting == 0 || options.max_nodes == 0 ||
      options.max_macro_expansions == 0) {
    throw std::invalid_argument("FormulaParseOptions limits must be strictly positive");
  }
}

void AppendPlainText(const MathNode& node, std::string& out) {
  switch (node.kind) {
    case MathNodeKind::Sequence:
    case MathNodeKind::ColorGroup:
    case MathNodeKind::Boxed:
      for (const auto& child : node.children) {
        AppendPlainText(child, out);
      }
      break;
    case MathNodeKind::Symbol:
      if (node.codepoint != 0) {
        if (node.atom_kind == MathAtomKind::Bin || node.atom_kind == MathAtomKind::Rel) {
          if (!out.empty() && out.back() != ' ') out.push_back(' ');
          detail::AppendUtf8(out, node.codepoint);
          out.push_back(' ');
        } else {
          detail::AppendUtf8(out, node.codepoint);
        }
      }
      break;
    case MathNodeKind::TextRun:
      out += node.text;
      if (node.atom_kind == MathAtomKind::Op && !out.empty() && out.back() != ' ') {
        out.push_back(' ');
      }
      break;
    case MathNodeKind::Script:
      if (!node.children.empty()) {
        AppendPlainText(node.children[0], out);
      }
      if (node.accent_stretchy && node.children.size() >= 3) {
        out += "_(";
        AppendPlainText(node.children[2], out);
        out += ")";
      }
      if (node.has_rule && node.children.size() >= 2) {
        out += "^(";
        AppendPlainText(node.children[1], out);
        out += ")";
      }
      break;
    case MathNodeKind::Fraction:
      if (node.children.size() >= 2) {
        if (node.left_delim != 0) detail::AppendUtf8(out, node.left_delim);
        out += "(";
        AppendPlainText(node.children[0], out);
        out += node.has_rule ? ")/(" : " choose ";
        AppendPlainText(node.children[1], out);
        out += ")";
        if (node.right_delim != 0) detail::AppendUtf8(out, node.right_delim);
      }
      break;
    case MathNodeKind::Radical:
      if (node.children.size() >= 2) {
        out += "root[";
        AppendPlainText(node.children[1], out);
        out += "](";
        AppendPlainText(node.children[0], out);
        out += ")";
      } else if (!node.children.empty()) {
        out += "sqrt(";
        AppendPlainText(node.children[0], out);
        out += ")";
      }
      break;
    case MathNodeKind::Delimited:
      if (node.left_delim != 0) detail::AppendUtf8(out, node.left_delim);
      for (const auto& child : node.children) {
        AppendPlainText(child, out);
      }
      if (node.right_delim != 0) detail::AppendUtf8(out, node.right_delim);
      break;
    case MathNodeKind::Accent:
    case MathNodeKind::OverUnder:
      if (!node.children.empty()) {
        AppendPlainText(node.children[0], out);
      }
      if (node.children.size() >= 2) {
        out += " ";
        AppendPlainText(node.children[1], out);
      }
      break;
    case MathNodeKind::Matrix:
      if (node.left_delim != 0) detail::AppendUtf8(out, node.left_delim);
      for (std::size_t r = 0; r < node.matrix_rows.size(); ++r) {
        if (r > 0) out += "; ";
        for (std::size_t c = 0; c < node.matrix_rows[r].size(); ++c) {
          if (c > 0) out += ", ";
          AppendPlainText(node.matrix_rows[r][c], out);
        }
      }
      if (node.right_delim != 0) detail::AppendUtf8(out, node.right_delim);
      break;
    case MathNodeKind::Space:
      if (node.space_em > 0.0F && !out.empty() && out.back() != ' ') {
        out.push_back(' ');
      }
      break;
    case MathNodeKind::StyleChange:
    case MathNodeKind::Phantom:
      break;
    case MathNodeKind::ErrorToken:
      out += node.text;
      break;
  }
}

} // namespace

FormulaDocument::FormulaDocument() : storage_([]() {
  static const auto kEmpty = std::make_shared<FormulaDocument::Storage>();
  return kEmpty;
}()) {}

FormulaDocument::FormulaDocument(std::shared_ptr<const Storage> storage)
    : storage_(storage ? std::move(storage) : FormulaDocument().storage_) {}

std::string_view FormulaDocument::Source() const noexcept {
  return storage_->source;
}

FormulaSyntax FormulaDocument::Syntax() const noexcept {
  return storage_->syntax;
}

bool FormulaDocument::IsEmpty() const noexcept {
  return storage_->root.children.empty();
}

bool FormulaDocument::IsValid() const noexcept {
  return storage_->diagnostics.empty();
}

std::span<const FormulaDiagnostic> FormulaDocument::Diagnostics() const noexcept {
  return storage_->diagnostics;
}

std::string FormulaDocument::PlainText() const {
  if (!IsValid() && storage_->root.children.empty()) {
    return storage_->source;
  }
  std::string out;
  AppendPlainText(storage_->root, out);
  while (!out.empty() && out.back() == ' ') {
    out.pop_back();
  }
  return out;
}

FormulaDocument ParseFormula(std::string_view source, const FormulaParseOptions& options) {
  ValidateParseOptions(options);

  auto storage = std::make_shared<FormulaDocument::Storage>();
  storage->source.assign(source);
  storage->syntax = options.syntax;

  if (source.size() > options.max_input_bytes) {
    storage->diagnostics.push_back(FormulaDiagnostic{
        .code = FormulaErrorCode::InputTooLarge,
        .range = {0, source.size()},
        .message = "Formula input exceeded FormulaParseOptions::max_input_bytes",
    });
    return FormulaDocument(std::move(storage));
  }

  if (!detail::ValidateUtf8(source)) {
    storage->diagnostics.push_back(FormulaDiagnostic{
        .code = FormulaErrorCode::InvalidUtf8,
        .range = {0, source.size()},
        .message = "Formula input contains invalid UTF-8 or embedded NUL bytes",
    });
    return FormulaDocument(std::move(storage));
  }

  TeXParser parser(source, options);
  storage->root = parser.ParseRoot();
  storage->diagnostics = parser.TakeDiagnostics();
  return FormulaDocument(std::move(storage));
}

Result<FormulaDocument, FormulaDiagnostic> TryParseFormula(std::string_view source,
                                                           const FormulaParseOptions& options) {
  FormulaDocument doc = ParseFormula(source, options);
  if (!doc.IsValid()) {
    return Result<FormulaDocument, FormulaDiagnostic>::Failure(doc.Diagnostics().front());
  }
  return Result<FormulaDocument, FormulaDiagnostic>::Success(std::move(doc));
}

} // namespace huxerui::formula
