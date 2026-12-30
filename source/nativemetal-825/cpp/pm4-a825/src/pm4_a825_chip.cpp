// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 hardware truth enforcement + GMEM tile budget (M5 phase 1).

#include "pm4_a825/pm4_a825_hw.h"

extern "C" int nm_pm4_a825_validate_chip_config(const NmPm4A825ChipConfig *cfg) {
    if (!cfg) return 0;
    if (cfg->chip_id != NM_A825_CHIP_ID) return 0;
    if (cfg->gmem_base != NM_A825_GMEM_BASE) return 0;
    if (cfg->gmem_bytes != NM_A825_GMEM_BYTES) return 0;
    if (cfg->num_ccu != NM_A825_NUM_CCU || cfg->num_slices != NM_A825_NUM_SLICES) return 0;
    if (cfg->tile_align_w != NM_A825_TILE_ALIGN_W || cfg->tile_align_h != NM_A825_TILE_ALIGN_H) return 0;
    if (cfg->ubwc_version != NM_A825_UBWC_VERSION) return 0;
    if (cfg->min_access_length != NM_A825_MIN_ACCESS_LENGTH) return 0;
    if (cfg->highest_bank_bit != NM_A825_HIGHEST_BANK_BIT) return 0;
    if (cfg->uche_trap_base != NM_A825_UCHE_TRAP_BASE) return 0;
    return 1;
}

extern "C" uint32_t nm_pm4_a825_gmem_block_budget(uint32_t gmem_usable_bytes,
                                                  uint32_t tile_align_w,
                                                  uint32_t tile_align_h,
                                                  uint32_t cpp_total) {
    if (tile_align_w == 0 || tile_align_h == 0 || cpp_total == 0) return 0;
    uint32_t block_align_shift = 3u;
    if (cpp_total == 1u && (tile_align_w % 64u) != 0u) {
        tile_align_w *= 2u;
        block_align_shift -= 1u;
    }
    uint64_t gmem_align = (1ULL << block_align_shift) * tile_align_w * tile_align_h;
    if (gmem_align == 0) return 0;
    return static_cast<uint32_t>(gmem_usable_bytes / gmem_align);
}
