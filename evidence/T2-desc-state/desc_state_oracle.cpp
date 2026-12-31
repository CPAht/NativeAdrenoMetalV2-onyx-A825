// SPDX-License-Identifier: BSD-2-Clause-Patent
// Oracle for T2.12: the A825 descriptor -> PM4 state path, transcribed from Mesa 85fda3b36405 with
// Mesa's own generated pack headers (A8XX variants) and Mesa's PM4 header encoders.
//
// Emits exactly what the reference implementation emits for:
//   tu_cmd_buffer.cc:4684-4760  tu6_emit_descriptor_sets   SP_{GFX,CS}_BINDLESS_BASE[set] = 64-bit
//   tu_cmd_buffer.cc:382-393    BINDLESS_DESCRIPTOR_INVALIDATE
//   tu_cmd_buffer.cc:4751-4754  SP_UPDATE_CNTL(0xff bindless)  -- A8XX variant has no such fields
//   tu_pipeline.cc:344-355      sp_xs_config
//   tu_pipeline.cc:40-55        emit_load_state(ST6_*, SS6_BINDLESS, SB6_*)
//
// Build (from the repository root):
//   cd evidence/T2-desc-state
//   g++ -std=c++20 -w -I ../../source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//       desc_state_oracle.cpp -o /tmp/desc_state_oracle && /tmp/desc_state_oracle > desc-state-golden.txt
#include <bit>
#include <cstdint>
#include <cstdio>
#include <vector>

static constexpr inline uint32_t fui(float f) { return std::bit_cast<uint32_t>(f); }

// The generated pack headers expect this exact pair type.
struct fd_reg_pair {
    uint32_t reg;
    uint64_t value;
    void *bo;
    bool is_address;
    uint32_t bo_offset;
    uint32_t bo_shift;
    uint32_t bo_low;
};

#ifndef TU_CS_H
#define TU_CS_H 1
#endif
#ifndef FD_NO_DEPRECATED_PACK
#define FD_NO_DEPRECATED_PACK 1
#endif
#ifndef __bo_type
#define __bo_type void *
#endif

#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a6xx.xml.h"
#include "a6xx-pack.xml.h"
#include "freedreno_pm4.h"

namespace {

struct Cs {
    std::vector<uint32_t> words;

    void pkt4(uint32_t reg, uint64_t value, unsigned count) {
        words.push_back(pm4_pkt4_hdr(reg, count));
        for (unsigned i = 0; i < count; ++i) words.push_back(static_cast<uint32_t>(value >> (32 * i)));
    }
    void pkt7(uint32_t opcode, const std::vector<uint32_t> &body) {
        words.push_back(pm4_pkt7_hdr(opcode, static_cast<uint16_t>(body.size())));
        for (uint32_t w : body) words.push_back(w);
    }
    void reg(uint32_t reg, uint32_t value) { pkt4(reg, value, 1); }
};

// tu_cmd_buffer.cc:4812 -- set_iova | BINDLESS_DESCRIPTOR_64B, then the A7XX+/A8XX 64-bit desciptor
// register. `REG_A7XX_...` is the variant A8XX inherits (a6xx.xml:4321 "A7XX-").
void emit_bindless_base(Cs &cs, bool gfx, unsigned set, uint64_t iova) {
    // The 64-bit DESCRIPTOR built from the register database's own field helpers:
    // DESC_SIZE[1:0] = 64B, ADDR[63:2] = iova >> 2.
    const uint64_t desc = gfx ? (A7XX_SP_GFX_BINDLESS_BASE_DESCRIPTOR_DESC_SIZE(BINDLESS_DESCRIPTOR_64B) |
                                A7XX_SP_GFX_BINDLESS_BASE_DESCRIPTOR_ADDR(iova))
                             : (A7XX_SP_CS_BINDLESS_BASE_DESCRIPTOR_DESC_SIZE(BINDLESS_DESCRIPTOR_64B) |
                                A7XX_SP_CS_BINDLESS_BASE_DESCRIPTOR_ADDR(iova));
    const uint32_t reg = gfx ? REG_A7XX_SP_GFX_BINDLESS_BASE(set) : REG_A7XX_SP_CS_BINDLESS_BASE(set);
    cs.pkt4(reg, desc, 2);
}

// tu_pipeline.cc:344-355
uint32_t sp_xs_config(bool enabled, bool b_tex, bool b_samp, bool b_uav, bool b_ubo, unsigned num_samp,
                      unsigned num_uav) {
    return (enabled ? A6XX_SP_VS_CONFIG_ENABLED : 0u) |
           (b_tex ? A6XX_SP_VS_CONFIG_BINDLESS_TEX : 0u) |
           (b_samp ? A6XX_SP_VS_CONFIG_BINDLESS_SAMP : 0u) |
           (b_uav ? A6XX_SP_VS_CONFIG_BINDLESS_UAV : 0u) | (b_ubo ? A6XX_SP_VS_CONFIG_BINDLESS_UBO : 0u) |
           A6XX_SP_VS_CONFIG_NUAV(num_uav) | A6XX_SP_VS_CONFIG_NTEX(num_samp) |
           A6XX_SP_VS_CONFIG_NSAMP(num_samp);
}

// tu_pipeline.cc:40-55
void emit_load_state(Cs &cs, uint32_t opcode, enum a6xx_state_type st, enum a6xx_state_block sb,
                     unsigned base, unsigned offset, unsigned count) {
    std::vector<uint32_t> body;
    body.push_back(CP_LOAD_STATE6_0_STATE_TYPE(st) | CP_LOAD_STATE6_0_STATE_SRC(SS6_BINDLESS) |
                   CP_LOAD_STATE6_0_STATE_BLOCK(sb) |
                   CP_LOAD_STATE6_0_NUM_UNIT(count < 1023u ? count : 1023u));
    const uint64_t qw = offset | (static_cast<uint64_t>(base) << 28);
    body.push_back(static_cast<uint32_t>(qw));
    body.push_back(static_cast<uint32_t>(qw >> 32));
    cs.pkt7(opcode, body);
}

void dump(const char *name, const Cs &cs) {
    std::printf("case %s\n", name);
    std::printf("  as_emitted words=%zu\n", cs.words.size());
    std::printf("   ");
    for (size_t i = 0; i < cs.words.size(); ++i) {
        std::printf(" %08x", cs.words[i]);
        if ((i % 4) == 3 && i + 1 < cs.words.size()) std::printf("\n   ");
    }
    std::printf("\n");
}

} // namespace

int main() {
    {
        Cs cs;
        emit_bindless_base(cs, true, 0, 0x00000a000040ull);
        dump("bindless_base_gfx_set0", cs);
    }
    {
        Cs cs;
        emit_bindless_base(cs, true, 7, 0x123456780ull); // > 32 bit: the hi half must carry
        dump("bindless_base_gfx_set7_high", cs);
    }
    {
        Cs cs;
        emit_bindless_base(cs, false, 3, 0x000000ffffc0ull);
        dump("bindless_base_cs_set3", cs);
    }
    {
        Cs cs;
        cs.reg(REG_A6XX_SP_GFX_BINDLESS_INVALIDATE, 1);
        dump("bindless_invalidate_gfx", cs);
    }
    {
        Cs cs;
        cs.reg(REG_A6XX_SP_CS_BINDLESS_INVALIDATE, 1);
        dump("bindless_invalidate_cs", cs);
    }
    {
        // A8XX pack struct: only the six *_STATE fields exist, so the 0xff bindless mask Mesa passes
        // for CHIP < A8XX maps to nothing here.
        Cs cs;
        // No bindless fields exist on A8XX, so the empty mask is 0. The pack helper for this register
        // is not emitted by the pinned reggen template, so the bit constants are used directly.
        cs.reg(REG_A8XX_SP_UPDATE_CNTL, 0u);
        dump("sp_update_cntl_a8xx_empty", cs);
    }
    {
        Cs cs;
        cs.reg(REG_A8XX_SP_UPDATE_CNTL, A8XX_SP_UPDATE_CNTL_VS_STATE | A8XX_SP_UPDATE_CNTL_HS_STATE |
                                            A8XX_SP_UPDATE_CNTL_DS_STATE | A8XX_SP_UPDATE_CNTL_GS_STATE |
                                            A8XX_SP_UPDATE_CNTL_FS_STATE | A8XX_SP_UPDATE_CNTL_CS_STATE);
        dump("sp_update_cntl_a8xx_all_states", cs);
    }
    {
        Cs cs;
        cs.reg(REG_A6XX_SP_VS_CONFIG,
               sp_xs_config(true, true, true, false, true, 4, 2));
        cs.reg(REG_A6XX_SP_PS_CONFIG, sp_xs_config(true, true, false, false, false, 1, 0));
        cs.reg(REG_A6XX_SP_CS_CONFIG, sp_xs_config(true, true, true, true, true, 0, 8));
        dump("stage_config_vs_ps_cs", cs);
    }
    {
        Cs cs;
        emit_load_state(cs, CP_LOAD_STATE6, ST6_SHADER, SB6_UAV, 2, 16, 24);
        dump("load_state_uav_graphics", cs);
    }
    {
        Cs cs;
        emit_load_state(cs, CP_LOAD_STATE6_FRAG, ST6_UAV, SB6_CS_SHADER, 3, 0, 8);
        dump("load_state_uav_compute", cs);
    }
    {
        Cs cs;
        emit_load_state(cs, CP_LOAD_STATE6_GEOM, ST6_CONSTANTS, SB6_VS_SHADER, 1, 4, 5000);
        dump("load_state_num_unit_clamp", cs);
    }
    return 0;
}
