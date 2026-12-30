// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000, A8XX) Image Layout & UBWC 5.0 Calculator.
// Exact port of pinned Mesa 85fda3b36405 src/freedreno/fdl/fd6_layout.c
// (`fdl6_layout_image`, `fdl6_get_ubwc_blockwidth`, `fdl6_tile_alignment`) and
// freedreno_layout.h helpers for the FD825 device entry.
// Golden: evidence/T2-a8xx-layout/layout-golden.txt (58 cases from layout_oracle.cpp).

#include "pm4_a825/fail_site.hpp"
#include "pm4_a825/ubwc_a825.h"

#include <cstring>

namespace {

struct FmtEntry {
    uint16_t fmt;
    uint8_t cpp;
    uint8_t bw;
    uint8_t bh;
    uint8_t ncomp;
    uint8_t ds;
};

/* 120 single-plane formats; generated from Mesa 85fda3b util_format properties
 * (oracle/format-props.txt, produced by format_probe.cpp). */
static const FmtEntry kFormats[] = {
    /* 120 formats; generated from Mesa 85fda3b util_format properties (format-props.txt) */
    { NM_FMT_A8_UNORM, 1u, 1u, 1u, 1u, 0u },
    { NM_FMT_R8_UNORM, 1u, 1u, 1u, 1u, 0u },
    { NM_FMT_R8_UNORM_SRGB, 1u, 1u, 1u, 1u, 0u },
    { NM_FMT_R8_SNORM, 1u, 1u, 1u, 1u, 0u },
    { NM_FMT_R8_UINT, 1u, 1u, 1u, 1u, 0u },
    { NM_FMT_R8_SINT, 1u, 1u, 1u, 1u, 0u },
    { NM_FMT_R16_UNORM, 2u, 1u, 1u, 1u, 0u },
    { NM_FMT_R16_SNORM, 2u, 1u, 1u, 1u, 0u },
    { NM_FMT_R16_UINT, 2u, 1u, 1u, 1u, 0u },
    { NM_FMT_R16_SINT, 2u, 1u, 1u, 1u, 0u },
    { NM_FMT_R16_FLOAT, 2u, 1u, 1u, 1u, 0u },
    { NM_FMT_RG8_UNORM, 2u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG8_UNORM_SRGB, 2u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG8_SNORM, 2u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG8_UINT, 2u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG8_SINT, 2u, 1u, 1u, 2u, 0u },
    { NM_FMT_B5G6R5_UNORM, 2u, 1u, 1u, 3u, 0u },
    { NM_FMT_A1BGR5_UNORM, 2u, 1u, 1u, 4u, 0u },
    { NM_FMT_ABGR4_UNORM, 2u, 1u, 1u, 4u, 0u },
    { NM_FMT_BGR5A1_UNORM, 2u, 1u, 1u, 4u, 0u },
    { NM_FMT_R32_UINT, 4u, 1u, 1u, 1u, 0u },
    { NM_FMT_R32_SINT, 4u, 1u, 1u, 1u, 0u },
    { NM_FMT_R32_FLOAT, 4u, 1u, 1u, 1u, 0u },
    { NM_FMT_RG16_UNORM, 4u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG16_SNORM, 4u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG16_UINT, 4u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG16_SINT, 4u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG16_FLOAT, 4u, 1u, 1u, 2u, 0u },
    { NM_FMT_RGBA8_UNORM, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA8_UNORM_SRGB, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA8_SNORM, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA8_UINT, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA8_SINT, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_BGRA8_UNORM, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_BGRA8_UNORM_SRGB, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGB10A2_UNORM, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGB10A2_UINT, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RG11B10_FLOAT, 4u, 1u, 1u, 3u, 0u },
    { NM_FMT_RGB9E5_FLOAT, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_BGR10A2_UNORM, 4u, 1u, 1u, 4u, 0u },
    { NM_FMT_RG32_UINT, 8u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG32_SINT, 8u, 1u, 1u, 2u, 0u },
    { NM_FMT_RG32_FLOAT, 8u, 1u, 1u, 2u, 0u },
    { NM_FMT_RGBA16_UNORM, 8u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA16_SNORM, 8u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA16_UINT, 8u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA16_SINT, 8u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA16_FLOAT, 8u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA32_UINT, 16u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA32_SINT, 16u, 1u, 1u, 4u, 0u },
    { NM_FMT_RGBA32_FLOAT, 16u, 1u, 1u, 4u, 0u },
    { NM_FMT_BC1_RGBA, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC1_RGBA_SRGB, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC2_RGBA, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC2_RGBA_SRGB, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC3_RGBA, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC3_RGBA_SRGB, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC4_R_UNORM, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC4_R_SNORM, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC5_RG_UNORM, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC5_RG_SNORM, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC6H_RGB_FLOAT, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC6H_RGB_UFLOAT, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC7_RGBA_UNORM, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_BC7_RGBA_UNORM_SRGB, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_EAC_R11_UNORM, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_EAC_R11_SNORM, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_EAC_RG11_UNORM, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_EAC_RG11_SNORM, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_EAC_RGBA8, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_EAC_RGBA8_SRGB, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_ETC2_RGB8, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_ETC2_RGB8_SRGB, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_ETC2_RGB8A1, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_ETC2_RGB8A1_SRGB, 8u, 4u, 4u, 1u, 0u },
    { NM_FMT_ASTC_4X4_SRGB, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_ASTC_5X4_SRGB, 16u, 5u, 4u, 1u, 0u },
    { NM_FMT_ASTC_5X5_SRGB, 16u, 5u, 5u, 1u, 0u },
    { NM_FMT_ASTC_6X5_SRGB, 16u, 6u, 5u, 1u, 0u },
    { NM_FMT_ASTC_6X6_SRGB, 16u, 6u, 6u, 1u, 0u },
    { NM_FMT_ASTC_8X5_SRGB, 16u, 8u, 5u, 1u, 0u },
    { NM_FMT_ASTC_8X6_SRGB, 16u, 8u, 6u, 1u, 0u },
    { NM_FMT_ASTC_8X8_SRGB, 16u, 8u, 8u, 1u, 0u },
    { NM_FMT_ASTC_10X5_SRGB, 16u, 10u, 5u, 1u, 0u },
    { NM_FMT_ASTC_10X6_SRGB, 16u, 10u, 6u, 1u, 0u },
    { NM_FMT_ASTC_10X8_SRGB, 16u, 10u, 8u, 1u, 0u },
    { NM_FMT_ASTC_10X10_SRGB, 16u, 10u, 10u, 1u, 0u },
    { NM_FMT_ASTC_12X10_SRGB, 16u, 12u, 10u, 1u, 0u },
    { NM_FMT_ASTC_12X12_SRGB, 16u, 12u, 12u, 1u, 0u },
    { NM_FMT_ASTC_4X4_LDR, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_ASTC_5X4_LDR, 16u, 5u, 4u, 1u, 0u },
    { NM_FMT_ASTC_5X5_LDR, 16u, 5u, 5u, 1u, 0u },
    { NM_FMT_ASTC_6X5_LDR, 16u, 6u, 5u, 1u, 0u },
    { NM_FMT_ASTC_6X6_LDR, 16u, 6u, 6u, 1u, 0u },
    { NM_FMT_ASTC_8X5_LDR, 16u, 8u, 5u, 1u, 0u },
    { NM_FMT_ASTC_8X6_LDR, 16u, 8u, 6u, 1u, 0u },
    { NM_FMT_ASTC_8X8_LDR, 16u, 8u, 8u, 1u, 0u },
    { NM_FMT_ASTC_10X5_LDR, 16u, 10u, 5u, 1u, 0u },
    { NM_FMT_ASTC_10X6_LDR, 16u, 10u, 6u, 1u, 0u },
    { NM_FMT_ASTC_10X8_LDR, 16u, 10u, 8u, 1u, 0u },
    { NM_FMT_ASTC_10X10_LDR, 16u, 10u, 10u, 1u, 0u },
    { NM_FMT_ASTC_12X10_LDR, 16u, 12u, 10u, 1u, 0u },
    { NM_FMT_ASTC_12X12_LDR, 16u, 12u, 12u, 1u, 0u },
    { NM_FMT_ASTC_4X4_HDR, 16u, 4u, 4u, 1u, 0u },
    { NM_FMT_ASTC_5X4_HDR, 16u, 5u, 4u, 1u, 0u },
    { NM_FMT_ASTC_5X5_HDR, 16u, 5u, 5u, 1u, 0u },
    { NM_FMT_ASTC_6X5_HDR, 16u, 6u, 5u, 1u, 0u },
    { NM_FMT_ASTC_6X6_HDR, 16u, 6u, 6u, 1u, 0u },
    { NM_FMT_ASTC_8X5_HDR, 16u, 8u, 5u, 1u, 0u },
    { NM_FMT_ASTC_8X6_HDR, 16u, 8u, 6u, 1u, 0u },
    { NM_FMT_ASTC_8X8_HDR, 16u, 8u, 8u, 1u, 0u },
    { NM_FMT_ASTC_10X5_HDR, 16u, 10u, 5u, 1u, 0u },
    { NM_FMT_ASTC_10X6_HDR, 16u, 10u, 6u, 1u, 0u },
    { NM_FMT_ASTC_10X8_HDR, 16u, 10u, 8u, 1u, 0u },
    { NM_FMT_ASTC_10X10_HDR, 16u, 10u, 10u, 1u, 0u },
    { NM_FMT_ASTC_12X10_HDR, 16u, 12u, 10u, 1u, 0u },
    { NM_FMT_ASTC_12X12_HDR, 16u, 12u, 12u, 1u, 0u },
    { NM_FMT_DEPTH16_UNORM, 2u, 1u, 1u, 1u, 1u },
    { NM_FMT_DEPTH32_FLOAT, 4u, 1u, 1u, 1u, 1u },
    { NM_FMT_STENCIL8, 1u, 1u, 1u, 1u, 1u },
};

constexpr uint32_t align_u32(uint32_t v, uint32_t a) {
    return (v + a - 1u) / a * a;
}

constexpr uint64_t align_u64(uint64_t v, uint64_t a) {
    return (v + a - 1u) / a * a;
}

constexpr uint32_t ceil_div_u32(uint32_t v, uint32_t d) {
    return (v + d - 1u) / d;
}

/* Mesa u_minify(x, level) = MAX2(1, x >> level); shifts >= 32 saturate to 1. */
uint32_t minify_u32(uint32_t v, uint32_t level) {
    if (level >= 32u) return 1u;
    const uint32_t r = v >> level;
    return r ? r : 1u;
}

/* Mesa util_next_power_of_two(): x <= 1 -> 1, else smallest power of two >= x. */
uint32_t next_pow2_u32(uint32_t v) {
    if (v <= 1u) return 1u;
    uint32_t p = 1u;
    while (p < v) p <<= 1u;
    return p;
}

uint32_t ctz_u32(uint32_t v) {
    uint32_t s = 0u;
    while ((v & 1u) == 0u && s < 32u) {
        v >>= 1u;
        s += 1u;
    }
    return s;
}

uint32_t ceil_log2_u32(uint32_t v) {
    if (v <= 1u) return 0u;
    uint32_t r = 0u, x = v - 1u;
    while (x) {
        x >>= 1u;
        r += 1u;
    }
    return r;
}

struct ResolvedFormat {
    uint32_t cpp_base;
    uint32_t bw;
    uint32_t bh;
    uint32_t ncomp;
    uint32_t ds;
    bool y8_plane0;     /* NV12 plane 0 -> Y8_UNORM (UBWC block 32x8) */
    bool force_no_ubwc; /* D32S8 plane 1 (stencil): tu_image.cc forces ubwc_enabled = false */
};

NmEmitStatus resolve_plane_format(uint16_t pixel_format, uint32_t plane, ResolvedFormat &out) {
    if (plane > 1u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    switch (pixel_format) {
        case NM_FMT_NONE:
            return NM_EMIT_ERR_INVALID_ARGUMENT;
        case NM_FMT_YCBCR_420V:
        case NM_FMT_YCBCR_420F:
            /* turnip tu6_plane_format(): plane 0 = PIPE_FORMAT_Y8_UNORM, plane 1 = PIPE_FORMAT_R8G8_UNORM. */
            if (plane == 0u) {
                out = {1u, 1u, 1u, 1u, 0u, true, false};
            } else {
                out = {2u, 1u, 1u, 2u, 0u, false, false};
            }
            return NM_EMIT_OK;
        case NM_FMT_DEPTH32_FLOAT_STENCIL8:
            /* turnip tu6_plane_format(): plane 0 = PIPE_FORMAT_Z32_FLOAT, plane 1 = PIPE_FORMAT_S8_UINT. */
            if (plane == 0u) {
                out = {4u, 1u, 1u, 1u, 1u, false, false};
            } else {
                out = {1u, 1u, 1u, 1u, 1u, false, true};
            }
            return NM_EMIT_OK;
        case NM_FMT_YCBCR_P010:
        case NM_FMT_GBGR422:
        case NM_FMT_BGRG422:
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
        default:
            break;
    }
    if (plane != 0u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    for (const FmtEntry &e : kFormats) {
        if (e.fmt == pixel_format) {
            out = {e.cpp, e.bw, e.bh, e.ncomp, e.ds, false, false};
            return NM_EMIT_OK;
        }
    }
    return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
}

/* fdl6_get_ubwc_blockwidth(): returns 0x0 when UBWC is not supported for cpp. */
void ubwc_blocksize(const ResolvedFormat &rf, uint32_t cpp_base, uint32_t cpp,
                    uint32_t samples, bool r8g8_layout, uint32_t &bw, uint32_t &bh) {
    bw = 0u;
    bh = 0u;
    if (r8g8_layout) {
        /* RG8 (and NV12 plane 1 R8G8) */
        bw = 16u;
        bh = 8u;
        return;
    }
    if (rf.y8_plane0) {
        bw = 32u;
        bh = 8u;
        return;
    }
    /* 1bpp/2bpp + MSAA (cpp already premultiplied by nr_samples in Mesa) */
    if (cpp_base <= 2u && samples > 1u) {
        if (samples == 2u) {
            bw = 8u; bh = 4u;
        } else if (samples == 4u) {
            bw = 4u; bh = 4u;
        } else if (samples == 8u) {
            bw = 4u; bh = 2u;
        }
        return;
    }
    const uint32_t cpp_shift = ctz_u32(cpp);
    switch (cpp_shift) {
        case 0u: /* cpp 1 */
        case 1u: /* cpp 2 */
        case 2u: /* cpp 4 */
            bw = 16u; bh = 4u; return;
        case 3u: /* cpp 8 */
            bw = 8u; bh = 4u; return;
        case 4u: /* cpp 16 */
            bw = 4u; bh = 4u; return;
        case 5u: /* cpp 32 */
            bw = 4u; bh = 2u; return;
        default: /* cpp 64/128: UBWC unsupported */
            return;
    }
}

} // namespace

extern "C" {

NmEmitStatus nm_a825_ubwc5_format_info(uint16_t pixel_format,
                                       uint32_t plane,
                                       uint32_t sample_count,
                                       NmA825UbwcFormatInfo *out_info) {
    if (!out_info) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    std::memset(out_info, 0, sizeof(*out_info));
    const uint32_t samples = sample_count ? sample_count : 1u;
    if (samples != 1u && samples != 2u && samples != 4u && samples != 8u) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
    }
    ResolvedFormat rf{};
    const NmEmitStatus st = resolve_plane_format(pixel_format, plane, rf);
    if (st != NM_EMIT_OK) {
        return st;
    }
    const uint32_t cpp_base = rf.cpp_base;
    const uint32_t cpp = cpp_base * samples;
    const bool r8g8_layout = (cpp == 2u && rf.ncomp == 2u);
    uint32_t bw = 0u, bh = 0u;
    ubwc_blocksize(rf, cpp_base, cpp, samples, r8g8_layout, bw, bh);

    uint32_t pitchalign_rel = ctz_u32(cpp);
    uint32_t height_align = 16u;
    if (r8g8_layout || cpp == 1u) {
        pitchalign_rel = 1u;
        height_align = 32u;
    } else if (cpp == 2u) {
        pitchalign_rel = 2u;
    }

    out_info->cpp_base = cpp_base;
    out_info->cpp = cpp;
    out_info->block_width = rf.bw;
    out_info->block_height = rf.bh;
    out_info->nr_components = rf.ncomp;
    out_info->is_depth_or_stencil = rf.ds;
    out_info->is_r8g8_layout = r8g8_layout ? 1u : 0u;
    out_info->ubwc_block_width = bw;
    out_info->ubwc_block_height = bh;
    out_info->linear_fallback_threshold_texels = NM_A825_LAYOUT_LINEAR_FALLBACK_TEXELS * rf.bw;
    out_info->tiled_pitchalign_rel = pitchalign_rel;
    out_info->tiled_height_align = height_align;
    return NM_EMIT_OK;
}

NmEmitStatus nm_a825_compute_image_layout(const NmA825ImageLayoutParams *params,
                                          NmA825ImageLayout *out_layout) {
    if (!params || !out_layout) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    std::memset(out_layout, 0, sizeof(*out_layout));

    if (params->reserved0[0] != 0u || params->reserved0[1] != 0u || params->reserved0[2] != 0u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    if (params->is_3d > 1u || params->ubwc > 1u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    if (params->tile_mode != NM_A825_LAYOUT_TILE_LINEAR &&
        params->tile_mode != NM_A825_LAYOUT_TILE_6_3) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    if (params->width == 0u || params->height == 0u ||
        params->width > NM_A825_LAYOUT_MAX_DIM || params->height > NM_A825_LAYOUT_MAX_DIM) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    const uint32_t samples = params->sample_count ? params->sample_count : 1u;
    if (samples != 1u && samples != 2u && samples != 4u && samples != 8u) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
    }
    const uint32_t mips = params->mip_levels ? params->mip_levels : 1u;
    const uint32_t layers = params->array_layers ? params->array_layers : 1u;
    const uint32_t depth_in = params->depth ? params->depth : 1u;
    if (mips > NM_A825_LAYOUT_MAX_MIP_LEVELS || layers > NM_A825_LAYOUT_MAX_ARRAY_LAYERS ||
        depth_in > NM_A825_LAYOUT_MAX_DIM) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    if (!params->is_3d && depth_in != 1u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    const uint32_t depth0 = params->is_3d ? depth_in : 1u;

    ResolvedFormat rf{};
    const NmEmitStatus fst = resolve_plane_format(params->pixel_format, params->plane, rf);
    if (fst != NM_EMIT_OK) {
        return fst;
    }

    const uint32_t width0 = params->width;
    const uint32_t height0 = params->height;
    const uint32_t cpp_base = rf.cpp_base;
    const uint32_t cpp = cpp_base * samples;
    const uint32_t cpp_shift = ctz_u32(cpp);
    const bool r8g8_layout = (cpp == 2u && rf.ncomp == 2u);
    const bool is_3d = params->is_3d != 0u;

    bool ubwc = params->ubwc != 0u;
    uint32_t tile_mode = params->tile_mode;
    if (rf.force_no_ubwc) {
        ubwc = false;
    }

    uint32_t ubwc_bw = 0u, ubwc_bh = 0u;
    ubwc_blocksize(rf, cpp_base, cpp, samples, r8g8_layout, ubwc_bw, ubwc_bh);
    /* 3D images with mipmaps drop UBWC (fd6_layout.c:140-144). */
    if (depth0 > 1u && mips > 1u) {
        ubwc = false;
    }
    if (ubwc_bw == 0u) {
        ubwc = false;
    }

    /* FD825: supports_linear_mipmap_threshold_in_blocks = true,
     * has_ubwc_linear_mipmap_fallback = true. force_ubwc = false. */
    const uint32_t threshold = NM_A825_LAYOUT_LINEAR_FALLBACK_TEXELS * rf.bw;
    if (width0 < threshold) {
        ubwc = false;
        if (!rf.ds) {
            tile_mode = NM_A825_LAYOUT_TILE_LINEAR;
        }
    }
    bool tile_all = false;
    if (rf.ds) {
        tile_all = true; /* linear D/S is not supported by HW */
    }

    const bool layer_first = !is_3d;
    const uint32_t layers_in_level = layer_first ? 1u : layers;

    uint32_t pitchalign_rel;
    uint32_t heightalign;
    uint32_t base_align;
    if (tile_mode != NM_A825_LAYOUT_TILE_LINEAR) {
        /* fdl6_tile_alignment() */
        pitchalign_rel = cpp_shift;
        heightalign = 16u;
        if (r8g8_layout || cpp == 1u) {
            pitchalign_rel = 1u;
            heightalign = 32u;
        } else if (cpp == 2u) {
            pitchalign_rel = 2u;
        }
        base_align = NM_A825_LAYOUT_TILED_BASE_ALIGN;
    } else {
        base_align = NM_A825_LAYOUT_LINEAR_BASE_ALIGN;
        /* cpp is a power of two for every supported format; explicit layouts are not modeled. */
        pitchalign_rel = cpp_shift;
        heightalign = 1u;
    }
    const uint8_t pitchalign = static_cast<uint8_t>(pitchalign_rel + 6u);
    const uint32_t pitch_align_bytes = 1u << pitchalign;
    const uint32_t nblocksx0 = ceil_div_u32(width0, rf.bw);
    const uint64_t pitch0_64 = align_u64(static_cast<uint64_t>(nblocksx0) * cpp, pitch_align_bytes);
    if (pitch0_64 > UINT32_MAX) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
    }
    const uint32_t pitch0 = static_cast<uint32_t>(pitch0_64);

    uint32_t ubwc_width0 = 0u;
    uint32_t ubwc_height0 = 0u;
    uint32_t ubwc_tile_h_align = NM_A825_LAYOUT_UBWC_TILE_H_ALIGN;
    if (ubwc) {
        uint32_t uw = width0;
        uint32_t uh = height0;
        if (mips > 1u) {
            uw = next_pow2_u32(width0);
            uh = next_pow2_u32(height0);
            ubwc_tile_h_align = NM_A825_LAYOUT_UBWC_MIP_TILE_H_ALIGN;
        }
        ubwc_width0 = align_u32(ceil_div_u32(uw, ubwc_bw), NM_A825_LAYOUT_UBWC_TILE_W_ALIGN);
        ubwc_height0 = align_u32(ceil_div_u32(uh, ubwc_bh), ubwc_tile_h_align);
    }

    uint64_t size = 0u;
    uint64_t ubwc_layer_size = 0u;
    uint32_t min_3d_layer_size = 0u;

    for (uint32_t level = 0u; level < mips; level++) {
        const uint32_t depth = minify_u32(depth0, level);
        const uint32_t width = minify_u32(width0, level);
        const uint32_t height = minify_u32(height0, level);
        const bool level_linear = !tile_all && width < threshold;
        const uint32_t lvl_tile_mode =
            (tile_mode != NM_A825_LAYOUT_TILE_LINEAR && level_linear) ? 0u : tile_mode;
        const uint32_t pitch = align_u32(minify_u32(pitch0, level), pitch_align_bytes);

        uint32_t nblocksy = ceil_div_u32(height, rf.bh);
        if (lvl_tile_mode != 0u) {
            nblocksy = align_u32(nblocksy, heightalign);
        }
        if (level == mips - 1u) {
            nblocksy = align_u32(nblocksy, 4u);
        }

        if (size > UINT32_MAX) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
        }
        NmA825ImageSlice &s = out_layout->slices[level];
        s.width = width;
        s.height = height;
        s.tile_mode = static_cast<uint8_t>(lvl_tile_mode);
        s.pitch = pitch;
        s.offset = size;

        uint64_t size0 = 0u;
        if (is_3d) {
            if (level == 0u) {
                size0 = align_u64(static_cast<uint64_t>(nblocksy) * pitch, 4096u);
            } else if (min_3d_layer_size != 0u) {
                size0 = min_3d_layer_size;
            } else {
                /* Note: level * 2 for minifying in both X and Y. */
                size0 = minify_u32(out_layout->slices[0].size0, level * 2u);
                const uint64_t np = static_cast<uint64_t>(nblocksy) * pitch;
                if (np > UINT32_MAX) {
                    return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
                }
                if (pitch != out_layout->slices[level - 1u].pitch / 2u) {
                    min_3d_layer_size = static_cast<uint32_t>(np);
                    size0 = np;
                }
                if (size0 < np) {
                    min_3d_layer_size = static_cast<uint32_t>(np);
                    size0 = np;
                }
                if (align_u64(size0, 4096u) != size0) {
                    size0 = align_u64(size0, 4096u);
                    if (size0 > UINT32_MAX) {
                        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
                    }
                    min_3d_layer_size = static_cast<uint32_t>(size0);
                }
            }
        } else {
            size0 = static_cast<uint64_t>(nblocksy) * pitch;
        }
        if (size0 > UINT32_MAX) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
        }
        s.size0 = static_cast<uint32_t>(size0);
        size += size0 * depth * layers_in_level;

        if (ubwc && lvl_tile_mode != 0u) {
            size = align_u64(size, 4096u);
            const uint32_t meta_pitch =
                align_u32(minify_u32(ubwc_width0, level), NM_A825_LAYOUT_UBWC_TILE_W_ALIGN);
            const uint32_t meta_height = align_u32(minify_u32(ubwc_height0, level), ubwc_tile_h_align);
            const uint64_t usz = align_u64(static_cast<uint64_t>(meta_pitch) * meta_height,
                                           NM_A825_LAYOUT_UBWC_PLANE_ALIGN);
            if (usz > UINT32_MAX || ubwc_layer_size > UINT32_MAX) {
                return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
            }
            s.ubwc_size0 = static_cast<uint32_t>(usz);
            s.ubwc_offset = ubwc_layer_size;
            s.ubwc = 1u;
            ubwc_layer_size += usz;
        } else {
            s.ubwc_size0 = 0u;
            s.ubwc_offset = 0u;
            s.ubwc = 0u;
        }
        if (ubwc) {
            s.ubwc_pitch = align_u32(minify_u32(ubwc_width0, level), NM_A825_LAYOUT_UBWC_TILE_W_ALIGN);
        } else {
            s.ubwc_pitch = 0u;
        }
        if (ubwc_bw != 0u) {
            s.ubwc_logw = ceil_log2_u32(ceil_div_u32(width, ubwc_bw));
            s.ubwc_logh = ceil_log2_u32(ceil_div_u32(height, ubwc_bh));
        }
    }

    uint64_t layer_size = 0u;
    if (layer_first) {
        layer_size = align_u64(size, 4096u);
        if (layer_size > UINT32_MAX) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
        }
        size = layer_size * layers;
    }

    /* UBWC flag planes are placed before the pixel slices. */
    uint64_t ubwc_total = 0u;
    if (ubwc) {
        ubwc_total = ubwc_layer_size * layers * depth0;
        for (uint32_t level = 0u; level < mips; level++) {
            NmA825ImageSlice &s = out_layout->slices[level];
            if (s.offset > UINT32_MAX || ubwc_total > UINT32_MAX - s.offset) {
                return NM_A825_EMIT_FAIL(NM_EMIT_ERR_BOUNDS_OVERFLOW);
            }
            s.offset += ubwc_total;
        }
        size += ubwc_total;
    }

    out_layout->pixel_format = params->pixel_format;
    out_layout->plane = params->plane;
    out_layout->is_3d = params->is_3d;
    out_layout->layer_first = layer_first ? 1u : 0u;
    out_layout->tile_mode = static_cast<uint8_t>(tile_mode);
    out_layout->ubwc = ubwc ? 1u : 0u;
    out_layout->tile_all = tile_all ? 1u : 0u;
    out_layout->pitchalign = pitchalign;
    out_layout->pitchalign_rel = static_cast<uint8_t>(pitchalign_rel);
    out_layout->width0 = width0;
    out_layout->height0 = height0;
    out_layout->depth0 = depth0;
    out_layout->mip_levels = mips;
    out_layout->array_layers = layers;
    out_layout->sample_count = samples;
    out_layout->base_align = base_align;
    out_layout->cpp = cpp;
    out_layout->cpp_shift = cpp_shift;
    out_layout->cpp_base = cpp_base;
    out_layout->nr_components = rf.ncomp;
    out_layout->block_width = rf.bw;
    out_layout->block_height = rf.bh;
    out_layout->is_depth_or_stencil = rf.ds;
    out_layout->ubwc_block_width = ubwc_bw;
    out_layout->ubwc_block_height = ubwc_bh;
    out_layout->ubwc_width0 = ubwc_width0;
    out_layout->ubwc_height0 = ubwc_height0;
    out_layout->linear_fallback_threshold_texels = threshold;
    out_layout->pitch0 = pitch0;
    out_layout->layer_size = layer_size;
    out_layout->ubwc_layer_size = ubwc_layer_size;
    out_layout->ubwc_total_bytes = ubwc_total;
    out_layout->size_bytes = size;
    return NM_EMIT_OK;
}

uint32_t nm_a825_image_layer_stride(const NmA825ImageLayout *layout, uint32_t level) {
    if (!layout || level >= layout->mip_levels) {
        return 0u;
    }
    if (layout->layer_first) {
        return static_cast<uint32_t>(layout->layer_size);
    }
    return layout->slices[level].size0;
}

uint64_t nm_a825_image_pixel_offset(const NmA825ImageLayout *layout, uint32_t level, uint32_t layer) {
    if (!layout || level >= layout->mip_levels) {
        return 0u;
    }
    return layout->slices[level].offset +
           static_cast<uint64_t>(nm_a825_image_layer_stride(layout, level)) * layer;
}

uint64_t nm_a825_image_ubwc_offset(const NmA825ImageLayout *layout, uint32_t level, uint32_t layer) {
    if (!layout || level >= layout->mip_levels) {
        return 0u;
    }
    return layout->slices[level].ubwc_offset + static_cast<uint64_t>(layer) * layout->ubwc_layer_size;
}

} // extern "C"
