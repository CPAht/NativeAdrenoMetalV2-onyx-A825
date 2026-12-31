// SPDX-License-Identifier: BSD-2-Clause-Patent
// Descriptor -> PM4 state emitters. See desc_state_a825.hpp for the Mesa line references.
#include "pm4_a825/desc_state_a825.hpp"

#include "pm4_a825/mesa_a825_regs.hpp"

namespace nm::pm4::a825 {

namespace {

constexpr uint32_t kSpGfxBindlessBase = 0x0000ab0au; // A7XX- variant (a6xx.xml:4321)
constexpr uint32_t kSpCsBindlessBase = 0x0000a9e8u;  // A7XX- variant (a6xx.xml:4223)
constexpr uint32_t kSpUpdateCntl = 0x0000ab1fu;      // A8XX (a6xx.xml:4932)
constexpr uint32_t kSpGfxBindlessInvalidate = 0x0000ab08u;
constexpr uint32_t kSpCsBindlessInvalidate = 0x0000a9c0u;

constexpr uint32_t kNumUnitLimit = 1023u; // CP_LOAD_STATE6_0_NUM_UNIT is 10 bits, Mesa uses 1024-1
constexpr uint32_t kBaseSetShift = 28u;    // `offset | (base << 28)` (tu_pipeline.cc:53)

uint64_t stage_config_reg(A825ShaderStage stage) {
    switch (stage) {
    case A825ShaderStage::VS: return REG_A6XX_SP_VS_CONFIG;
    case A825ShaderStage::HS: return REG_A6XX_SP_HS_CONFIG;
    case A825ShaderStage::DS: return REG_A6XX_SP_DS_CONFIG;
    case A825ShaderStage::GS: return REG_A6XX_SP_GS_CONFIG;
    case A825ShaderStage::PS: return REG_A6XX_SP_PS_CONFIG;
    case A825ShaderStage::CS: return REG_A6XX_SP_CS_CONFIG;
    }
    return 0u;
}

uint32_t state_type_bits(A825StateType type) {
    return CP_LOAD_STATE6_0_STATE_TYPE(static_cast<enum a6xx_state_type>(type));
}

uint32_t state_block_bits(A825StateBlock block) {
    return CP_LOAD_STATE6_0_STATE_BLOCK(static_cast<enum a6xx_state_block>(block));
}

} // namespace

uint64_t a825_bindless_base_reg(A825BindlessSpace space, uint32_t set_index) {
    const uint32_t base = space == A825BindlessSpace::Gfx ? kSpGfxBindlessBase : kSpCsBindlessBase;
    return static_cast<uint64_t>(base + 2u * set_index);
}

uint64_t a825_bindless_base_value(uint64_t table_iova) {
    // DESC_SIZE[1:0] = 64B, ADDR[63:2] = iova >> 2. Writing the low bits as the size is exactly what
    // `set->va | BINDLESS_DESCRIPTOR_64B` does in tu_cmd_buffer.cc:4812.
    return (table_iova & ~UINT64_C(3)) | kA825BindlessDescSize64B;
}

uint32_t a825_sp_update_cntl_reg() { return kSpUpdateCntl; }

uint32_t a825_sp_update_cntl_value(uint32_t state_bits) { return state_bits & A825_SP_STATE_ALL; }

uint64_t a825_stage_config_reg(A825ShaderStage stage) { return stage_config_reg(stage); }

uint32_t a825_stage_config_value(const A825StageConfigPlan &plan) {
    uint32_t v = 0u;
    if (plan.bindless_tex) v |= A6XX_SP_VS_CONFIG_BINDLESS_TEX;
    if (plan.bindless_samp) v |= A6XX_SP_VS_CONFIG_BINDLESS_SAMP;
    if (plan.bindless_uav) v |= A6XX_SP_VS_CONFIG_BINDLESS_UAV;
    if (plan.bindless_ubo) v |= A6XX_SP_VS_CONFIG_BINDLESS_UBO;
    if (plan.enabled) v |= A6XX_SP_VS_CONFIG_ENABLED;
    // sp_xs_config feeds num_samp into NTEX as well; every stage's CONFIG has the same field layout,
    // so the VS field macros are the ones to use for all six stages.
    v |= A6XX_SP_VS_CONFIG_NTEX(plan.num_samp);
    v |= A6XX_SP_VS_CONFIG_NSAMP(plan.num_samp);
    v |= A6XX_SP_VS_CONFIG_NUAV(plan.num_uav);
    return v;
}

uint32_t a825_load_state_num_unit(uint32_t count) {
    return count < kNumUnitLimit ? count : kNumUnitLimit;
}

uint64_t a825_load_state_src(const A825LoadStateBindlessPlan &plan) {
    return static_cast<uint64_t>(plan.offset_dwords) |
           (static_cast<uint64_t>(plan.base_set) << kBaseSetShift);
}

EmitStatus emit_a825_bindless_base(IbWriter &writer, const A825BindlessBasePlan &plan,
                                   uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.set_index >= kA825BindlessMaxSets) return EmitStatus::InvalidArgument;
    if (plan.table_iova == 0u) return EmitStatus::InvalidArgument;
    // Local safety check, not Mesa semantics: DESC_SIZE occupies bits 1:0, so a base that is not
    // 64-byte aligned would put descriptor bytes on top of the size field's neighbours.
    if ((plan.table_iova & (kA825BindlessTableAlign - 1u)) != 0u) return EmitStatus::InvalidArgument;

    fd_reg_pair r{};
    r.reg = static_cast<uint32_t>(a825_bindless_base_reg(plan.space, plan.set_index));
    const EmitStatus st = writer.reg64(r, a825_bindless_base_value(plan.table_iova));
    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_BINDLESS_BASE_DWORDS;
    return st;
}

EmitStatus emit_a825_bindless_invalidate(IbWriter &writer, A825BindlessSpace space,
                                         uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    fd_reg_pair r{};
    r.reg = space == A825BindlessSpace::Gfx ? kSpGfxBindlessInvalidate : kSpCsBindlessInvalidate;
    r.value = 1u;
    const EmitStatus st = writer.reg32(r);
    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_BINDLESS_INVALIDATE_DWORDS;
    return st;
}

EmitStatus emit_a825_sp_update_cntl(IbWriter &writer, uint32_t state_bits, uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    // A8XX SP_UPDATE_CNTL has no bindless fields: bits above CS_STATE are reserved. Mesa's union
    // pack helper would swallow them silently, so refuse instead of writing garbage into 0xab1f.
    if ((state_bits & ~A825_SP_STATE_ALL) != 0u) return EmitStatus::InvalidArgument;
    fd_reg_pair r{};
    r.reg = kSpUpdateCntl;
    r.value = a825_sp_update_cntl_value(state_bits);
    const EmitStatus st = writer.reg32(r);
    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_SP_UPDATE_CNTL_DWORDS;
    return st;
}

EmitStatus emit_a825_stage_config(IbWriter &writer, const A825StageConfigPlan &plan,
                                  uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    // NTEX is 7 bits, NSAMP 5, NUAV 7. A wider input would be masked away by the pack helper, so
    // refuse it: a pipeline that asked for 200 UAVs is a caller bug, not something to truncate.
    if (plan.num_samp > 0x7Fu || plan.num_uav > 0x7Fu) return EmitStatus::InvalidArgument;
    const uint64_t reg = a825_stage_config_reg(plan.stage);
    if (reg == 0u) return EmitStatus::InvalidArgument;
    fd_reg_pair r{};
    r.reg = static_cast<uint32_t>(reg);
    r.value = a825_stage_config_value(plan);
    const EmitStatus st = writer.reg32(r);
    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_STAGE_CONFIG_DWORDS;
    return st;
}

EmitStatus emit_a825_load_state_bindless(IbWriter &writer, const A825LoadStateBindlessPlan &plan,
                                         uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.base_set >= kA825BindlessMaxSets) return EmitStatus::InvalidArgument;
    if (plan.count == 0u) return EmitStatus::InvalidArgument;
    // EXT_SRC_ADDR drops bits 1:0 (it is `(val >> 2) << 2`), so a descriptor offset that is not a
    // multiple of 4 dwords cannot be expressed; a caller that passes one is refused, not rounded.
    if ((plan.offset_dwords & 3u) != 0u) return EmitStatus::InvalidArgument;

    const uint32_t body[3] = {
        CP_LOAD_STATE6_0_DST_OFF(0u) | state_type_bits(plan.type) | CP_LOAD_STATE6_0_STATE_SRC(SS6_BINDLESS) |
            state_block_bits(plan.block) | CP_LOAD_STATE6_0_NUM_UNIT(a825_load_state_num_unit(plan.count)),
        static_cast<uint32_t>(a825_load_state_src(plan) & 0xFFFFFFFFu),
        static_cast<uint32_t>((a825_load_state_src(plan) >> 32) & 0xFFFFFFFFu),
    };
    const EmitStatus st =
        writer.pkt7_raw(static_cast<uint8_t>(plan.op), body, A825_LOAD_STATE_DWORDS - 1u);
    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_LOAD_STATE_DWORDS;
    return st;
}

} // namespace nm::pm4::a825
