// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 tu_lrz_before_sysmem_br. See lrz_sysmem_br_a825.hpp for the transcription map.
#include "pm4_a825/lrz_sysmem_br_a825.hpp"

#include "pm4_a825/mesa_a825_regs.hpp"
#include "pm4_a825/vsc_state_emit_a825.hpp"

namespace nm::pm4::a825 {
namespace {

constexpr std::size_t kMaxSteps = sizeof(A825LrzBrTrace::steps) / sizeof(A825LrzBrTrace::steps[0]);

EmitStatus push_step(A825LrzBrTrace *trace, A825LrzBrStep step) {
    if (!trace) return EmitStatus::Ok;
    if (trace->count >= kMaxSteps) return EmitStatus::IoError;
    trace->steps[trace->count++] = step;
    return EmitStatus::Ok;
}

EmitStatus emit_pkt7_0(IbWriter &w, enum adreno_pm4_type3_packets opcode) {
    return w.pkt7(opcode, nullptr, 0u);
}

bool valid_va(uint64_t va) {
    return va != 0u && (va & 0x3ull) == 0u && (va >> 49) == 0u;
}

// tu_lrz.cc:766-773: make sure the clear value is in memory before reading it back.
EmitStatus seq_cache_clean_wfi(IbWriter &w) {
    EmitStatus st = emit_a825_lrz_event(w, A825LrzEvent::CacheClean);
    if (st != EmitStatus::Ok) return st;
    return emit_pkt7_0(w, CP_WAIT_FOR_IDLE); // tu_cs.h:358-361 tu_cs_emit_wfi
}

// tu_lrz.cc:775-789: if (br_cur_buffer != 0) { GRAS_LRZ_DEPTH_CLEAR = buffer[1].depth_clear_val }
// CP_COND_EXEC's payload layout is not described by adreno_pm4.xml (opcode 68 only), so the six
// payload dwords are reproduced verbatim: (addr, addr, 2, if_dwords + 1).
EmitStatus seq_cond_exec_mem_to_reg(IbWriter &w, uint64_t br_cur_buffer_iova,
                                    uint64_t value_iova) {
    const uint32_t cond[6] = {
        static_cast<uint32_t>(br_cur_buffer_iova & 0xFFFFFFFFu),
        static_cast<uint32_t>(br_cur_buffer_iova >> 32),
        static_cast<uint32_t>(br_cur_buffer_iova & 0xFFFFFFFFu),
        static_cast<uint32_t>(br_cur_buffer_iova >> 32),
        2u,                                                    // REF
        kA825LrzBrMemToRegDwords + 1u,                         // if_dwords + 1
    };
    EmitStatus st = w.pkt7(CP_COND_EXEC, cond, 6u);
    if (st != EmitStatus::Ok) return st;

    // CP_MEM_TO_REG(<reg>, value_iova): CNT = 0 / SHIFT_BY_2 = 0, exactly as Mesa emits it.
    const uint32_t body[3] = {
        CP_MEM_TO_REG_0_REG(GRAS_LRZ_DEPTH_CLEAR(A8XX).reg),
        static_cast<uint32_t>(value_iova & 0xFFFFFFFFu),
        static_cast<uint32_t>(value_iova >> 32),
    };
    return w.pkt7(CP_MEM_TO_REG, body, 3u);
}

// tu_lrz.cc:790-795: CP_NOP(4) skips the "else" read after the "if" branch ran.
EmitStatus seq_nop_skip(IbWriter &w) {
    const uint32_t zeros[4] = {0u, 0u, 0u, 0u};
    return w.pkt7(CP_NOP, zeros, 4u);
}

EmitStatus seq_mem_to_reg(IbWriter &w, uint64_t value_iova) {
    const uint32_t body[3] = {
        CP_MEM_TO_REG_0_REG(GRAS_LRZ_DEPTH_CLEAR(A8XX).reg),
        static_cast<uint32_t>(value_iova & 0xFFFFFFFFu),
        static_cast<uint32_t>(value_iova >> 32),
    };
    return w.pkt7(CP_MEM_TO_REG, body, 3u);
}

} // namespace

const char *a825_lrz_br_step_name(A825LrzBrStep step) {
    switch (step) {
    case A825LrzBrStep::NullBuffer: return "NullBuffer";
    case A825LrzBrStep::ClearResource: return "ClearResource";
    case A825LrzBrStep::Buffer: return "Buffer";
    case A825LrzBrStep::View: return "View";
    case A825LrzBrStep::Flip: return "Flip";
    case A825LrzBrStep::DepthClear: return "DepthClear";
    case A825LrzBrStep::CacheClean: return "CacheClean";
    case A825LrzBrStep::WaitForIdle: return "WaitForIdle";
    case A825LrzBrStep::WaitForMe: return "WaitForMe";
    case A825LrzBrStep::CondExec: return "CondExec";
    case A825LrzBrStep::MemToRegIf: return "MemToRegIf";
    case A825LrzBrStep::NopSkip: return "NopSkip";
    case A825LrzBrStep::MemToRegElse: return "MemToRegElse";
    }
    return "?";
}

const char *a825_lrz_br_finding_name(A825LrzBrFinding finding) {
    switch (finding) {
    case A825LrzBrFinding::None: return "None";
    case A825LrzBrFinding::MissingCacheClean: return "MissingCacheClean";
    case A825LrzBrFinding::ReadBeforeSync: return "ReadBeforeSync";
    case A825LrzBrFinding::ReadWithoutCondExec: return "ReadWithoutCondExec";
    case A825LrzBrFinding::MissingNopSkip: return "MissingNopSkip";
    case A825LrzBrFinding::MissingSecondRead: return "MissingSecondRead";
    case A825LrzBrFinding::FlipNotTerminal: return "FlipNotTerminal";
    case A825LrzBrFinding::WorkaroundOnNullImage: return "WorkaroundOnNullImage";
    }
    return "?";
}

bool a825_lrz_br_finding_is_fatal(A825LrzBrFinding finding) {
    return finding != A825LrzBrFinding::None;
}

A825LrzBrReport a825_check_lrz_sysmem_br_order(const A825LrzBrStep *steps, std::size_t count) {
    A825LrzBrReport report;
    report.steps = static_cast<uint32_t>(count);
    if (!steps || count == 0u) return report;

    auto note = [&report](A825LrzBrFinding f, std::size_t at) {
        if (report.fatal + report.warnings == 0u) {
            report.first_finding = f;
            report.first_index = at;
        }
        if (a825_lrz_br_finding_is_fatal(f)) ++report.fatal;
        else ++report.warnings;
    };

    bool saw_clean = false;
    bool saw_wfi = false;
    bool saw_wait_me = false;
    bool saw_cond = false;
    bool saw_nop = false;
    std::size_t reads = 0u;
    bool saw_null = false;
    bool saw_flip = false;
    std::size_t flip_at = kMaxSteps;
    std::size_t depth_clear_at = kMaxSteps;

    for (std::size_t i = 0; i < count; ++i) {
        switch (steps[i]) {
        case A825LrzBrStep::NullBuffer:
            // Mesa writes only the CRB on the null image; anything after it is a plan/lint mismatch.
            saw_null = true;
            break;
        case A825LrzBrStep::ClearResource:
        case A825LrzBrStep::Buffer:
        case A825LrzBrStep::View:
            break;
        case A825LrzBrStep::Flip:
            if (saw_flip) note(A825LrzBrFinding::FlipNotTerminal, i); // never two flips in one BR
            saw_flip = true;
            flip_at = i;
            break;
        case A825LrzBrStep::DepthClear:
            // tu_lrz.cc:754-756 order: flip first, then the CPU-side clear value. Only this may
            // follow a flip.
            depth_clear_at = i;
            break;
        case A825LrzBrStep::CacheClean:
            saw_clean = true;
            break;
        case A825LrzBrStep::WaitForIdle:
            saw_wfi = true;
            break;
        case A825LrzBrStep::WaitForMe:
            if (!saw_wfi) note(A825LrzBrFinding::ReadBeforeSync, i);
            saw_wait_me = true;
            break;
        case A825LrzBrStep::CondExec:
            if (!saw_clean) note(A825LrzBrFinding::MissingCacheClean, i);
            if (!saw_wait_me) note(A825LrzBrFinding::ReadBeforeSync, i);
            saw_cond = true;
            break;
        case A825LrzBrStep::MemToRegIf:
            if (!saw_cond) note(A825LrzBrFinding::ReadWithoutCondExec, i);
            ++reads;
            break;
        case A825LrzBrStep::NopSkip:
            saw_nop = true;
            break;
        case A825LrzBrStep::MemToRegElse:
            if (!saw_nop) note(A825LrzBrFinding::MissingNopSkip, i);
            ++reads;
            break;
        }
    }

    // The flip ends this BR's contribution: BV picks the buffer from here on. DepthClear is the one
    // legal follower (flip pairs with the sysmem_begin flip; the clear value is written after it).
    if (saw_flip && flip_at + 1u < count && steps[flip_at + 1u] != A825LrzBrStep::DepthClear) {
        note(A825LrzBrFinding::FlipNotTerminal, flip_at + 1u);
    }
    if (saw_flip && flip_at + 2u < count) note(A825LrzBrFinding::FlipNotTerminal, flip_at + 2u);
    if (saw_null && count > 1u) note(A825LrzBrFinding::WorkaroundOnNullImage, 1u);
    (void)depth_clear_at;
    if (reads == 1u) note(A825LrzBrFinding::MissingSecondRead, count - 1u);
    return report;
}

// tu_lrz.cc:735-806
uint32_t a825_lrz_before_sysmem_br_dwords(const A825LrzBeforeSysmemBrPlan &plan) {
    if (!plan.has_lrz_image) return kA825LrzBufferDwords;
    uint32_t n = kA825LrzClearResourceDwords + kA825LrzBufferDwords + kA825LrzViewInfoDwords;
    if (!plan.reuse_previous_state) {
        n += kA825LrzBrFlipDwords;
        if (plan.fast_clear) n += kA825LrzBrDepthClearDwords;
    } else {
        n += kA825LrzBrCacheCleanDwords + kA825LrzBrWaitForIdleDwords +
             kA825LrzBrWaitForMeDwords + kA825LrzBrCondExecDwords + kA825LrzBrMemToRegDwords +
             kA825LrzBrNopSkipDwords + kA825LrzBrMemToRegDwords;
    }
    return n;
}

EmitStatus emit_a825_lrz_before_sysmem_br(IbWriter &writer, const A825LrzBeforeSysmemBrPlan &plan,
                                          A825LrzBrTrace *trace) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.has_lrz_image) {
        if (!valid_va(plan.lrz_fc_iova)) return EmitStatus::InvalidArgument;
        if (plan.buffer.depth_format > 7u) return EmitStatus::InvalidArgument;
        if (plan.view.layer_count == 0u || plan.view.layer_count > kA825LrzViewFieldMax ||
            plan.view.base_layer > kA825LrzViewFieldMax ||
            plan.view.base_mip_level > kA825LrzViewMipMax) {
            return EmitStatus::InvalidArgument;
        }
        if (plan.reuse_previous_state && !valid_va(plan.lrz_fc_iova)) {
            return EmitStatus::InvalidArgument;
        }
    }

    const uint32_t total = a825_lrz_before_sysmem_br_dwords(plan);
    EmitStatus st = writer.ensure_budget(total);
    if (st != EmitStatus::Ok) return st;

    const uint32_t start = writer.word_count();
    if (trace) trace->count = 0;

    if (!plan.has_lrz_image) {
        // Mesa writes the null CRB and nothing else: no clear resource, no view, no flip.
        st = emit_a825_lrz_buffer(writer, A825LrzBufferPlan{});
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::NullBuffer);
        if (st != EmitStatus::Ok) return st;
        if (writer.word_count() - start != total) return EmitStatus::IoError;
        return EmitStatus::Ok;
    }

    st = emit_a825_lrz_clear_resource(writer, plan.lrz_fc_iova);
    if (st != EmitStatus::Ok) return st;
    st = push_step(trace, A825LrzBrStep::ClearResource);
    if (st != EmitStatus::Ok) return st;

    st = emit_a825_lrz_buffer(writer, plan.buffer);
    if (st != EmitStatus::Ok) return st;
    st = push_step(trace, A825LrzBrStep::Buffer);
    if (st != EmitStatus::Ok) return st;

    st = emit_a825_lrz_view_info(writer, plan.view);
    if (st != EmitStatus::Ok) return st;
    st = push_step(trace, A825LrzBrStep::View);
    if (st != EmitStatus::Ok) return st;

    if (!plan.reuse_previous_state) {
        // tu_lrz.cc:752-756: "flip the buffer BR is using, pairing with the flip in sysmem_begin".
        // Only this branch flips -- the reuse branch leaves the buffer choice to BV.
        st = emit_a825_lrz_event(writer, A825LrzEvent::Flip);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::Flip);
        if (st != EmitStatus::Ok) return st;

        if (plan.fast_clear) {
            st = emit_a825_lrz_depth_clear(writer, plan.depth_clear_value);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzBrStep::DepthClear);
            if (st != EmitStatus::Ok) return st;
        }
    } else {
        // The same errata workaround, but the clear value has to come out of memory.
        st = seq_cache_clean_wfi(writer);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::CacheClean);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::WaitForIdle);
        if (st != EmitStatus::Ok) return st;

        st = emit_pkt7_0(writer, CP_WAIT_FOR_ME);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::WaitForMe);
        if (st != EmitStatus::Ok) return st;

        const uint64_t br_iova = plan.lrz_fc_iova + plan.offsets.br_cur_buffer;
        const uint64_t if_iova = plan.lrz_fc_iova + plan.offsets.depth_clear_val[1];
        st = seq_cond_exec_mem_to_reg(writer, br_iova, if_iova);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::CondExec);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::MemToRegIf);
        if (st != EmitStatus::Ok) return st;

        st = seq_nop_skip(writer);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::NopSkip);
        if (st != EmitStatus::Ok) return st;

        st = seq_mem_to_reg(writer, plan.lrz_fc_iova + plan.offsets.depth_clear_val[0]);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBrStep::MemToRegElse);
        if (st != EmitStatus::Ok) return st;
    }

    if (writer.word_count() - start != total) return EmitStatus::IoError;
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
