/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Adreno 825 (Redmi Turbo 4 Pro / onyx) PM4 hardware contract.
 * All constants are live-silicon verified via KGSL IOCTL_KGSL_DEVICE_GETPROPERTY
 * and cross-checked against Mesa freedreno_devices.py `FD825` (a8xx_825).
 * C11 / C++20 ABI safe. */
#ifndef NATIVE_METAL_PM4_A825_HW_H
#define NATIVE_METAL_PM4_A825_HW_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NM_A825_CHIP_ID              UINT32_C(0x44030000)
#define NM_A825_GMEM_BASE            UINT64_C(0x0000000004000000)
#define NM_A825_GMEM_BYTES           UINT32_C(0x00260000) /* 2432 KiB, NOT 3/12 MiB */
/* 0x260000 - 4*(depth CCU 262144 + color CCU 16384 + VPC pos 24576 + attr 49152 +
 * bv_pos 24576) = 0xF0000 (960 KiB). Provenance: Mesa 85fda3b freedreno_devices.py
 * FD825 gmem props (`gmem_per_ccu_depth_cache_size=262144`, color=16384,
 * vpc attr/pos/bvpos=49152/24576/24576) through fd6_gmem_cache.h gen8 branch
 * (`fd6_calc_gmem_cache_offsets`), reproduced by evidence/T2-a8xx-descriptors/gmem_probe. */
#define NM_A825_GMEM_USABLE_BYTES    UINT32_C(0x000F0000)
#define NM_A825_UCHE_TRAP_BASE       UINT64_C(0x0001FFFFFFFFF000)
#define NM_A825_HIGHEST_BANK_BIT     UINT32_C(16)
#define NM_A825_MIN_ACCESS_LENGTH    UINT32_C(32)
#define NM_A825_UBWC_VERSION         UINT32_C(5)
#define NM_A825_UBWC_SWIZZLE         UINT32_C(6) /* DT qcom,sde-ubwc-swizzle=6, live 2026-12-29 */
#define NM_A825_VA_INPUT_BITS        UINT32_C(48)
#define NM_A825_NUM_CCU              UINT32_C(4)
#define NM_A825_NUM_SLICES           UINT32_C(2)
#define NM_A825_TILE_ALIGN_W         UINT32_C(64)
#define NM_A825_TILE_ALIGN_H         UINT32_C(32)
#define NM_A825_TILE_MAX_W           UINT32_C(16384)
#define NM_A825_TILE_MAX_H           UINT32_C(16384)
#define NM_A825_NUM_VSC_PIPES        UINT32_C(32)
#define NM_A825_CS_SHARED_MEM_BYTES  UINT32_C(32768)
#define NM_A825_MAX_GX_HZ            UINT32_C(1150000000)
#define NM_A825_GOP_WIDTH            UINT32_C(1280)
#define NM_A825_GOP_HEIGHT           UINT32_C(2772)
#define NM_A825_GOP_STRIDE_BYTES     UINT32_C(5120)
#define NM_A825_GOP_REFRESH_HZ       UINT32_C(120)

/* Panel timing truth: onyx DT overlay dtbo_a-overlay.dts:10743 node
 * qcom,mdss_dsi_o10u_42_02_0a_dsc_vid ("xiaomi o10u 42 02 0a video mode dsc dsi panel")
 * + Android live probe 2026-12-29 (evidence/W02/GPU/S7-panel-gop-truth.md). */
#define NM_A825_GOP_HSYNC            UINT32_C(16)   /* 0x10 */
#define NM_A825_GOP_HFP              UINT32_C(42)   /* 0x2a */
#define NM_A825_GOP_HBP              UINT32_C(32)   /* 0x20 */
#define NM_A825_GOP_HTOTAL           UINT32_C(1370) /* 1280+16+42+32 */
#define NM_A825_GOP_VSYNC            UINT32_C(2)
#define NM_A825_GOP_VFP              UINT32_C(56)   /* 0x38 */
#define NM_A825_GOP_VBP              UINT32_C(18)   /* 0x12 */
#define NM_A825_GOP_VTOTAL           UINT32_C(2848) /* 2772+2+56+18 */
#define NM_A825_GOP_PIXEL_CLOCK_HZ   UINT32_C(468211200) /* 1370*2848*120 */
#define NM_A825_DSI_PANEL_CLOCKRATE  UINT32_C(1110990000) /* 0x42385cb0 */
#define NM_A825_DSC_SLICE_W          UINT32_C(640)  /* 0x280 */
#define NM_A825_DSC_SLICE_H          UINT32_C(12)   /* 0x0c */
#define NM_A825_DSC_BPP              UINT32_C(8)
#define NM_A825_DSC_BPC              UINT32_C(10)

/* Runtime-probed by M1 (XNU MMIO); zero means not yet probed, never guessed. */
typedef struct NmPm4A825ChipConfig {
    uint32_t chip_id;
    uint64_t gmem_base;
    uint32_t gmem_bytes;
    uint32_t num_ccu;
    uint32_t num_slices;
    uint32_t tile_align_w;
    uint32_t tile_align_h;
    uint32_t ubwc_version;
    uint32_t min_access_length;
    uint32_t highest_bank_bit;
    uint64_t uche_trap_base;
    uint64_t va_start;      /* 0 until M1 MMIO probe */
    uint64_t va_size;       /* 0 until M1 MMIO probe */
    uint32_t ubwc_swizzle;  /* 0 until M1 MMIO probe */
    uint32_t macrotile_mode;/* 0 until M1 MMIO probe */
} NmPm4A825ChipConfig;

/* Returns 1 iff every live-verified A825 field matches and no A740/A830 value leaked in. */
int nm_pm4_a825_validate_chip_config(const NmPm4A825ChipConfig *cfg);

/* GMEM tile block budget for a given attachment cpp total (0 if no valid tile fits). */
uint32_t nm_pm4_a825_gmem_block_budget(uint32_t gmem_usable_bytes,
                                       uint32_t tile_align_w,
                                       uint32_t tile_align_h,
                                       uint32_t cpp_total);

#ifdef __cplusplus
}
#endif

#endif
