#include "opentype_math.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#include <huxerui/app.h>

namespace huxerui::formula::detail {

namespace {

std::uint16_t ReadU16(std::span<const std::uint8_t> data, std::size_t off) noexcept {
  if (off + 2 > data.size()) return 0;
  return static_cast<std::uint16_t>((static_cast<std::uint16_t>(data[off]) << 8) | data[off + 1]);
}

std::int16_t ReadI16(std::span<const std::uint8_t> data, std::size_t off) noexcept {
  return static_cast<std::int16_t>(ReadU16(data, off));
}

std::uint32_t ReadU32(std::span<const std::uint8_t> data, std::size_t off) noexcept {
  if (off + 4 > data.size()) return 0;
  return (static_cast<std::uint32_t>(data[off]) << 24) | (static_cast<std::uint32_t>(data[off + 1]) << 16) |
         (static_cast<std::uint32_t>(data[off + 2]) << 8) | static_cast<std::uint32_t>(data[off + 3]);
}

std::vector<std::uint16_t> ParseCoverage(std::span<const std::uint8_t> data, std::size_t offset) {
  std::vector<std::uint16_t> glyphs;
  if (offset + 4 > data.size()) return glyphs;
  const std::uint16_t format = ReadU16(data, offset);
  if (format == 1) {
    const std::uint16_t count = ReadU16(data, offset + 2);
    if (offset + 4 + static_cast<std::size_t>(count) * 2 > data.size()) return glyphs;
    glyphs.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
      glyphs.push_back(ReadU16(data, offset + 4 + static_cast<std::size_t>(i) * 2));
    }
  } else if (format == 2) {
    const std::uint16_t range_count = ReadU16(data, offset + 2);
    if (offset + 4 + static_cast<std::size_t>(range_count) * 6 > data.size()) return glyphs;
    for (std::uint16_t i = 0; i < range_count; ++i) {
      const std::size_t pos = offset + 4 + static_cast<std::size_t>(i) * 6;
      const std::uint16_t start = ReadU16(data, pos);
      const std::uint16_t end = ReadU16(data, pos + 2);
      const std::uint16_t start_idx = ReadU16(data, pos + 4);
      if (end < start) continue;
      const std::size_t needed = static_cast<std::size_t>(start_idx) + static_cast<std::size_t>(end - start) + 1;
      if (needed > 65536) break;
      if (glyphs.size() < needed) glyphs.resize(needed, 0);
      for (std::uint32_t g = start; g <= end; ++g) {
        glyphs[start_idx + (g - start)] = static_cast<std::uint16_t>(g);
      }
    }
  }
  return glyphs;
}

bool ParseCffIndex(std::span<const std::uint8_t> cff, std::size_t& cursor,
                   std::vector<std::span<const std::uint8_t>>& items) {
  items.clear();
  if (cursor + 2 > cff.size()) return false;
  const std::uint16_t count = ReadU16(cff, cursor);
  cursor += 2;
  if (count == 0) return true;
  if (cursor >= cff.size()) return false;
  const std::uint8_t off_size = cff[cursor++];
  if (off_size < 1 || off_size > 4) return false;
  const std::size_t offset_bytes = (static_cast<std::size_t>(count) + 1) * off_size;
  if (cursor + offset_bytes > cff.size()) return false;

  std::vector<std::uint32_t> offsets;
  offsets.reserve(static_cast<std::size_t>(count) + 1);
  for (std::size_t i = 0; i <= count; ++i) {
    std::uint32_t val = 0;
    for (std::uint8_t b = 0; b < off_size; ++b) {
      val = (val << 8) | cff[cursor++];
    }
    offsets.push_back(val);
  }
  const std::size_t data_base = cursor - 1;
  items.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const std::uint32_t o0 = offsets[i];
    const std::uint32_t o1 = offsets[i + 1];
    if (o0 < 1 || o1 < o0) return false;
    const std::size_t start = data_base + o0;
    const std::size_t end = data_base + o1;
    if (end > cff.size()) return false;
    items.push_back(cff.subspan(start, end - start));
  }
  cursor = data_base + offsets.back();
  return cursor <= cff.size();
}

struct CffDictValues {
  std::optional<std::uint32_t> charstrings_offset;
  std::optional<std::uint32_t> private_size;
  std::optional<std::uint32_t> private_offset;
  std::optional<std::uint32_t> subrs_offset;
  std::optional<std::uint32_t> fd_array_offset;
  std::optional<std::uint32_t> fd_select_offset;
};

CffDictValues ParseCffDict(std::span<const std::uint8_t> dict) {
  CffDictValues result;
  std::vector<double> operands;
  std::size_t i = 0;
  while (i < dict.size()) {
    const std::uint8_t b0 = dict[i++];
    if (b0 <= 21) {
      int op = b0;
      if (b0 == 12) {
        if (i >= dict.size()) break;
        op = 0x100 | dict[i++];
      }
      if (op == 17 && !operands.empty()) {
        result.charstrings_offset = static_cast<std::uint32_t>(operands.back());
      } else if (op == 18 && operands.size() >= 2) {
        result.private_size = static_cast<std::uint32_t>(operands[operands.size() - 2]);
        result.private_offset = static_cast<std::uint32_t>(operands[operands.size() - 1]);
      } else if (op == 19 && !operands.empty()) {
        result.subrs_offset = static_cast<std::uint32_t>(operands.back());
      } else if (op == (0x100 | 36) && !operands.empty()) {
        result.fd_array_offset = static_cast<std::uint32_t>(operands.back());
      } else if (op == (0x100 | 37) && !operands.empty()) {
        result.fd_select_offset = static_cast<std::uint32_t>(operands.back());
      }
      operands.clear();
    } else if (b0 == 28) {
      if (i + 2 > dict.size()) break;
      const std::int16_t v = static_cast<std::int16_t>((static_cast<std::uint16_t>(dict[i]) << 8) | dict[i + 1]);
      i += 2;
      operands.push_back(static_cast<double>(v));
    } else if (b0 == 29) {
      if (i + 4 > dict.size()) break;
      const std::int32_t v = static_cast<std::int32_t>(
          (static_cast<std::uint32_t>(dict[i]) << 24) | (static_cast<std::uint32_t>(dict[i + 1]) << 16) |
          (static_cast<std::uint32_t>(dict[i + 2]) << 8) | dict[i + 3]);
      i += 4;
      operands.push_back(static_cast<double>(v));
    } else if (b0 == 30) {
      std::string num;
      bool done = false;
      while (i < dict.size() && !done) {
        const std::uint8_t byte = dict[i++];
        const std::uint8_t nibbles[2] = {static_cast<std::uint8_t>(byte >> 4), static_cast<std::uint8_t>(byte & 0x0F)};
        for (std::uint8_t nib : nibbles) {
          if (nib <= 9) num.push_back(static_cast<char>('0' + nib));
          else if (nib == 0xA) num.push_back('.');
          else if (nib == 0xB) num.push_back('E');
          else if (nib == 0xC) num += "E-";
          else if (nib == 0xE) num.push_back('-');
          else if (nib == 0xF) {
            done = true;
            break;
          }
        }
      }
      operands.push_back(num.empty() ? 0.0 : std::strtod(num.c_str(), nullptr));
    } else if (b0 >= 32 && b0 <= 246) {
      operands.push_back(static_cast<double>(static_cast<int>(b0) - 139));
    } else if (b0 >= 247 && b0 <= 250) {
      if (i >= dict.size()) break;
      const std::uint8_t b1 = dict[i++];
      operands.push_back(static_cast<double>((static_cast<int>(b0) - 247) * 256 + static_cast<int>(b1) + 108));
    } else if (b0 >= 251 && b0 <= 254) {
      if (i >= dict.size()) break;
      const std::uint8_t b1 = dict[i++];
      operands.push_back(static_cast<double>(-(static_cast<int>(b0) - 251) * 256 - static_cast<int>(b1) - 108));
    }
  }
  return result;
}

class OutlineRecorder final {
public:
  void MoveTo(float x, float y) {
    if (contour_open_) {
      Close();
    }
    outline_.commands.push_back({OutlineCommand::Op::MoveTo, x, y, 0, 0, 0, 0});
    cur_x_ = x;
    cur_y_ = y;
    contour_open_ = true;
  }

  void LineTo(float x, float y) {
    if (!contour_open_) {
      MoveTo(cur_x_, cur_y_);
    }
    IncludePoint(cur_x_, cur_y_);
    IncludePoint(x, y);
    outline_.commands.push_back({OutlineCommand::Op::LineTo, x, y, 0, 0, 0, 0});
    cur_x_ = x;
    cur_y_ = y;
  }

  void QuadTo(float cx, float cy, float x, float y) {
    if (!contour_open_) {
      MoveTo(cur_x_, cur_y_);
    }
    IncludePoint(cur_x_, cur_y_);
    IncludePoint(cx, cy);
    IncludePoint(x, y);
    outline_.commands.push_back({OutlineCommand::Op::QuadTo, cx, cy, x, y, 0, 0});
    cur_x_ = x;
    cur_y_ = y;
  }

  void CubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y) {
    if (!contour_open_) {
      MoveTo(cur_x_, cur_y_);
    }
    IncludePoint(cur_x_, cur_y_);
    IncludePoint(c1x, c1y);
    IncludePoint(c2x, c2y);
    IncludePoint(x, y);
    outline_.commands.push_back({OutlineCommand::Op::CubicTo, c1x, c1y, c2x, c2y, x, y});
    cur_x_ = x;
    cur_y_ = y;
  }

  void Close() {
    if (contour_open_) {
      outline_.commands.push_back({OutlineCommand::Op::Close, 0, 0, 0, 0, 0, 0});
      contour_open_ = false;
    }
  }

  float X() const noexcept { return cur_x_; }
  float Y() const noexcept { return cur_y_; }

  std::shared_ptr<const GlyphOutline> Finish() {
    Close();
    return std::make_shared<const GlyphOutline>(std::move(outline_));
  }

private:
  void IncludePoint(float x, float y) noexcept {
    if (!outline_.has_ink) {
      outline_.min_x = outline_.max_x = x;
      outline_.min_y = outline_.max_y = y;
      outline_.has_ink = true;
    } else {
      outline_.min_x = std::min(outline_.min_x, x);
      outline_.max_x = std::max(outline_.max_x, x);
      outline_.min_y = std::min(outline_.min_y, y);
      outline_.max_y = std::max(outline_.max_y, y);
    }
  }

  GlyphOutline outline_;
  float cur_x_ = 0.0F;
  float cur_y_ = 0.0F;
  bool contour_open_ = false;
};

int SubrBias(std::size_t count) noexcept {
  if (count < 1240) return 107;
  if (count < 33900) return 1131;
  return 32768;
}

class Type2Interpreter final {
public:
  Type2Interpreter(const std::vector<std::span<const std::uint8_t>>& global_subrs,
                   const std::vector<std::span<const std::uint8_t>>& local_subrs)
      : global_subrs_(global_subrs), local_subrs_(local_subrs) {}

  std::shared_ptr<const GlyphOutline> Execute(std::span<const std::uint8_t> program) {
    Run(program, 0);
    return recorder_.Finish();
  }

private:
  void ConsumeOptionalWidth(std::size_t expected_parity_base) {
    if (!width_checked_) {
      width_checked_ = true;
      if (stack_.size() > expected_parity_base && ((stack_.size() - expected_parity_base) % 2 == 1)) {
        stack_.erase(stack_.begin());
      }
    }
  }

  void Run(std::span<const std::uint8_t> prog, int depth) {
    if (depth > 32) return;
    std::size_t i = 0;
    while (i < prog.size()) {
      const std::uint8_t b0 = prog[i++];
      if (b0 >= 32 && b0 <= 246) {
        stack_.push_back(static_cast<float>(static_cast<int>(b0) - 139));
        continue;
      }
      if (b0 >= 247 && b0 <= 250) {
        if (i >= prog.size()) return;
        const std::uint8_t b1 = prog[i++];
        stack_.push_back(static_cast<float>((static_cast<int>(b0) - 247) * 256 + static_cast<int>(b1) + 108));
        continue;
      }
      if (b0 >= 251 && b0 <= 254) {
        if (i >= prog.size()) return;
        const std::uint8_t b1 = prog[i++];
        stack_.push_back(static_cast<float>(-(static_cast<int>(b0) - 251) * 256 - static_cast<int>(b1) - 108));
        continue;
      }
      if (b0 == 28) {
        if (i + 2 > prog.size()) return;
        const std::int16_t v = static_cast<std::int16_t>((static_cast<std::uint16_t>(prog[i]) << 8) | prog[i + 1]);
        i += 2;
        stack_.push_back(static_cast<float>(v));
        continue;
      }
      if (b0 == 255) {
        if (i + 4 > prog.size()) return;
        const std::int32_t v = static_cast<std::int32_t>(
            (static_cast<std::uint32_t>(prog[i]) << 24) | (static_cast<std::uint32_t>(prog[i + 1]) << 16) |
            (static_cast<std::uint32_t>(prog[i + 2]) << 8) | prog[i + 3]);
        i += 4;
        stack_.push_back(static_cast<float>(v) / 65536.0F);
        continue;
      }

      switch (b0) {
        case 1:
        case 3:
        case 18:
        case 23: {
          ConsumeOptionalWidth(0);
          stem_count_ += stack_.size() / 2;
          stack_.clear();
          break;
        }
        case 19:
        case 20: {
          ConsumeOptionalWidth(0);
          stem_count_ += stack_.size() / 2;
          stack_.clear();
          const std::size_t mask_bytes = (stem_count_ + 7) / 8;
          i = std::min(prog.size(), i + mask_bytes);
          break;
        }
        case 4: {
          ConsumeOptionalWidth(1);
          if (!stack_.empty()) {
            recorder_.MoveTo(recorder_.X(), recorder_.Y() + stack_[0]);
          }
          stack_.clear();
          break;
        }
        case 22: {
          ConsumeOptionalWidth(1);
          if (!stack_.empty()) {
            recorder_.MoveTo(recorder_.X() + stack_[0], recorder_.Y());
          }
          stack_.clear();
          break;
        }
        case 21: {
          ConsumeOptionalWidth(2);
          if (stack_.size() >= 2) {
            recorder_.MoveTo(recorder_.X() + stack_[0], recorder_.Y() + stack_[1]);
          }
          stack_.clear();
          break;
        }
        case 5: {
          for (std::size_t k = 0; k + 1 < stack_.size(); k += 2) {
            recorder_.LineTo(recorder_.X() + stack_[k], recorder_.Y() + stack_[k + 1]);
          }
          stack_.clear();
          break;
        }
        case 6: {
          bool horiz = true;
          for (float d : stack_) {
            if (horiz) recorder_.LineTo(recorder_.X() + d, recorder_.Y());
            else recorder_.LineTo(recorder_.X(), recorder_.Y() + d);
            horiz = !horiz;
          }
          stack_.clear();
          break;
        }
        case 7: {
          bool horiz = false;
          for (float d : stack_) {
            if (horiz) recorder_.LineTo(recorder_.X() + d, recorder_.Y());
            else recorder_.LineTo(recorder_.X(), recorder_.Y() + d);
            horiz = !horiz;
          }
          stack_.clear();
          break;
        }
        case 8: {
          for (std::size_t k = 0; k + 5 < stack_.size(); k += 6) {
            const float x1 = recorder_.X() + stack_[k];
            const float y1 = recorder_.Y() + stack_[k + 1];
            const float x2 = x1 + stack_[k + 2];
            const float y2 = y1 + stack_[k + 3];
            const float x3 = x2 + stack_[k + 4];
            const float y3 = y2 + stack_[k + 5];
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
          }
          stack_.clear();
          break;
        }
        case 24: {
          std::size_t k = 0;
          while (k + 7 < stack_.size()) {
            const float x1 = recorder_.X() + stack_[k];
            const float y1 = recorder_.Y() + stack_[k + 1];
            const float x2 = x1 + stack_[k + 2];
            const float y2 = y1 + stack_[k + 3];
            const float x3 = x2 + stack_[k + 4];
            const float y3 = y2 + stack_[k + 5];
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            k += 6;
          }
          if (k + 1 < stack_.size()) {
            recorder_.LineTo(recorder_.X() + stack_[k], recorder_.Y() + stack_[k + 1]);
          }
          stack_.clear();
          break;
        }
        case 25: {
          std::size_t k = 0;
          while (k + 7 < stack_.size()) {
            recorder_.LineTo(recorder_.X() + stack_[k], recorder_.Y() + stack_[k + 1]);
            k += 2;
          }
          if (k + 5 < stack_.size()) {
            const float x1 = recorder_.X() + stack_[k];
            const float y1 = recorder_.Y() + stack_[k + 1];
            const float x2 = x1 + stack_[k + 2];
            const float y2 = y1 + stack_[k + 3];
            const float x3 = x2 + stack_[k + 4];
            const float y3 = y2 + stack_[k + 5];
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
          }
          stack_.clear();
          break;
        }
        case 26: {
          std::size_t k = 0;
          float dx1 = 0.0F;
          if (stack_.size() % 4 == 1) {
            dx1 = stack_[k++];
          }
          while (k + 3 < stack_.size()) {
            const float x1 = recorder_.X() + dx1;
            const float y1 = recorder_.Y() + stack_[k];
            const float x2 = x1 + stack_[k + 1];
            const float y2 = y1 + stack_[k + 2];
            const float x3 = x2;
            const float y3 = y2 + stack_[k + 3];
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            dx1 = 0.0F;
            k += 4;
          }
          stack_.clear();
          break;
        }
        case 27: {
          std::size_t k = 0;
          float dy1 = 0.0F;
          if (stack_.size() % 4 == 1) {
            dy1 = stack_[k++];
          }
          while (k + 3 < stack_.size()) {
            const float x1 = recorder_.X() + stack_[k];
            const float y1 = recorder_.Y() + dy1;
            const float x2 = x1 + stack_[k + 1];
            const float y2 = y1 + stack_[k + 2];
            const float x3 = x2 + stack_[k + 3];
            const float y3 = y2;
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            dy1 = 0.0F;
            k += 4;
          }
          stack_.clear();
          break;
        }
        case 30:
        case 31: {
          bool start_horiz = (b0 == 31);
          std::size_t k = 0;
          while (k + 3 < stack_.size()) {
            const bool is_last = (k + 5 == stack_.size());
            if (start_horiz) {
              const float x1 = recorder_.X() + stack_[k];
              const float y1 = recorder_.Y();
              const float x2 = x1 + stack_[k + 1];
              const float y2 = y1 + stack_[k + 2];
              const float x3 = x2 + (is_last ? stack_[k + 4] : 0.0F);
              const float y3 = y2 + stack_[k + 3];
              recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            } else {
              const float x1 = recorder_.X();
              const float y1 = recorder_.Y() + stack_[k];
              const float x2 = x1 + stack_[k + 1];
              const float y2 = y1 + stack_[k + 2];
              const float x3 = x2 + stack_[k + 3];
              const float y3 = y2 + (is_last ? stack_[k + 4] : 0.0F);
              recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            }
            k += is_last ? 5 : 4;
            start_horiz = !start_horiz;
          }
          stack_.clear();
          break;
        }
        case 10: {
          if (!stack_.empty()) {
            const int idx = static_cast<int>(stack_.back()) + SubrBias(local_subrs_.size());
            stack_.pop_back();
            if (idx >= 0 && static_cast<std::size_t>(idx) < local_subrs_.size()) {
              Run(local_subrs_[static_cast<std::size_t>(idx)], depth + 1);
            }
          }
          break;
        }
        case 29: {
          if (!stack_.empty()) {
            const int idx = static_cast<int>(stack_.back()) + SubrBias(global_subrs_.size());
            stack_.pop_back();
            if (idx >= 0 && static_cast<std::size_t>(idx) < global_subrs_.size()) {
              Run(global_subrs_[static_cast<std::size_t>(idx)], depth + 1);
            }
          }
          break;
        }
        case 11:
          return;
        case 14:
          ConsumeOptionalWidth(0);
          recorder_.Close();
          stack_.clear();
          return;
        case 12: {
          if (i >= prog.size()) return;
          const std::uint8_t b1 = prog[i++];
          if (b1 == 34 && stack_.size() >= 7) {
            const float x0 = recorder_.X();
            const float y0 = recorder_.Y();
            const float x1 = x0 + stack_[0];
            const float x2 = x1 + stack_[1];
            const float y2 = y0 + stack_[2];
            const float x3 = x2 + stack_[3];
            const float x4 = x3 + stack_[4];
            const float x5 = x4 + stack_[5];
            const float x6 = x5 + stack_[6];
            recorder_.CubicTo(x1, y0, x2, y2, x3, y2);
            recorder_.CubicTo(x4, y2, x5, y0, x6, y0);
            stack_.clear();
          } else if (b1 == 35 && stack_.size() >= 13) {
            const float x1 = recorder_.X() + stack_[0];
            const float y1 = recorder_.Y() + stack_[1];
            const float x2 = x1 + stack_[2];
            const float y2 = y1 + stack_[3];
            const float x3 = x2 + stack_[4];
            const float y3 = y2 + stack_[5];
            const float x4 = x3 + stack_[6];
            const float y4 = y3 + stack_[7];
            const float x5 = x4 + stack_[8];
            const float y5 = y4 + stack_[9];
            const float x6 = x5 + stack_[10];
            const float y6 = y5 + stack_[11];
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            recorder_.CubicTo(x4, y4, x5, y5, x6, y6);
            stack_.clear();
          } else if (b1 == 36 && stack_.size() >= 9) {
            const float y0 = recorder_.Y();
            const float x1 = recorder_.X() + stack_[0];
            const float y1 = y0 + stack_[1];
            const float x2 = x1 + stack_[2];
            const float y2 = y1 + stack_[3];
            const float x3 = x2 + stack_[4];
            const float x4 = x3 + stack_[5];
            const float x5 = x4 + stack_[6];
            const float y5 = y2 + stack_[7];
            const float x6 = x5 + stack_[8];
            recorder_.CubicTo(x1, y1, x2, y2, x3, y2);
            recorder_.CubicTo(x4, y2, x5, y5, x6, y0);
            stack_.clear();
          } else if (b1 == 37 && stack_.size() >= 11) {
            const float x0 = recorder_.X();
            const float y0 = recorder_.Y();
            const float x1 = x0 + stack_[0];
            const float y1 = y0 + stack_[1];
            const float x2 = x1 + stack_[2];
            const float y2 = y1 + stack_[3];
            const float x3 = x2 + stack_[4];
            const float y3 = y2 + stack_[5];
            const float x4 = x3 + stack_[6];
            const float y4 = y3 + stack_[7];
            const float x5 = x4 + stack_[8];
            const float y5 = y4 + stack_[9];
            const bool horiz = std::fabs(x5 - x0) > std::fabs(y5 - y0);
            const float x6 = horiz ? (x5 + stack_[10]) : x0;
            const float y6 = horiz ? y0 : (y5 + stack_[10]);
            recorder_.CubicTo(x1, y1, x2, y2, x3, y3);
            recorder_.CubicTo(x4, y4, x5, y5, x6, y6);
            stack_.clear();
          } else {
            stack_.clear();
          }
          break;
        }
        default:
          stack_.clear();
          break;
      }
    }
  }

  const std::vector<std::span<const std::uint8_t>>& global_subrs_;
  const std::vector<std::span<const std::uint8_t>>& local_subrs_;
  std::vector<float> stack_;
  OutlineRecorder recorder_;
  std::size_t stem_count_ = 0;
  bool width_checked_ = false;
};

} // namespace

Result<std::shared_ptr<const OpenTypeFace>, std::string>
OpenTypeFace::Parse(std::span<const std::uint8_t> bytes, std::shared_ptr<const void> owner) {
  if (bytes.size() < 12) {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Font buffer too small");
  }
  const std::uint32_t sfnt = ReadU32(bytes, 0);
  if (sfnt != 0x4F54544FU && sfnt != 0x00010000U && sfnt != 0x74727565U) {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure(
        "Unsupported font container (expected OpenType CFF or TrueType)");
  }

  const std::uint16_t num_tables = ReadU16(bytes, 4);
  if (12 + static_cast<std::size_t>(num_tables) * 16 > bytes.size()) {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Truncated SFNT table directory");
  }

  auto face = std::make_shared<OpenTypeFace>();
  face->owner_ = std::move(owner);
  face->data_ = bytes;

  std::unordered_map<std::string, TableSlice> tables;
  for (std::uint16_t i = 0; i < num_tables; ++i) {
    const std::size_t rec = 12 + static_cast<std::size_t>(i) * 16;
    std::string tag(reinterpret_cast<const char*>(bytes.data() + rec), 4);
    const std::uint32_t off = ReadU32(bytes, rec + 8);
    const std::uint32_t len = ReadU32(bytes, rec + 12);
    if (static_cast<std::size_t>(off) + len <= bytes.size()) {
      tables.emplace(std::move(tag), TableSlice{off, len});
    }
  }

  auto find_table = [&](const char* tag) -> std::optional<TableSlice> {
    const auto it = tables.find(tag);
    if (it == tables.end()) return std::nullopt;
    return it->second;
  };

  const auto head = find_table("head");
  const auto hhea = find_table("hhea");
  const auto maxp = find_table("maxp");
  const auto hmtx = find_table("hmtx");
  const auto cmap = find_table("cmap");
  if (!head || !hhea || !maxp || !hmtx || !cmap) {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure(
        "Font is missing required OpenType tables (head/hhea/maxp/hmtx/cmap)");
  }

  if (head->length < 54 || hhea->length < 36 || maxp->length < 6) {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Truncated core OpenType metrics tables");
  }

  face->units_per_em_ = ReadU16(bytes, head->offset + 18);
  if (face->units_per_em_ == 0) {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Font unitsPerEm is zero");
  }
  const float inv_upem = 1.0F / static_cast<float>(face->units_per_em_);
  face->index_to_loc_format_ = ReadI16(bytes, head->offset + 50);
  face->ascent_em_ = std::max(0.0F, static_cast<float>(ReadI16(bytes, hhea->offset + 4)) * inv_upem);
  face->descent_em_ = std::max(0.0F, -static_cast<float>(ReadI16(bytes, hhea->offset + 6)) * inv_upem);
  face->num_hmetrics_ = ReadU16(bytes, hhea->offset + 34);
  face->num_glyphs_ = ReadU16(bytes, maxp->offset + 4);

  face->advance_em_.resize(face->num_glyphs_, 0.5F);
  float last_advance = 0.5F;
  for (std::uint16_t gid = 0; gid < face->num_glyphs_; ++gid) {
    if (gid < face->num_hmetrics_) {
      const std::size_t off = hmtx->offset + static_cast<std::size_t>(gid) * 4;
      if (off + 2 <= bytes.size()) {
        last_advance = static_cast<float>(ReadU16(bytes, off)) * inv_upem;
      }
    }
    face->advance_em_[gid] = last_advance;
  }

  if (const auto name_tbl = find_table("name"); name_tbl && name_tbl->length >= 6) {
    const std::uint16_t count = ReadU16(bytes, name_tbl->offset + 2);
    const std::uint16_t str_off = ReadU16(bytes, name_tbl->offset + 4);
    for (std::uint16_t i = 0; i < count; ++i) {
      const std::size_t rec = name_tbl->offset + 6 + static_cast<std::size_t>(i) * 12;
      if (rec + 12 > bytes.size()) break;
      const std::uint16_t pid = ReadU16(bytes, rec);
      const std::uint16_t eid = ReadU16(bytes, rec + 2);
      const std::uint16_t nid = ReadU16(bytes, rec + 6);
      const std::uint16_t slen = ReadU16(bytes, rec + 8);
      const std::uint16_t soff = ReadU16(bytes, rec + 10);
      if (nid == 1 && pid == 3 && eid == 1) {
        const std::size_t abs_off = name_tbl->offset + str_off + soff;
        if (abs_off + slen <= bytes.size()) {
          std::string decoded;
          for (std::size_t p = 0; p + 1 < slen; p += 2) {
            const std::uint16_t ch = ReadU16(bytes, abs_off + p);
            if (ch < 0x80) decoded.push_back(static_cast<char>(ch));
          }
          if (!decoded.empty()) {
            face->family_name_ = std::move(decoded);
            break;
          }
        }
      }
    }
  }

  const std::uint16_t num_subtables = ReadU16(bytes, cmap->offset + 2);
  std::optional<std::size_t> fmt12_off;
  std::optional<std::size_t> fmt4_off;
  for (std::uint16_t i = 0; i < num_subtables; ++i) {
    const std::size_t rec = cmap->offset + 4 + static_cast<std::size_t>(i) * 8;
    if (rec + 8 > bytes.size()) break;
    const std::uint16_t pid = ReadU16(bytes, rec);
    const std::uint16_t eid = ReadU16(bytes, rec + 2);
    const std::uint32_t sub = ReadU32(bytes, rec + 4);
    const std::size_t abs_sub = cmap->offset + sub;
    if (abs_sub + 2 > bytes.size()) continue;
    const std::uint16_t fmt = ReadU16(bytes, abs_sub);
    if (fmt == 12 && ((pid == 3 && eid == 10) || (pid == 0 && eid == 4))) {
      fmt12_off = abs_sub;
    } else if (fmt == 4 && ((pid == 3 && eid == 1) || (pid == 0 && eid == 3))) {
      if (!fmt4_off) fmt4_off = abs_sub;
    }
  }

  if (fmt12_off && *fmt12_off + 16 <= bytes.size()) {
    const std::uint32_t ngroups = ReadU32(bytes, *fmt12_off + 12);
    face->cmap12_groups_.reserve(ngroups);
    for (std::uint32_t g = 0; g < ngroups; ++g) {
      const std::size_t off = *fmt12_off + 16 + static_cast<std::size_t>(g) * 12;
      if (off + 12 > bytes.size()) break;
      face->cmap12_groups_.push_back({ReadU32(bytes, off), ReadU32(bytes, off + 4), ReadU32(bytes, off + 8)});
    }
  }

  if (fmt4_off && *fmt4_off + 14 <= bytes.size()) {
    const std::uint16_t seg_count = ReadU16(bytes, *fmt4_off + 6) / 2;
    const std::size_t end_off = *fmt4_off + 14;
    const std::size_t start_off = end_off + static_cast<std::size_t>(seg_count) * 2 + 2;
    const std::size_t delta_off = start_off + static_cast<std::size_t>(seg_count) * 2;
    const std::size_t range_off = delta_off + static_cast<std::size_t>(seg_count) * 2;
    if (range_off + static_cast<std::size_t>(seg_count) * 2 <= bytes.size()) {
      face->cmap4_segments_.reserve(seg_count);
      for (std::uint16_t s = 0; s < seg_count; ++s) {
        const std::size_t step = static_cast<std::size_t>(s) * 2;
        face->cmap4_segments_.push_back({
            .start = ReadU16(bytes, start_off + step),
            .end = ReadU16(bytes, end_off + step),
            .delta = ReadI16(bytes, delta_off + step),
            .range_offset = ReadU16(bytes, range_off + step),
            .range_offset_pos = static_cast<std::uint32_t>(range_off + step),
        });
      }
    }
  }

  if (const auto cff_tbl = find_table("CFF ")) {
    const auto cff = bytes.subspan(cff_tbl->offset, cff_tbl->length);
    if (cff.size() < 4 || cff[0] != 1) {
      return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Unsupported CFF table version");
    }
    std::size_t cursor = cff[2];
    std::vector<std::span<const std::uint8_t>> names;
    std::vector<std::span<const std::uint8_t>> top_dicts;
    std::vector<std::span<const std::uint8_t>> strings;
    if (!ParseCffIndex(cff, cursor, names) || !ParseCffIndex(cff, cursor, top_dicts) ||
        !ParseCffIndex(cff, cursor, strings) || !ParseCffIndex(cff, cursor, face->cff_global_subrs_) ||
        top_dicts.empty()) {
      return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Malformed CFF table structure");
    }

    const CffDictValues top = ParseCffDict(top_dicts[0]);
    if (!top.charstrings_offset || *top.charstrings_offset >= cff.size()) {
      return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("CFF table missing CharStrings");
    }
    std::size_t cs_cursor = *top.charstrings_offset;
    if (!ParseCffIndex(cff, cs_cursor, face->cff_charstrings_)) {
      return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure("Malformed CFF CharStrings INDEX");
    }

    if (top.fd_array_offset && top.fd_select_offset && *top.fd_array_offset < cff.size() &&
        *top.fd_select_offset < cff.size()) {
      std::size_t fda_cursor = *top.fd_array_offset;
      std::vector<std::span<const std::uint8_t>> fd_dicts;
      if (ParseCffIndex(cff, fda_cursor, fd_dicts)) {
        face->cff_fd_subrs_.resize(fd_dicts.size());
        for (std::size_t idx = 0; idx < fd_dicts.size(); ++idx) {
          const CffDictValues fdv = ParseCffDict(fd_dicts[idx]);
          if (fdv.private_offset && fdv.private_size &&
              static_cast<std::size_t>(*fdv.private_offset) + *fdv.private_size <= cff.size()) {
            const CffDictValues priv = ParseCffDict(cff.subspan(*fdv.private_offset, *fdv.private_size));
            if (priv.subrs_offset) {
              std::size_t sc = static_cast<std::size_t>(*fdv.private_offset) + *priv.subrs_offset;
              ParseCffIndex(cff, sc, face->cff_fd_subrs_[idx].local_subrs);
            }
          }
        }
        const std::size_t fds = *top.fd_select_offset;
        const std::uint8_t fmt = cff[fds];
        face->cff_glyph_fd_.assign(face->cff_charstrings_.size(), 0);
        if (fmt == 0 && fds + 1 + face->cff_charstrings_.size() <= cff.size()) {
          for (std::size_t g = 0; g < face->cff_charstrings_.size(); ++g) {
            face->cff_glyph_fd_[g] = cff[fds + 1 + g];
          }
        } else if (fmt == 3 && fds + 3 <= cff.size()) {
          const std::uint16_t nranges = ReadU16(cff, fds + 1);
          for (std::uint16_t r = 0; r < nranges; ++r) {
            const std::size_t roff = fds + 3 + static_cast<std::size_t>(r) * 3;
            if (roff + 5 > cff.size()) break;
            const std::uint16_t first = ReadU16(cff, roff);
            const std::uint8_t fd = cff[roff + 2];
            const std::uint16_t next = ReadU16(cff, roff + 3);
            for (std::uint32_t g = first; g < next && g < face->cff_glyph_fd_.size(); ++g) {
              face->cff_glyph_fd_[g] = fd;
            }
          }
        }
      }
    } else {
      face->cff_fd_subrs_.resize(1);
      if (top.private_offset && top.private_size &&
          static_cast<std::size_t>(*top.private_offset) + *top.private_size <= cff.size()) {
        const CffDictValues priv = ParseCffDict(cff.subspan(*top.private_offset, *top.private_size));
        if (priv.subrs_offset) {
          std::size_t sc = static_cast<std::size_t>(*top.private_offset) + *priv.subrs_offset;
          ParseCffIndex(cff, sc, face->cff_fd_subrs_[0].local_subrs);
        }
      }
    }

    face->is_cff_ = true;
  } else if (const auto loca = find_table("loca"), glyf = find_table("glyf"); loca && glyf) {
    face->loca_table_ = *loca;
    face->glyf_table_ = *glyf;
    face->is_cff_ = false;
  } else {
    return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Failure(
        "Font contains neither CFF nor TrueType glyf outlines");
  }

  if (const auto math_tbl = find_table("MATH"); math_tbl && math_tbl->length >= 10) {
    const std::size_t base = math_tbl->offset;
    const std::uint16_t const_off = ReadU16(bytes, base + 4);
    const std::uint16_t info_off = ReadU16(bytes, base + 6);
    const std::uint16_t var_off = ReadU16(bytes, base + 8);

    if (const_off != 0 && base + const_off + 214 <= bytes.size()) {
      const std::size_t c = base + const_off;
      auto rec_em = [&](std::size_t idx) -> float {
        return static_cast<float>(ReadI16(bytes, c + 8 + idx * 4)) * inv_upem;
      };
      auto& k = face->constants_;
      const std::int16_t s1 = ReadI16(bytes, c);
      const std::int16_t s2 = ReadI16(bytes, c + 2);
      if (s1 > 0 && s1 <= 100) k.script_scale = static_cast<float>(s1) / 100.0F;
      if (s2 > 0 && s2 <= 100) k.script_script_scale = static_cast<float>(s2) / 100.0F;
      k.delimited_sub_formula_min_height = static_cast<float>(ReadU16(bytes, c + 4)) * inv_upem;
      k.display_operator_min_height = static_cast<float>(ReadU16(bytes, c + 6)) * inv_upem;

      k.axis_height = rec_em(1);
      k.accent_base_height = rec_em(2);
      k.flattened_accent_base_height = rec_em(3);
      k.subscript_shift_down = rec_em(4);
      k.subscript_top_max = rec_em(5);
      k.subscript_baseline_drop_min = rec_em(6);
      k.superscript_shift_up = rec_em(7);
      k.superscript_shift_up_cramped = rec_em(8);
      k.superscript_bottom_min = rec_em(9);
      k.superscript_baseline_drop_max = rec_em(10);
      k.sub_superscript_gap_min = rec_em(11);
      k.superscript_bottom_max_with_subscript = rec_em(12);
      k.space_after_script = rec_em(13);
      k.upper_limit_gap_min = rec_em(14);
      k.upper_limit_baseline_rise_min = rec_em(15);
      k.lower_limit_gap_min = rec_em(16);
      k.lower_limit_baseline_drop_min = rec_em(17);
      k.stack_top_shift_up = rec_em(18);
      k.stack_top_display_style_shift_up = rec_em(19);
      k.stack_bottom_shift_down = rec_em(20);
      k.stack_bottom_display_style_shift_down = rec_em(21);
      k.stack_gap_min = rec_em(22);
      k.stack_display_style_gap_min = rec_em(23);
      k.fraction_numerator_shift_up = rec_em(28);
      k.fraction_numerator_display_style_shift_up = rec_em(29);
      k.fraction_denominator_shift_down = rec_em(30);
      k.fraction_denominator_display_style_shift_down = rec_em(31);
      k.fraction_numerator_gap_min = rec_em(32);
      k.fraction_num_display_style_gap_min = rec_em(33);
      k.fraction_rule_thickness = std::max(0.025F, rec_em(34));
      k.fraction_denominator_gap_min = rec_em(35);
      k.fraction_denom_display_style_gap_min = rec_em(36);
      k.overbar_vertical_gap = rec_em(39);
      k.overbar_rule_thickness = std::max(0.025F, rec_em(40));
      k.overbar_extra_ascender = rec_em(41);
      k.underbar_vertical_gap = rec_em(42);
      k.underbar_rule_thickness = std::max(0.025F, rec_em(43));
      k.underbar_extra_descender = rec_em(44);
      k.radical_vertical_gap = rec_em(45);
      k.radical_display_style_vertical_gap = rec_em(46);
      k.radical_rule_thickness = std::max(0.025F, rec_em(47));
      k.radical_extra_ascender = rec_em(48);
      k.radical_kern_before_degree = rec_em(49);
      k.radical_kern_after_degree = rec_em(50);
      k.radical_degree_bottom_raise_percent = static_cast<float>(ReadI16(bytes, c + 212)) / 100.0F;
    }

    if (info_off != 0 && base + info_off + 8 <= bytes.size()) {
      const std::size_t gi = base + info_off;
      const std::uint16_t ic_off = ReadU16(bytes, gi);
      const std::uint16_t ta_off = ReadU16(bytes, gi + 2);

      if (ic_off != 0 && gi + ic_off + 4 <= bytes.size()) {
        const std::size_t tbl = gi + ic_off;
        const std::uint16_t cov_off = ReadU16(bytes, tbl);
        const std::uint16_t count = ReadU16(bytes, tbl + 2);
        const auto glyphs = ParseCoverage(bytes, tbl + cov_off);
        const std::size_t n = std::min<std::size_t>(glyphs.size(), count);
        for (std::size_t i = 0; i < n; ++i) {
          const std::size_t rec = tbl + 4 + i * 4;
          if (rec + 4 > bytes.size()) break;
          face->italic_corrections_[glyphs[i]] = static_cast<float>(ReadI16(bytes, rec)) * inv_upem;
        }
      }

      if (ta_off != 0 && gi + ta_off + 4 <= bytes.size()) {
        const std::size_t tbl = gi + ta_off;
        const std::uint16_t cov_off = ReadU16(bytes, tbl);
        const std::uint16_t count = ReadU16(bytes, tbl + 2);
        const auto glyphs = ParseCoverage(bytes, tbl + cov_off);
        const std::size_t n = std::min<std::size_t>(glyphs.size(), count);
        for (std::size_t i = 0; i < n; ++i) {
          const std::size_t rec = tbl + 4 + i * 4;
          if (rec + 4 > bytes.size()) break;
          face->top_accents_[glyphs[i]] = static_cast<float>(ReadI16(bytes, rec)) * inv_upem;
        }
      }
    }

    if (var_off != 0 && base + var_off + 10 <= bytes.size()) {
      const std::size_t mv = base + var_off;
      face->constants_.min_connector_overlap = static_cast<float>(ReadU16(bytes, mv)) * inv_upem;
      const std::uint16_t vcov = ReadU16(bytes, mv + 2);
      const std::uint16_t hcov = ReadU16(bytes, mv + 4);
      const std::uint16_t vcnt = ReadU16(bytes, mv + 6);
      const std::uint16_t hcnt = ReadU16(bytes, mv + 8);

      auto parse_constructions = [&](std::uint16_t cov_rel, std::uint16_t count, std::size_t offsets_pos,
                                     std::unordered_map<std::uint16_t, GlyphConstruction>& dest) {
        if (cov_rel == 0 || count == 0) return;
        const auto glyphs = ParseCoverage(bytes, mv + cov_rel);
        const std::size_t n = std::min<std::size_t>(glyphs.size(), count);
        for (std::size_t i = 0; i < n; ++i) {
          const std::size_t off_pos = offsets_pos + i * 2;
          if (off_pos + 2 > bytes.size()) break;
          const std::uint16_t c_rel = ReadU16(bytes, off_pos);
          if (c_rel == 0) continue;
          const std::size_t c_abs = mv + c_rel;
          if (c_abs + 4 > bytes.size()) continue;
          const std::uint16_t asm_rel = ReadU16(bytes, c_abs);
          const std::uint16_t var_count = ReadU16(bytes, c_abs + 2);
          GlyphConstruction gc;
          gc.variants.reserve(var_count);
          for (std::uint16_t v = 0; v < var_count; ++v) {
            const std::size_t vp = c_abs + 4 + static_cast<std::size_t>(v) * 4;
            if (vp + 4 > bytes.size()) break;
            gc.variants.push_back({ReadU16(bytes, vp), static_cast<float>(ReadU16(bytes, vp + 2)) * inv_upem});
          }
          if (asm_rel != 0 && c_abs + asm_rel + 6 <= bytes.size()) {
            const std::size_t a_abs = c_abs + asm_rel;
            GlyphAssembly ga;
            ga.italics_correction_em = static_cast<float>(ReadI16(bytes, a_abs)) * inv_upem;
            const std::uint16_t part_count = ReadU16(bytes, a_abs + 4);
            ga.parts.reserve(part_count);
            for (std::uint16_t p = 0; p < part_count; ++p) {
              const std::size_t pp = a_abs + 6 + static_cast<std::size_t>(p) * 10;
              if (pp + 10 > bytes.size()) break;
              ga.parts.push_back({
                  .glyph_id = ReadU16(bytes, pp),
                  .start_connector_em = static_cast<float>(ReadU16(bytes, pp + 2)) * inv_upem,
                  .end_connector_em = static_cast<float>(ReadU16(bytes, pp + 4)) * inv_upem,
                  .full_advance_em = static_cast<float>(ReadU16(bytes, pp + 6)) * inv_upem,
                  .is_extender = (ReadU16(bytes, pp + 8) & 0x0001U) != 0,
              });
            }
            if (!ga.parts.empty()) {
              gc.assembly = std::move(ga);
            }
          }
          dest.emplace(glyphs[i], std::move(gc));
        }
      };

      parse_constructions(vcov, vcnt, mv + 10, face->vert_constructions_);
      parse_constructions(hcov, hcnt, mv + 10 + static_cast<std::size_t>(vcnt) * 2, face->horiz_constructions_);
    }
  }

  return Result<std::shared_ptr<const OpenTypeFace>, std::string>::Success(std::move(face));
}

std::uint16_t OpenTypeFace::LookupGlyph(char32_t codepoint) const noexcept {
  if (!cmap12_groups_.empty()) {
    const auto it = std::lower_bound(
        cmap12_groups_.begin(), cmap12_groups_.end(), codepoint,
        [](const CmapFormat12Group& group, char32_t cp) { return group.end < cp; });
    if (it != cmap12_groups_.end() && codepoint >= it->start && codepoint <= it->end) {
      const std::uint32_t gid = it->start_glyph + (codepoint - it->start);
      return gid < num_glyphs_ ? static_cast<std::uint16_t>(gid) : 0;
    }
  }

  if (codepoint <= 0xFFFF && !cmap4_segments_.empty()) {
    const auto cp16 = static_cast<std::uint16_t>(codepoint);
    const auto it = std::lower_bound(
        cmap4_segments_.begin(), cmap4_segments_.end(), cp16,
        [](const CmapFormat4Segment& seg, std::uint16_t cp) { return seg.end < cp; });
    if (it != cmap4_segments_.end() && cp16 >= it->start && cp16 <= it->end) {
      if (it->range_offset == 0) {
        return static_cast<std::uint16_t>(cp16 + it->delta);
      }
      const std::size_t pos = static_cast<std::size_t>(it->range_offset_pos) + it->range_offset +
                              static_cast<std::size_t>(cp16 - it->start) * 2;
      if (pos + 2 <= data_.size()) {
        const std::uint16_t raw = ReadU16(data_, pos);
        if (raw != 0) {
          return static_cast<std::uint16_t>(raw + it->delta);
        }
      }
    }
  }
  return 0;
}

GlyphMetrics OpenTypeFace::GetGlyphMetrics(std::uint16_t glyph_id) const {
  GlyphMetrics m;
  const float inv_upem = 1.0F / static_cast<float>(units_per_em_);
  if (glyph_id < advance_em_.size()) {
    m.advance_em = advance_em_[glyph_id];
  }
  const auto outline = GetGlyphOutline(glyph_id);
  if (outline && outline->has_ink) {
    m.ascent_em = std::max(0.0F, outline->max_y * inv_upem);
    m.descent_em = std::max(0.0F, -outline->min_y * inv_upem);
    m.min_x_em = outline->min_x * inv_upem;
    m.max_x_em = outline->max_x * inv_upem;
  }
  if (const auto it = italic_corrections_.find(glyph_id); it != italic_corrections_.end()) {
    m.italic_correction_em = it->second;
  }
  if (const auto it = top_accents_.find(glyph_id); it != top_accents_.end()) {
    m.top_accent_em = it->second;
  }
  return m;
}

std::shared_ptr<const GlyphOutline> OpenTypeFace::GetGlyphOutline(std::uint16_t glyph_id) const {
  {
    std::lock_guard<std::mutex> lock(outline_mutex_);
    if (const auto it = outline_cache_.find(glyph_id); it != outline_cache_.end()) {
      return it->second;
    }
  }
  auto decoded = DecodeGlyphOutline(glyph_id);
  {
    std::lock_guard<std::mutex> lock(outline_mutex_);
    auto [it, inserted] = outline_cache_.emplace(glyph_id, std::move(decoded));
    return it->second;
  }
}

const GlyphConstruction* OpenTypeFace::VerticalConstruction(std::uint16_t glyph_id) const noexcept {
  const auto it = vert_constructions_.find(glyph_id);
  return it == vert_constructions_.end() ? nullptr : &it->second;
}

const GlyphConstruction* OpenTypeFace::HorizontalConstruction(std::uint16_t glyph_id) const noexcept {
  const auto it = horiz_constructions_.find(glyph_id);
  return it == horiz_constructions_.end() ? nullptr : &it->second;
}

std::shared_ptr<const GlyphOutline> OpenTypeFace::DecodeGlyphOutline(std::uint16_t glyph_id) const {
  if (glyph_id >= num_glyphs_) {
    return std::make_shared<const GlyphOutline>();
  }
  if (is_cff_) {
    return DecodeCffGlyph(glyph_id);
  }
  return DecodeTrueTypeGlyph(glyph_id, 0);
}

std::shared_ptr<const GlyphOutline> OpenTypeFace::DecodeCffGlyph(std::uint16_t glyph_id) const {
  if (glyph_id >= cff_charstrings_.size()) {
    return std::make_shared<const GlyphOutline>();
  }
  static const std::vector<std::span<const std::uint8_t>> kEmptySubrs;
  const std::vector<std::span<const std::uint8_t>>* local = &kEmptySubrs;
  if (!cff_fd_subrs_.empty()) {
    std::size_t fd = 0;
    if (glyph_id < cff_glyph_fd_.size()) {
      fd = cff_glyph_fd_[glyph_id];
    }
    if (fd < cff_fd_subrs_.size()) {
      local = &cff_fd_subrs_[fd].local_subrs;
    }
  }
  Type2Interpreter interp(cff_global_subrs_, *local);
  return interp.Execute(cff_charstrings_[glyph_id]);
}

std::shared_ptr<const GlyphOutline> OpenTypeFace::DecodeTrueTypeGlyph(std::uint16_t glyph_id, int depth) const {
  if (depth > 16 || glyph_id >= num_glyphs_) {
    return std::make_shared<const GlyphOutline>();
  }
  std::uint32_t g_start = 0;
  std::uint32_t g_end = 0;
  if (index_to_loc_format_ == 0) {
    const std::size_t p = loca_table_.offset + static_cast<std::size_t>(glyph_id) * 2;
    if (p + 4 > data_.size()) return std::make_shared<const GlyphOutline>();
    g_start = static_cast<std::uint32_t>(ReadU16(data_, p)) * 2U;
    g_end = static_cast<std::uint32_t>(ReadU16(data_, p + 2)) * 2U;
  } else {
    const std::size_t p = loca_table_.offset + static_cast<std::size_t>(glyph_id) * 4;
    if (p + 8 > data_.size()) return std::make_shared<const GlyphOutline>();
    g_start = ReadU32(data_, p);
    g_end = ReadU32(data_, p + 4);
  }
  if (g_end <= g_start || glyf_table_.offset + g_end > data_.size()) {
    return std::make_shared<const GlyphOutline>();
  }

  const std::size_t off = glyf_table_.offset + g_start;
  const std::size_t end = glyf_table_.offset + g_end;
  if (off + 10 > end) return std::make_shared<const GlyphOutline>();

  const std::int16_t num_contours = ReadI16(data_, off);
  OutlineRecorder rec;

  if (num_contours >= 0) {
    if (num_contours == 0) return rec.Finish();
    std::size_t p = off + 10;
    if (p + static_cast<std::size_t>(num_contours) * 2 + 2 > end) return rec.Finish();
    std::vector<std::uint16_t> end_pts(static_cast<std::size_t>(num_contours));
    for (int c = 0; c < num_contours; ++c) {
      end_pts[static_cast<std::size_t>(c)] = ReadU16(data_, p);
      p += 2;
    }
    const std::size_t total_pts = static_cast<std::size_t>(end_pts.back()) + 1;
    const std::uint16_t instr_len = ReadU16(data_, p);
    p += 2 + instr_len;
    if (p > end) return rec.Finish();

    std::vector<std::uint8_t> flags;
    flags.reserve(total_pts);
    while (flags.size() < total_pts && p < end) {
      const std::uint8_t f = data_[p++];
      flags.push_back(f);
      if ((f & 0x08U) != 0 && p < end) {
        const std::uint8_t rep = data_[p++];
        for (std::uint8_t r = 0; r < rep && flags.size() < total_pts; ++r) {
          flags.push_back(f);
        }
      }
    }
    if (flags.size() < total_pts) return rec.Finish();

    std::vector<float> xs(total_pts, 0.0F);
    std::vector<float> ys(total_pts, 0.0F);
    int cur = 0;
    for (std::size_t i = 0; i < total_pts; ++i) {
      const std::uint8_t f = flags[i];
      if ((f & 0x02U) != 0) {
        if (p >= end) return rec.Finish();
        const int d = data_[p++];
        cur += ((f & 0x10U) != 0) ? d : -d;
      } else if ((f & 0x10U) == 0) {
        if (p + 2 > end) return rec.Finish();
        cur += ReadI16(data_, p);
        p += 2;
      }
      xs[i] = static_cast<float>(cur);
    }
    cur = 0;
    for (std::size_t i = 0; i < total_pts; ++i) {
      const std::uint8_t f = flags[i];
      if ((f & 0x04U) != 0) {
        if (p >= end) return rec.Finish();
        const int d = data_[p++];
        cur += ((f & 0x20U) != 0) ? d : -d;
      } else if ((f & 0x20U) == 0) {
        if (p + 2 > end) return rec.Finish();
        cur += ReadI16(data_, p);
        p += 2;
      }
      ys[i] = static_cast<float>(cur);
    }

    std::size_t first_pt = 0;
    for (std::uint16_t end_pt : end_pts) {
      const std::size_t last_pt = end_pt;
      if (last_pt < first_pt || last_pt >= total_pts) break;
      const std::size_t count = last_pt - first_pt + 1;
      auto pt_x = [&](std::size_t k) { return xs[first_pt + (k % count)]; };
      auto pt_y = [&](std::size_t k) { return ys[first_pt + (k % count)]; };
      auto on_curve = [&](std::size_t k) { return (flags[first_pt + (k % count)] & 0x01U) != 0; };

      float start_x = 0.0F;
      float start_y = 0.0F;
      std::size_t start_idx = 0;
      if (on_curve(0)) {
        start_x = pt_x(0);
        start_y = pt_y(0);
        start_idx = 1;
      } else if (on_curve(count - 1)) {
        start_x = pt_x(count - 1);
        start_y = pt_y(count - 1);
        start_idx = 0;
      } else {
        start_x = 0.5F * (pt_x(count - 1) + pt_x(0));
        start_y = 0.5F * (pt_y(count - 1) + pt_y(0));
        start_idx = 0;
      }
      rec.MoveTo(start_x, start_y);

      std::size_t k = 0;
      while (k < count) {
        const std::size_t idx = (start_idx + k) % count;
        if (on_curve(idx)) {
          rec.LineTo(pt_x(idx), pt_y(idx));
          ++k;
        } else {
          const float cx = pt_x(idx);
          const float cy = pt_y(idx);
          const std::size_t next_idx = (start_idx + k + 1) % count;
          if (k + 1 < count && on_curve(next_idx)) {
            rec.QuadTo(cx, cy, pt_x(next_idx), pt_y(next_idx));
            k += 2;
          } else {
            const float mx = 0.5F * (cx + pt_x(next_idx));
            const float my = 0.5F * (cy + pt_y(next_idx));
            rec.QuadTo(cx, cy, mx, my);
            ++k;
          }
        }
      }
      rec.Close();
      first_pt = last_pt + 1;
    }
    return rec.Finish();
  }

  std::size_t p = off + 10;
  bool more = true;
  while (more && p + 4 <= end) {
    const std::uint16_t flags = ReadU16(data_, p);
    const std::uint16_t comp_gid = ReadU16(data_, p + 2);
    p += 4;
    float dx = 0.0F;
    float dy = 0.0F;
    if ((flags & 0x0001U) != 0) {
      if (p + 4 > end) break;
      dx = static_cast<float>(ReadI16(data_, p));
      dy = static_cast<float>(ReadI16(data_, p + 2));
      p += 4;
    } else {
      if (p + 2 > end) break;
      dx = static_cast<float>(static_cast<std::int8_t>(data_[p]));
      dy = static_cast<float>(static_cast<std::int8_t>(data_[p + 1]));
      p += 2;
    }
    float a = 1.0F;
    float b = 0.0F;
    float c = 0.0F;
    float d = 1.0F;
    if ((flags & 0x0008U) != 0) {
      if (p + 2 > end) break;
      a = d = static_cast<float>(ReadI16(data_, p)) / 16384.0F;
      p += 2;
    } else if ((flags & 0x0040U) != 0) {
      if (p + 4 > end) break;
      a = static_cast<float>(ReadI16(data_, p)) / 16384.0F;
      d = static_cast<float>(ReadI16(data_, p + 2)) / 16384.0F;
      p += 4;
    } else if ((flags & 0x0080U) != 0) {
      if (p + 8 > end) break;
      a = static_cast<float>(ReadI16(data_, p)) / 16384.0F;
      b = static_cast<float>(ReadI16(data_, p + 2)) / 16384.0F;
      c = static_cast<float>(ReadI16(data_, p + 4)) / 16384.0F;
      d = static_cast<float>(ReadI16(data_, p + 6)) / 16384.0F;
      p += 8;
    }
    const bool args_are_xy = (flags & 0x0002U) != 0;
    const auto comp = DecodeTrueTypeGlyph(comp_gid, depth + 1);
    if (comp) {
      auto tx = [&](float x, float y) { return a * x + c * y + (args_are_xy ? dx : 0.0F); };
      auto ty = [&](float x, float y) { return b * x + d * y + (args_are_xy ? dy : 0.0F); };
      for (const auto& cmd : comp->commands) {
        switch (cmd.op) {
          case OutlineCommand::Op::MoveTo:
            rec.MoveTo(tx(cmd.x1, cmd.y1), ty(cmd.x1, cmd.y1));
            break;
          case OutlineCommand::Op::LineTo:
            rec.LineTo(tx(cmd.x1, cmd.y1), ty(cmd.x1, cmd.y1));
            break;
          case OutlineCommand::Op::QuadTo:
            rec.QuadTo(tx(cmd.x1, cmd.y1), ty(cmd.x1, cmd.y1), tx(cmd.x2, cmd.y2), ty(cmd.x2, cmd.y2));
            break;
          case OutlineCommand::Op::CubicTo:
            rec.CubicTo(tx(cmd.x1, cmd.y1), ty(cmd.x1, cmd.y1), tx(cmd.x2, cmd.y2), ty(cmd.x2, cmd.y2),
                        tx(cmd.x3, cmd.y3), ty(cmd.x3, cmd.y3));
            break;
          case OutlineCommand::Op::Close:
            rec.Close();
            break;
        }
      }
    }
    more = (flags & 0x0020U) != 0;
  }
  return rec.Finish();
}

Path OpenTypeFace::BuildScaledPath(const GlyphOutline& outline, float font_size, Point baseline_origin) const {
  Path path;
  const float scale = font_size / static_cast<float>(units_per_em_);
  auto map = [&](float fx, float fy) -> Point {
    return {baseline_origin.x + fx * scale, baseline_origin.y - fy * scale};
  };
  for (const auto& cmd : outline.commands) {
    switch (cmd.op) {
      case OutlineCommand::Op::MoveTo:
        path.MoveTo(map(cmd.x1, cmd.y1));
        break;
      case OutlineCommand::Op::LineTo:
        path.LineTo(map(cmd.x1, cmd.y1));
        break;
      case OutlineCommand::Op::QuadTo:
        path.QuadraticTo(map(cmd.x1, cmd.y1), map(cmd.x2, cmd.y2));
        break;
      case OutlineCommand::Op::CubicTo:
        path.CubicTo(map(cmd.x1, cmd.y1), map(cmd.x2, cmd.y2), map(cmd.x3, cmd.y3));
        break;
      case OutlineCommand::Op::Close:
        path.Close();
        break;
    }
  }
  return path;
}

} // namespace huxerui::formula::detail

namespace huxerui::formula {

MathFont::MathFont(std::shared_ptr<const Data> data) : data_(std::move(data)) {}

MathFont MathFont::Default() {
  static const MathFont kDefault = []() -> MathFont {
    const auto embedded = detail::EmbeddedDefaultMathFontBytes();
    if (embedded.empty()) {
      return MathFont{};
    }
    auto parsed = detail::OpenTypeFace::Parse(embedded, nullptr);
    if (!parsed.Succeeded()) {
      return MathFont{};
    }
    auto data = std::make_shared<Data>();
    data->primary = std::move(parsed).Value();
    return MathFont(std::move(data));
  }();
  return kDefault;
}

Result<MathFont, std::string> MathFont::FromBytes(Bytes data) {
  if (data.empty()) {
    return Result<MathFont, std::string>::Failure("Font byte buffer is empty");
  }
  auto owned = std::make_shared<Bytes>(std::move(data));
  const std::span<const std::uint8_t> view(reinterpret_cast<const std::uint8_t*>(owned->data()), owned->size());
  auto parsed = detail::OpenTypeFace::Parse(view, owned);
  if (!parsed.Succeeded()) {
    return Result<MathFont, std::string>::Failure(parsed.Error());
  }
  auto font_data = std::make_shared<Data>();
  font_data->primary = std::move(parsed).Value();
  return Result<MathFont, std::string>::Success(MathFont(std::move(font_data)));
}

Result<MathFont, std::string> MathFont::FromFile(const File& file) {
  auto read_result = file.ReadBytes();
  if (!read_result.Succeeded()) {
    return Result<MathFont, std::string>::Failure("Failed to read font file");
  }
  return FromBytes(std::move(read_result).Value());
}

Result<MathFont, std::string> MathFont::FromResource(RawResource resource) {
  try {
    auto resources = UseService<Resources>();
    if (!resources) {
      return Result<MathFont, std::string>::Failure("Resources service is unavailable");
    }
    auto asset = resources->GetRawResource(resource);
    return FromBytes(asset.ReadBytes(true));
  } catch (const std::exception& ex) {
    return Result<MathFont, std::string>::Failure(ex.what());
  }
}

Result<MathFont, std::string> MathFont::WithVectorFallback(Bytes font_bytes) const {
  if (!data_ || !data_->primary) {
    return Result<MathFont, std::string>::Failure("Cannot attach a fallback face to an empty MathFont");
  }
  if (font_bytes.empty()) {
    return Result<MathFont, std::string>::Failure("Fallback font byte buffer is empty");
  }
  auto owned = std::make_shared<Bytes>(std::move(font_bytes));
  const std::span<const std::uint8_t> view(reinterpret_cast<const std::uint8_t*>(owned->data()), owned->size());
  auto parsed = detail::OpenTypeFace::Parse(view, owned);
  if (!parsed.Succeeded()) {
    return Result<MathFont, std::string>::Failure(parsed.Error());
  }
  auto next = std::make_shared<Data>(*data_);
  next->fallbacks.push_back(std::move(parsed).Value());
  return Result<MathFont, std::string>::Success(MathFont(std::move(next)));
}

bool MathFont::HasValue() const noexcept {
  return data_ != nullptr && data_->primary != nullptr;
}

std::string_view MathFont::FamilyName() const noexcept {
  if (!HasValue()) {
    return {};
  }
  return data_->primary->FamilyName();
}

} // namespace huxerui::formula
