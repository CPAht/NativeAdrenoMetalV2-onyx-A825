// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000 / A8XX Gen8.6.0) 64-byte bindless descriptor packer.
//
// Word layout taken from Mesa 85fda3b36405:
//   src/freedreno/fdl/fd6_view.cc   fdl6_view_init<A8XX> / fdl6_buffer_view_init<A8XX>
//   src/freedreno/vulkan/tu_sampler.cc  A8XX branch
//   src/freedreno/registers/adreno/a8xx_descriptors.xml -> generated a8xx_descriptors.xml.h
// The format / tiling / swizzle helper tables are the chip-independent fd6 tables shared
// with the pm4-a740 packer (a6xx_format codes are identical on A8XX; only word positions
// and a8xx_tex_swiz values differ).
// Golden cross-check: evidence/T2-a8xx-descriptors/ (host oracle built against the Mesa
// fdl library; see docs/T2-a8xx-descriptors-20261230.md).

#include "pm4_a825/descriptors_a825.h"
#include "pm4_a825/fail_site.hpp"
#include "pm4_a825/mesa_a825_regs.hpp"

#include <algorithm>
#include <cstring>

namespace {


bool map_tex_format(uint16_t fmt, uint16_t layout, enum a6xx_format &hw_fmt,
                    enum a3xx_color_swap &swap, bool &srgb, bool &is_ycbcr_2plane) {
    swap = WZYX;
    srgb = false;
    is_ycbcr_2plane = false;
    switch (fmt) {
        case NM_FMT_A8_UNORM:
            hw_fmt = FMT6_A8_UNORM;
            return true;
        case NM_FMT_R8_UNORM:
            hw_fmt = FMT6_8_UNORM;
            return true;
        case NM_FMT_R8_UNORM_SRGB:
            hw_fmt = FMT6_8_UNORM;
            srgb = true;
            return true;
        case NM_FMT_R8_SNORM:
            hw_fmt = FMT6_8_SNORM;
            return true;
        case NM_FMT_R8_UINT:
        case NM_FMT_STENCIL8:
            hw_fmt = FMT6_8_UINT;
            return true;
        case NM_FMT_R8_SINT:
            hw_fmt = FMT6_8_SINT;
            return true;
        case NM_FMT_R16_UNORM:
        case NM_FMT_DEPTH16_UNORM:
            hw_fmt = FMT6_16_UNORM;
            return true;
        case NM_FMT_R16_SNORM:
            hw_fmt = FMT6_16_SNORM;
            return true;
        case NM_FMT_R16_UINT:
            hw_fmt = FMT6_16_UINT;
            return true;
        case NM_FMT_R16_SINT:
            hw_fmt = FMT6_16_SINT;
            return true;
        case NM_FMT_R16_FLOAT:
            hw_fmt = FMT6_16_FLOAT;
            return true;
        case NM_FMT_RG8_UNORM:
            hw_fmt = FMT6_8_8_UNORM;
            return true;
        case NM_FMT_RG8_UNORM_SRGB:
            hw_fmt = FMT6_8_8_UNORM;
            srgb = true;
            return true;
        case NM_FMT_RG8_SNORM:
            hw_fmt = FMT6_8_8_SNORM;
            return true;
        case NM_FMT_RG8_UINT:
            hw_fmt = FMT6_8_8_UINT;
            return true;
        case NM_FMT_RG8_SINT:
            hw_fmt = FMT6_8_8_SINT;
            return true;
        // Packed 16-bit Metal formats name components from the least significant bit
        // (B5G6R5 = PIPE_FORMAT_B5G6R5_UNORM, A1BGR5 = A1B5G5R5, ABGR4 = A4B4G4R4,
        // BGR5A1 = B5G5R5A1); formats and swaps from Mesa fd6_format_table.c.
        case NM_FMT_B5G6R5_UNORM:
            hw_fmt = FMT6_5_6_5_UNORM;
            swap = WXYZ;
            return true;
        case NM_FMT_A1BGR5_UNORM:
            if (layout == NM_LAYOUT_LINEAR) {
                hw_fmt = FMT6_1_5_5_5_UNORM;
                swap = WXYZ;
            } else {
                hw_fmt = FMT6_5_5_5_1_UNORM;
                swap = XYZW;
            }
            return true;
        case NM_FMT_ABGR4_UNORM:
            hw_fmt = FMT6_4_4_4_4_UNORM;
            swap = XYZW;
            return true;
        case NM_FMT_BGR5A1_UNORM:
            hw_fmt = FMT6_5_5_5_1_UNORM;
            swap = WXYZ;
            return true;
        case NM_FMT_R32_UINT:
            hw_fmt = FMT6_32_UINT;
            return true;
        case NM_FMT_R32_SINT:
            hw_fmt = FMT6_32_SINT;
            return true;
        case NM_FMT_R32_FLOAT:
        case NM_FMT_DEPTH32_FLOAT:
        case NM_FMT_DEPTH32_FLOAT_STENCIL8:
            hw_fmt = FMT6_32_FLOAT;
            return true;
        case NM_FMT_RG16_UNORM:
            hw_fmt = FMT6_16_16_UNORM;
            return true;
        case NM_FMT_RG16_SNORM:
            hw_fmt = FMT6_16_16_SNORM;
            return true;
        case NM_FMT_RG16_UINT:
            hw_fmt = FMT6_16_16_UINT;
            return true;
        case NM_FMT_RG16_SINT:
            hw_fmt = FMT6_16_16_SINT;
            return true;
        case NM_FMT_RG16_FLOAT:
            hw_fmt = FMT6_16_16_FLOAT;
            return true;
        case NM_FMT_RGBA8_UNORM:
            hw_fmt = FMT6_8_8_8_8_UNORM;
            return true;
        case NM_FMT_RGBA8_UNORM_SRGB:
            hw_fmt = FMT6_8_8_8_8_UNORM;
            srgb = true;
            return true;
        case NM_FMT_RGBA8_SNORM:
            hw_fmt = FMT6_8_8_8_8_SNORM;
            return true;
        case NM_FMT_RGBA8_UINT:
            hw_fmt = FMT6_8_8_8_8_UINT;
            return true;
        case NM_FMT_RGBA8_SINT:
            hw_fmt = FMT6_8_8_8_8_SINT;
            return true;
        case NM_FMT_BGRA8_UNORM:
            hw_fmt = FMT6_8_8_8_8_UNORM;
            swap = WXYZ;
            return true;
        case NM_FMT_BGRA8_UNORM_SRGB:
            hw_fmt = FMT6_8_8_8_8_UNORM;
            swap = WXYZ;
            srgb = true;
            return true;
        case NM_FMT_RGB10A2_UNORM:
            // TPL1 texture format is FMT6_10_10_10_2_UNORM (NOT _DEST which is RB-only, #203.5).
            hw_fmt = FMT6_10_10_10_2_UNORM;
            return true;
        case NM_FMT_RGB10A2_UINT:
            hw_fmt = FMT6_10_10_10_2_UINT;
            return true;
        case NM_FMT_BGR10A2_UNORM:
            hw_fmt = FMT6_10_10_10_2_UNORM;
            swap = WXYZ;
            return true;
        case NM_FMT_RG11B10_FLOAT:
            hw_fmt = FMT6_11_11_10_FLOAT;
            return true;
        case NM_FMT_RGB9E5_FLOAT:
            hw_fmt = FMT6_9_9_9_E5_FLOAT;
            return true;
        case NM_FMT_RG32_UINT:
            hw_fmt = FMT6_32_32_UINT;
            return true;
        case NM_FMT_RG32_SINT:
            hw_fmt = FMT6_32_32_SINT;
            return true;
        case NM_FMT_RG32_FLOAT:
            hw_fmt = FMT6_32_32_FLOAT;
            return true;
        case NM_FMT_RGBA16_UNORM:
            hw_fmt = FMT6_16_16_16_16_UNORM;
            return true;
        case NM_FMT_RGBA16_SNORM:
            hw_fmt = FMT6_16_16_16_16_SNORM;
            return true;
        case NM_FMT_RGBA16_UINT:
            hw_fmt = FMT6_16_16_16_16_UINT;
            return true;
        case NM_FMT_RGBA16_SINT:
            hw_fmt = FMT6_16_16_16_16_SINT;
            return true;
        case NM_FMT_RGBA16_FLOAT:
            hw_fmt = FMT6_16_16_16_16_FLOAT;
            return true;
        case NM_FMT_RGBA32_UINT:
            hw_fmt = FMT6_32_32_32_32_UINT;
            return true;
        case NM_FMT_RGBA32_SINT:
            hw_fmt = FMT6_32_32_32_32_SINT;
            return true;
        case NM_FMT_RGBA32_FLOAT:
            hw_fmt = FMT6_32_32_32_32_FLOAT;
            return true;
        case NM_FMT_GBGR422:
            hw_fmt = FMT6_R8G8R8B8_422_UNORM;
            return true;
        case NM_FMT_BGRG422:
            hw_fmt = FMT6_G8R8B8R8_422_UNORM;
            return true;
        // Desktop BC1-BC7 4x4 block-compressed formats (Mesa 85fda3b36405 fd6_format_table.c:308-329).
        case NM_FMT_BC1_RGBA:
            hw_fmt = FMT6_DXT1;
            return true;
        case NM_FMT_BC1_RGBA_SRGB:
            hw_fmt = FMT6_DXT1;
            srgb = true;
            return true;
        case NM_FMT_BC2_RGBA:
            hw_fmt = FMT6_DXT3;
            return true;
        case NM_FMT_BC2_RGBA_SRGB:
            hw_fmt = FMT6_DXT3;
            srgb = true;
            return true;
        case NM_FMT_BC3_RGBA:
            hw_fmt = FMT6_DXT5;
            return true;
        case NM_FMT_BC3_RGBA_SRGB:
            hw_fmt = FMT6_DXT5;
            srgb = true;
            return true;
        case NM_FMT_BC4_R_UNORM:
            hw_fmt = FMT6_RGTC1_UNORM_FAST;
            return true;
        case NM_FMT_BC4_R_SNORM:
            hw_fmt = FMT6_RGTC1_SNORM_FAST;
            return true;
        case NM_FMT_BC5_RG_UNORM:
            hw_fmt = FMT6_RGTC2_UNORM_FAST;
            return true;
        case NM_FMT_BC5_RG_SNORM:
            hw_fmt = FMT6_RGTC2_SNORM_FAST;
            return true;
        case NM_FMT_BC6H_RGB_FLOAT:
            hw_fmt = FMT6_BPTC_FLOAT;
            return true;
        case NM_FMT_BC6H_RGB_UFLOAT:
            hw_fmt = FMT6_BPTC_UFLOAT;
            return true;
        case NM_FMT_BC7_RGBA_UNORM:
            hw_fmt = FMT6_BPTC;
            return true;
        case NM_FMT_BC7_RGBA_UNORM_SRGB:
            hw_fmt = FMT6_BPTC;
            srgb = true;
            return true;
        // Mobile ETC2 / EAC 4x4 block-compressed formats (Mesa fd6_format_table.c:297-306).
        case NM_FMT_EAC_R11_UNORM:
            hw_fmt = FMT6_ETC2_R11_UNORM;
            return true;
        case NM_FMT_EAC_R11_SNORM:
            hw_fmt = FMT6_ETC2_R11_SNORM;
            return true;
        case NM_FMT_EAC_RG11_UNORM:
            hw_fmt = FMT6_ETC2_RG11_UNORM;
            return true;
        case NM_FMT_EAC_RG11_SNORM:
            hw_fmt = FMT6_ETC2_RG11_SNORM;
            return true;
        case NM_FMT_EAC_RGBA8:
            hw_fmt = FMT6_ETC2_RGBA8;
            return true;
        case NM_FMT_EAC_RGBA8_SRGB:
            hw_fmt = FMT6_ETC2_RGBA8;
            srgb = true;
            return true;
        case NM_FMT_ETC2_RGB8:
            hw_fmt = FMT6_ETC2_RGB8;
            return true;
        case NM_FMT_ETC2_RGB8_SRGB:
            hw_fmt = FMT6_ETC2_RGB8;
            srgb = true;
            return true;
        case NM_FMT_ETC2_RGB8A1:
            hw_fmt = FMT6_ETC2_RGB8A1;
            return true;
        case NM_FMT_ETC2_RGB8A1_SRGB:
            hw_fmt = FMT6_ETC2_RGB8A1;
            srgb = true;
            return true;
        // Mobile ASTC sRGB / LDR / HDR formats (Mesa fd6_format_table.c:331-374; Adreno 750 has_astc_hdr=true).
        case NM_FMT_ASTC_4X4_SRGB:   hw_fmt = FMT6_ASTC_4x4;   srgb = true; return true;
        case NM_FMT_ASTC_5X4_SRGB:   hw_fmt = FMT6_ASTC_5x4;   srgb = true; return true;
        case NM_FMT_ASTC_5X5_SRGB:   hw_fmt = FMT6_ASTC_5x5;   srgb = true; return true;
        case NM_FMT_ASTC_6X5_SRGB:   hw_fmt = FMT6_ASTC_6x5;   srgb = true; return true;
        case NM_FMT_ASTC_6X6_SRGB:   hw_fmt = FMT6_ASTC_6x6;   srgb = true; return true;
        case NM_FMT_ASTC_8X5_SRGB:   hw_fmt = FMT6_ASTC_8x5;   srgb = true; return true;
        case NM_FMT_ASTC_8X6_SRGB:   hw_fmt = FMT6_ASTC_8x6;   srgb = true; return true;
        case NM_FMT_ASTC_8X8_SRGB:   hw_fmt = FMT6_ASTC_8x8;   srgb = true; return true;
        case NM_FMT_ASTC_10X5_SRGB:  hw_fmt = FMT6_ASTC_10x5;  srgb = true; return true;
        case NM_FMT_ASTC_10X6_SRGB:  hw_fmt = FMT6_ASTC_10x6;  srgb = true; return true;
        case NM_FMT_ASTC_10X8_SRGB:  hw_fmt = FMT6_ASTC_10x8;  srgb = true; return true;
        case NM_FMT_ASTC_10X10_SRGB: hw_fmt = FMT6_ASTC_10x10; srgb = true; return true;
        case NM_FMT_ASTC_12X10_SRGB: hw_fmt = FMT6_ASTC_12x10; srgb = true; return true;
        case NM_FMT_ASTC_12X12_SRGB: hw_fmt = FMT6_ASTC_12x12; srgb = true; return true;
        case NM_FMT_ASTC_4X4_LDR:
        case NM_FMT_ASTC_4X4_HDR:    hw_fmt = FMT6_ASTC_4x4;   return true;
        case NM_FMT_ASTC_5X4_LDR:
        case NM_FMT_ASTC_5X4_HDR:    hw_fmt = FMT6_ASTC_5x4;   return true;
        case NM_FMT_ASTC_5X5_LDR:
        case NM_FMT_ASTC_5X5_HDR:    hw_fmt = FMT6_ASTC_5x5;   return true;
        case NM_FMT_ASTC_6X5_LDR:
        case NM_FMT_ASTC_6X5_HDR:    hw_fmt = FMT6_ASTC_6x5;   return true;
        case NM_FMT_ASTC_6X6_LDR:
        case NM_FMT_ASTC_6X6_HDR:    hw_fmt = FMT6_ASTC_6x6;   return true;
        case NM_FMT_ASTC_8X5_LDR:
        case NM_FMT_ASTC_8X5_HDR:    hw_fmt = FMT6_ASTC_8x5;   return true;
        case NM_FMT_ASTC_8X6_LDR:
        case NM_FMT_ASTC_8X6_HDR:    hw_fmt = FMT6_ASTC_8x6;   return true;
        case NM_FMT_ASTC_8X8_LDR:
        case NM_FMT_ASTC_8X8_HDR:    hw_fmt = FMT6_ASTC_8x8;   return true;
        case NM_FMT_ASTC_10X5_LDR:
        case NM_FMT_ASTC_10X5_HDR:   hw_fmt = FMT6_ASTC_10x5;  return true;
        case NM_FMT_ASTC_10X6_LDR:
        case NM_FMT_ASTC_10X6_HDR:   hw_fmt = FMT6_ASTC_10x6;  return true;
        case NM_FMT_ASTC_10X8_LDR:
        case NM_FMT_ASTC_10X8_HDR:   hw_fmt = FMT6_ASTC_10x8;  return true;
        case NM_FMT_ASTC_10X10_LDR:
        case NM_FMT_ASTC_10X10_HDR:  hw_fmt = FMT6_ASTC_10x10; return true;
        case NM_FMT_ASTC_12X10_LDR:
        case NM_FMT_ASTC_12X10_HDR:  hw_fmt = FMT6_ASTC_12x10; return true;
        case NM_FMT_ASTC_12X12_LDR:
        case NM_FMT_ASTC_12X12_HDR:  hw_fmt = FMT6_ASTC_12x12; return true;
        case NM_FMT_YCBCR_420V:
        case NM_FMT_YCBCR_420F:
            hw_fmt = FMT6_R8_G8B8_2PLANE_420_UNORM;
            is_ycbcr_2plane = true;
            return true;
        case NM_FMT_YCBCR_P010:
            hw_fmt = FMT6_P010;
            is_ycbcr_2plane = true;
            return true;
        default:
            hw_fmt = FMT6_NONE;
            return false;
    }
}

enum a6xx_tex_clamp map_addr_mode(uint32_t m) {
    switch (m) {
        case NM_A825_ADDR_REPEAT:          return A6XX_TEX_REPEAT;
        case NM_A825_ADDR_MIRROR_REPEAT:   return A6XX_TEX_MIRROR_REPEAT;
        case NM_A825_ADDR_CLAMP_TO_BORDER: return A6XX_TEX_CLAMP_TO_BORDER;
        case NM_A825_ADDR_MIRROR_CLAMP:    return A6XX_TEX_MIRROR_CLAMP;
        default:                           return A6XX_TEX_CLAMP_TO_EDGE;
    }
}

enum a6xx_tex_aniso map_aniso(uint32_t max_aniso) {
    if (max_aniso >= 16u) return A6XX_TEX_ANISO_16;
    if (max_aniso >= 8u)  return A6XX_TEX_ANISO_8;
    if (max_aniso >= 4u)  return A6XX_TEX_ANISO_4;
    if (max_aniso >= 2u)  return A6XX_TEX_ANISO_2;
    return A6XX_TEX_ANISO_1;
}

enum adreno_compare_func map_sampler_compare(uint32_t fn) {
    switch (fn) {
        case NM_COMPARE_NEVER:         return FUNC_NEVER;
        case NM_COMPARE_LESS:          return FUNC_LESS;
        case NM_COMPARE_EQUAL:         return FUNC_EQUAL;
        case NM_COMPARE_LESS_EQUAL:    return FUNC_LEQUAL;
        case NM_COMPARE_GREATER:       return FUNC_GREATER;
        case NM_COMPARE_NOT_EQUAL:     return FUNC_NOTEQUAL;
        case NM_COMPARE_GREATER_EQUAL: return FUNC_GEQUAL;
        default:                       return FUNC_ALWAYS;
    }
}

uint32_t tex_format_cpp(uint16_t fmt) {
    switch (fmt) {
        case NM_FMT_A8_UNORM:
        case NM_FMT_R8_UNORM:
        case NM_FMT_R8_UNORM_SRGB:
        case NM_FMT_R8_SNORM:
        case NM_FMT_R8_UINT:
        case NM_FMT_R8_SINT:
        case NM_FMT_STENCIL8:              return 1u;
        case NM_FMT_R16_UNORM:
        case NM_FMT_R16_SNORM:
        case NM_FMT_R16_UINT:
        case NM_FMT_R16_SINT:
        case NM_FMT_R16_FLOAT:
        case NM_FMT_RG8_UNORM:
        case NM_FMT_RG8_UNORM_SRGB:
        case NM_FMT_RG8_SNORM:
        case NM_FMT_RG8_UINT:
        case NM_FMT_RG8_SINT:
        case NM_FMT_GBGR422:
        case NM_FMT_BGRG422:
        case NM_FMT_B5G6R5_UNORM:
        case NM_FMT_A1BGR5_UNORM:
        case NM_FMT_ABGR4_UNORM:
        case NM_FMT_BGR5A1_UNORM:
        case NM_FMT_DEPTH16_UNORM:         return 2u;
        case NM_FMT_R32_UINT:
        case NM_FMT_R32_SINT:
        case NM_FMT_R32_FLOAT:
        case NM_FMT_RG16_UNORM:
        case NM_FMT_RG16_SNORM:
        case NM_FMT_RG16_UINT:
        case NM_FMT_RG16_SINT:
        case NM_FMT_RG16_FLOAT:
        case NM_FMT_RGBA8_UNORM:
        case NM_FMT_RGBA8_UNORM_SRGB:
        case NM_FMT_RGBA8_SNORM:
        case NM_FMT_RGBA8_UINT:
        case NM_FMT_RGBA8_SINT:
        case NM_FMT_BGRA8_UNORM:
        case NM_FMT_BGRA8_UNORM_SRGB:
        case NM_FMT_RGB10A2_UNORM:
        case NM_FMT_RGB10A2_UINT:
        case NM_FMT_BGR10A2_UNORM:
        case NM_FMT_RG11B10_FLOAT:
        case NM_FMT_RGB9E5_FLOAT:
        case NM_FMT_DEPTH32_FLOAT:
        case NM_FMT_DEPTH32_FLOAT_STENCIL8: return 4u;
        case NM_FMT_RG32_UINT:
        case NM_FMT_RG32_SINT:
        case NM_FMT_RG32_FLOAT:
        case NM_FMT_RGBA16_UNORM:
        case NM_FMT_RGBA16_SNORM:
        case NM_FMT_RGBA16_UINT:
        case NM_FMT_RGBA16_SINT:
        case NM_FMT_RGBA16_FLOAT:          return 8u;
        case NM_FMT_RGBA32_UINT:
        case NM_FMT_RGBA32_SINT:
        case NM_FMT_RGBA32_FLOAT:          return 16u;
        default:                           return 0u;
    }
}

void tex_format_block_dims(uint16_t fmt, uint32_t &bw, uint32_t &bh) {
    switch (fmt) {
        case NM_FMT_BC1_RGBA:
        case NM_FMT_BC1_RGBA_SRGB:
        case NM_FMT_BC2_RGBA:
        case NM_FMT_BC2_RGBA_SRGB:
        case NM_FMT_BC3_RGBA:
        case NM_FMT_BC3_RGBA_SRGB:
        case NM_FMT_BC4_R_UNORM:
        case NM_FMT_BC4_R_SNORM:
        case NM_FMT_BC5_RG_UNORM:
        case NM_FMT_BC5_RG_SNORM:
        case NM_FMT_BC6H_RGB_FLOAT:
        case NM_FMT_BC6H_RGB_UFLOAT:
        case NM_FMT_BC7_RGBA_UNORM:
        case NM_FMT_BC7_RGBA_UNORM_SRGB:
        case NM_FMT_EAC_R11_UNORM:
        case NM_FMT_EAC_R11_SNORM:
        case NM_FMT_EAC_RG11_UNORM:
        case NM_FMT_EAC_RG11_SNORM:
        case NM_FMT_EAC_RGBA8:
        case NM_FMT_EAC_RGBA8_SRGB:
        case NM_FMT_ETC2_RGB8:
        case NM_FMT_ETC2_RGB8_SRGB:
        case NM_FMT_ETC2_RGB8A1:
        case NM_FMT_ETC2_RGB8A1_SRGB:
        case NM_FMT_ASTC_4X4_SRGB:
        case NM_FMT_ASTC_4X4_LDR:
        case NM_FMT_ASTC_4X4_HDR:
            bw = 4u; bh = 4u; return;
        case NM_FMT_ASTC_5X4_SRGB:
        case NM_FMT_ASTC_5X4_LDR:
        case NM_FMT_ASTC_5X4_HDR:
            bw = 5u; bh = 4u; return;
        case NM_FMT_ASTC_5X5_SRGB:
        case NM_FMT_ASTC_5X5_LDR:
        case NM_FMT_ASTC_5X5_HDR:
            bw = 5u; bh = 5u; return;
        case NM_FMT_ASTC_6X5_SRGB:
        case NM_FMT_ASTC_6X5_LDR:
        case NM_FMT_ASTC_6X5_HDR:
            bw = 6u; bh = 5u; return;
        case NM_FMT_ASTC_6X6_SRGB:
        case NM_FMT_ASTC_6X6_LDR:
        case NM_FMT_ASTC_6X6_HDR:
            bw = 6u; bh = 6u; return;
        case NM_FMT_ASTC_8X5_SRGB:
        case NM_FMT_ASTC_8X5_LDR:
        case NM_FMT_ASTC_8X5_HDR:
            bw = 8u; bh = 5u; return;
        case NM_FMT_ASTC_8X6_SRGB:
        case NM_FMT_ASTC_8X6_LDR:
        case NM_FMT_ASTC_8X6_HDR:
            bw = 8u; bh = 6u; return;
        case NM_FMT_ASTC_8X8_SRGB:
        case NM_FMT_ASTC_8X8_LDR:
        case NM_FMT_ASTC_8X8_HDR:
            bw = 8u; bh = 8u; return;
        case NM_FMT_ASTC_10X5_SRGB:
        case NM_FMT_ASTC_10X5_LDR:
        case NM_FMT_ASTC_10X5_HDR:
            bw = 10u; bh = 5u; return;
        case NM_FMT_ASTC_10X6_SRGB:
        case NM_FMT_ASTC_10X6_LDR:
        case NM_FMT_ASTC_10X6_HDR:
            bw = 10u; bh = 6u; return;
        case NM_FMT_ASTC_10X8_SRGB:
        case NM_FMT_ASTC_10X8_LDR:
        case NM_FMT_ASTC_10X8_HDR:
            bw = 10u; bh = 8u; return;
        case NM_FMT_ASTC_10X10_SRGB:
        case NM_FMT_ASTC_10X10_LDR:
        case NM_FMT_ASTC_10X10_HDR:
            bw = 10u; bh = 10u; return;
        case NM_FMT_ASTC_12X10_SRGB:
        case NM_FMT_ASTC_12X10_LDR:
        case NM_FMT_ASTC_12X10_HDR:
            bw = 12u; bh = 10u; return;
        case NM_FMT_ASTC_12X12_SRGB:
        case NM_FMT_ASTC_12X12_LDR:
        case NM_FMT_ASTC_12X12_HDR:
            bw = 12u; bh = 12u; return;
        default:
            bw = 1u; bh = 1u; return;
    }
}

uint32_t tex_format_block_bytes(uint16_t fmt) {
    switch (fmt) {
        case NM_FMT_BC1_RGBA:
        case NM_FMT_BC1_RGBA_SRGB:
        case NM_FMT_BC4_R_UNORM:
        case NM_FMT_BC4_R_SNORM:
        case NM_FMT_EAC_R11_UNORM:
        case NM_FMT_EAC_R11_SNORM:
        case NM_FMT_ETC2_RGB8:
        case NM_FMT_ETC2_RGB8_SRGB:
        case NM_FMT_ETC2_RGB8A1:
        case NM_FMT_ETC2_RGB8A1_SRGB:
            return 8u;
        case NM_FMT_BC2_RGBA:
        case NM_FMT_BC2_RGBA_SRGB:
        case NM_FMT_BC3_RGBA:
        case NM_FMT_BC3_RGBA_SRGB:
        case NM_FMT_BC5_RG_UNORM:
        case NM_FMT_BC5_RG_SNORM:
        case NM_FMT_BC6H_RGB_FLOAT:
        case NM_FMT_BC6H_RGB_UFLOAT:
        case NM_FMT_BC7_RGBA_UNORM:
        case NM_FMT_BC7_RGBA_UNORM_SRGB:
        case NM_FMT_EAC_RG11_UNORM:
        case NM_FMT_EAC_RG11_SNORM:
        case NM_FMT_EAC_RGBA8:
        case NM_FMT_EAC_RGBA8_SRGB:
        case NM_FMT_ASTC_4X4_SRGB:
        case NM_FMT_ASTC_5X4_SRGB:
        case NM_FMT_ASTC_5X5_SRGB:
        case NM_FMT_ASTC_6X5_SRGB:
        case NM_FMT_ASTC_6X6_SRGB:
        case NM_FMT_ASTC_8X5_SRGB:
        case NM_FMT_ASTC_8X6_SRGB:
        case NM_FMT_ASTC_8X8_SRGB:
        case NM_FMT_ASTC_10X5_SRGB:
        case NM_FMT_ASTC_10X6_SRGB:
        case NM_FMT_ASTC_10X8_SRGB:
        case NM_FMT_ASTC_10X10_SRGB:
        case NM_FMT_ASTC_12X10_SRGB:
        case NM_FMT_ASTC_12X12_SRGB:
        case NM_FMT_ASTC_4X4_LDR:
        case NM_FMT_ASTC_5X4_LDR:
        case NM_FMT_ASTC_5X5_LDR:
        case NM_FMT_ASTC_6X5_LDR:
        case NM_FMT_ASTC_6X6_LDR:
        case NM_FMT_ASTC_8X5_LDR:
        case NM_FMT_ASTC_8X6_LDR:
        case NM_FMT_ASTC_8X8_LDR:
        case NM_FMT_ASTC_10X5_LDR:
        case NM_FMT_ASTC_10X6_LDR:
        case NM_FMT_ASTC_10X8_LDR:
        case NM_FMT_ASTC_10X10_LDR:
        case NM_FMT_ASTC_12X10_LDR:
        case NM_FMT_ASTC_12X12_LDR:
        case NM_FMT_ASTC_4X4_HDR:
        case NM_FMT_ASTC_5X4_HDR:
        case NM_FMT_ASTC_5X5_HDR:
        case NM_FMT_ASTC_6X5_HDR:
        case NM_FMT_ASTC_6X6_HDR:
        case NM_FMT_ASTC_8X5_HDR:
        case NM_FMT_ASTC_8X6_HDR:
        case NM_FMT_ASTC_8X8_HDR:
        case NM_FMT_ASTC_10X5_HDR:
        case NM_FMT_ASTC_10X6_HDR:
        case NM_FMT_ASTC_10X8_HDR:
        case NM_FMT_ASTC_10X10_HDR:
        case NM_FMT_ASTC_12X10_HDR:
        case NM_FMT_ASTC_12X12_HDR:
            return 16u;
        default:
            return tex_format_cpp(fmt);
    }
}

void format_default_swizzle(uint16_t fmt, enum a8xx_tex_swiz base[4]) {
    // Exact match to Mesa 85fda3b36405 fdl6_format_swiz() (fd6_view.cc:31-118) & golden A740
    // captures (3,138/3,138 R/RG descriptors set SWIZ_X=X, SWIZ_Y=Y, SWIZ_Z=Z, SWIZ_W=ONE):
    // Adreno TPL1 natively fills missing G/B channels with 0 on in-bounds R*/RG* fetches while
    // keeping Y/Z untouched for border-color sampling, and forces SWIZ_W = A8XX_SWIZ_ONE on all
    // non-alpha formats (R*, RG*, RG11B10_FLOAT, Depth/Stencil) while leaving A8_UNORM (native
    // FMT6_A8_UNORM) and RGBA/BGRA at (X, Y, Z, W).
    // Bi-planar YCbCr formats (NV12/P010) use {Z, X, Y, W} per fd6_view.cc:46-68.
    base[0] = A8XX_SWIZ_X;
    base[1] = A8XX_SWIZ_Y;
    base[2] = A8XX_SWIZ_Z;
    base[3] = A8XX_SWIZ_W;
    switch (fmt) {
        case NM_FMT_YCBCR_420V:
        case NM_FMT_YCBCR_420F:
        case NM_FMT_YCBCR_P010:
            // Mesa 85fda3b36405 fdl6_format_swiz() (fd6_view.cc:46-68):
            // Adreno TPL1 2-plane YCbCr returns (Cb, Y, Cr, 1); swizzle {Z, X, Y, W} yields
            // (Cr, Y, Cb, 1) matching Vulkan VK_FORMAT_G8_B8R8_2PLANE_420_UNORM.
            base[0] = A8XX_SWIZ_Z;
            base[1] = A8XX_SWIZ_X;
            base[2] = A8XX_SWIZ_Y;
            base[3] = A8XX_SWIZ_W;
            return;
        case NM_FMT_R8_UNORM:
        case NM_FMT_R8_UNORM_SRGB:
        case NM_FMT_R8_SNORM:
        case NM_FMT_R8_UINT:
        case NM_FMT_R8_SINT:
        case NM_FMT_STENCIL8:
        case NM_FMT_R16_UNORM:
        case NM_FMT_R16_SNORM:
        case NM_FMT_DEPTH16_UNORM:
        case NM_FMT_R16_UINT:
        case NM_FMT_R16_SINT:
        case NM_FMT_R16_FLOAT:
        case NM_FMT_B5G6R5_UNORM:
        case NM_FMT_R32_UINT:
        case NM_FMT_R32_SINT:
        case NM_FMT_R32_FLOAT:
        case NM_FMT_DEPTH32_FLOAT:
        case NM_FMT_DEPTH32_FLOAT_STENCIL8:
        case NM_FMT_RG8_UNORM:
        case NM_FMT_RG8_UNORM_SRGB:
        case NM_FMT_RG8_SNORM:
        case NM_FMT_RG8_UINT:
        case NM_FMT_RG8_SINT:
        case NM_FMT_RG16_UNORM:
        case NM_FMT_RG16_SNORM:
        case NM_FMT_RG16_UINT:
        case NM_FMT_RG16_SINT:
        case NM_FMT_RG16_FLOAT:
        case NM_FMT_RG32_UINT:
        case NM_FMT_RG32_SINT:
        case NM_FMT_RG32_FLOAT:
        case NM_FMT_RG11B10_FLOAT:
        case NM_FMT_RGB9E5_FLOAT:
        case NM_FMT_BC4_R_UNORM:
        case NM_FMT_BC4_R_SNORM:
        case NM_FMT_BC5_RG_UNORM:
        case NM_FMT_BC5_RG_SNORM:
        case NM_FMT_BC6H_RGB_FLOAT:
        case NM_FMT_BC6H_RGB_UFLOAT:
        case NM_FMT_EAC_R11_UNORM:
        case NM_FMT_EAC_R11_SNORM:
        case NM_FMT_EAC_RG11_UNORM:
        case NM_FMT_EAC_RG11_SNORM:
        case NM_FMT_ETC2_RGB8:
        case NM_FMT_ETC2_RGB8_SRGB:
            base[3] = A8XX_SWIZ_ONE;
            break;
        case NM_FMT_GBGR422:
        case NM_FMT_BGRG422:
            // Match Mesa fd6_view.cc:44-68 & Metal GBGR422/BGRG422 spec:
            // Adreno TPL1 decodes 4:2:2 into (X=Y, Y=Cb/U, Z=Cr/V) with WZYX swap;
            // swizzle to Metal (.r=Cr/V, .g=Y, .b=Cb/U, .a=1.0).
            base[0] = A8XX_SWIZ_Z;
            base[1] = A8XX_SWIZ_X;
            base[2] = A8XX_SWIZ_Y;
            base[3] = A8XX_SWIZ_ONE;
            break;
        default:
            break;
    }
}

bool map_swizzle_channel(uint8_t swiz, const enum a8xx_tex_swiz base[4], int ch_idx,
                         enum a8xx_tex_swiz &out) {
    switch (swiz) {
        case NM_A825_SWIZ_DEFAULT: out = base[ch_idx]; return true;
        case NM_A825_SWIZ_ZERO:    out = A8XX_SWIZ_ZERO; return true;
        case NM_A825_SWIZ_ONE:     out = A8XX_SWIZ_ONE; return true;
        case NM_A825_SWIZ_RED:     out = base[0]; return true;
        case NM_A825_SWIZ_GREEN:   out = base[1]; return true;
        case NM_A825_SWIZ_BLUE:    out = base[2]; return true;
        case NM_A825_SWIZ_ALPHA:   out = base[3]; return true;
        default:                   return false;
    }
}


static inline uint32_t u32_lo(uint64_t v) { return (uint32_t)(v & 0xffffffffULL); }
static inline uint32_t u32_hi(uint64_t v) { return (uint32_t)(v >> 32); }

static uint32_t log2_ceil_u32(uint32_t v) {
    if (v <= 1u) return 0u;
    uint32_t r = 0u, x = v - 1u;
    while (x) { x >>= 1u; r++; }
    return r;
}

static bool sample_count_log2(uint32_t n, uint32_t &out) {
    switch (n) {
        case 1: out = 0; return true;
        case 2: out = 1; return true;
        case 4: out = 2; return true;
        case 8: out = 3; return true;
        default: return false;
    }
}

static uint32_t tile_mode_from_layout(uint16_t layout) {
    /* Mesa fdl_tile_mode(): UBWC layouts are TILE6_3 (A8XX never uses TILE6_2 for UBWC). */
    if (layout == NM_LAYOUT_TILED_6_3 || layout == NM_A825_LAYOUT_UBWC) return TILE6_3;
    return TILE6_LINEAR;
}

} // namespace

extern "C" {

NmEmitStatus nm_a825_pack_buffer_descriptor(uint64_t gpu_va, uint64_t size_bytes,
                                            uint32_t out_dwords[16]) {
    if (!out_dwords || gpu_va == 0 || size_bytes == 0 || size_bytes > UINT32_MAX) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);

    /* Mesa tu_descriptor_set.cc write_buffer_descriptor_addr<A8XX>() with
     * storage_16bit && has_isam_v: one FMT6_16_UINT descriptor covers 16/32/64-bit
     * SSBO ops. fdl6_buffer_view_init<A8XX>(): INSTANCE_DESC_BASE_LO/HI carry the
     * full VA (no 64B rounding, no STARTOFFSETTEXELS), NUM_ELEMENTS is 32-bit. */
    uint64_t elements = size_bytes / 2u;
    if (elements == 0) elements = 1;
    if (elements > 0xffffffffULL) elements = 0xffffffffULL;

    out_dwords[0] = A8XX_TEX_MEMOBJ_0_INSTANCE_DESC_BASE_LO(u32_lo(gpu_va));
    out_dwords[1] = A8XX_TEX_MEMOBJ_1_BASE_HI(u32_hi(gpu_va)) |
                    A8XX_TEX_MEMOBJ_1_TYPE(A6XX_TEX_BUFFER) |
                    A8XX_TEX_MEMOBJ_1_STRUCTSIZETEXELS(1);
    out_dwords[2] = A8XX_TEX_MEMOBJ_2_NUM_ELEMENTS((uint32_t)elements);
    /* Mesa fdl6_texswiz<A8XX>: fdl6_format_swiz(R16/R32/R8_UINT) forces W = ONE
     * (util_format_has_alpha() is false), composed with identity X/Y/Z/W. */
    out_dwords[3] = A8XX_TEX_MEMOBJ_3_FMT(FMT6_16_UINT) |
                    A8XX_TEX_MEMOBJ_3_SWAP(WZYX) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_X(A8XX_SWIZ_X) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_Y(A8XX_SWIZ_Y) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_Z(A8XX_SWIZ_Z) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_W(A8XX_SWIZ_ONE);
    out_dwords[4] = A8XX_TEX_MEMOBJ_4_TILE_MODE(TILE6_LINEAR);
    return NM_EMIT_OK;
}

NmEmitStatus nm_a825_pack_buffer_u8_descriptor(uint64_t gpu_va, uint64_t size_bytes,
                                               uint32_t out_dwords[16]) {
    if (!out_dwords || gpu_va == 0 || size_bytes == 0 || size_bytes > UINT32_MAX) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);
    out_dwords[0] = A8XX_TEX_MEMOBJ_0_INSTANCE_DESC_BASE_LO(u32_lo(gpu_va));
    out_dwords[1] = A8XX_TEX_MEMOBJ_1_BASE_HI(u32_hi(gpu_va)) |
                    A8XX_TEX_MEMOBJ_1_TYPE(A6XX_TEX_BUFFER) |
                    A8XX_TEX_MEMOBJ_1_STRUCTSIZETEXELS(1);
    out_dwords[2] = A8XX_TEX_MEMOBJ_2_NUM_ELEMENTS((uint32_t)size_bytes);
    out_dwords[3] = A8XX_TEX_MEMOBJ_3_FMT(FMT6_8_UINT) |
                    A8XX_TEX_MEMOBJ_3_SWAP(WZYX) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_X(A8XX_SWIZ_X) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_Y(A8XX_SWIZ_Y) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_Z(A8XX_SWIZ_Z) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_W(A8XX_SWIZ_ONE);
    out_dwords[4] = A8XX_TEX_MEMOBJ_4_TILE_MODE(TILE6_LINEAR);
    return NM_EMIT_OK;
}

NmEmitStatus nm_a825_pack_ubo_descriptor(uint64_t gpu_va, uint64_t size_bytes,
                                         uint32_t out_dwords[16]) {
    if (!out_dwords || gpu_va == 0 || size_bytes == 0) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    if ((gpu_va & 0xFULL) != 0) {
        return NM_EMIT_ERR_INVALID_ALIGNMENT;
    }
    std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);
    /* Mesa tu_descriptor_set.cc UBO path has no A8XX branch: A6XX_UBO_0/1 encoding. */
    uint64_t vec4s = (size_bytes + 15ULL) / 16ULL;
    if (vec4s > 0x7FFFULL) vec4s = 0x7FFFULL;
    out_dwords[0] = A6XX_UBO_0_BASE_LO(static_cast<uint32_t>(gpu_va & 0xFFFFFFFFULL));
    out_dwords[1] =
        A6XX_UBO_1_BASE_HI(static_cast<uint32_t>((gpu_va >> 32u) & 0x1FFFFULL)) |
        A6XX_UBO_1_SIZE(static_cast<uint32_t>(vec4s));
    return NM_EMIT_OK;
}

NmEmitStatus nm_a825_pack_texture_descriptor(const NmA825TextureDescParams *params,
                                             uint32_t out_dwords[16]) {
    return nm_a825_pack_texture_descriptor_ex(params, nullptr, 0.0f, out_dwords);
}

NmEmitStatus nm_a825_pack_texture_descriptor_ex(const NmA825TextureDescParams *params,
                                                const uint8_t swizzle_rgba[4],
                                                float min_lod_clamp,
                                                uint32_t out_dwords[16]) {
    if (!params || !out_dwords || params->gpu_va == 0 || params->width == 0 || params->height == 0) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    enum a8xx_tex_swiz base_swiz[4];
    format_default_swizzle(params->pixel_format, base_swiz);
    enum a8xx_tex_swiz swiz_x = base_swiz[0];
    enum a8xx_tex_swiz swiz_y = base_swiz[1];
    enum a8xx_tex_swiz swiz_z = base_swiz[2];
    enum a8xx_tex_swiz swiz_w = base_swiz[3];
    if (swizzle_rgba) {
        if (!map_swizzle_channel(swizzle_rgba[0], base_swiz, 0, swiz_x) ||
            !map_swizzle_channel(swizzle_rgba[1], base_swiz, 1, swiz_y) ||
            !map_swizzle_channel(swizzle_rgba[2], base_swiz, 2, swiz_z) ||
            !map_swizzle_channel(swizzle_rgba[3], base_swiz, 3, swiz_w)) {
            return NM_EMIT_ERR_INVALID_ARGUMENT;
        }
    }
    if (params->layout != NM_LAYOUT_LINEAR &&
        params->layout != NM_LAYOUT_TILED_6_3 &&
        params->layout != NM_A825_LAYOUT_UBWC) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }

    enum a6xx_format hw_fmt = FMT6_NONE;
    enum a3xx_color_swap swap = WZYX;
    bool srgb = false;
    bool is_ycbcr_2plane = false;
    if (!map_tex_format(params->pixel_format, params->layout, hw_fmt, swap, srgb, is_ycbcr_2plane)) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
    }

    const uint32_t samples = params->sample_count ? params->sample_count : 1u;
    const uint32_t mips = params->mip_levels ? params->mip_levels : 1u;
    uint32_t samples_log2 = 0u;
    if (!sample_count_log2(samples, samples_log2) || mips > 15u ||
        params->min_line_offset > 15u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    const bool is_ubwc = (params->layout == NM_A825_LAYOUT_UBWC);
    /* Mesa fd6_format_table.c fd6_pipe2swap(): CCU ignores swap and always
     * uses WZYX when tiled (tile_mode != TILE6_LINEAR && !is_mutable), so TP
     * must emit WZYX too. Only linear descriptors carry the format swap. */
    const enum a3xx_color_swap eff_swap = (params->layout == NM_LAYOUT_LINEAR) ? swap : WZYX;

    /* Sampled buffer texture (MTLTextureTypeTextureBuffer): Mesa fdl6_buffer_view_init<A8XX>. */
    if (params->tex_type == NM_A825_TEX_BUFFER) {
        if (is_ycbcr_2plane || params->layout != NM_LAYOUT_LINEAR || samples > 1u || mips > 1u ||
            params->plane1_gpu_va != 0 || params->plane2_gpu_va != 0) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
        }
        if (params->width > 0xffffffffu) {
            return NM_EMIT_ERR_INVALID_ARGUMENT;
        }
        std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);
        out_dwords[0] = A8XX_TEX_MEMOBJ_0_INSTANCE_DESC_BASE_LO(u32_lo(params->gpu_va));
        out_dwords[1] = A8XX_TEX_MEMOBJ_1_BASE_HI(u32_hi(params->gpu_va)) |
                        A8XX_TEX_MEMOBJ_1_TYPE(A6XX_TEX_BUFFER) |
                        A8XX_TEX_MEMOBJ_1_STRUCTSIZETEXELS(1);
        out_dwords[2] = A8XX_TEX_MEMOBJ_2_NUM_ELEMENTS(params->width);
        out_dwords[3] = A8XX_TEX_MEMOBJ_3_FMT(hw_fmt) |
                        A8XX_TEX_MEMOBJ_3_SWAP(swap) |
                        A8XX_TEX_MEMOBJ_3_SWIZ_X(swiz_x) |
                        A8XX_TEX_MEMOBJ_3_SWIZ_Y(swiz_y) |
                        A8XX_TEX_MEMOBJ_3_SWIZ_Z(swiz_z) |
                        A8XX_TEX_MEMOBJ_3_SWIZ_W(swiz_w);
        out_dwords[4] = A8XX_TEX_MEMOBJ_4_TILE_MODE(TILE6_LINEAR) |
                        (srgb ? A8XX_TEX_MEMOBJ_4_SRGB : 0u);
        return NM_EMIT_OK;
    }

    if ((params->gpu_va & 0x3FULL) != 0) {
        return NM_EMIT_ERR_INVALID_ALIGNMENT;
    }
    if (params->width > 16384u || params->height > 16384u) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }

    uint32_t comp_bw = 1u, comp_bh = 1u;
    tex_format_block_dims(params->pixel_format, comp_bw, comp_bh);
    const bool is_compressed = (comp_bw > 1u || comp_bh > 1u);
    if (params->stride_bytes == 0 || (params->stride_bytes & 0x3Fu) != 0 ||
        params->stride_bytes > 0xFFFFFFu / 8u) {
        return NM_EMIT_ERR_INVALID_ALIGNMENT;
    }
    if (is_compressed) {
        const uint32_t block_bytes = tex_format_block_bytes(params->pixel_format);
        const uint32_t min_row = ((params->width + comp_bw - 1u) / comp_bw) * block_bytes;
        if (params->stride_bytes < min_row) {
            return NM_EMIT_ERR_INVALID_ALIGNMENT;
        }
    }

    const bool multi = is_ycbcr_2plane;
    if (multi) {
        if (is_ubwc) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
        }
        if (params->plane1_gpu_va == 0 || (params->plane1_gpu_va & 0x3FULL) != 0 ||
            params->plane1_stride_bytes == 0 || (params->plane1_stride_bytes & 0x3Fu) != 0 ||
            params->plane1_stride_bytes > 0xFFFFu * 64u) {
            return NM_EMIT_ERR_INVALID_ALIGNMENT;
        }
        if (params->tex_type == NM_A825_TEX_3D || samples > 1u || mips != 1u) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
        }
    } else if (is_ubwc) {
        if (params->ubwc_flag_va == 0 || (params->ubwc_flag_va & 0x3FULL) != 0) {
            return NM_EMIT_ERR_INVALID_ALIGNMENT;
        }
        if ((params->ubwc_flag_pitch & 0x3Fu) != 0 || (params->ubwc_flag_pitch >> 6) > 0xFFu) {
            return NM_EMIT_ERR_INVALID_ALIGNMENT;
        }
        if ((params->ubwc_flag_array_pitch & 0xFFFu) != 0 ||
            (params->ubwc_flag_array_pitch >> 12) > 0x7FFFu) {
            return NM_EMIT_ERR_INVALID_ALIGNMENT;
        }
        if (params->ubwc_block_w == 0 || params->ubwc_block_h == 0) {
            return NM_EMIT_ERR_INVALID_ARGUMENT;
        }
    }
    if ((params->array_pitch_bytes & 0xFFFu) != 0 ||
        (params->array_pitch_bytes >> 12) > 0x7FFFFFu) {
        return NM_EMIT_ERR_INVALID_ALIGNMENT;
    }
    if (params->tex_type == NM_A825_TEX_3D && (params->min_array_slice_bytes & 0xFFFu) != 0) {
        return NM_EMIT_ERR_INVALID_ALIGNMENT;
    }

    enum a6xx_tex_type hw_type = A6XX_TEX_2D;
    switch (params->tex_type) {
        case NM_A825_TEX_1D:       hw_type = A6XX_TEX_1D; break;
        case NM_A825_TEX_2D:
        case NM_A825_TEX_2D_ARRAY:
        case NM_A825_TEX_2D_MS:    hw_type = A6XX_TEX_2D; break;
        case NM_A825_TEX_CUBE:     hw_type = A6XX_TEX_CUBE; break;
        case NM_A825_TEX_3D:       hw_type = A6XX_TEX_3D; break;
        default:                   return NM_EMIT_ERR_INVALID_ARGUMENT;
    }

    /* Mesa fdl6_view_init<A8XX>: depth = layer_count (cube: layer_count/6; 3D: depth0). */
    uint32_t depth = 1u;
    if (params->tex_type == NM_A825_TEX_3D) {
        depth = params->depth_or_layers ? params->depth_or_layers : 1u;
    } else {
        uint32_t layers = params->depth_or_layers ? params->depth_or_layers : 1u;
        if (params->tex_type == NM_A825_TEX_CUBE) {
            if ((layers % 6u) != 0u) return NM_EMIT_ERR_INVALID_ARGUMENT;
            layers /= 6u;
        }
        depth = layers;
    }

    std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);
    uint32_t d0 = A8XX_TEX_MEMOBJ_0_BASE_LO(u32_lo(params->gpu_va));
    uint32_t d1 = A8XX_TEX_MEMOBJ_1_BASE_HI(u32_hi(params->gpu_va)) |
                  A8XX_TEX_MEMOBJ_1_TYPE(hw_type);
    uint32_t d2 = A8XX_TEX_MEMOBJ_2_WIDTH(params->width) |
                  A8XX_TEX_MEMOBJ_2_HEIGHT(params->height) |
                  A8XX_TEX_MEMOBJ_2_SAMPLES(static_cast<enum a3xx_msaa_samples>(samples_log2));
    uint32_t d3 = A8XX_TEX_MEMOBJ_3_FMT(hw_fmt) |
                  A8XX_TEX_MEMOBJ_3_SWAP(eff_swap) |
                  A8XX_TEX_MEMOBJ_3_SWIZ_X(swiz_x) |
                  A8XX_TEX_MEMOBJ_3_SWIZ_Y(swiz_y) |
                  A8XX_TEX_MEMOBJ_3_SWIZ_Z(swiz_z) |
                  A8XX_TEX_MEMOBJ_3_SWIZ_W(swiz_w);
    uint32_t d4 = A8XX_TEX_MEMOBJ_4_TILE_MODE(static_cast<enum a6xx_tile_mode>(
                      tile_mode_from_layout(params->layout)));
    if (params->tile_all && !multi) d4 |= A8XX_TEX_MEMOBJ_4_TILE_ALL;
    if (srgb) d4 |= A8XX_TEX_MEMOBJ_4_SRGB;
    uint32_t d5 = 0, d6 = 0, d7 = 0, d8 = 0, d9 = 0;

    if (multi) {
        d4 |= A8XX_TEX_MEMOBJ_4_BASE_U_LO(u32_lo(params->plane1_gpu_va));
        d5 |= A8XX_TEX_MEMOBJ_5_BASE_U_HI(u32_hi(params->plane1_gpu_va));
    } else {
        d1 |= A8XX_TEX_MEMOBJ_1_DEPTH(depth);
        if (is_ubwc) {
            d4 |= A8XX_TEX_MEMOBJ_4_FLAG | A8XX_TEX_MEMOBJ_4_FLAG_LO(u32_lo(params->ubwc_flag_va));
            d5 |= A8XX_TEX_MEMOBJ_5_FLAG_HI(u32_hi(params->ubwc_flag_va)) |
                  A8XX_TEX_MEMOBJ_5_FLAG_BUFFER_PITCH(params->ubwc_flag_pitch);
        }
    }

    d6 = A8XX_TEX_MEMOBJ_6_TEX_LINE_OFFSET(params->stride_bytes * 8u) |
         A8XX_TEX_MEMOBJ_6_MIN_LINE_OFFSET(params->min_line_offset) |
         A8XX_TEX_MEMOBJ_6_MIPLVLS(multi ? 0u : (mips - 1u));

    if (multi) {
        if (params->chroma_midpoint_x) d7 |= A8XX_TEX_MEMOBJ_7_UV_OFFSET_H(0.25f);
        if (params->chroma_midpoint_y) d7 |= A8XX_TEX_MEMOBJ_7_UV_OFFSET_V(0.25f);
        /* Mesa fdl6_view_init<A8XX>() always fills base_addr[2] = iova +
         * fdl_surface_offset(layouts[2]); for 2-plane formats layouts[2] is the
         * zeroed third slot, so base_addr[2] == iova. Mirror that when the
         * caller leaves plane2_gpu_va == 0. */
        const uint64_t v_va = params->plane2_gpu_va ? params->plane2_gpu_va : params->gpu_va;
        d8 |= A8XX_TEX_MEMOBJ_8_BASE_V_LO(u32_lo(v_va));
        d9 |= A8XX_TEX_MEMOBJ_9_BASE_V_HI(u32_hi(v_va)) |
              A8XX_TEX_MEMOBJ_9_UV_PITCH(params->plane1_stride_bytes);
    } else {
        d7 = A8XX_TEX_MEMOBJ_7_ARRAY_SLICE_OFFSET(params->array_pitch_bytes);
        if (params->tex_type == NM_A825_TEX_3D && params->min_array_slice_bytes != 0) {
            d7 |= A8XX_TEX_MEMOBJ_7_MIN_ARRAY_SLIZE_OFFSET(params->min_array_slice_bytes);
        }
        if (is_ubwc) {
            const uint32_t lw = log2_ceil_u32((params->width + params->ubwc_block_w - 1u) /
                                              params->ubwc_block_w);
            const uint32_t lh = log2_ceil_u32((params->height + params->ubwc_block_h - 1u) /
                                              params->ubwc_block_h);
            d8 = A8XX_TEX_MEMOBJ_8_FLAG_ARRAY_PITCH(params->ubwc_flag_array_pitch) |
                 A8XX_TEX_MEMOBJ_8_FLAG_BUFFER_LOGW(lw) |
                 A8XX_TEX_MEMOBJ_8_FLAG_BUFFER_LOGH(lh);
        }
        const float clamped_lod = std::clamp(min_lod_clamp, 0.0f, 4095.0f / 256.0f);
        d9 = A8XX_TEX_MEMOBJ_9_MIN_LOD_CLAMP(clamped_lod);
    }

    out_dwords[0] = d0;
    out_dwords[1] = d1;
    out_dwords[2] = d2;
    out_dwords[3] = d3;
    out_dwords[4] = d4;
    out_dwords[5] = d5;
    out_dwords[6] = d6;
    out_dwords[7] = d7;
    out_dwords[8] = d8;
    out_dwords[9] = d9;
    return NM_EMIT_OK;
}

NmEmitStatus nm_a825_pack_null_texture_descriptor(uint32_t out_dwords[16]) {
    if (!out_dwords) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);
    /* Legal A8XX descriptor with zero extent and all-ZERO swizzle: sam/isam on a
     * nil slot returns (0,0,0,0) and issues no memory access. Mirrors the A740
     * null-slot design (not a Mesa-provided constant; no device A/B yet). */
    out_dwords[0] = A8XX_TEX_MEMOBJ_0_INSTANCE_DESC_BASE_LO(0u);
    out_dwords[1] = A8XX_TEX_MEMOBJ_1_TYPE(A6XX_TEX_BUFFER) |
                    A8XX_TEX_MEMOBJ_1_STRUCTSIZETEXELS(1);
    out_dwords[2] = A8XX_TEX_MEMOBJ_2_NUM_ELEMENTS(0u);
    out_dwords[3] = A8XX_TEX_MEMOBJ_3_FMT(FMT6_8_8_8_8_UNORM) |
                    A8XX_TEX_MEMOBJ_3_SWAP(WZYX) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_X(A8XX_SWIZ_ZERO) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_Y(A8XX_SWIZ_ZERO) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_Z(A8XX_SWIZ_ZERO) |
                    A8XX_TEX_MEMOBJ_3_SWIZ_W(A8XX_SWIZ_ZERO);
    out_dwords[4] = A8XX_TEX_MEMOBJ_4_TILE_MODE(TILE6_LINEAR);
    return NM_EMIT_OK;
}

NmEmitStatus nm_a825_pack_sampler_descriptor(const NmA825SamplerDescParams *params,
                                             uint32_t out_dwords[16]) {
    if (!params || !out_dwords) {
        return NM_EMIT_ERR_INVALID_ARGUMENT;
    }
    std::memset(out_dwords, 0, NM_A825_BINDLESS_DESC_BYTES);

    const enum a6xx_tex_aniso aniso = map_aniso(params->max_anisotropy);
    const bool use_aniso = (aniso != A6XX_TEX_ANISO_1);
    const enum a6xx_tex_filter mag =
        (params->mag_filter == NM_A825_FILTER_LINEAR)
            ? (use_aniso ? A6XX_TEX_ANISO : A6XX_TEX_LINEAR)
            : A6XX_TEX_NEAREST;
    const enum a6xx_tex_filter min =
        (params->min_filter == NM_A825_FILTER_LINEAR)
            ? (use_aniso ? A6XX_TEX_ANISO : A6XX_TEX_LINEAR)
            : A6XX_TEX_NEAREST;
    const bool mip_linear = (params->mip_filter == NM_A825_MIP_LINEAR);
    const bool mip_none = (params->mip_filter == NM_A825_MIP_NONE);

    const float min_lod = std::clamp(params->lod_min_clamp, 0.0f, 4095.0f / 256.0f);
    const float max_lod = mip_none ? 0.0f
                                   : std::clamp(params->lod_max_clamp, min_lod, 4095.0f / 256.0f);
    const float lod_bias = std::clamp(params->lod_bias, -16.0f, 4095.0f / 256.0f);

    enum a6xx_fast_border_color fast_bc = A6XX_BORDER_COLOR_0_0_0_0;
    switch (params->border_color) {
        case NM_A825_BORDER_OPAQUE_BLACK: fast_bc = A6XX_BORDER_COLOR_0_0_0_1; break;
        case NM_A825_BORDER_OPAQUE_WHITE: fast_bc = A6XX_BORDER_COLOR_1_1_1_1; break;
        default:                          fast_bc = A6XX_BORDER_COLOR_0_0_0_0; break;
    }

    /* Mesa tu_sampler.cc A8XX branch: no MIPFILTER_LINEAR_FAR field on A8XX; mip_none
     * is expressed through max_lod = 0 (plus MIPMAPING_DIS only on blit samplers). */
    out_dwords[0] =
        (mip_linear ? A8XX_TEX_SAMP_0_MIPFILTER_LINEAR_NEAR : 0u) |
        A8XX_TEX_SAMP_0_XY_MAG(mag) |
        A8XX_TEX_SAMP_0_XY_MIN(min) |
        A8XX_TEX_SAMP_0_WRAP_S(map_addr_mode(params->addr_s)) |
        A8XX_TEX_SAMP_0_WRAP_T(map_addr_mode(params->addr_t)) |
        A8XX_TEX_SAMP_0_WRAP_R(map_addr_mode(params->addr_r)) |
        A8XX_TEX_SAMP_0_LOD_BIAS(lod_bias) |
        A8XX_TEX_SAMP_0_ANISO(aniso);

    out_dwords[1] =
        A8XX_TEX_SAMP_1_MAX_LOD(max_lod) |
        A8XX_TEX_SAMP_1_MIN_LOD(min_lod) |
        (params->compare_enable
             ? A8XX_TEX_SAMP_1_COMPARE_FUNC(map_sampler_compare(params->compare_func))
             : 0u) |
        (params->unnormalized_coords ? A8XX_TEX_SAMP_1_UNNORM_COORDS : 0u) |
        (params->chroma_linear ? A8XX_TEX_SAMP_1_CHROMA_LINEAR : 0u);

    out_dwords[2] =
        A8XX_TEX_SAMP_2_BCOLOR(0u) |
        A8XX_TEX_SAMP_2_FASTBORDERCOLOR(fast_bc) |
        A8XX_TEX_SAMP_2_FASTBORDERCOLOREN;
    out_dwords[3] = 0u;
    return NM_EMIT_OK;
}

} // extern "C"
