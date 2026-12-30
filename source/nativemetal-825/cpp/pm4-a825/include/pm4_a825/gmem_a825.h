/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Adreno 825 (0x44030000 / onyx) GMEM tile + VSC binning planner (C11/C++20/ObjC++ ABI).
 *
 * Algorithm is the pinned Mesa 85fda3b36405 FD825 GMEM plan:
 *   - src/freedreno/vulkan/tu_pass.cc  tu_gmem_alloc / tu_render_pass_gmem_config
 *     (attachment cpp allocation, FULL vs AVOID_CCU layout, gmem_pixels per layout)
 *   - src/freedreno/vulkan/tu_util.cc  tu_tiling_config_update_tile_layout (best bin walk),
 *     tu_tiling_config_divide_tile (divisor 1..6), tu_tiling_config_update_pipe_layout
 *     (VSC pipes, 32 max), tu_tiling_config_update_pipes (A6XX_VSC_PIPE_CONFIG_REG_* +
 *     CP_SET_BIN_DATA5_0_VSC_SIZE), tu_tiling_config_update_binning / get_tiling_config.
 *
 * FD825 device truth (Mesa freedreno_devices.py:1396-1428 + fd6_gmem_cache.h, reproduced
 * by evidence/T2-a8xx-descriptors/gmem_probe): 0x260000 total GMEM; usable_gmem 0xF0000;
 * gmem config color_ccu_offset 0x1F0000; tile_align 64x32; tile_max 16384x16384;
 * 32 VSC pipes; gmem resolve granularity 16x4.
 *
 * Domain notes (deliberate, documented in docs/T2-a8xx-descriptors-20261230.md):
 *   - Fragment Density Map (pass->has_fdm) is a Vulkan-only feature; Native Metal has no
 *     FDM, so has_fdm is constant 0 (the FDM tile penalty / fdm_offset_vsc paths are not
 *     modelled).
 *   - max_tile_{w,h}_constraint are ~0 (no framebuffer tile-size constraints).
 *   - A pass with zero GMEM attachments (all in_gmem == 0) follows Mesa's cpp_total == 0
 *     path: gmem_pixels = 1024*1024 for both layouts, min_cpp = UINT32_MAX, no offsets.
 *   - Divisor levels (2..6) are computed per layout independently. Mesa's
 *     fb->initd_divisor is a cross-layout lazy-init bookkeeping field; the per-level math
 *     (divide from base, pipe update, revert on !possible / binning broken / >100 tiles)
 *     is identical.
 */
#ifndef NATIVE_METAL_GMEM_A825_H
#define NATIVE_METAL_GMEM_A825_H

#include <stdint.h>

#include "native_metal/command_batch.h"
#include "pm4_a825/pm4_a825_hw.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NM_A825_GMEM_LAYOUT_COUNT        UINT32_C(2)
#define NM_A825_GMEM_LAYOUT_FULL         UINT32_C(0) /* gmem_size = usable_gmem 0xF0000 */
#define NM_A825_GMEM_LAYOUT_AVOID_CCU    UINT32_C(1) /* gmem_size = gmem color_ccu_offset 0x1F0000 */
#define NM_A825_GMEM_DIVISOR_MAX         UINT32_C(6) /* divisor levels 1..6 */
#define NM_A825_GMEM_MAX_ATTACHMENTS     UINT32_C(8)
#define NM_A825_VSC_MAX_PIPES            UINT32_C(32)

/* GMEM resolve granularity (fd_dev_info.gmem_align_w/h for FD825) used by the resolve /
 * store rect alignment, distinct from the tiling gmem_align (8 * 64 * 32 = 0x4000). */
#define NM_A825_GMEM_ALIGN_W             UINT32_C(16)
#define NM_A825_GMEM_ALIGN_H             UINT32_C(4)

/* FD825 GMEM non-tile carveouts (Mesa fd6_calc_gmem_cache_offsets gen8 branch, 4 CCUs).
 * All per-CCU sizes are multiplied by NM_A825_NUM_CCU (4) in the layout. */
#define NM_A825_GMEM_DEPTH_CCU_OFFSET          UINT32_C(0x000F0000)
#define NM_A825_GMEM_COLOR_CCU_OFFSET          UINT32_C(0x001F0000)
#define NM_A825_GMEM_VPC_POS_OFFSET            UINT32_C(0x00200000)
#define NM_A825_GMEM_VPC_ATTR_OFFSET           UINT32_C(0x00218000)
#define NM_A825_GMEM_VPC_BVPOS_OFFSET          UINT32_C(0x00248000)
#define NM_A825_GMEM_DEPTH_CCU_SIZE_PER_CCU    UINT32_C(0x00040000)
#define NM_A825_GMEM_COLOR_CCU_SIZE_PER_CCU    UINT32_C(0x00004000)
#define NM_A825_GMEM_VPC_POS_SIZE_PER_CCU      UINT32_C(0x00006000)
#define NM_A825_GMEM_VPC_ATTR_SIZE_PER_CCU     UINT32_C(0x0000C000)
#define NM_A825_GMEM_VPC_BVPOS_SIZE_PER_CCU    UINT32_C(0x00006000)

/* Sysmem-layout carveout offsets reported by Mesa for the same 0x260000 GMEM. */
#define NM_A825_SYSMEM_DEPTH_CCU_OFFSET        UINT32_C(0x00018000)
#define NM_A825_SYSMEM_COLOR_CCU_OFFSET        UINT32_C(0x00118000)
#define NM_A825_SYSMEM_VPC_POS_OFFSET          UINT32_C(0x00198000)
#define NM_A825_SYSMEM_VPC_ATTR_OFFSET         UINT32_C(0x001C8000)
#define NM_A825_SYSMEM_VPC_BVPOS_OFFSET        UINT32_C(0x00248000)
#define NM_A825_SYSMEM_DEPTH_CCU_SIZE_PER_CCU  UINT32_C(0x00040000)
#define NM_A825_SYSMEM_COLOR_CCU_SIZE_PER_CCU  UINT32_C(0x00020000)
#define NM_A825_SYSMEM_VPC_POS_SIZE_PER_CCU    UINT32_C(0x0000C000)
#define NM_A825_SYSMEM_VPC_ATTR_SIZE_PER_CCU   UINT32_C(0x00020000)
#define NM_A825_SYSMEM_VPC_BVPOS_SIZE_PER_CCU  UINT32_C(0x00006000)

typedef struct NmA825GmemAttachment {
    uint32_t cpp;            /* bytes per pixel incl. samples (Mesa tu_render_pass_attachment.cpp) */
    uint32_t samples;        /* 1/2/4/8; separate-stencil cpp when is_d32s8 == 1 */
    uint32_t first_subpass;  /* allocation sharing range (single-subpass pass: 0 / 0) */
    uint32_t last_subpass;
    uint8_t  in_gmem;        /* 1 = attachment rendered in GMEM, 0 = sysmem (ignored by budget) */
    uint8_t  is_d32s8;       /* 1 = D32_FLOAT_S8_UINT (separate stencil alloc of cpp=samples) */
    uint8_t  reserved[2];
} NmA825GmemAttachment;

typedef struct NmA825GmemPlanParams {
    uint32_t width;     /* framebuffer width, 1..16384 */
    uint32_t height;    /* framebuffer height, 1..16384 */
    uint32_t layers;    /* MAX(fb.layers, pass.views), 1..2048 */
    uint32_t attachment_count; /* 1..NM_A825_GMEM_MAX_ATTACHMENTS */
    NmA825GmemAttachment attachments[NM_A825_GMEM_MAX_ATTACHMENTS];
} NmA825GmemPlanParams;

typedef struct NmA825GmemTiling {
    uint32_t tile_w;           /* tiling->tile0.width (~0 when !possible) */
    uint32_t tile_h;           /* tiling->tile0.height */
    uint32_t tile_count_w;     /* vsc.tile_count */
    uint32_t tile_count_h;
    uint32_t pipe0_w;          /* vsc.pipe0: tiles per VSC pipe */
    uint32_t pipe0_h;
    uint32_t pipe_count_w;     /* vsc.pipe_count */
    uint32_t pipe_count_h;
    uint32_t used_pipes;       /* pipe_count_w * pipe_count_h */
    uint32_t binning_useful;   /* tile_count > 2 */
    uint32_t binning_possible; /* pipe0.w * pipe0.h <= 32 */
    uint32_t possible;
    uint32_t pipe_config[NM_A825_VSC_MAX_PIPES]; /* A6XX_VSC_PIPE_CONFIG_REG_* packed */
    uint32_t pipe_sizes[NM_A825_VSC_MAX_PIPES];  /* CP_SET_BIN_DATA5_0_VSC_SIZE(pipe_w*pipe_h) */
} NmA825GmemTiling;

typedef struct NmA825GmemPlan {
    uint32_t tile_align_w;   /* pass->tile_align_w (FD825: always 64; cpp1 widening branch is dead) */
    uint32_t tile_align_h;   /* device tile_align_h (32); tiling may shift it up for layers > 1 */
    uint32_t min_cpp;        /* min alloc cpp (UINT32_MAX when no gmem attachment) */
    uint32_t gmem_align;     /* 8 * tile_align_w * tile_align_h = 0x4000 */
    uint32_t gmem_align_w;   /* 16 (resolve granularity) */
    uint32_t gmem_align_h;   /* 4 */
    uint32_t gmem_pixels[NM_A825_GMEM_LAYOUT_COUNT];      /* pass->gmem_pixels[layout] */
    uint32_t gmem_bytes_used[NM_A825_GMEM_LAYOUT_COUNT];  /* derived: allocation cursor */
    int32_t  attachment_gmem_offset[NM_A825_GMEM_MAX_ATTACHMENTS][NM_A825_GMEM_LAYOUT_COUNT];
    int32_t  attachment_stencil_gmem_offset[NM_A825_GMEM_MAX_ATTACHMENTS][NM_A825_GMEM_LAYOUT_COUNT];
    NmA825GmemTiling tiling[NM_A825_GMEM_LAYOUT_COUNT][NM_A825_GMEM_DIVISOR_MAX];
} NmA825GmemPlan;

/* Plan the FD825 GMEM tile layout / VSC pipes for a render pass. Rejects NULL, zero or
 * >16384 width/height, layers 0/>2048, attachment_count 0/>8, gmem attachments with cpp 0
 * or cpp > 256, and samples outside {1,2,4,8}. Attachment offsets are -1 when the
 * attachment is not in GMEM or when the layout is impossible (gmem_pixels == 0). */
NmEmitStatus nm_a825_plan_gmem(const NmA825GmemPlanParams *params, NmA825GmemPlan *out_plan);

/* Divisor level lookup (1..6); NULL on NULL plan / bad layout / divisor out of range. */
const NmA825GmemTiling *nm_a825_gmem_tiling_for_divisor(const NmA825GmemPlan *plan,
                                                        uint32_t layout, uint32_t divisor);

/* gmem_size fed to Mesa's block allocator: FULL -> NM_A825_GMEM_USABLE_BYTES (0xF0000),
 * AVOID_CCU -> NM_A825_GMEM_COLOR_CCU_OFFSET (0x1F0000). */
uint32_t nm_a825_gmem_layout_budget_bytes(uint32_t layout);

#ifdef __cplusplus
}
#endif

#endif /* NATIVE_METAL_GMEM_A825_H */
