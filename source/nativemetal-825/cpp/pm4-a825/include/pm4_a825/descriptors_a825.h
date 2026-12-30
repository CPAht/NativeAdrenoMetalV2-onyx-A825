/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Adreno 825 (0x44030000, A8XX Gen8.6.0) 64-byte Bindless Descriptor Packer (C11/C++20/ObjC++ ABI).
 *
 * Layout is the A8XX descriptor layout from Mesa 85fda3b36405
 * (src/freedreno/fdl/fd6_view.cc fdl6_view_init<CHIP>=A8XX branch,
 *  fdl6_buffer_view_init<CHIP>=A8XX branch, tu_sampler.cc A8XX branch),
 * packed exclusively through the generated a8xx_descriptors.xml.h builders
 * (zero hand-rolled bitfields).
 *
 * A8XX differs from A6XX/A7XX in every word — do NOT reuse a6xx_descriptors
 * builders or A740 word positions here:
 *   d0  BASE_LO[31:6] (>>6)            | TEX_BUFFER: INSTANCE_DESC_BASE_LO[31:0]
 *   d1  BASE_HI[16:0] TYPE[19:17] DEPTH[31:20] | TEX_BUFFER: BASE_HI TYPE STRUCTSIZETEXELS[31:20]
 *   d2  WIDTH[14:0] HEIGHT[29:15] SAMPLES[31:30] | TEX_BUFFER: NUM_ELEMENTS[31:0]
 *   d3  FMT[7:0] SWAP[9:8] SWIZ_X/Y/Z/W[12:10,15:13,18:16,21:19]
 *   d4  TILE_MODE[1:0] FLAG[2] TILE_ALL[4] SRGB[5] FLAG_LO/BASE_U_LO[31:6]
 *   d5  FLAG_HI/BASE_U_HI[16:0] FLAG_BUFFER_PITCH[24:17] MUTABLEEN[31]
 *   d6  TEX_LINE_OFFSET[23:0](bits=pitch*8) MIN_LINE_OFFSET[27:24] MIPLVLS[31:28]
 *   d7  ARRAY_SLICE_OFFSET[22:0](>>12) MIN_ARRAY_SLIZE_OFFSET[27:24](>>12) | UV_OFFSET_H/V[25:24,27:26]
 *   d8  FLAG_ARRAY_PITCH[14:0](>>12) FLAG_BUFFER_LOGW[27:24] LOGH[31:28] | BASE_V_LO[31:6](>>6)
 *   d9  MIN_LOD_CLAMP[30:19] | BASE_V_HI[16:0] UV_PITCH[26:17](>>6)
 *
 * Bindless slot map is the shared compiler ABI (identical slot numbers to pm4-a740).
 */
#ifndef NATIVE_METAL_DESCRIPTORS_A825_H
#define NATIVE_METAL_DESCRIPTORS_A825_H

#include <stdint.h>

#include "native_metal/command_batch.h"
#include "native_metal/resource_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NM_A825_BINDLESS_DESC_DWORDS         UINT32_C(16)
#define NM_A825_BINDLESS_DESC_BYTES          UINT32_C(64)
#define NM_A825_BINDLESS_SLOT_COUNT          UINT32_C(248)
#define NM_A825_BINDLESS_TABLE_BYTES         UINT32_C(16384) /* 4 pages >= 248 * 64B (15,872B) */
#define NM_A825_SLOT_ARGBUF_BASE             UINT32_C(256)
#define NM_A825_SLOT_ARGBUF_STRIDE           UINT32_C(32)
#define NM_A825_BINDLESS_ARGBUF_SLOT_COUNT   UINT32_C(1280) /* 256 + 32*32 slots */
#define NM_A825_BINDLESS_ARGBUF_TABLE_BYTES  UINT32_C(81920) /* 20 pages = 1280 * 64B */

#define NM_A825_SLOT_BUFFER_BASE         UINT32_C(0)
#define NM_A825_SLOT_BUFFER_MAX          UINT32_C(31)
#define NM_A825_SLOT_BUF_VA_TABLE        UINT32_C(31) /* Internal 32x u64 buffer GPU VA UBO */
#define NM_A825_SLOT_TEXTURE_BASE        UINT32_C(32)
#define NM_A825_SLOT_TEXTURE_MAX         UINT32_C(128)
#define NM_A825_SLOT_SAMPLER_BASE        UINT32_C(160)
#define NM_A825_SLOT_SAMPLER_MAX         UINT32_C(16)
#define NM_A825_SLOT_INLINE_SAMP_BASE    UINT32_C(176)
#define NM_A825_SLOT_INLINE_SAMP_MAX     UINT32_C(16)
#define NM_A825_SLOT_FB_FETCH_BASE       UINT32_C(192)
#define NM_A825_SLOT_FB_FETCH_MAX        UINT32_C(8)
#define NM_A825_SLOT_ARGBUF_TP_BASE      UINT32_C(200)
#define NM_A825_SLOT_ARGBUF_TP_MAX       UINT32_C(32)
#define NM_A825_SLOT_MIP_WRITE_BASE      UINT32_C(232)
#define NM_A825_SLOT_MIP_WRITE_MAX       UINT32_C(16)

/* The schema enum keeps the historical A740 name; on A825 the selector means
 * UBWC version 5 (NM_A825_UBWC_VERSION == 5, swizzle 6). */
#define NM_A825_LAYOUT_UBWC              ((uint16_t)NM_LAYOUT_UBWC_4)

enum NmA825TexType {
    NM_A825_TEX_1D       = 0,
    NM_A825_TEX_2D       = 1,
    NM_A825_TEX_CUBE     = 2,
    NM_A825_TEX_3D       = 3,
    NM_A825_TEX_BUFFER   = 4,
    NM_A825_TEX_2D_ARRAY = 5,
    NM_A825_TEX_2D_MS    = 6,
};

enum NmA825TexFilter {
    NM_A825_FILTER_NEAREST = 0,
    NM_A825_FILTER_LINEAR  = 1,
};

enum NmA825MipFilter {
    NM_A825_MIP_NONE    = 0,
    NM_A825_MIP_NEAREST = 1,
    NM_A825_MIP_LINEAR  = 2,
};

enum NmA825AddressMode {
    NM_A825_ADDR_CLAMP_TO_EDGE   = 0,
    NM_A825_ADDR_REPEAT          = 1,
    NM_A825_ADDR_MIRROR_REPEAT   = 2,
    NM_A825_ADDR_CLAMP_TO_BORDER = 3,
    NM_A825_ADDR_MIRROR_CLAMP    = 4,
};

enum NmA825BorderColor {
    NM_A825_BORDER_TRANSPARENT_BLACK = 0,
    NM_A825_BORDER_OPAQUE_BLACK      = 1,
    NM_A825_BORDER_OPAQUE_WHITE      = 2,
};

/* A8XX texture swizzle selector; numeric values ARE enum a8xx_tex_swiz
 * (IDENTITY=0, ZERO=1, ONE=2, X=3, Y=4, Z=5, W=6) plus DEFAULT meaning
 * "keep the format's implicit channel" (resolved to X/Y/Z/W or format default). */
enum NmA825TexSwizzle {
    NM_A825_SWIZ_DEFAULT = 0, /* format-implicit: R->X, G->Y, B->Z, A->W (or format rule) */
    NM_A825_SWIZ_ZERO    = 1,
    NM_A825_SWIZ_ONE     = 2,
    NM_A825_SWIZ_RED     = 3,
    NM_A825_SWIZ_GREEN   = 4,
    NM_A825_SWIZ_BLUE    = 5,
    NM_A825_SWIZ_ALPHA   = 6,
};

typedef struct NmA825TextureDescParams {
    uint64_t gpu_va;              /* plane 0 base VA, 64-byte aligned. For UBWC this is the
                                   * pixel base AFTER the flag area (Mesa fdl_surface_offset:
                                   * base + ubwc_layer_size * layers). */
    uint64_t plane1_gpu_va;       /* U plane VA for 2/3-plane YCbCr, else 0 */
    uint64_t plane2_gpu_va;       /* V plane VA for 3-plane YCbCr; 0 => same base as plane 0
                                   * (Mesa fdl6_view_init<A8XX> leaves base_addr[2] = iova for
                                   * 2-plane formats because layouts[2] is the zeroed slot). */
    uint64_t ubwc_flag_va;        /* single-plane UBWC flag buffer VA (0 => not UBWC) */
    uint32_t width;               /* pixels (block units for compressed formats) */
    uint32_t height;
    uint32_t depth_or_layers;     /* 3D depth; cube=6; 2D array layers; >=1 */
    uint32_t stride_bytes;        /* plane 0 row pitch in bytes */
    uint32_t plane1_stride_bytes; /* U plane row pitch in bytes (YCbCr) */
    uint32_t array_pitch_bytes;   /* layer/slice stride in bytes, 4 KiB aligned */
    uint32_t mip_levels;          /* >= 1 */
    uint32_t sample_count;        /* 1, 2, 4, 8 */
    uint16_t pixel_format;        /* NmPixelFormat */
    uint16_t layout;              /* NmImageLayout / NM_A825_LAYOUT_UBWC */
    uint32_t tex_type;            /* NmA825TexType */
    uint32_t chroma_midpoint_x;   /* 1 => UV_OFFSET_H = 0.25 */
    uint32_t chroma_midpoint_y;   /* 1 => UV_OFFSET_V = 0.25 */
    uint32_t min_line_offset;     /* fdl pitchalign - 6, 0..15 */
    uint32_t tile_all;            /* 1 => TILE_ALL (TILE6_3 mip layout) */
    uint32_t min_array_slice_bytes; /* 3D only: last-slice size in bytes (4 KiB aligned) */
    uint32_t ubwc_block_w;        /* UBWC block width in pixels (16 for cpp<=4) */
    uint32_t ubwc_block_h;        /* UBWC block height in pixels (4 for cpp<=4) */
    uint32_t ubwc_flag_pitch;     /* UBWC flag row pitch bytes, 64-byte aligned */
    uint32_t ubwc_flag_array_pitch; /* UBWC flag layer stride bytes, 4 KiB aligned */
} NmA825TextureDescParams;

typedef struct NmA825SamplerDescParams {
    uint32_t min_filter;           /* NmA825TexFilter */
    uint32_t mag_filter;           /* NmA825TexFilter */
    uint32_t mip_filter;           /* NmA825MipFilter */
    uint32_t max_anisotropy;       /* 1..16 */
    uint32_t addr_s;               /* NmA825AddressMode */
    uint32_t addr_t;
    uint32_t addr_r;
    uint32_t compare_enable;       /* 0 or 1 */
    uint32_t compare_func;         /* NmCompareFunc */
    uint32_t unnormalized_coords;  /* 0 or 1 */
    uint32_t border_color;         /* NmA825BorderColor */
    uint32_t chroma_linear;        /* 0 or 1 -> TEX_SAMP_1_CHROMA_LINEAR (A8XX bit 29) */
    float    lod_min_clamp;
    float    lod_max_clamp;
    float    lod_bias;
} NmA825SamplerDescParams;

/* Pack a 64B A8XX SSBO descriptor: FMT6_16_UINT, INSTANCE_DESC_BASE_LO/HI,
 * STRUCTSIZETEXELS=1, NUM_ELEMENTS = size/2 (Mesa tu_descriptor_set.cc
 * write_buffer_descriptor_addr<A8XX> + fd6_view.cc fdl6_buffer_view_init<A8XX>).
 * A8XX carries no A7XX SSBO emulation words (d7/d8/d11/d12 stay 0). */
NmEmitStatus nm_a825_pack_buffer_descriptor(uint64_t gpu_va, uint64_t size_bytes,
                                            uint32_t out_dwords[16]);

/* Pack a 64B A8XX R8_UINT buffer texture descriptor (FMT6_8_UINT, NUM_ELEMENTS = size). */
NmEmitStatus nm_a825_pack_buffer_u8_descriptor(uint64_t gpu_va, uint64_t size_bytes,
                                               uint32_t out_dwords[16]);

/* Pack a 64B A8XX UBO descriptor (A6XX_UBO_0/1 unchanged on A8XX). */
NmEmitStatus nm_a825_pack_ubo_descriptor(uint64_t gpu_va, uint64_t size_bytes,
                                         uint32_t out_dwords[16]);

/* Pack a 64B A8XX texture / image / YCbCr / buffer descriptor (identity swizzle, min_lod=0). */
NmEmitStatus nm_a825_pack_texture_descriptor(const NmA825TextureDescParams *params,
                                             uint32_t out_dwords[16]);

/* Same with explicit per-channel swizzle (swizzle_rgba[4] of NmA825TexSwizzle; NULL => format
 * default) and min_lod_clamp (written to d9 MIN_LOD_CLAMP, ufixed 8). */
NmEmitStatus nm_a825_pack_texture_descriptor_ex(const NmA825TextureDescParams *params,
                                                const uint8_t swizzle_rgba[4],
                                                float min_lod_clamp,
                                                uint32_t out_dwords[16]);

/* Pack a 64B A8XX safe null texture descriptor: FMT6_8_8_8_8_UNORM + TILE6_LINEAR +
 * TEX_BUFFER + all-ZERO swizzle, empty. TEX_BUFFER on A8XX uses NUM_ELEMENTS/FMT/SWIZ in
 * d2/d3; d1 carries TYPE only (no DEPTH), so sam/isam on unbound slots touches no memory. */
NmEmitStatus nm_a825_pack_null_texture_descriptor(uint32_t out_dwords[16]);

/* Pack a 16B A8XX sampler descriptor (A8XX_TEX_SAMP_0..3) into a 64B slot (d4..d15 zeroed). */
NmEmitStatus nm_a825_pack_sampler_descriptor(const NmA825SamplerDescParams *params,
                                             uint32_t out_dwords[16]);

#ifdef __cplusplus
}
#endif

#endif /* NATIVE_METAL_DESCRIPTORS_A825_H */
