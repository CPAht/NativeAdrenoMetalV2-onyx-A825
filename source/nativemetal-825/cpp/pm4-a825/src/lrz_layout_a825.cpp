// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "pm4_a825/lrz_layout_a825.hpp"

namespace nm::pm4::a825 {
namespace {

constexpr uint32_t div_round_up(uint32_t n, uint32_t d) { return (n + d - 1u) / d; }

constexpr uint32_t align_to(uint32_t v, uint32_t a) {
    return a == 0u ? v : ((v + a - 1u) / a) * a;
}

// Mesa `ffs(x) - 1`: index of the lowest set bit.
constexpr uint32_t ffs_minus_one(uint32_t x) {
    uint32_t i = 0;
    while (x != 0u && (x & 1u) == 0u) {
        x >>= 1;
        ++i;
    }
    return i;
}

// fdl6_lrz_get_super_sampled_size(): for 2x/4x/8x MSAA the surface is scaled up so the
// block count matches sample 0's coverage.
void super_sampled_size(uint32_t *width, uint32_t *height, uint32_t nr_samples) {
    // Mesa uses FALLTHROUGH: 8 => height*2, width*2, height*2 (so 8x is width*2 height*4);
    // 4 => width*2, height*2; 2 => height*2 only.
    switch (nr_samples) {
    case 8: *height = *height * 2u; *width = *width * 2u; *height = *height * 2u; break;
    case 4: *width = *width * 2u; *height = *height * 2u; break;
    case 2: *height = *height * 2u; break;
    default: break;
    }
}

} // namespace

const char *a825_lrz_layout_status_name(A825LrzLayoutStatus status) {
    switch (status) {
    case A825LrzLayoutStatus::Ok: return "ok";
    case A825LrzLayoutStatus::InvalidArgument: return "invalid_argument";
    case A825LrzLayoutStatus::TooTallToClear: return "too_tall_to_clear";
    }
    return "unknown";
}

A825LrzBlock a825_lrz_block(uint32_t num_slices, uint32_t samples) {
    // lrz_block_sizes[dev_info->num_slices - 1][ffs(layout->nr_samples) - 1], A8XX table.
    static constexpr A825LrzBlock table[4][4] = {
        {{64, 128}, {64, 64}, {32, 64}, {32, 32}},
        {{128, 128}, {128, 64}, {64, 64}, {64, 32}},
        {{192, 128}, {192, 64}, {96, 64}, {96, 32}},
        {{128, 256}, {128, 128}, {64, 128}, {64, 64}},
    };
    uint32_t slice_idx = num_slices >= 1u ? num_slices - 1u : 0u;
    if (slice_idx > 3u) {
        slice_idx = 3u;
    }
    uint32_t sample_idx = ffs_minus_one(samples);
    if (sample_idx > 3u) {
        sample_idx = 3u;
    }
    return table[slice_idx][sample_idx];
}

A825LrzLayoutStatus a825_lrz_layout(const A825LrzLayoutParams &params, A825LrzLayout *out) {
    if (out == nullptr) {
        return A825LrzLayoutStatus::InvalidArgument;
    }
    if (params.width0 == 0u || params.height0 == 0u || params.array_layers == 0u) {
        return A825LrzLayoutStatus::InvalidArgument;
    }
    if (params.samples != 1u && params.samples != 2u && params.samples != 4u &&
        params.samples != 8u) {
        return A825LrzLayoutStatus::InvalidArgument;
    }
    if (params.num_slices == 0u || params.num_slices > 4u) {
        return A825LrzLayoutStatus::InvalidArgument;
    }

    const A825LrzBlock block = a825_lrz_block(params.num_slices, params.samples);
    const uint32_t extent_w = params.width0 + params.extra_width;
    const uint32_t extent_h = params.height0 + params.extra_height;
    if (extent_w < params.width0 || extent_h < params.height0) {
        return A825LrzLayoutStatus::InvalidArgument; /* extent overflow */
    }

    const uint32_t blocks_w = div_round_up(extent_w, block.width);
    const uint32_t blocks_h = div_round_up(extent_h, block.height);

    A825LrzLayout layout{};
    layout.pitch = align_to(blocks_w * kA825LrzPerSliceBlockWidthInTiles, 64u);
    layout.height = params.num_slices * blocks_h * kA825LrzPerSliceBlockHeightInTiles;

    const uint64_t slice_pitch = static_cast<uint64_t>(blocks_h) *
                                 kA825LrzPerSliceBlockHeightInTiles * layout.pitch * 2u;
    const uint64_t layer_size = slice_pitch * params.num_slices;
    const uint64_t buffer_size = layer_size * params.array_layers;
    if (slice_pitch > 0xffffffffu || layer_size > 0xffffffffu || buffer_size > 0xffffffffu) {
        return A825LrzLayoutStatus::InvalidArgument;
    }
    layout.slice_pitch = static_cast<uint32_t>(slice_pitch);
    layout.layer_size = static_cast<uint32_t>(layer_size);
    layout.buffer_size = static_cast<uint32_t>(buffer_size);
    layout.buffer_count = kA825LrzBufferCount;
    layout.clear_height = layout.height * params.array_layers;

    // ((lrz_clear_height - 1) >> 14) > 0  =>  no LRZ at all.
    if (layout.clear_height > kA825LrzMaxClearHeight) {
        *out = A825LrzLayout{};
        return A825LrzLayoutStatus::TooTallToClear;
    }

    // fdl6_lrz_get_fc_size<A8XX>: 1 bit per block, then the A8XX padding Mesa derives from the
    // LRZ slice pitch (one bit per 256-byte block, slice padded to 256 bits, layer to 64 bytes).
    uint32_t fc_w = extent_w;
    uint32_t fc_h = extent_h;
    super_sampled_size(&fc_w, &fc_h, params.samples);
    const uint32_t nblocks_x = div_round_up(div_round_up(fc_w, 8u), 16u);
    const uint32_t nblocks_y = div_round_up(div_round_up(fc_h, 8u), 4u);
    uint64_t fc_size = static_cast<uint64_t>(div_round_up(nblocks_x * nblocks_y, 8u)) *
                       params.array_layers;
    if (fc_size > kA825LrzFcSizeLimit) {
        fc_size = 0;
    }
    if (fc_size != 0u) {
        const uint64_t fc_slice_pitch =
            align_to(static_cast<uint32_t>(slice_pitch * 2u / 256u), 256u) / 8u;
        const uint64_t fc_layer_pitch = align_to(static_cast<uint32_t>(fc_slice_pitch *
                                                                     params.num_slices),
                                                 64u);
        fc_size = fc_layer_pitch * params.array_layers;
        if (fc_size > kA825LrzFcSizeLimit) {
            fc_size = 0;
        }
    }
    if (!params.enable_lrz_fast_clear) {
        fc_size = 0;
    }
    layout.fc_size = static_cast<uint32_t>(fc_size);

    uint64_t lrz_size = static_cast<uint64_t>(layout.buffer_size) * layout.buffer_count;
    if (params.enable_lrz_fast_clear || params.has_lrz_dir_tracking) {
        layout.fc_offset = params.base_offset + lrz_size;
        lrz_size += kA825LrzFcLayoutBytes;
    }
    layout.total_size = lrz_size;

    *out = layout;
    return A825LrzLayoutStatus::Ok;
}

} // namespace nm::pm4::a825
