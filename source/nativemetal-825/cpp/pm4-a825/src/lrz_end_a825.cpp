// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 LRZ end / BR-side emitters. See lrz_end_a825.hpp for the transcription map.
#include "pm4_a825/lrz_end_a825.hpp"

#include "pm4_a825/mesa_a825_regs.hpp"
#include "pm4_a825/vsc_state_emit_a825.hpp"

namespace nm::pm4::a825 {
namespace {

// tu_lrz.cc:722-733: CB_ENABLED { FIRST_TILE { FD_LRZ_FLIP } } - two nested 3-dword brackets.
EmitStatus seq_nested_flip(IbWriter &writer) {
    EmitStatus st = writer.ensure_budget(kA825LrzNestedFlipDwords);
    if (st != EmitStatus::Ok) return st;

    const uint32_t outer[2] = {
        CP_COND_REG_EXEC_0_MODE(PRED_TEST) |
            CP_COND_REG_EXEC_0_PRED_BIT(static_cast<uint32_t>(A825PredicateBit::CbEnabled)),
        5u, // inner bracket (3) + event (2)
    };
    st = writer.pkt7(CP_COND_REG_EXEC, outer, 2u);
    if (st != EmitStatus::Ok) return st;

    const uint32_t inner[2] = {
        CP_COND_REG_EXEC_0_MODE(PRED_TEST) |
            CP_COND_REG_EXEC_0_PRED_BIT(static_cast<uint32_t>(A825PredicateBit::FirstTile)),
        2u,
    };
    st = writer.pkt7(CP_COND_REG_EXEC, inner, 2u);
    if (st != EmitStatus::Ok) return st;

    return emit_a825_lrz_event(writer, A825LrzEvent::Flip);
}

EmitStatus push_step(A825LrzEndTrace *trace, A825LrzEndStep step) {
    if (!trace) return EmitStatus::Ok;
    if (trace->count >= sizeof(trace->steps) / sizeof(trace->steps[0])) return EmitStatus::IoError;
    trace->steps[trace->count++] = step;
    return EmitStatus::Ok;
}

bool view_fits(const A825LrzViewInfoPlan &view) {
    return view.base_layer <= kA825LrzViewFieldMax &&
           view.layer_count <= kA825LrzViewFieldMax && view.base_mip_level <= kA825LrzViewMipMax;
}

} // namespace

const char *a825_lrz_end_step_name(A825LrzEndStep step) {
    switch (step) {
    case A825LrzEndStep::Buffer: return "Buffer";
    case A825LrzEndStep::Flip: return "Flip";
    case A825LrzEndStep::PredClear: return "PredClear";
    case A825LrzEndStep::View: return "View";
    case A825LrzEndStep::Cntl: return "Cntl";
    case A825LrzEndStep::InvalidView: return "InvalidView";
    case A825LrzEndStep::Clear: return "Clear";
    case A825LrzEndStep::Flush: return "Flush";
    }
    return "?";
}

const char *a825_lrz_end_finding_name(A825LrzEndFinding finding) {
    switch (finding) {
    case A825LrzEndFinding::None: return "None";
    case A825LrzEndFinding::MissingFlush: return "MissingFlush";
    case A825LrzEndFinding::FlushNotLast: return "FlushNotLast";
    case A825LrzEndFinding::CntlWithoutBuffer: return "CntlWithoutBuffer";
    case A825LrzEndFinding::ClearWithoutInvalidView: return "ClearWithoutInvalidView";
    case A825LrzEndFinding::InvalidViewWithoutClear: return "InvalidViewWithoutClear";
    case A825LrzEndFinding::FlipWithoutPredClear: return "FlipWithoutPredClear";
    case A825LrzEndFinding::FlipInEndChain: return "FlipInEndChain";
    }
    return "?";
}

bool a825_lrz_end_finding_is_fatal(A825LrzEndFinding finding) {
    return finding != A825LrzEndFinding::None;
}

A825LrzEndReport a825_check_lrz_end_order(const A825LrzEndStep *steps, std::size_t count,
                                          bool is_before_tile) {
    A825LrzEndReport report;
    report.steps = static_cast<uint32_t>(count);
    if (!steps || count == 0u) return report;

    auto note = [&report](A825LrzEndFinding f, std::size_t at) {
        if (report.fatal + report.warnings == 0u) {
            report.first_finding = f;
            report.first_index = at;
        }
        if (a825_lrz_end_finding_is_fatal(f)) ++report.fatal;
        else ++report.warnings;
    };

    bool saw_buffer = false;
    bool saw_cntl = false;
    bool saw_invalid_view = false;
    bool saw_clear = false;
    bool saw_flush = false;
    constexpr std::size_t kMaxTraceSteps = sizeof(A825LrzEndTrace::steps) /
                                          sizeof(A825LrzEndTrace::steps[0]);
    std::size_t flip_pending = kMaxTraceSteps; // index of a flip not yet paired

    for (std::size_t i = 0; i < count; ++i) {
        switch (steps[i]) {
        case A825LrzEndStep::Buffer: saw_buffer = true; break;
        case A825LrzEndStep::Flip:
            if (!is_before_tile) note(A825LrzEndFinding::FlipInEndChain, i);
            // Mesa flips FIRST_TILE and only then clears it, so the pairing is looked for *after*.
            flip_pending = i;
            break;
        case A825LrzEndStep::PredClear:
            flip_pending = kMaxTraceSteps;
            break;
        case A825LrzEndStep::View: break;
        case A825LrzEndStep::Cntl:
            saw_cntl = true;
            if (!saw_buffer) note(A825LrzEndFinding::CntlWithoutBuffer, i);
            break;
        case A825LrzEndStep::InvalidView: saw_invalid_view = true; break;
        case A825LrzEndStep::Clear:
            saw_clear = true;
            if (!saw_invalid_view) note(A825LrzEndFinding::ClearWithoutInvalidView, i);
            break;
        case A825LrzEndStep::Flush:
            saw_flush = true;
            if (i + 1u != count) note(A825LrzEndFinding::FlushNotLast, i);
            break;
        }
    }

    // E1 and E5 are properties of the whole trace, so they are decided after the walk.
    // tu_lrz_before_tile never flushes (that is tiling_end's job), so E1 only applies to the end chain.
    if (!is_before_tile && !saw_flush) note(A825LrzEndFinding::MissingFlush, count - 1u);
    if (saw_invalid_view && !saw_clear) note(A825LrzEndFinding::InvalidViewWithoutClear, count - 1u);
    // E6: a flip whose FIRST_TILE is never cleared re-flips on every later tile.
    if (flip_pending < kMaxTraceSteps) {
        note(A825LrzEndFinding::FlipWithoutPredClear, flip_pending);
    }
    (void)saw_cntl;
    return report;
}

// ---------------------------------------------------------------------------------------------
// tu_lrz.cc:700-735
uint32_t a825_lrz_before_tile_dwords(const A825LrzBeforeTilePlan &plan) {
    if (!plan.has_lrz_image) return kA825LrzBufferDwords; // null CRB, and Mesa clears nothing else
    uint32_t n = kA825LrzBufferDwords;
    if (!plan.reuse_previous_state) n += kA825LrzNestedFlipDwords;
    n += kA825LrzPredClearDwords;
    if (plan.gpu_dir_tracking) n += kA825LrzViewInfoDwords;
    return n;
}

EmitStatus emit_a825_lrz_before_tile(IbWriter &writer, const A825LrzBeforeTilePlan &plan,
                                     A825LrzEndTrace *trace) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.has_lrz_image && !view_fits(plan.view)) return EmitStatus::InvalidArgument;
    if (plan.has_lrz_image && plan.buffer.depth_format > 7u) return EmitStatus::InvalidArgument;

    const uint32_t total = a825_lrz_before_tile_dwords(plan);
    EmitStatus st = writer.ensure_budget(total);
    if (st != EmitStatus::Ok) return st;

    const uint32_t start = writer.word_count();
    if (trace) trace->count = 0;

    // Both branches write the eight registers; the null image writes all-zero values.
    const A825LrzBufferPlan buffer = plan.has_lrz_image ? plan.buffer : A825LrzBufferPlan{};
    st = emit_a825_lrz_buffer(writer, buffer);
    if (st != EmitStatus::Ok) return st;
    st = push_step(trace, A825LrzEndStep::Buffer);
    if (st != EmitStatus::Ok) return st;

    if (plan.has_lrz_image) {
        if (!plan.reuse_previous_state) {
            st = seq_nested_flip(writer);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzEndStep::Flip);
            if (st != EmitStatus::Ok) return st;
        }
        // tu_lrz.cc:733: FIRST_TILE is cleared here, pairing with the flip above.
        st = emit_a825_set_pred_bit(writer, A825PredicateBit::FirstTile, false);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzEndStep::PredClear);
        if (st != EmitStatus::Ok) return st;

        if (plan.gpu_dir_tracking) {
            st = emit_a825_lrz_view_info(writer, plan.view);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzEndStep::View);
            if (st != EmitStatus::Ok) return st;
        }
    }

    if (writer.word_count() - start != total) return EmitStatus::IoError;
    return EmitStatus::Ok;
}

// ---------------------------------------------------------------------------------------------
// tu_lrz.cc:808-856
uint32_t a825_lrz_tiling_end_dwords(const A825LrzTilingEndPlan &plan) {
    uint32_t n = 0;
    if (plan.fast_clear || plan.gpu_dir_tracking) {
        n += kA825LrzBufferDwords;
        if (plan.gpu_dir_tracking) n += kA825LrzViewInfoDwords;
    }
    n += kA825LrzCntlDwords;
    if (plan.gpu_dir_tracking && plan.disable_for_next_rp) n += kA825LrzEndDisableTailDwords;
    else n += kA825LrzEndFlushDwords;
    return n;
}

EmitStatus emit_a825_lrz_tiling_end(IbWriter &writer, const A825LrzTilingEndPlan &plan,
                                    A825LrzEndTrace *trace) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const bool writes_state = plan.fast_clear || plan.gpu_dir_tracking;
    if (writes_state && plan.buffer.depth_format > 7u) return EmitStatus::InvalidArgument;
    if (writes_state && plan.gpu_dir_tracking && !view_fits(plan.view)) {
        return EmitStatus::InvalidArgument;
    }

    const uint32_t total = a825_lrz_tiling_end_dwords(plan);
    EmitStatus st = writer.ensure_budget(total);
    if (st != EmitStatus::Ok) return st;

    const uint32_t start = writer.word_count();
    if (trace) trace->count = 0;

    if (writes_state) {
        st = emit_a825_lrz_buffer(writer, plan.buffer);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzEndStep::Buffer);
        if (st != EmitStatus::Ok) return st;
        if (plan.gpu_dir_tracking) {
            st = emit_a825_lrz_view_info(writer, plan.view);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzEndStep::View);
            if (st != EmitStatus::Ok) return st;
        }
    }

    A825LrzCntlPlan cntl;
    cntl.enable = writes_state;
    cntl.fc_enable = plan.fast_clear;
    cntl.disable_on_wrong_dir = plan.gpu_dir_tracking;
    st = emit_a825_lrz_cntl(writer, cntl);
    if (st != EmitStatus::Ok) return st;
    st = push_step(trace, A825LrzEndStep::Cntl);
    if (st != EmitStatus::Ok) return st;

    if (plan.gpu_dir_tracking && plan.disable_for_next_rp) {
        st = emit_a825_lrz_view_info_invalid(writer);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzEndStep::InvalidView);
        if (st != EmitStatus::Ok) return st;
        st = emit_a825_lrz_event(writer, A825LrzEvent::Clear);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzEndStep::Clear);
        if (st != EmitStatus::Ok) return st;
        st = emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzEndStep::Flush);
        if (st != EmitStatus::Ok) return st;
    } else {
        st = emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzEndStep::Flush);
        if (st != EmitStatus::Ok) return st;
    }

    if (writer.word_count() - start != total) return EmitStatus::IoError;
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
