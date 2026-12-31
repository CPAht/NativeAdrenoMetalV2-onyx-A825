// SPDX-License-Identifier: BSD-2-Clause-Patent
// Texture-side descriptor loading + PS sampler prefetch. See tex_load_a825.hpp for the Mesa refs.
#include "pm4_a825/tex_load_a825.hpp"

#include <cstddef>

#include "pm4_a825/mesa_a825_regs.hpp"

namespace nm::pm4::a825 {

namespace {

constexpr uint32_t kPsInitialTexLoadCntl = kA825PsInitialTexLoadCntlReg;
constexpr uint32_t kPsInitialTexIndex0 = kA825PsInitialTexIndexCmdReg0;
// The CMD words ride inside the CNTL packet starting at CTNL+1 (kA825PsInitialTexLoadCmdReg0); no
// separate packet is emitted for them, which is why the register base only appears in the docs.
static_assert(kA825PsInitialTexLoadCmdReg0 == kA825PsInitialTexLoadCntlReg + 1u, "CMD regs follow CNTL");

A825StateBlock block_plus(A825StateBlock base, uint32_t delta) {
    return static_cast<A825StateBlock>(static_cast<uint32_t>(base) + delta);
}

// tu_foreach_stage order: lowest stage bit first.
struct StageIter {
    uint32_t bits = 0;
    bool next(A825ShaderStage *out) {
        if (bits == 0u) return false;
        uint32_t i = 0;
        while (((bits >> i) & 1u) == 0u) ++i;
        bits &= ~(1u << i);
        *out = static_cast<A825ShaderStage>(i);
        return true;
    }
};

bool is_uav_backed(A825DescType t) {
    switch (t) {
    case A825DescType::StorageBuffer:
    case A825DescType::StorageBufferDynamic:
    case A825DescType::StorageImage:
    case A825DescType::StorageTexelBuffer:
    case A825DescType::AccelerationStructure:
        return true;
    default:
        return false;
    }
}

bool is_tex_backed(A825DescType t) {
    switch (t) {
    case A825DescType::Sampler:
    case A825DescType::SampledImage:
    case A825DescType::UniformTexelBuffer:
        return true;
    default:
        return false;
    }
}

bool is_ubo(A825DescType t) {
    return t == A825DescType::UniformBuffer || t == A825DescType::UniformBufferDynamic;
}

bool is_combined(A825DescType t) {
    return t == A825DescType::CombinedImageSampler || t == A825DescType::BlockMatchImage;
}

bool is_skipped_type(A825DescType t) {
    return t == A825DescType::InputAttachment || t == A825DescType::InlineUniformBlock ||
           t == A825DescType::Mutable;
}

A825PlanStatus push_step(A825LoadStatePlan *out, const A825LoadStateStep &step) {
    // A NUM_UNIT=0 packet is a no-op that our loader refuses, and Mesa only produces it when a UAV
    // stride is smaller than one 64-byte descriptor. Count it and move on (documented deviation).
    if (step.count == 0u) {
        ++out->skipped_zero_count;
        return A825PlanStatus::Ok;
    }
    if (out->step_count >= kA825MaxLoadStateSteps) return A825PlanStatus::TooManySteps;
    out->steps[out->step_count++] = step;
    return A825PlanStatus::Ok;
}

} // namespace

const char *a825_plan_status_name(A825PlanStatus status) {
    switch (status) {
    case A825PlanStatus::Ok: return "Ok";
    case A825PlanStatus::TooManySteps: return "TooManySteps";
    case A825PlanStatus::InvalidArgument: return "InvalidArgument";
    case A825PlanStatus::ReservedSetRequired: return "ReservedSetRequired";
    }
    return "Unknown";
}

A825LoadStateOp a825_stage_load_state_opcode(A825ShaderStage stage) {
    // tu6_stage2opcode: only FRAGMENT and COMPUTE use CP_LOAD_STATE6_FRAG.
    if (stage == A825ShaderStage::PS || stage == A825ShaderStage::CS) return A825LoadStateOp::State6Frag;
    return A825LoadStateOp::State6Geom;
}

A825StateBlock a825_stage_tex_block(A825ShaderStage stage) {
    return block_plus(A825StateBlock::VsTex, static_cast<uint32_t>(stage));
}

A825StateBlock a825_stage_shader_block(A825ShaderStage stage) {
    return block_plus(A825StateBlock::VsShader, static_cast<uint32_t>(stage));
}

A825PlanStatus plan_a825_load_state(const A825PipelineLayoutInfo &layout, A825LoadStatePlan *out) {
    if (out == nullptr) return A825PlanStatus::InvalidArgument;
    *out = A825LoadStatePlan{};
    if (layout.num_sets > kA825BindlessMaxSets) return A825PlanStatus::InvalidArgument;
    if (layout.active_desc_sets >= (1u << layout.num_sets) && layout.active_desc_sets != 0u) {
        return A825PlanStatus::InvalidArgument;
    }
    if (layout.sets == nullptr && layout.num_sets != 0u) return A825PlanStatus::InvalidArgument;

    for (uint32_t s = 0; s < layout.num_sets; ++s) {
        // Unused sets may have a garbage or zero BINDLESS_BASE: prefetching from them faults.
        if ((layout.active_desc_sets & (1u << s)) == 0u) continue;
        const A825DescSetLayout &set = layout.sets[s];
        if (set.bindings == nullptr && set.binding_count != 0u) return A825PlanStatus::InvalidArgument;

        for (uint32_t j = 0; j < set.binding_count; ++j) {
            const A825DescBinding &b = set.bindings[j];
            // Variable-count last binding: array_size is only an upper bound, cannot preload.
            if (j + 1u == set.binding_count && set.has_variable_descriptors) continue;
            if (b.array_size == 0u) continue;
            const uint32_t stages = layout.active_stages & b.shader_stages;
            if (stages == 0u) continue;
            if ((b.offset_bytes & 3u) != 0u) return A825PlanStatus::InvalidArgument;

            uint32_t base = s;
            uint32_t offset = b.offset_bytes / 4u;

            if (b.type == A825DescType::StorageBufferDynamic ||
                b.type == A825DescType::UniformBufferDynamic) {
                if (!layout.has_reserved_set) return A825PlanStatus::ReservedSetRequired;
                if (layout.reserved_set_idx >= kA825BindlessMaxSets) {
                    return A825PlanStatus::ReservedSetRequired;
                }
                if (layout.dynamic_descriptor_offsets == nullptr) return A825PlanStatus::InvalidArgument;
                base = layout.reserved_set_idx;
                const uint32_t dyn = layout.dynamic_descriptor_offsets[s] + b.dynamic_offset_offset;
                if ((dyn & 3u) != 0u) return A825PlanStatus::InvalidArgument;
                offset = dyn / 4u;
            }

            A825LoadStateStep step;
            step.base = base;
            step.offset_dwords = offset;

            if (is_uav_backed(b.type)) {
                const uint32_t mul = b.size_bytes / (kA825TexConstDwords * 4u);
                step.op = A825LoadStateOp::State6;
                step.type = A825StateType::Shader;
                step.block = A825StateBlock::Uav;
                step.count = b.array_size * mul;
                if ((stages & ~kA825StageCompute) != 0u) {
                    const A825PlanStatus st = push_step(out, step);
                    if (st != A825PlanStatus::Ok) return st;
                }
                if ((stages & kA825StageCompute) != 0u) {
                    step.op = A825LoadStateOp::State6Frag;
                    step.type = A825StateType::Uav;
                    step.block = A825StateBlock::CsShader;
                    const A825PlanStatus st = push_step(out, step);
                    if (st != A825PlanStatus::Ok) return st;
                }
                continue;
            }

            if (is_tex_backed(b.type)) {
                // One packet per stage; sampler uses ST6_SHADER, image/texel uses ST6_CONSTANTS.
                StageIter it{stages};
                A825ShaderStage stage;
                while (it.next(&stage)) {
                    step.op = a825_stage_load_state_opcode(stage);
                    step.type = b.type == A825DescType::Sampler ? A825StateType::Shader
                                                                : A825StateType::Constants;
                    step.block = a825_stage_tex_block(stage);
                    step.count = b.array_size;
                    const A825PlanStatus st = push_step(out, step);
                    if (st != A825PlanStatus::Ok) return st;
                }
                continue;
            }

            if (is_ubo(b.type)) {
                StageIter it{stages};
                A825ShaderStage stage;
                while (it.next(&stage)) {
                    step.op = a825_stage_load_state_opcode(stage);
                    step.type = A825StateType::Ubo;
                    step.block = a825_stage_shader_block(stage);
                    step.count = b.array_size;
                    const A825PlanStatus st = push_step(out, step);
                    if (st != A825PlanStatus::Ok) return st;
                }
                continue;
            }

            if (is_combined(b.type)) {
                // Array-of-structs: element i is 16 dwords of texture constants followed by 16
                // dwords of sampler, so every element costs two single-descriptor packets.
                StageIter it{stages};
                A825ShaderStage stage;
                while (it.next(&stage)) {
                    const A825LoadStateOp op = a825_stage_load_state_opcode(stage);
                    const A825StateBlock texsb = a825_stage_tex_block(stage);
                    for (uint32_t e = 0; e < b.array_size; ++e) {
                        step.op = op;
                        step.block = texsb;
                        step.type = A825StateType::Constants;
                        step.offset_dwords = offset + 2u * e * kA825TexConstDwords;
                        step.count = 1u;
                        A825PlanStatus st = push_step(out, step);
                        if (st != A825PlanStatus::Ok) return st;
                        step.type = A825StateType::Shader;
                        step.offset_dwords =
                            offset + (2u * e + 1u) * kA825TexConstDwords;
                        st = push_step(out, step);
                        if (st != A825PlanStatus::Ok) return st;
                    }
                }
                continue;
            }

            if (is_skipped_type(b.type)) continue;
            return A825PlanStatus::InvalidArgument; // unhandled type: caller bug, not a silent skip
        }
    }
    return A825PlanStatus::Ok;
}

uint32_t a825_load_state_plan_dwords(const A825LoadStatePlan &plan) {
    return plan.step_count * A825_LOAD_STATE_DWORDS;
}

EmitStatus emit_a825_load_state_plan(IbWriter &writer, const A825LoadStatePlan &plan,
                                     uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.step_count == 0u) {
        if (out_dwords != nullptr) *out_dwords = 0u;
        return EmitStatus::Ok;
    }
    if (plan.step_count > kA825MaxLoadStateSteps) return EmitStatus::InvalidArgument;

    // Refuse the whole plan before touching the IB: a partially written preload is worse than none.
    const uint32_t need = a825_load_state_plan_dwords(plan);
    if (writer.current_segment_dwords() + need > writer.limits().max_dwords_per_ib) {
        return EmitStatus::OutOfCapacity;
    }
    for (uint32_t i = 0; i < plan.step_count; ++i) {
        const A825LoadStateStep &s = plan.steps[i];
        if (s.count == 0u || (s.offset_dwords & 3u) != 0u) return EmitStatus::InvalidArgument;
        if (s.base >= kA825BindlessMaxSets) return EmitStatus::InvalidArgument;
    }

    for (uint32_t i = 0; i < plan.step_count; ++i) {
        const A825LoadStateStep &s = plan.steps[i];
        A825LoadStateBindlessPlan lp;
        lp.op = s.op;
        lp.type = s.type;
        lp.block = s.block;
        lp.base_set = s.base;
        lp.offset_dwords = s.offset_dwords;
        lp.count = s.count;
        const EmitStatus st = emit_a825_load_state_bindless(writer, lp);
        if (st != EmitStatus::Ok) return st;
    }
    if (out_dwords != nullptr) *out_dwords = need;
    return EmitStatus::Ok;
}

// ---------------------------------------------------------------- PS sampler prefetch

uint32_t a825_ps_prefetch_cntl_value(const A825PsPrefetchPlan &plan) {
    // A8XX is >= A7XX, so both CONSTSLOTID fields are 0x1ff and the COUNT field is the count.
    uint32_t v = A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_COUNT(plan.count) |
                 A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_CONSTSLOTID(0x1ffu) |
                 A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_CONSTSLOTID4COORD(0x1ffu);
    if (plan.ij_write_disable) v |= A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_IJ_WRITE_DISABLE;
    if (plan.end_of_quad) v |= A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_ENDOFQUAD;
    return v;
}

uint32_t a825_ps_prefetch_cmd_value(const A825SamplerPrefetchCmd &cmd) {
    // A7XX- layout (A8XX inherits); the A6XX field shifts are 3-4 bits different.
    uint32_t v = A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_SRC(cmd.src) |
                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_SAMP_ID(cmd.samp_id) |
                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_TEX_ID(cmd.tex_id) |
                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_DST(cmd.dst) |
                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_WRMASK(cmd.wrmask) |
                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_CMD(static_cast<enum a6xx_tex_prefetch_cmd>(cmd.cmd));
    if (cmd.half) v |= A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_HALF;
    if (cmd.bindless) v |= A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_BINDLESS;
    return v;
}

uint32_t a825_ps_prefetch_load_cmd_dwords(const A825PsPrefetchPlan &plan) {
    if (plan.count == 0u) return 0u; // nothing is emitted at all
    return 1u + plan.count + 1u;     // pkt4 header + CNTL + n CMDs
}

uint32_t a825_ps_prefetch_index_dwords(const A825PsPrefetchPlan &plan) {
    if (plan.count == 0u) return 0u;
    return plan.count + 1u; // pkt4 header + n INDEX words
}

uint32_t a825_ps_prefetch_total_dwords(const A825PsPrefetchPlan &plan) {
    return a825_ps_prefetch_load_cmd_dwords(plan) + a825_ps_prefetch_index_dwords(plan);
}

EmitStatus emit_a825_ps_sampler_prefetch(IbWriter &writer, const A825PsPrefetchPlan &plan,
                                         uint32_t *out_dwords) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.count > kA825PsPrefetchMax) return EmitStatus::InvalidArgument;
    if (plan.count == 0u) {
        if (out_dwords != nullptr) *out_dwords = 0u;
        return EmitStatus::Ok;
    }
    // Field widths of the A7XX- CMD (A8XX inherits): SRC 7 bits, SAMP_ID 3, TEX_ID 3, DST 6,
    // WRMASK 4, CMD 4. A value that only fits the A6XX widths is refused rather than truncated.
    for (uint32_t i = 0; i < plan.count; ++i) {
        const A825SamplerPrefetchCmd &c = plan.cmds[i];
        if (c.src > 0x7fu || c.samp_id > 0x7u || c.tex_id > 0x7u || c.dst > 0x3fu ||
            c.wrmask > 0xfu || c.cmd > 0xfu) {
            return EmitStatus::InvalidArgument;
        }
        if (plan.samp_bindless_id[i] > 0xffffu || plan.tex_bindless_id[i] > 0xffffu) {
            return EmitStatus::InvalidArgument;
        }
    }

    const uint32_t need = a825_ps_prefetch_total_dwords(plan);
    if (writer.current_segment_dwords() + need > writer.limits().max_dwords_per_ib) {
        return EmitStatus::OutOfCapacity;
    }

    uint32_t load[1u + kA825PsPrefetchMax];
    load[0] = a825_ps_prefetch_cntl_value(plan);
    for (uint32_t i = 0; i < plan.count; ++i) load[1u + i] = a825_ps_prefetch_cmd_value(plan.cmds[i]);
    EmitStatus st = writer.pkt4(kPsInitialTexLoadCntl, load, 1u + plan.count);
    if (st != EmitStatus::Ok) return st;

    uint32_t index[kA825PsPrefetchMax];
    for (uint32_t i = 0; i < plan.count; ++i) {
        index[i] = A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_SAMP_ID(plan.samp_bindless_id[i]) |
                   A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_TEX_ID(plan.tex_bindless_id[i]);
    }
    st = writer.pkt4(kPsInitialTexIndex0, index, plan.count);
    if (st != EmitStatus::Ok) return st;
    if (out_dwords != nullptr) *out_dwords = need;
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
