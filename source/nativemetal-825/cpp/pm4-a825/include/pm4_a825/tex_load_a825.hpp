// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 (Gen8, 0x44030000) texture-side descriptor loading: the decision layer that decides *which*
// CP_LOAD_STATE6 packets a pipeline needs, plus the PS sampler-prefetch register set.
//
// Transcribed from Mesa 85fda3b36405 Turnip:
//   tu_pipeline.cc:59-104   tu6_load_state_size       (pre-computes the exact sub-stream size)
//   tu_pipeline.cc:129-260  tu6_emit_load_state       (the actual walk; see the switch below)
//   tu_util.h:165-184       tu6_stage2opcode / tu6_stage2texsb / tu6_stage2shadersb
//   tu_shader.cc:2364-2384  SP_PS_INITIAL_TEX_LOAD_CNTL + SP_PS_INITIAL_TEX_LOAD(i) + INDEX_CMD(i)
//   a6xx.xml:12624-12735    the three register groups, with *different* field layouts on A6XX vs
//                           A7XX- (A8XX inherits the A7XX layout)
//
// Why the decision layer matters: T2.12 can emit one loader packet, but "how many packets, for which
// stages, with which base and offset" is decided here, and the rules are not obvious:
//
//   * UAV-backed resources need ONE packet for all graphics stages (ST6_SHADER/SB6_UAV) plus a
//     separate ST6_UAV/SB6_CS_SHADER packet for compute;
//   * sampler / sampled image / uniform texel buffer need ONE packet PER STAGE, and the sampler one
//     uses ST6_SHADER while the image one uses ST6_CONSTANTS -- same block, different state type;
//   * a combined image sampler costs 2 packets PER ARRAY ELEMENT PER STAGE (16 dwords of texture
//     constant then 16 dwords of sampler), because bindless packs them array-of-structs;
//   * dynamic UBO/SSBO do not read base = set index at all: they swap to the reserved set and add the
//     per-draw dynamic offset, so the same binding emits a different base every draw;
//   * a variable-count last binding is never preloaded (array_size is only an upper bound).
//
// A8XX CMD layout is the A7XX one (a6xx.xml:12701-12735): SRC 7 bits @0, SAMP_ID **3 bits** @7, TEX_ID
// 3 bits @10, DST 6 bits @13, WRMASK 4 bits @19, HALF bit23, BINDLESS bit25, CMD 4 bits @26. The A6XX
// layout is *not* compatible (SAMP_ID 4 bits @7, TEX_ID 5 bits @11, DST 6 bits @16, WRMASK 4 bits @22,
// HALF bit26, BINDLESS bit28, CMD 3 bits @29) -- copying an A6XX emitter shifts every field, and even
// the A7XX-vs-A6XX field *widths* differ, so a value legal on one chip is out of range on the other.
#ifndef NATIVE_METAL_PM4_A825_TEX_LOAD_A825_HPP
#define NATIVE_METAL_PM4_A825_TEX_LOAD_A825_HPP

#include <cstdint>

#include "pm4_a825/desc_state_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// FDL6_TEX_CONST_DWORDS: one texture/sampler descriptor is 16 dwords (64 bytes), the same 64-byte
// granule descriptors_a825 emits.
constexpr uint32_t kA825TexConstDwords = 16u;

// mesa_shader_stage order is VERTEX, TESS_CTRL, TESS_EVAL, GEOMETRY, FRAGMENT, COMPUTE -- identical to
// A825ShaderStage, which is what makes `SB6_VS_TEX + stage` work.
constexpr uint32_t kA825StageVertex = 1u << 0;
constexpr uint32_t kA825StageTessCtrl = 1u << 1;
constexpr uint32_t kA825StageTessEval = 1u << 2;
constexpr uint32_t kA825StageGeometry = 1u << 3;
constexpr uint32_t kA825StageFragment = 1u << 4;
constexpr uint32_t kA825StageCompute = 1u << 5;
constexpr uint32_t kA825StageAllGraphics = 0x1fu;

// The descriptor types tu6_emit_load_state distinguishes. Anything Vulkan allows but Mesa's switch
// does not name is a caller bug, not a silent no-op.
enum class A825DescType : uint8_t {
    StorageBuffer,
    StorageBufferDynamic,
    StorageImage,
    StorageTexelBuffer,
    AccelerationStructure,
    Sampler,
    SampledImage,
    UniformTexelBuffer,
    UniformBuffer,
    UniformBufferDynamic,
    CombinedImageSampler,
    BlockMatchImage,
    InputAttachment,
    InlineUniformBlock,
    Mutable,
};

struct A825DescBinding {
    A825DescType type = A825DescType::StorageBuffer;
    uint32_t array_size = 0;          // descriptor count
    uint32_t offset_bytes = 0;        // descriptor offset inside the set (must be 4-byte aligned)
    uint32_t size_bytes = 0;          // per-descriptor stride source for UAV: size/(16*4) = mul
    uint32_t shader_stages = 0;       // kA825Stage* mask from the layout
    uint32_t dynamic_offset_offset = 0; // byte offset into the per-draw dynamic offset array
};

struct A825DescSetLayout {
    const A825DescBinding *bindings = nullptr;
    uint32_t binding_count = 0;
    bool has_variable_descriptors = false;
};

struct A825PipelineLayoutInfo {
    const A825DescSetLayout *sets = nullptr;
    uint32_t num_sets = 0;
    uint32_t active_desc_sets = 0;      // bitmask: sets any shader in the pipeline statically uses
    uint32_t active_stages = 0;         // bitmask of stages present in the pipeline
    const uint32_t *dynamic_descriptor_offsets = nullptr; // per-set u32 base offsets
    uint32_t reserved_set_idx = 0;       // the bindless set Mesa reserves for dynamic descriptors
    bool has_reserved_set = false;
};

// One planned CP_LOAD_STATE6 packet. `count` is the raw descriptor count; NUM_UNIT clamps it to 1023
// at emission, exactly like Mesa's MIN2.
struct A825LoadStateStep {
    A825LoadStateOp op = A825LoadStateOp::State6;
    A825StateType type = A825StateType::Shader;
    A825StateBlock block = A825StateBlock::Uav;
    uint32_t base = 0;
    uint32_t offset_dwords = 0;
    uint32_t count = 0;
};

constexpr uint32_t kA825MaxLoadStateSteps = 128u;

struct A825LoadStatePlan {
    A825LoadStateStep steps[kA825MaxLoadStateSteps]{};
    uint32_t step_count = 0;
    uint32_t skipped_zero_count = 0;  // steps Mesa would emit with count 0; see plan_a825_load_state
};

enum class A825PlanStatus : uint8_t {
    Ok = 0,
    TooManySteps,       // more than kA825MaxLoadStateSteps packets this pipeline wants
    InvalidArgument,    // bad mask, unaligned offset, unknown type pairing
    ReservedSetRequired // a dynamic binding without a reserved set index
};

const char *a825_plan_status_name(A825PlanStatus status);

// stage -> loader opcode / texture state block / shader state block (tu_util.h:165-184).
A825LoadStateOp a825_stage_load_state_opcode(A825ShaderStage stage);
A825StateBlock a825_stage_tex_block(A825ShaderStage stage);    // SB6_VS_TEX + stage
A825StateBlock a825_stage_shader_block(A825ShaderStage stage); // SB6_VS_SHADER + stage

// tu6_emit_load_state: walks the layout in set order then binding order and appends one step per
// packet Mesa would emit. Deterministic; never emits for a skipped binding.
A825PlanStatus plan_a825_load_state(const A825PipelineLayoutInfo &layout, A825LoadStatePlan *out);

// 4 dwords per step (the same number tu6_load_state_size budgets for).
uint32_t a825_load_state_plan_dwords(const A825LoadStatePlan &plan);

// Emits every planned packet. Refuses the whole plan before writing anything if a step is inconsistent
// (count 0, offset not 4-dword aligned, too few dwords left in the segment for the whole plan).
EmitStatus emit_a825_load_state_plan(IbWriter &writer, const A825LoadStatePlan &plan,
                                     uint32_t *out_dwords = nullptr);

// --- Emission order constraint (upstream NativeMetal #33, commit 8616728) ------------------------
//
// Every emitted pipeline bind writes SP_UPDATE_CNTL with `.fs_state = 1`, and that write DROPS a
// CP_LOAD_STATE6_FRAG(SB6_FS_TEX) that was queued before it (upstream found this while fixing
// framebuffer-fetch ordering on A740; register semantics from a6xx.xml SP_UPDATE_CNTL). Upstream's
// fix reloads the FS texture block after EACH framebuffer-fetch bind, and inside a GMEM recording it
// records the body offset and re-emits the load from IB1 on every tile.
//
// Consequence for this module: for the fragment stage a load-state plan must be emitted AFTER the
// pipeline bind, never before it. `emit_a825_load_state_plan` validates dwords and cannot see the
// bind, so such an ordering mistake is accepted here and then silently lost by the hardware. The plan
// is stage-agnostic, so the rule lives at the call site and is named here so it is not rediscovered.
constexpr bool kA825FsTexLoadMustFollowPipeBind = true;

// --- PS sampler prefetch (tu_shader.cc:2364-2384) ----------------------------------------------
//
// The fragment shader can ask SP to fetch a few sampler descriptors into constant-file slots before
// the shader runs. Three register groups:
//   REG_A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL (0xa99e)  : COUNT(1+n) words => CNTL + n CMDs
//   REG_A6XX_SP_PS_INITIAL_TEX_LOAD(i)    (0xa99f+i): one packed CMD per prefetch
//   REG_A6XX_SP_PS_INITIAL_TEX_INDEX_CMD(i)(0xa9a3+i): SAMP_ID 15:0 / TEX_ID 31:16 per prefetch
constexpr uint32_t kA825PsInitialTexLoadCntlReg = 0x0000a99eu; // REG_A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL
constexpr uint32_t kA825PsInitialTexLoadCmdReg0 = 0x0000a99fu; // REG_A6XX_SP_PS_INITIAL_TEX_LOAD(i) = +i
constexpr uint32_t kA825PsInitialTexIndexCmdReg0 = 0x0000a9a3u; // REG_A6XX_SP_PS_INITIAL_TEX_INDEX_CMD(i)

constexpr uint32_t kA825PsPrefetchMax = 7u; // CNTL COUNT is 3 bits (a6xx.xml:12625)
// n > 4 makes the CMD packet's register range (0xa99f+0..n-1) run into the INDEX_CMD range
// (0xa9a3+...). Mesa does not guard this; named here so the hazard is not silently inherited.
constexpr uint32_t kA825PsPrefetchNonOverlapping = 4u;

struct A825SamplerPrefetchCmd {
    uint32_t src = 0;       // 7 bits
    uint32_t samp_id = 0;   // 3 bits on A7XX- (4 bits on A6XX): the A825 bindless sampler id field
    uint32_t tex_id = 0;    // 3 bits on A7XX- (5 bits on A6XX)
    uint32_t dst = 0;       // 6 bits
    uint32_t wrmask = 0;    // 4 bits
    bool half = false;
    bool bindless = true;
    uint8_t cmd = 1u;       // enum a6xx_tex_prefetch_cmd; 1 = TEX_PREFETCH_SAM
};

struct A825PsPrefetchPlan {
    uint32_t count = 0;     // <= kA825PsPrefetchMax
    A825SamplerPrefetchCmd cmds[kA825PsPrefetchMax]{};
    bool ij_write_disable = false; // !VALIDREG(ij_regid[IJ_PERSP_PIXEL])
    bool end_of_quad = false;
    uint32_t samp_bindless_id[kA825PsPrefetchMax]{};
    uint32_t tex_bindless_id[kA825PsPrefetchMax]{};
};

uint32_t a825_ps_prefetch_cntl_value(const A825PsPrefetchPlan &plan);
uint32_t a825_ps_prefetch_cmd_value(const A825SamplerPrefetchCmd &cmd);

// Whole-packet word counts, header included.
uint32_t a825_ps_prefetch_load_cmd_dwords(const A825PsPrefetchPlan &plan); // 1 + count
uint32_t a825_ps_prefetch_index_dwords(const A825PsPrefetchPlan &plan);    // count
uint32_t a825_ps_prefetch_total_dwords(const A825PsPrefetchPlan &plan);    // both packets + headers

EmitStatus emit_a825_ps_sampler_prefetch(IbWriter &writer, const A825PsPrefetchPlan &plan,
                                         uint32_t *out_dwords = nullptr);

} // namespace nm::pm4::a825

#endif // NATIVE_METAL_PM4_A825_TEX_LOAD_A825_HPP
