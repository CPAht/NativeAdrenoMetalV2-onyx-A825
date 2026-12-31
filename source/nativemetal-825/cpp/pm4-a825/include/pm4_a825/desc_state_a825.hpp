// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 (Gen8, 0x44030000) descriptor -> PM4 state path: how the 64-byte bindless descriptors built
// by `descriptors_a825` actually get in front of the shader.
//
// Transcribed from Mesa 85fda3b36405 Turnip:
//   tu_cmd_buffer.cc:4684-4760  tu6_emit_descriptor_sets  -> per-bound-set 64-bit
//                                                    SP_GFX/SP_CS_BINDLESS_BASE descriptor,
//                                                    then SP_UPDATE_CNTL(0xff bindless)
//   tu_cmd_buffer.cc:382-393    TU_CMD_FLAG_BINDLESS_DESCRIPTOR_INVALIDATE -> SP_*_BINDLESS_INVALIDATE
//   tu_pipeline.cc:40-55        emit_load_state(ST6_*, SS6_BINDLESS, SB6_*, base, offset, count)
//   tu_pipeline.cc:344-355      sp_xs_config: SP_<stage>_CONFIG{BINDLESS_*, NTEX, NSAMP, NUAV}
//   a6xx.xml                    SP_CS_BINDLESS_BASE 0xa9e8, SP_GFX_BINDLESS_BASE 0xab0a (A7XX-,
//                               stride 2 dwords, length 8); DESCRIPTOR = {DESC_SIZE 1:0=64B|16B,
//                               ADDR 63:2 shr 2}; SP_UPDATE_CNTL 0xab1f (A8XX: only the six
//                               *_STATE bits, NO bindless fields); SP_CS_BINDLESS_INVALIDATE
//                               0xa9c0, SP_GFX_BINDLESS_INVALIDATE 0xab08; SP_{VS,HS,DS,GS,CS,PS}
//                               _CONFIG at 0xa823/0xa83b/0xa863/0xa894/0xa9bb/0xab04 with an
//                               identical field layout
//
// Two facts drive the whole module, and both are traps if you copy an A7XX emitter verbatim:
//
// 1. On A8XX `SP_UPDATE_CNTL` has no bindless fields at all (a6xx.xml:4932-4946 lists only
//    VS..CS_STATE). Mesa's pack helper is a union over all chips, so passing `.gfx_bindless` still
//    compiles but the value is silently dropped -- and Mesa only writes those bits when
//    `CHIP < A8XX`, replacing them with a separate SP_GFX/SP_CS_BINDLESS_INVALIDATE write.
//    `emit_a825_sp_update_cntl` therefore *refuses* a bindless mask instead of ORing reserved bits
//    into 0xab1f.
// 2. `sp_xs_config` writes `num_samp` into BOTH `NTEX` and `NSAMP`. That is not a transcription
//    slip: with bindless sampling the non-bindless texture-slot count is meaningless, so Mesa feeds
//    it the sampler count. We reproduce it bit for bit and say so.
//
// Structural only: no address is validated against a real mapping, no packet is submitted, nothing
// here is hardware-verified.
#ifndef NATIVE_METAL_PM4_A825_DESC_STATE_A825_HPP
#define NATIVE_METAL_PM4_A825_DESC_STATE_A825_HPP

#include <cstddef>
#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// SP_{GFX,CS}_BINDLESS_BASE array length in the A7XX-/A8XX register database (a6xx.xml:4223,4321).
constexpr uint32_t kA825BindlessMaxSets = 8u;

// enum a6xx_bindless_descriptor_size: 16B = 1, 64B = 3 (a6xx.xml.h:184-185).
constexpr uint32_t kA825BindlessDescSize64B = 3u;

// A 64-byte descriptor table must start on a 64-byte boundary: DESC_SIZE lives in bits 1:0 and ADDR
// is `iova >> 2`, so a misaligned base would silently move every descriptor.
constexpr uint64_t kA825BindlessTableAlign = 64u;

enum class A825BindlessSpace : uint8_t { Gfx = 0, Cs = 1 };

enum class A825ShaderStage : uint8_t { VS = 0, HS = 1, DS = 2, GS = 3, PS = 4, CS = 5 };

// CP_LOAD_STATE6{,_FRAG,_GEOM} opcodes (adreno_pm4.xml.h:284-286).
enum class A825LoadStateOp : uint16_t {
    State6 = 54,     // 0x36
    State6Frag = 52, // 0x34
    State6Geom = 50, // 0x32
};

// enum a6xx_state_type (adreno_pm4.xml.h:402-405).
enum class A825StateType : uint16_t {
    Shader = 0,
    Constants = 1,
    Ubo = 2,
    Uav = 3,
};

// enum a6xx_state_block (adreno_pm4.xml.h:385-398); only the blocks Mesa's emit_load_state reaches
// are listed, plus the per-stage TEX blocks for completeness.
enum class A825StateBlock : uint16_t {
    VsTex = 0,
    HsTex = 1,
    DsTex = 2,
    GsTex = 3,
    FsTex = 4,
    CsTex = 5,
    VsShader = 8,
    HsShader = 9,
    DsShader = 10,
    GsShader = 11,
    FsShader = 12,
    CsShader = 13,
    Uav = 14,
    CsUav = 15,
};

struct A825BindlessBasePlan {
    A825BindlessSpace space = A825BindlessSpace::Gfx;
    uint32_t set_index = 0;      // < kA825BindlessMaxSets
    uint64_t table_iova = 0;     // 64-byte aligned, the descriptor table base of that set
};

struct A825StageConfigPlan {
    A825ShaderStage stage = A825ShaderStage::VS;
    bool enabled = true;         // SP_<stage>_CONFIG_ENABLED
    bool bindless_tex = false;   // ..._BINDLESS_TEX
    bool bindless_samp = false;  // ..._BINDLESS_SAMP
    bool bindless_uav = false;   // ..._BINDLESS_UAV
    bool bindless_ubo = false;   // ..._BINDLESS_UBO
    uint32_t num_samp = 0;       // -> NTEX *and* NSAMP, exactly like sp_xs_config
    uint32_t num_uav = 0;        // -> NUAV
};

struct A825LoadStateBindlessPlan {
    A825LoadStateOp op = A825LoadStateOp::State6;
    A825StateType type = A825StateType::Shader;
    A825StateBlock block = A825StateBlock::Uav;
    uint32_t base_set = 0;       // bindless set index, encoded as << 28 in the 64-bit operand
    uint32_t offset_dwords = 0;  // descriptor offset inside the set, in dwords (must be 4-aligned)
    uint32_t count = 0;          // descriptors; clamped to 1023 in NUM_UNIT, like Mesa's MIN2
};

// --- shape queries (no emission) -------------------------------------------
uint64_t a825_bindless_base_reg(A825BindlessSpace space, uint32_t set_index);
uint64_t a825_bindless_base_value(uint64_t table_iova); // (iova & ~3) | DESC_SIZE(64B)
uint32_t a825_sp_update_cntl_reg();                      // 0xab1f
uint32_t a825_sp_update_cntl_value(uint32_t state_bits); // only bits 0..5 survive
uint64_t a825_stage_config_reg(A825ShaderStage stage);
uint32_t a825_stage_config_value(const A825StageConfigPlan &plan);
uint32_t a825_load_state_num_unit(uint32_t count);       // MIN2(count, 1024-1)
uint64_t a825_load_state_src(const A825LoadStateBindlessPlan &plan); // offset | (base << 28)

// --- emitters (each returns the number of dwords written through `out_dwords`) ----------------
//
// 2 dwords: pkt4 SP_{GFX,CS}_BINDLESS_BASE[set_index] = 64-bit descriptor.
EmitStatus emit_a825_bindless_base(IbWriter &writer, const A825BindlessBasePlan &plan,
                                   uint32_t *out_dwords = nullptr);
// 1 dword: SP_{GFX,CS}_BINDLESS_INVALIDATE(1).
EmitStatus emit_a825_bindless_invalidate(IbWriter &writer, A825BindlessSpace space,
                                        uint32_t *out_dwords = nullptr);
// 1 dword: SP_UPDATE_CNTL with only the six *_STATE bits; a bindless mask is refused, because on
// A8XX those fields do not exist and ORing them would set reserved bits.
EmitStatus emit_a825_sp_update_cntl(IbWriter &writer, uint32_t state_bits,
                                   uint32_t *out_dwords = nullptr);
// 1 dword: SP_<stage>_CONFIG.
EmitStatus emit_a825_stage_config(IbWriter &writer, const A825StageConfigPlan &plan,
                                  uint32_t *out_dwords = nullptr);
// 4 dwords: CP_LOAD_STATE6{,_FRAG,_GEOM} with SS6_BINDLESS (header + 3 payload words).
EmitStatus emit_a825_load_state_bindless(IbWriter &writer, const A825LoadStateBindlessPlan &plan,
                                         uint32_t *out_dwords = nullptr);

// Whole-packet word counts (header included), the unit `out_dwords` reports.
constexpr uint32_t A825_BINDLESS_BASE_DWORDS = 3u;      // pkt4 hdr + 64-bit value
constexpr uint32_t A825_BINDLESS_INVALIDATE_DWORDS = 2u; // pkt4 hdr + 1
constexpr uint32_t A825_SP_UPDATE_CNTL_DWORDS = 2u;     // pkt4 hdr + 1
constexpr uint32_t A825_STAGE_CONFIG_DWORDS = 2u;       // pkt4 hdr + 1
constexpr uint32_t A825_LOAD_STATE_DWORDS = 4u;         // pkt7 hdr + 3 payload

// The six per-stage bits of SP_UPDATE_CNTL (A8XX layout).
constexpr uint32_t A825_SP_STATE_VS = 1u << 0;
constexpr uint32_t A825_SP_STATE_HS = 1u << 1;
constexpr uint32_t A825_SP_STATE_DS = 1u << 2;
constexpr uint32_t A825_SP_STATE_GS = 1u << 3;
constexpr uint32_t A825_SP_STATE_FS = 1u << 4;
constexpr uint32_t A825_SP_STATE_CS = 1u << 5;
constexpr uint32_t A825_SP_STATE_ALL = 0x3fu;

} // namespace nm::pm4::a825

#endif // NATIVE_METAL_PM4_A825_DESC_STATE_A825_HPP
