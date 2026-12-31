// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) LRZ buffer layout.
//
// Transcribed from Mesa 85fda3b36405:
//   src/freedreno/fdl/freedreno_lrz_layout.h:118-240   fdl6_lrz_layout_init<A8XX>
//   src/freedreno/fdl/freedreno_lrz_layout.h:56-75     fdl6_lrz_get_fc_size<A8XX>
//   src/freedreno/common/freedreno_lrz.h:112-190       fd_lrzfc_layout<A8XX> (FC_SIZE 2048, 32576 B total)
//   src/freedreno/vulkan/tu_clear_blit.cc:2463-2505    tu6_clear_lrz (what the numbers are for)
//   src/freedreno/vulkan/tu_lrz.cc:134-150             GRAS_LRZ_BUFFER_BASE pitch = lrz_pitch * 2
//
// Why this is a separate module: `lrz_emit_a825` takes `pitch`, `array_pitch` and
// `double_buffer_pitch` as caller inputs (correctly - they come from fdl), but nothing in this
// repo computed them, so nothing could reach the LRZ path end to end. This is that missing layer:
// pure arithmetic on the image extent, unit-testable without hardware, and the *only* part of
// `tu6_clear_lrz` that does not need the 2D engine.
//
// Scope (deliberate, mirrors the transcription):
//   * A8XX branch of `fdl6_lrz_layout_init` only; A6XX/A7XX do not have the block table.
//   * `num_slices` is a device property (A825/SM8735: 2). The block table is indexed by
//     `num_slices - 1` and by `ffs(samples) - 1`, exactly as Mesa does.
//   * FDM offset (`extra_width/extra_height`) accepted because it changes the extent, but our
//     caller passes 0 - we do not implement QCOM_fragment_density_map_offset.
//   * NOT transcribed: `tu6_calculate_lrz_state` (the register-value derivation that consumes
//     these numbers), `tu6_dirty_lrz_fc`, and the 2D-engine clear itself (`r2d_ops`).
//
// Honesty: these are *layout* numbers, not silicon behaviour. The 16384-row "clear in one go"
// bail-out is Mesa's own constraint and is reproduced, not invented.
#pragma once

#include <cstdint>

namespace nm::pm4::a825 {

// fd_lrzfc_layout<A8XX>::FC_SIZE — per-buffer fast-clear bitmap limit.
constexpr uint32_t kA825LrzFcSizeLimit = 2048u;
// sizeof(fd_lrzfc_layout<A8XX>) = 32584 (0x7F48), which is what Mesa adds to `lrz_size`
// (freedreno_lrz_layout.h:230 `lrz_size += sizeof(fd_lrzfc_layout<CHIP>)`).
//
// This was 32576 until T2.23 and that was *wrong*: 4096(fc1) + 4096(fc2) + metadata + 4096
// (wrdisbuf) + 16192 (compmaskidx). The metadata part is not 4096 but 4104, because the anonymous
// struct inside it is 8 bytes wider than the `metadata[4096]` union member it aliases:
//   buffer[2] = 2 x 1028 (each: dir 4 + pad 47 + pad-to-4 + view 4 + view_2 1 + pad 3 +
//   depth_clear_val 4 + pad 4 + 960) = 2056, + bv(4)+60+960 + br(4)+60+960 = 4104.
// (The extra byte per buffer comes from `uint32_t gras_lrz_depth_view` needing 4-byte alignment
// *inside the nested, non-packed struct* -- `PACKED` on the outer struct does not pack the inner
// type.) Verified by reproducing fd_lrzfc_layout<A7XX> with the same method and checking it against
// Mesa's own static_asserts: sizeof == 0x1800 and fc2 @ 0x1000 both hold.
constexpr uint32_t kA825LrzFcLayoutBytes = 32584u;

// Field offsets inside that layout (bytes). Only these four are consumed by the emitters:
// tu_lrz.cc:766-795 reads `br_cur_buffer` and both `buffer[i].depth_clear_val`, and
// tu6_dirty_lrz_fc writes `fc1`/`fc2` at their own base.
constexpr uint32_t kA825LrzFcOffsetFc1 = 0u;
constexpr uint32_t kA825LrzFcOffsetFc2 = 4096u;
constexpr uint32_t kA825LrzFcOffsetMetadata = 8192u;
constexpr uint32_t kA825LrzFcOffsetDepthClearVal0 = 8252u;
constexpr uint32_t kA825LrzFcOffsetDepthClearVal1 = 9280u;
constexpr uint32_t kA825LrzFcOffsetBvCurBuffer = 10248u;
constexpr uint32_t kA825LrzFcOffsetBrCurBuffer = 11272u;
// LRZ buffers are double-buffered from A7XX on (A8XX included): `CHIP >= A7XX ? 2 : 1`.
constexpr uint32_t kA825LrzBufferCount = 2u;
// "For simplicity bail out if LRZ cannot be cleared in one go" — ((h - 1) >> 14) > 0.
constexpr uint32_t kA825LrzMaxClearHeight = 16384u;
// Per-slice block dimensions used by the A8XX layout: 8 tiles wide, 16 tiles tall.
constexpr uint32_t kA825LrzPerSliceBlockWidthInTiles = 8u;
constexpr uint32_t kA825LrzPerSliceBlockHeightInTiles = 16u;

enum class A825LrzLayoutStatus : uint32_t {
    Ok = 0,
    InvalidArgument = 1,
    // The surface cannot be cleared in one pass, so Mesa sets lrz_height = 0 and allocates no LRZ
    // at all: LRZ is off for this image. Not an error, a documented outcome.
    TooTallToClear = 2,
};

const char *a825_lrz_layout_status_name(A825LrzLayoutStatus status);

struct A825LrzLayoutParams {
    uint32_t width0 = 0;              // base mip level extent
    uint32_t height0 = 0;
    uint32_t array_layers = 1;
    uint32_t samples = 1;             // 1, 2, 4 or 8 (ffs()-1 indexes the block table)
    uint32_t num_slices = 2;          // device property; A825 = 2
    uint32_t extra_width = 0;         // FDM offset extra extent (0 in this repo)
    uint32_t extra_height = 0;
    uint64_t base_offset = 0;         // where LRZ is placed = image->total_size
    bool enable_lrz_fast_clear = true; // device property
    bool has_lrz_dir_tracking = false; // device property
};

struct A825LrzLayout {
    uint32_t pitch = 0;          // lrz_pitch, in 16-bit units; register pitch is pitch * 2 bytes
    uint32_t height = 0;         // lrz_height (per layer, all slices)
    uint32_t slice_pitch = 0;    // lrz_slice_pitch, bytes
    uint32_t layer_size = 0;     // lrz_layer_size, bytes
    uint32_t buffer_size = 0;    // lrz_buffer_size = layer_size * array_layers
    uint32_t buffer_count = 0;   // 2 (double buffered)
    uint32_t fc_size = 0;        // 0 means "no fast clear"
    uint64_t fc_offset = 0;      // valid when the FC block is allocated
    uint64_t total_size = 0;     // bytes reserved after base_offset
    uint32_t clear_height = 0;   // height * array_layers, the extent the clear blit covers
};

// Computes the layout. Returns InvalidArgument (and writes nothing) for a degenerate extent,
// an out-of-range sample count, or a slice count outside 1..4. Returns TooTallToClear (with
// total_size 0) when the clear would exceed kA825LrzMaxClearHeight rows.
A825LrzLayoutStatus a825_lrz_layout(const A825LrzLayoutParams &params, A825LrzLayout *out);

// The block table, exposed so tests and the docs can pin it without duplicating the numbers.
struct A825LrzBlock {
    uint16_t width = 0;
    uint16_t height = 0;
};
A825LrzBlock a825_lrz_block(uint32_t num_slices, uint32_t samples);

} // namespace nm::pm4::a825
