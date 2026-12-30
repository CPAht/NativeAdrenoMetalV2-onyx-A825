// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "pm4_a825/pm4_a825_hw.h"
#include <cassert>
#include <cstdio>

static NmPm4A825ChipConfig live_825_config() {
    NmPm4A825ChipConfig c{};
    c.chip_id = NM_A825_CHIP_ID;
    c.gmem_base = NM_A825_GMEM_BASE;
    c.gmem_bytes = NM_A825_GMEM_BYTES;
    c.num_ccu = NM_A825_NUM_CCU;
    c.num_slices = NM_A825_NUM_SLICES;
    c.tile_align_w = NM_A825_TILE_ALIGN_W;
    c.tile_align_h = NM_A825_TILE_ALIGN_H;
    c.ubwc_version = NM_A825_UBWC_VERSION;
    c.min_access_length = NM_A825_MIN_ACCESS_LENGTH;
    c.highest_bank_bit = NM_A825_HIGHEST_BANK_BIT;
    c.uche_trap_base = NM_A825_UCHE_TRAP_BASE;
    return c; // va_start / va_size / swizzle / macrotile stay 0 until M1 probe
}

int main() {
    assert(NM_A825_GMEM_BYTES == 0x00260000u);
    assert(NM_A825_GMEM_BYTES == 2432u * 1024u);
    /* Mesa 85fda3b fd6_gmem_cache.h gen8 branch: 0x260000 - 4*(dc 262144 + cc 16384 +
     * vpc pos 24576 + attr 49152 + bvpos 24576) = 0xF0000 (gmem_probe golden). */
    assert(NM_A825_GMEM_USABLE_BYTES == 0x000F0000u);
    assert(NM_A825_GMEM_USABLE_BYTES ==
           NM_A825_GMEM_BYTES - 4u * (262144u + 16384u + 24576u + 49152u + 24576u));
    assert(NM_A825_CHIP_ID == 0x44030000u);
    assert(NM_A825_GOP_STRIDE_BYTES == 1280u * 4u);
    assert(NM_A825_UBWC_SWIZZLE == 6u); /* DT sde-ubwc-swizzle */
    // Panel timing (dtbo o10u_42_02_0a_dsc_vid), must stay consistent.
    assert(NM_A825_GOP_HTOTAL == NM_A825_GOP_WIDTH + NM_A825_GOP_HSYNC + NM_A825_GOP_HFP + NM_A825_GOP_HBP);
    assert(NM_A825_GOP_VTOTAL == NM_A825_GOP_HEIGHT + NM_A825_GOP_VSYNC + NM_A825_GOP_VFP + NM_A825_GOP_VBP);
    assert(NM_A825_GOP_PIXEL_CLOCK_HZ == NM_A825_GOP_HTOTAL * NM_A825_GOP_VTOTAL * NM_A825_GOP_REFRESH_HZ);
    assert(NM_A825_DSI_PANEL_CLOCKRATE == 0x42385cb0u);
    assert(NM_A825_DSC_SLICE_W * 2 == NM_A825_GOP_WIDTH);

    NmPm4A825ChipConfig c = live_825_config();
    assert(nm_pm4_a825_validate_chip_config(&c) == 1);

    // A830 12 MiB leak must be rejected.
    c.gmem_bytes = 0x00c00000u;
    assert(nm_pm4_a825_validate_chip_config(&c) == 0);
    c = live_825_config();
    // A740 3 MiB / UBWC 4 leak must be rejected.
    c.gmem_bytes = 0x00300000u;
    assert(nm_pm4_a825_validate_chip_config(&c) == 0);
    c = live_825_config();
    c.ubwc_version = 4;
    assert(nm_pm4_a825_validate_chip_config(&c) == 0);
    c = live_825_config();
    c.chip_id = 0x44050001u;
    assert(nm_pm4_a825_validate_chip_config(&c) == 0);
    assert(nm_pm4_a825_validate_chip_config(nullptr) == 0);

    // 8*64*32 = 16384 bytes per tile at cpp_total=4, shift 3.
    assert(nm_pm4_a825_gmem_block_budget(NM_A825_GMEM_USABLE_BYTES, 64, 32, 4)
           == NM_A825_GMEM_USABLE_BYTES / 16384u);
    assert(nm_pm4_a825_gmem_block_budget(0, 64, 32, 4) == 0);
    assert(nm_pm4_a825_gmem_block_budget(NM_A825_GMEM_USABLE_BYTES, 0, 32, 4) == 0);

    std::printf("PASS: pm4_a825_hw live truth + A740/A830 leak rejection + GMEM tile budget\n");
    return 0;
}
