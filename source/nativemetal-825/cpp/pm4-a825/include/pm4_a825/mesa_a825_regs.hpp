// SPDX-License-Identifier: BSD-2-Clause-Patent
// Direct inclusion of upstream pinned Mesa generated register/PM4 headers
// (same pinned Mesa 85fda3b36405 headers already verified by tools/verify_mesa_pin.py).
// The generated a6xx.xml.h / a6xx-pack.xml.h carry the A8XX (Gen8, 0x44030000)
// register definitions and pack structs used by the pm4-a825 emitter:
//   - GRAS_A2D_* (A8XX- moved to 0x8500+)
//   - RB_A2D_* (unchanged A6XX names, 0x8c00+)
//   - SP_A2D_OUTPUT_INFO (A7XX- variant), TPL1_A2D_BLT_CNTL (A8XX- variant)
// The A740/A750 register sequences and constants in cpp/pm4-a740 are NOT imported.
#pragma once

#include <bit>
#include <cassert>
#include <cstdint>

#ifndef TU_CS_H
#define TU_CS_H 1
#endif

#ifndef FD_NO_DEPRECATED_PACK
#define FD_NO_DEPRECATED_PACK 1
#endif

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

static constexpr inline uint32_t fui(float f) {
    return std::bit_cast<uint32_t>(f);
}

// Required struct fd_reg_pair definition consumed by Mesa's a6xx-pack.xml.h & adreno-pm4-pack.xml.h.
struct fd_reg_pair {
    uint32_t reg;
    uint64_t value;
    void *bo;
    bool is_address;
    uint32_t bo_offset;
    uint32_t bo_shift;
    uint32_t bo_low;
};

#ifndef __bo_type
#define __bo_type void *
#endif

#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a6xx_descriptors.xml.h"
#include "a8xx_descriptors.xml.h"
#include "a6xx.xml.h"
#include "a6xx-pack.xml.h"
#include "adreno-pm4-pack.xml.h"
#include "freedreno_pm4.h"

#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

// Compile-time guard that the Gen8 (A8XX) A2D register addresses came from the XML and are
// genuinely the Gen8 bank (0x8500+), never the A6XX-A7XX 0x8400 bank.
static_assert(REG_A8XX_GRAS_A2D_BLT_CNTL == 0x00008500u, "A8XX GRAS_A2D_BLT_CNTL must be 0x8500");
static_assert(REG_A8XX_GRAS_A2D_SRC_XMIN == 0x00008501u, "A8XX GRAS_A2D_SRC_XMIN must be 0x8501");
static_assert(REG_A8XX_GRAS_A2D_DEST_TL == 0x00008505u, "A8XX GRAS_A2D_DEST_TL must be 0x8505");
static_assert(REG_A8XX_GRAS_A2D_SCISSOR_TL == 0x00008507u, "A8XX GRAS_A2D_SCISSOR_TL must be 0x8507");
static_assert(REG_A6XX_RB_A2D_BLT_CNTL == 0x00008c00u, "RB_A2D_BLT_CNTL (shared name) must be 0x8c00");
static_assert(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0 == 0x00008c2cu, "RB_A2D_CLEAR_COLOR_DW0 must be 0x8c2c");
static_assert(REG_A8XX_GRAS_A2D_BLT_CNTL != 0x00008400u, "must not use the A6XX-A7XX A2D bank");