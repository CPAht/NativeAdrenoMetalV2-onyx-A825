// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) sysmem A2D clear emitter — S5.
//
// Gen8 (A8XX) specific facts enforced here (never the A740/A750 or A830 values):
//   * GRAS_A2D_* registers live in the A8XX bank 0x8500..0x8508, NOT 0x8400..;
//   * TPL1_A2D_BLT_CNTL is the A8XX variant (no start_offset_texels field);
//   * SP_A2D_OUTPUT_INFO uses the A7XX-and-later template instance (0xa9bf);
//   * RB_A2D_* stays on the shared 0x8c00.. bank (A6XX names, B0 hardware);
//   * only a linear (TILE6_LINEAR) RGBA8_UNORM destination, 1x sample, no UBWC.
//
// No A740/A750 GMEM/tile/UBWC/GOP constant and no K90 (A830) 12 MiB / 6 CCU /
// 3 slice value is referenced.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// Destination formats implemented by this v1 sysmem A2D clear emitter.
enum class A825ClearFormat : uint16_t {
    Rgba8Unorm = 0, // FMT6_8_8_8_8_UNORM, 4 bytes per pixel, linear pitch
};

// One linear sysmem colour target to clear with RB_A2D / GRAS_A2D / TPL1_A2D.
struct SysmemClearDesc {
    uint64_t va = 0;           // pixel base GPU VA, 64-byte aligned
    uint32_t width = 0;        // pixels, 1..NM_A825_TILE_MAX_W
    uint32_t height = 0;       // pixels, 1..NM_A825_TILE_MAX_H
    uint32_t stride_bytes = 0; // row pitch, 64-byte aligned, >= width * 4, (stride >> 6) <= 0xFFFF
    A825ClearFormat format = A825ClearFormat::Rgba8Unorm;
    float r = 0.0f; // linear UNORM colour components, clamped to [0, 1]
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
    bool srgb = false; // apply linear->sRGB transfer to RGB before packing R2D_UNORM8
};

// Number of dwords a single emit_sysmem_a2d_clear() appends (preamble excluded).
// 2 (marker) + 2 (RB pixel cntl) + 2 (RB blt cntl) + 2 (GRAS blt cntl) +
// 2 (TPL1 blt cntl) + 2 (SP output info) + 5 (clear colour x4) +
// 5 (dest info + lo/hi + pitch) + 4 (flag buffer base x3) + 3 (dest TL/BR) +
// 5 (src window x4) + 3 (scissor TL/BR) + 2 (CP_BLIT) = 39.
constexpr uint32_t kA825A2DClearDwords = 39u;

// Returns EmitStatus::Ok when `d` is a legal linear RGBA8 clear target.
EmitStatus validate_sysmem_clear(const SysmemClearDesc &d);

// Emits one full-surface solid-colour A2D clear. The writer must have an open
// segment; ensure_budget() is called first so a refused split never leaves a
// half-written packet sequence behind.
EmitStatus emit_sysmem_a2d_clear(IbWriter &writer, const SysmemClearDesc &d);

// Pure colour packing helper (exposed for tests / callers that feed a fixed ref).
void pack_clear_color_rgba8(const SysmemClearDesc &d, uint32_t out_dw[4]);

} // namespace nm::pm4::a825