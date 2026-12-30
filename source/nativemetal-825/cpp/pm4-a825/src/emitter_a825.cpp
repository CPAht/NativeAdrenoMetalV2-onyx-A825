// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) sysmem A2D clear emitter implementation (S5).
#include "pm4_a825/emitter_a825.hpp"

#include <bit>
#include <cmath>

namespace nm::pm4::a825 {

namespace {

// Linear -> sRGB transfer used before packing UNORM8 when the target is sRGB.
float linear_to_srgb_f32(float c) {
    if (!(c > 0.0f)) return 0.0f;
    if (c >= 1.0f) return 1.0f;
    return (c <= 0.0031308f) ? (c * 12.92f) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
}

uint32_t f32_to_unorm8(float c) {
    if (!(c > 0.0f)) return 0u; // also maps NaN to 0
    if (c >= 1.0f) return 255u;
    const long v = std::lround(c * 255.0f);
    if (v <= 0) return 0u;
    if (v >= 255) return 255u;
    return static_cast<uint32_t>(v);
}

constexpr uint32_t kDestVaAlignBytes = 64u;
constexpr uint32_t kPitchAlignBytes = 64u;
constexpr uint32_t kMaxPitchRatio = 0xFFFFu; // pitch field is 16 bits wide, in 64-byte units

} // namespace

EmitStatus validate_sysmem_clear(const SysmemClearDesc &d) {
    if (d.format != A825ClearFormat::Rgba8Unorm) return EmitStatus::InvalidArgument;
    if (d.width == 0u || d.height == 0u) return EmitStatus::InvalidArgument;
    if (d.width > NM_A825_TILE_MAX_W || d.height > NM_A825_TILE_MAX_H) return EmitStatus::InvalidArgument;
    if (d.va == 0u || (d.va & (kDestVaAlignBytes - 1u)) != 0u) return EmitStatus::InvalidArgument;
    if (d.stride_bytes == 0u || (d.stride_bytes & (kPitchAlignBytes - 1u)) != 0u) return EmitStatus::InvalidArgument;
    if (d.stride_bytes < d.width * 4u) return EmitStatus::InvalidArgument;
    if ((d.stride_bytes >> 6) > kMaxPitchRatio) return EmitStatus::InvalidArgument;
    return EmitStatus::Ok;
}

void pack_clear_color_rgba8(const SysmemClearDesc &d, uint32_t out_dw[4]) {
    // A2D solid clears always use the non-sRGB R2D_UNORM8 ifmt; sRGB output is
    // produced by encoding the RGB channels on the CPU first (same rule as Turnip).
    float r = d.r;
    float g = d.g;
    float b = d.b;
    if (d.srgb) {
        r = linear_to_srgb_f32(r);
        g = linear_to_srgb_f32(g);
        b = linear_to_srgb_f32(b);
    }
    out_dw[0] = f32_to_unorm8(r);
    out_dw[1] = f32_to_unorm8(g);
    out_dw[2] = f32_to_unorm8(b);
    out_dw[3] = f32_to_unorm8(d.a);
}

EmitStatus emit_sysmem_a2d_clear(IbWriter &writer, const SysmemClearDesc &d) {
    EmitStatus st = validate_sysmem_clear(d);
    if (st != EmitStatus::Ok) return st;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;

    // Reserve room for the whole sequence so a mid-sequence capacity refusal
    // can never leave half a clear programmed into the IB.
    st = writer.ensure_budget(kA825A2DClearDwords);
    if (st != EmitStatus::Ok) return st;

    // 1. CP_SET_MARKER(RM6_BLIT2DSCALE)
    const uint32_t marker = A6XX_CP_SET_MARKER_0_MODE(RM6_BLIT2DSCALE);
    st = writer.pkt7(CP_SET_MARKER, &marker, 1u);
    if (st != EmitStatus::Ok) return st;

    // 2. Select the 2D blt pipe with pixel processing disabled.
    st = writer.reg32(A6XX_RB_A2D_PIXEL_CNTL(.pixel_op = PIXEL_OP_DISABLED));
    if (st != EmitStatus::Ok) return st;

    // 3. Solid-colour 2D blt, RGBA8 UNORM, all 4 channels, 2D raster mode.
    st = writer.reg32(A6XX_RB_A2D_BLT_CNTL(
        .rotate = ROTATE_0, .solid_color = true, .color_format = FMT6_8_8_8_8_UNORM,
        .mask = 0xFu, .ifmt = R2D_UNORM8, .raster_mode = TYPE_TILED));
    if (st != EmitStatus::Ok) return st;

    // 4. Gen8 GRAS A2D bank (0x8500..), NOT the A6XX/A7XX 0x8400 bank.
    st = writer.reg32(GRAS_A2D_BLT_CNTL(
        A8XX, .rotate = ROTATE_0, .solid_color = true, .color_format = FMT6_8_8_8_8_UNORM,
        .mask = 0xFu, .ifmt = R2D_UNORM8, .raster_mode = TYPE_TILED));
    if (st != EmitStatus::Ok) return st;

    // 5. Gen8 TPL1 A2D variant: no start_offset_texels field exists on A8XX.
    st = writer.reg32(TPL1_A2D_BLT_CNTL(A8XX, .type = A6XX_TEX_2D));
    if (st != EmitStatus::Ok) return st;

    // 6. SP A2D output info: A7XX-and-later template instance (REG 0xa9bf).
    st = writer.reg32(SP_A2D_OUTPUT_INFO(
        A7XX, .half_precision = false, .ifmt_type = OUTPUT_IFMT_2D_FLOAT,
        .color_format = FMT6_8_8_8_8_UNORM, .mask = 0xFu));
    if (st != EmitStatus::Ok) return st;

    // 7. Clear colour: one UNORM8 byte per dword for R2D_UNORM8.
    uint32_t clear_dw[4] = {0u, 0u, 0u, 0u};
    pack_clear_color_rgba8(d, clear_dw);
    st = writer.pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, clear_dw, 4u);
    if (st != EmitStatus::Ok) return st;

    // 8. Linear destination: INFO @0x8c17, BASE_LO/HI @0x8c18/19, PITCH @0x8c1a.
    const auto dst_info = A6XX_RB_A2D_DEST_BUFFER_INFO(
        .color_format = FMT6_8_8_8_8_UNORM, .tile_mode = TILE6_LINEAR, .color_swap = WZYX,
        .flags = false, .srgb = false);
    const auto dst_pitch = A6XX_RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch = d.stride_bytes);
    const uint32_t dst_regs[4] = {
        static_cast<uint32_t>(dst_info.value),
        static_cast<uint32_t>(d.va & 0xFFFFFFFFu),
        static_cast<uint32_t>((d.va >> 32) & 0xFFFFFFFFu),
        static_cast<uint32_t>(dst_pitch.value),
    };
    st = writer.pkt4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, dst_regs, 4u);
    if (st != EmitStatus::Ok) return st;

    // 9. No UBWC flag buffer for linear destinations.
    const uint32_t flag_regs[3] = {0u, 0u, 0u};
    st = writer.pkt4(REG_A6XX_RB_A2D_DEST_FLAG_BUFFER_BASE, flag_regs, 3u);
    if (st != EmitStatus::Ok) return st;

    // 10. Destination rectangle [0, 0] .. [w-1, h-1] (A8XX 0x8505/0x8506).
    const auto dest_tl = GRAS_A2D_DEST_TL(A8XX, .x = 0u, .y = 0u);
    const auto dest_br = GRAS_A2D_DEST_BR(A8XX, .x = d.width - 1u, .y = d.height - 1u);
    const uint32_t dest_rect[2] = {static_cast<uint32_t>(dest_tl.value), static_cast<uint32_t>(dest_br.value)};
    st = writer.pkt4(REG_A8XX_GRAS_A2D_DEST_TL, dest_rect, 2u);
    if (st != EmitStatus::Ok) return st;

    // 11. Source window [0, 0] .. [w-1, h-1] (A8XX 0x8501..0x8504).
    const auto src_xmin = GRAS_A2D_SRC_XMIN(A8XX, .gras_a2d_src_xmin = 0);
    const auto src_xmax = GRAS_A2D_SRC_XMAX(A8XX, .gras_a2d_src_xmax = static_cast<int32_t>(d.width - 1u));
    const auto src_ymin = GRAS_A2D_SRC_YMIN(A8XX, .gras_a2d_src_ymin = 0);
    const auto src_ymax = GRAS_A2D_SRC_YMAX(A8XX, .gras_a2d_src_ymax = static_cast<int32_t>(d.height - 1u));
    const uint32_t src_win[4] = {
        static_cast<uint32_t>(src_xmin.value), static_cast<uint32_t>(src_xmax.value),
        static_cast<uint32_t>(src_ymin.value), static_cast<uint32_t>(src_ymax.value),
    };
    st = writer.pkt4(REG_A8XX_GRAS_A2D_SRC_XMIN, src_win, 4u);
    if (st != EmitStatus::Ok) return st;

    // 12. Scissor [0, 0] .. [w-1, h-1] (A8XX 0x8507/0x8508).
    const auto sc_tl = GRAS_A2D_SCISSOR_TL(A8XX, .x = 0u, .y = 0u);
    const auto sc_br = GRAS_A2D_SCISSOR_BR(A8XX, .x = d.width - 1u, .y = d.height - 1u);
    const uint32_t scissor[2] = {static_cast<uint32_t>(sc_tl.value), static_cast<uint32_t>(sc_br.value)};
    st = writer.pkt4(REG_A8XX_GRAS_A2D_SCISSOR_TL, scissor, 2u);
    if (st != EmitStatus::Ok) return st;

    // 13. Execute the blit.
    const uint32_t blit = static_cast<uint32_t>(CP_BLIT_0(.op = BLIT_OP_SCALE).value);
    return writer.pkt7(CP_BLIT, &blit, 1u);
}

} // namespace nm::pm4::a825