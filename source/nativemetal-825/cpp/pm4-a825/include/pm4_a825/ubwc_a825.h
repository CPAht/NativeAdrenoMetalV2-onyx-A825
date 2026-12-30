/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Adreno 825 (0x44030000, A8XX) Image Layout & UBWC 5.0 Calculator (C11/C++20/ObjC++ ABI).
 *
 * Exact port of pinned Mesa 85fda3b36405 `src/freedreno/fdl/fd6_layout.c`
 * `fdl6_layout_image()` + `freedreno_layout.h` helpers for the FD825 device entry
 * (`supports_linear_mipmap_threshold_in_blocks = true`,
 *  `has_ubwc_linear_mipmap_fallback = true`, `has_8bpp_ubwc = true`).
 * Golden reference: evidence/T2-a8xx-layout/layout-golden.txt (57 cases, generated
 * straight from Mesa's fdl6_layout_image via layout_oracle.cpp).
 *
 * BO layout convention (identical to Mesa fdl_layout):
 *   - UBWC flag planes live at offset 0 for all layers/levels
 *     (`ubwc_layer_size * array_layers * depth0` bytes total, 4 KiB aligned slices)
 *   - Pixel (TILE6_3 macrotile or TILE6_LINEAR) slices follow, shifted by
 *     `ubwc_total_bytes`; per-layer stride is `layer_size` (layer_first) or
 *     `slices[level].size0` (3D)
 *   - `size_bytes` covers both regions (`fdl_layout.size`)
 *
 * Per-level linear fallback: levels whose minified width is below
 * `linear_fallback_threshold_texels` (= 16 * format block width on A8XX) drop
 * UBWC and (unless TILE_ALL) fall back to TILE6_LINEAR, exactly like
 * `fdl_tile_mode()` / `fdl_ubwc_enabled()`.
 *
 * Plane model mirrors turnip `tu6_plane_format()`:
 *   - NM_FMT_YCBCR_420V / NM_FMT_YCBCR_420F: plane 0 -> Y8 (cpp 1, UBWC block
 *     32x8), plane 1 -> R8G8 (cpp 2, 2 components => r8g8 layout, UBWC block 16x8)
 *   - NM_FMT_DEPTH32_FLOAT_STENCIL8: plane 0 -> Z32_FLOAT, plane 1 -> STENCIL8
 *     (stencil plane never gets UBWC, per tu_image.cc:721-723)
 *   - All other formats: single plane (plane must be 0)
 *   - NM_FMT_YCBCR_P010 / NM_FMT_GBGR422 / NM_FMT_BGRG422: not laid out here
 */
#ifndef NATIVE_METAL_UBWC_A825_H
#define NATIVE_METAL_UBWC_A825_H

#include <stdint.h>

#include "native_metal/command_batch.h"
#include "native_metal/resource_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NM_A825_LAYOUT_MAX_MIP_LEVELS          UINT32_C(15)   /* FDL_MAX_MIP_LEVELS */
#define NM_A825_LAYOUT_MAX_ARRAY_LAYERS        UINT32_C(2048)
#define NM_A825_LAYOUT_MAX_DIM                 UINT32_C(16384) /* FD825 tile_max_w/h */
#define NM_A825_LAYOUT_LINEAR_FALLBACK_TEXELS  UINT32_C(16)   /* FDL_LINEAR_FALLBACK_THRESHOLD */
#define NM_A825_LAYOUT_UBWC_TILE_W_ALIGN       UINT32_C(64)   /* RGB_TILE_WIDTH_ALIGNMENT */
#define NM_A825_LAYOUT_UBWC_TILE_H_ALIGN       UINT32_C(16)   /* RGB_TILE_HEIGHT_ALIGNMENT */
#define NM_A825_LAYOUT_UBWC_MIP_TILE_H_ALIGN   UINT32_C(64)   /* mipmapped UBWC height alignment */
#define NM_A825_LAYOUT_UBWC_PLANE_ALIGN        UINT32_C(4096) /* UBWC_PLANE_SIZE_ALIGNMENT */
#define NM_A825_LAYOUT_TILED_BASE_ALIGN        UINT32_C(4096)
#define NM_A825_LAYOUT_LINEAR_BASE_ALIGN       UINT32_C(64)

/* a6xx_tile_mode values used by A8XX (`TILE6_LINEAR` = 0, `TILE6_3` = 3). */
enum NmA825LayoutTileMode {
    NM_A825_LAYOUT_TILE_LINEAR = 0,
    NM_A825_LAYOUT_TILE_6_3    = 3,
};

typedef struct NmA825ImageLayoutParams {
    uint16_t pixel_format;  /* NmPixelFormat */
    uint8_t  plane;         /* 0 or 1 (plane model above); 0 for single-plane formats */
    uint8_t  is_3d;         /* 0 => 2D/array (layer_first), 1 => 3D volume */
    uint8_t  tile_mode;     /* requested NmA825LayoutTileMode (0 linear, 3 TILE6_3) */
    uint8_t  ubwc;          /* request UBWC 5.0 (0/1); may be dropped per Mesa rules */
    uint8_t  reserved0[3];  /* must be zero */
    uint32_t width;         /* texels/blocks at level 0, 1..16384 */
    uint32_t height;        /* texels/blocks at level 0, 1..16384 */
    uint32_t depth;         /* 3D depth (0/1 for non-3D), 0 => 1 */
    uint32_t mip_levels;    /* 0 => 1, max 15 */
    uint32_t array_layers;  /* 0 => 1, max 2048 */
    uint32_t sample_count;  /* 0 => 1, allowed 1/2/4/8 */
} NmA825ImageLayoutParams;

typedef struct NmA825ImageSlice {
    uint64_t offset;        /* pixel slice base offset in BO (includes UBWC shift) */
    uint32_t size0;         /* slice bytes for one layer at this level (fdl_slice.size0) */
    uint32_t pitch;         /* row pitch bytes at this level (fdl_pitch) */
    uint64_t ubwc_offset;   /* flag slice base offset in BO (valid if ubwc_size0 != 0) */
    uint32_t ubwc_size0;    /* flag slice bytes at this level (0 => linear level, no UBWC) */
    uint32_t ubwc_pitch;    /* flag row pitch bytes, 64-byte aligned (fdl_ubwc_pitch) */
    uint32_t width;         /* u_minify(width0, level) */
    uint32_t height;        /* u_minify(height0, level) */
    uint32_t ubwc_logw;     /* ceil_log2(ceil_div(width, ubwc_block_width)) */
    uint32_t ubwc_logh;     /* ceil_log2(ceil_div(height, ubwc_block_height)) */
    uint8_t  tile_mode;     /* effective TILE6_* at this level (fdl_tile_mode) */
    uint8_t  ubwc;          /* 1 if this level has UBWC (fdl_ubwc_enabled) */
    uint8_t  reserved0[2];
} NmA825ImageSlice;

typedef struct NmA825ImageLayout {
    uint16_t pixel_format;  /* caller NmPixelFormat */
    uint8_t  plane;
    uint8_t  is_3d;
    uint8_t  layer_first;   /* !is_3d */
    uint8_t  tile_mode;     /* resolved top-level tile mode (fdl_layout.tile_mode) */
    uint8_t  ubwc;          /* resolved UBWC flag (fdl_layout.ubwc) */
    uint8_t  tile_all;      /* fdl_layout.tile_all (depth/stencil forces 1) */
    uint8_t  pitchalign;    /* log2 pitch alignment incl. +6 (fdl_layout.pitchalign) */
    uint8_t  pitchalign_rel;/* pitchalign - 6 (descriptor MIN_LINE_OFFSET) */
    uint8_t  reserved0[2];
    uint32_t width0;
    uint32_t height0;
    uint32_t depth0;
    uint32_t mip_levels;
    uint32_t array_layers;
    uint32_t sample_count;
    uint32_t base_align;    /* required base address alignment in bytes (64 or 4096) */
    uint32_t cpp;           /* bytes per block/pixel incl. samples */
    uint32_t cpp_shift;     /* log2(cpp) */
    uint32_t cpp_base;      /* bytes per block/pixel before samples */
    uint32_t nr_components;
    uint32_t block_width;   /* format block width (BC/ASTC), 1 otherwise */
    uint32_t block_height;
    uint32_t is_depth_or_stencil;
    uint32_t ubwc_block_width;   /* UBWC block width in pixels (0 if unsupported) */
    uint32_t ubwc_block_height;
    uint32_t ubwc_width0;   /* level-0 UBWC flag row pitch in bytes (64-aligned) */
    uint32_t ubwc_height0;  /* level-0 UBWC flag height (rows, 16 or 64 aligned) */
    uint32_t linear_fallback_threshold_texels;
    uint32_t pitch0;        /* level-0 row pitch bytes (fdl_layout.pitch0) */
    uint64_t layer_size;    /* layer-first per-layer pixel stride (4 KiB aligned; 0 for 3D) */
    uint64_t ubwc_layer_size;  /* per-layer UBWC flag bytes summed over levels */
    uint64_t ubwc_total_bytes; /* ubwc_layer_size * array_layers * depth0 (flag region at BO offset 0) */
    uint64_t size_bytes;    /* total BO bytes (fdl_layout.size) */
    NmA825ImageSlice slices[NM_A825_LAYOUT_MAX_MIP_LEVELS];
} NmA825ImageLayout;

typedef struct NmA825UbwcFormatInfo {
    uint32_t cpp_base;      /* bytes per block/pixel, single sample */
    uint32_t cpp;           /* cpp_base * sample_count */
    uint32_t block_width;   /* format block width (BC/ASTC), 1 otherwise */
    uint32_t block_height;
    uint32_t nr_components;
    uint32_t is_depth_or_stencil;
    uint32_t is_r8g8_layout; /* cpp==2 && nr_components==2 (non-mutable RG8) */
    uint32_t ubwc_block_width;  /* 0 => UBWC not supported for this format */
    uint32_t ubwc_block_height;
    uint32_t linear_fallback_threshold_texels;
    uint32_t tiled_pitchalign_rel; /* fdl6_tile_alignment pitchalign (descriptor MIN_LINE_OFFSET) */
    uint32_t tiled_height_align;   /* fdl6_tile_alignment heightalign (16 or 32) */
} NmA825UbwcFormatInfo;

/* Resolve NmPixelFormat + plane + sample_count into Mesa util_format properties,
 * UBWC5 block dimensions and tiled alignment (fdl6_get_ubwc_blockwidth +
 * fdl6_tile_alignment + fdl_linear_fallback_threshold_texels). */
NmEmitStatus nm_a825_ubwc5_format_info(uint16_t pixel_format,
                                       uint32_t plane,
                                       uint32_t sample_count,
                                       NmA825UbwcFormatInfo *out_info);

/* Compute the full fdl_layout equivalent (all levels, UBWC5 flag plane and pixel
 * plane offsets/sizes, linear fallback, tile_all, 3D slice size reduction). */
NmEmitStatus nm_a825_compute_image_layout(const NmA825ImageLayoutParams *params,
                                          NmA825ImageLayout *out_layout);

/* fdl_layer_stride(): layer stride bytes at `level` (layer_size if layer_first else slices[level].size0). */
uint32_t nm_a825_image_layer_stride(const NmA825ImageLayout *layout, uint32_t level);

/* fdl_surface_offset(): pixel slice offset for (level, layer). */
uint64_t nm_a825_image_pixel_offset(const NmA825ImageLayout *layout, uint32_t level, uint32_t layer);

/* fdl_ubwc_offset(): UBWC flag slice offset for (level, layer). */
uint64_t nm_a825_image_ubwc_offset(const NmA825ImageLayout *layout, uint32_t level, uint32_t layer);

#ifdef __cplusplus
}
#endif

#endif /* NATIVE_METAL_UBWC_A825_H */
