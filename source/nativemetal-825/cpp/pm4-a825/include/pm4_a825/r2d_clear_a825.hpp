// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) r2d (A2D BLIT) buffer-clear PM4 emitter.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan (A8XX):
//   tu_clear_blit.cc:283-301    r2d_coords
//   tu_clear_blit.cc:303-379    r2d_clear_value
//   tu_clear_blit.cc:587-603    r2d_dst_buffer
//   tu_clear_blit.cc:605-697    r2d_setup_common
//   tu_clear_blit.cc:728-756    r2d_run (CP_BLIT BLIT_OP_SCALE)
//   tu_clear_blit.cc:2461-2509  tu6_clear_lrz  (the LRZ slow clear: 2× r2d Z16 buffer clear on A7XX+)
// and cross-checked against the gallium second source
//   src/gallium/drivers/freedreno/a6xx/fd6_blitter.cc:826-877  clear_lrz_setup
//   src/gallium/drivers/freedreno/a6xx/fd6_blitter.cc:672-777  emit_blit_setup / emit_clear_color
//
// Why this module exists: T2.10's concurrent-binning handshake leaves the LRZ buffer itself
// un-cleared; tu6_clear_lrz is the only path that writes it (LRZ is not a render target, so it
// cannot be cleared by a draw or a CCU resolve). struct fd_lrz_layout allocates 2 buffers on
// A7XX+, hence 2 clears back to back.
//
// Scope limits (deliberate):
//   * buffer (linear) destinations only -- the image / tiled / UBWC variants of the r2d path
//     (r2d_src, r2d_dst, fixup_src_format, is_src_yuv) are not ported;
//   * the caller owns the FD_CACHE_CLEAN event before the clears and the
//     CCU_CLEAN_COLOR|CACHE_INVALIDATE|WAIT_FOR_IDLE flush afterwards (tu6_clear_lrz sets the
//     cache flush bits but emits them at the next flush point, not here);
//   * RB_DBG_ECO_CNTL_blit switching and the blit_wfi_quirk WFI inside r2d_run are caller-side
//     (device magic / props), because they are not per-clear constants;
//   * D24S8 partial clears (PIXEL_OP_BLENDING + factor masks) are accepted as inputs but the
//     aspect -> pixel_op mapping is the caller's job, exactly like the D24S8 clear_mask mapping
//     in blit_emit_a825.
//
// Every entry point validates its arguments and reserves the exact dword count through
// IbWriter::ensure_budget() before writing, so a refused call leaves the IB untouched.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// Exact dword counts (segment preamble excluded).
constexpr uint32_t kA825R2dPixelCntlDwords = 2u;   // RB_A2D_PIXEL_CNTL pkt4 (reg 0x8c01)
constexpr uint32_t kA825R2dBltCntlDwords = 4u;     // RB_A2D_BLT_CNTL (0x8c00) + GRAS_A2D_BLT_CNTL (0x8500)
constexpr uint32_t kA825R2dTpl1Dwords = 2u;        // TPL1_A2D_BLT_CNTL (0xb2d2), A7XX+
constexpr uint32_t kA825R2dOutputInfoDwords = 2u;  // SP_A2D_OUTPUT_INFO (0xa9bf)
constexpr uint32_t kA825R2dSetupDwords =
    kA825R2dPixelCntlDwords + kA825R2dBltCntlDwords + kA825R2dTpl1Dwords + kA825R2dOutputInfoDwords; // 10
constexpr uint32_t kA825R2dClearColorDwords = 5u;  // RB_A2D_CLEAR_COLOR_DW0..DW3 pkt4 (reg 0x8c2c)
constexpr uint32_t kA825R2dDstBufferDwords = 7u;    // INFO (0x8c17) + BASE 64-bit (0x8c18) + PITCH (0x8c1a)
constexpr uint32_t kA825R2dCoordsDwords = 4u;       // GRAS_A2D_DEST_TL (0x8505) + GRAS_A2D_DEST_BR (0x8506)
constexpr uint32_t kA825R2dBlitDwords = 2u;         // CP_BLIT(1) BLIT_OP_SCALE
constexpr uint32_t kA825R2dBufferClearDwords =
    kA825R2dSetupDwords + kA825R2dClearColorDwords + kA825R2dDstBufferDwords + kA825R2dCoordsDwords +
    kA825R2dBlitDwords; // 28

constexpr uint32_t kA825R2dMaxCoord = 0x3FFFu;   // 14-bit x/y in GRAS_A2D_DEST_TL/BR
constexpr uint32_t kA825R2dMaxPitch = 0x3FFFFFu; // (pitch >> 6) must fit 16 bits
constexpr uint32_t kA825R2dMaxFormat = 0x7Fu;    // 7-bit COLOR_FORMAT field
constexpr uint32_t kA825R2dMaxSwap = 3u;         // COLOR_SWAP 2 bits

// r2d_setup_common inputs (the register values are the caller's format decision; the mapping
// PIPE_FORMAT -> FMT6 / ifmt lives in the fdl layer, not here).
// Raw 32-bit fields (not C++ enum-typed): the encoders below validate the range first, and a
// memset-to-refusal path must not leave an out-of-range enum value in memory (UBSan).
struct A825R2dSetup {
    uint32_t color_format = FMT6_16_UNORM;
    uint32_t ifmt = R2D_FLOAT32;
    uint32_t ifmt_type = OUTPUT_IFMT_2D_FLOAT;
    uint32_t rotate = ROTATE_0;
    bool solid_color = true;
    bool scissor = false;
    bool is_src_yuv = false;
    bool srgb = false;
    bool half_precision = false;
    uint32_t mask = 0xFu;
};

// r2d_dst_buffer inputs.
struct A825R2dDst {
    uint32_t color_format = FMT6_16_UNORM;
    uint32_t color_swap = WZYX;
    bool srgb = false;
    uint64_t base = 0;
    // Byte pitch exactly as Mesa passes it: A6XX_RB_A2D_DEST_BUFFER_PITCH shifts it right by 6, so
    // the units are 64 bytes and the field is a plain right shift. Mesa's own call sites are lossless
    // (tu6_clear_lrz passes lrz_pitch * 2 >= 128 B, tu6_dirty_lrz_fc passes sizeof(fc1) = 4096 B);
    // a caller passing < 64 B would truncate to 0 and lose the pitch, which is why this is
    // documented rather than clamped. Correction (2026-12-31): an earlier version of this comment
    // claimed tu6_dirty_lrz_fc passes a sub-64-byte pitch - it does not, sizeof(fc1) is 4096.
    uint32_t pitch_bytes = 0;
};

// r2d_coords destination rect (inclusive bottom-right, as GRAS_A2D_DEST_BR stores it).
struct A825R2dRect {
    uint32_t x0 = 0;
    uint32_t y0 = 0;
    uint32_t x1 = 0;
    uint32_t y1 = 0;
};

// One full r2d buffer clear: setup -> clear color -> dst buffer -> coords -> CP_BLIT.
struct A825R2dBufferClear {
    A825R2dSetup setup;
    A825R2dDst dst;
    A825R2dRect rect;
    uint32_t clear[4] = {0, 0, 0, 0};
};

// tu_quantize_float32_for_unorm_depth(v, 16): round onto the 16-bit unorm grid, returned as float.
// Non-negative clamp to [0, 1]; NaN maps to 0.
float a825_quantize_unorm16(float v);

// fui(a825_quantize_unorm16(depth)) -- the value tu6_clear_lrz puts in RB_A2D_CLEAR_COLOR_DW0.
uint32_t a825_z16_clear_dword(float depth);

// r2d_setup_common: RB_A2D_PIXEL_CNTL, RB_A2D_BLT_CNTL, GRAS_A2D_BLT_CNTL, TPL1_A2D_BLT_CNTL,
// SP_A2D_OUTPUT_INFO. The RB and GRAS BLT_CNTL dwords are asserted equal.
EmitStatus emit_a825_r2d_setup(IbWriter &writer, const A825R2dSetup &setup);

// r2d_clear_value tail: RB_A2D_CLEAR_COLOR_DW0..DW3 (always 4 dwords, even for Z16).
EmitStatus emit_a825_r2d_clear_color(IbWriter &writer, const uint32_t values[4]);

// r2d_dst_buffer: RB_A2D_DEST_BUFFER_INFO / _BASE (64-bit) / _PITCH.
EmitStatus emit_a825_r2d_dst_buffer(IbWriter &writer, const A825R2dDst &dst);

// r2d_coords (destination only; Mesa skips the SRC_* registers when src == blt_no_coord).
EmitStatus emit_a825_r2d_coords(IbWriter &writer, const A825R2dRect &rect);

// r2d_run: CP_BLIT(1) with the given op (BLIT_OP_SCALE for every r2d clear).
EmitStatus emit_a825_r2d_blit(IbWriter &writer, uint32_t op = BLIT_OP_SCALE);

// Full single-buffer clear, exactly kA825R2dBufferClearDwords dwords.
EmitStatus emit_a825_r2d_buffer_clear(IbWriter &writer, const A825R2dBufferClear &clear);

// tu6_clear_lrz inputs.
struct A825LrzClear {
    uint64_t lrz_va = 0;         // image iova + lrz_layout.lrz_offset (buffer 0)
    uint64_t lrz_buffer_size = 0;// lrz_layout.lrz_buffer_size (only used when buffers > 1)
    uint32_t buffers = 2;        // CHIP >= A7XX ? 2 : 1
    uint32_t lrz_pitch = 0;      // lrz_layout.lrz_pitch, in 2-byte units (bytes = pitch * 2)
    uint32_t lrz_height = 0;     // lrz_layout.lrz_height * vk.array_layers
    uint32_t clear[4] = {0, 0, 0, 0}; // DW0 = a825_z16_clear_dword(depth); DW1..DW3 = 0
};

// tu6_clear_lrz: `buffers` back-to-back r2d Z16 buffer clears at lrz_va + i * lrz_buffer_size,
// width = lrz_pitch (2-byte units), height = lrz_height. Total dwords = buffers * 28.
EmitStatus emit_a825_lrz_clear(IbWriter &writer, const A825LrzClear &clear);

} // namespace nm::pm4::a825
