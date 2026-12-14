#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <huxerui/formula/layout.h>
#include <huxerui/geometry.h>
#include <huxerui/vector.h>

namespace huxerui::formula {
namespace detail {

std::span<const std::uint8_t> EmbeddedDefaultMathFontBytes() noexcept;

struct MathConstants {
  float script_scale = 0.70F;
  float script_script_scale = 0.50F;
  float delimited_sub_formula_min_height = 1.50F;
  float display_operator_min_height = 1.40F;

  float axis_height = 0.25F;
  float accent_base_height = 0.45F;
  float flattened_accent_base_height = 0.66F;

  float subscript_shift_down = 0.25F;
  float subscript_top_max = 0.40F;
  float subscript_baseline_drop_min = 0.20F;
  float superscript_shift_up = 0.41F;
  float superscript_shift_up_cramped = 0.35F;
  float superscript_bottom_min = 0.11F;
  float superscript_baseline_drop_max = 0.38F;
  float sub_superscript_gap_min = 0.16F;
  float superscript_bottom_max_with_subscript = 0.40F;
  float space_after_script = 0.055F;

  float upper_limit_gap_min = 0.20F;
  float upper_limit_baseline_rise_min = 0.11F;
  float lower_limit_gap_min = 0.17F;
  float lower_limit_baseline_drop_min = 0.60F;

  float stack_top_shift_up = 0.44F;
  float stack_top_display_style_shift_up = 0.68F;
  float stack_bottom_shift_down = 0.34F;
  float stack_bottom_display_style_shift_down = 0.69F;
  float stack_gap_min = 0.12F;
  float stack_display_style_gap_min = 0.28F;

  float fraction_numerator_shift_up = 0.39F;
  float fraction_numerator_display_style_shift_up = 0.68F;
  float fraction_denominator_shift_down = 0.34F;
  float fraction_denominator_display_style_shift_down = 0.69F;
  float fraction_numerator_gap_min = 0.04F;
  float fraction_num_display_style_gap_min = 0.12F;
  float fraction_rule_thickness = 0.04F;
  float fraction_denominator_gap_min = 0.04F;
  float fraction_denom_display_style_gap_min = 0.12F;

  float overbar_vertical_gap = 0.12F;
  float overbar_rule_thickness = 0.04F;
  float overbar_extra_ascender = 0.04F;
  float underbar_vertical_gap = 0.12F;
  float underbar_rule_thickness = 0.04F;
  float underbar_extra_descender = 0.04F;

  float radical_vertical_gap = 0.05F;
  float radical_display_style_vertical_gap = 0.15F;
  float radical_rule_thickness = 0.04F;
  float radical_extra_ascender = 0.04F;
  float radical_kern_before_degree = 0.28F;
  float radical_kern_after_degree = -0.55F;
  float radical_degree_bottom_raise_percent = 0.60F;

  float min_connector_overlap = 0.025F;
};

struct GlyphVariant {
  std::uint16_t glyph_id = 0;
  float advance_em = 0.0F;
};

struct GlyphAssemblyPart {
  std::uint16_t glyph_id = 0;
  float start_connector_em = 0.0F;
  float end_connector_em = 0.0F;
  float full_advance_em = 0.0F;
  bool is_extender = false;
};

struct GlyphAssembly {
  float italics_correction_em = 0.0F;
  std::vector<GlyphAssemblyPart> parts;
};

struct GlyphConstruction {
  std::vector<GlyphVariant> variants;
  std::optional<GlyphAssembly> assembly;
};

struct OutlineCommand {
  enum class Op : std::uint8_t {
    MoveTo,
    LineTo,
    QuadTo,
    CubicTo,
    Close,
  };
  Op op = Op::MoveTo;
  float x1 = 0.0F;
  float y1 = 0.0F;
  float x2 = 0.0F;
  float y2 = 0.0F;
  float x3 = 0.0F;
  float y3 = 0.0F;
};

struct GlyphOutline {
  std::vector<OutlineCommand> commands;
  float min_x = 0.0F;
  float min_y = 0.0F;
  float max_x = 0.0F;
  float max_y = 0.0F;
  bool has_ink = false;
};

struct GlyphMetrics {
  float advance_em = 0.0F;
  float ascent_em = 0.0F;
  float descent_em = 0.0F;
  float italic_correction_em = 0.0F;
  std::optional<float> top_accent_em;
  float min_x_em = 0.0F;
  float max_x_em = 0.0F;
};

class OpenTypeFace final {
public:
  static Result<std::shared_ptr<const OpenTypeFace>, std::string> Parse(std::span<const std::uint8_t> bytes,
                                                                        std::shared_ptr<const void> owner);

  std::string_view FamilyName() const noexcept { return family_name_; }
  std::uint16_t UnitsPerEm() const noexcept { return units_per_em_; }
  float AscentEm() const noexcept { return ascent_em_; }
  float DescentEm() const noexcept { return descent_em_; }
  const MathConstants& Constants() const noexcept { return constants_; }

  std::uint16_t LookupGlyph(char32_t codepoint) const noexcept;
  GlyphMetrics GetGlyphMetrics(std::uint16_t glyph_id) const;
  std::shared_ptr<const GlyphOutline> GetGlyphOutline(std::uint16_t glyph_id) const;

  const GlyphConstruction* VerticalConstruction(std::uint16_t glyph_id) const noexcept;
  const GlyphConstruction* HorizontalConstruction(std::uint16_t glyph_id) const noexcept;

  Path BuildScaledPath(const GlyphOutline& outline, float font_size, Point baseline_origin) const;

private:
  struct TableSlice {
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
  };

  struct CmapFormat4Segment {
    std::uint16_t start = 0;
    std::uint16_t end = 0;
    std::int16_t delta = 0;
    std::uint16_t range_offset = 0;
    std::uint32_t range_offset_pos = 0;
  };

  struct CmapFormat12Group {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t start_glyph = 0;
  };

  struct CffSubrData {
    std::vector<std::span<const std::uint8_t>> local_subrs;
  };

  std::shared_ptr<const GlyphOutline> DecodeGlyphOutline(std::uint16_t glyph_id) const;
  std::shared_ptr<const GlyphOutline> DecodeCffGlyph(std::uint16_t glyph_id) const;
  std::shared_ptr<const GlyphOutline> DecodeTrueTypeGlyph(std::uint16_t glyph_id, int depth) const;

  std::shared_ptr<const void> owner_;
  std::span<const std::uint8_t> data_;
  std::string family_name_;
  std::uint16_t units_per_em_ = 1000;
  float ascent_em_ = 0.8F;
  float descent_em_ = 0.2F;
  std::uint16_t num_glyphs_ = 0;
  std::uint16_t num_hmetrics_ = 0;
  std::int16_t index_to_loc_format_ = 0;
  std::vector<float> advance_em_;

  std::vector<CmapFormat4Segment> cmap4_segments_;
  std::vector<CmapFormat12Group> cmap12_groups_;

  MathConstants constants_;
  std::unordered_map<std::uint16_t, float> italic_corrections_;
  std::unordered_map<std::uint16_t, float> top_accents_;
  std::unordered_map<std::uint16_t, GlyphConstruction> vert_constructions_;
  std::unordered_map<std::uint16_t, GlyphConstruction> horiz_constructions_;

  bool is_cff_ = false;
  std::vector<std::span<const std::uint8_t>> cff_charstrings_;
  std::vector<std::span<const std::uint8_t>> cff_global_subrs_;
  std::vector<CffSubrData> cff_fd_subrs_;
  std::vector<std::uint8_t> cff_glyph_fd_;

  TableSlice loca_table_{};
  TableSlice glyf_table_{};

  mutable std::mutex outline_mutex_;
  mutable std::unordered_map<std::uint16_t, std::shared_ptr<const GlyphOutline>> outline_cache_;
};

} // namespace detail

struct MathFont::Data {
  std::shared_ptr<const detail::OpenTypeFace> primary;
  std::vector<std::shared_ptr<const detail::OpenTypeFace>> fallbacks;
};

namespace detail {

struct FontAccess {
  static std::shared_ptr<const OpenTypeFace> Primary(const MathFont& font) noexcept {
    return font.data_ ? font.data_->primary : nullptr;
  }
  static const std::vector<std::shared_ptr<const OpenTypeFace>>& Fallbacks(const MathFont& font) noexcept {
    static const std::vector<std::shared_ptr<const OpenTypeFace>> kEmpty;
    return font.data_ ? font.data_->fallbacks : kEmpty;
  }
  static const void* Identity(const MathFont& font) noexcept {
    return font.data_.get();
  }
};

} // namespace detail
} // namespace huxerui::formula
