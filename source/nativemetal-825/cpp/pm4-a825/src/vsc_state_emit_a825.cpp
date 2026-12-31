// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) VSC state handoff PM4 emitter implementation.
// Line-by-line port of Mesa 85fda3b36405 tu_cmd_buffer.cc; see vsc_state_emit_a825.hpp for
// the function/line map and scope limits.
#include "pm4_a825/vsc_state_emit_a825.hpp"

namespace nm::pm4::a825 {

namespace {

bool valid_va(uint64_t va) {
    return va != 0u && (va & 3u) == 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;
}

bool valid_addrs(const A825VscHandoffAddrs &a) {
    return valid_va(a.state_addr) && valid_va(a.draw_base) && valid_va(a.size_base) &&
           valid_va(a.prim_base);
}

bool valid_pipe_count(uint32_t n) {
    return n >= 1u && n <= NM_A825_NUM_VSC_PIPES;
}

EmitStatus emit_pkt7_0(IbWriter &w, enum adreno_pm4_type3_packets opcode) {
    return w.pkt7(opcode, nullptr, 0u);
}

EmitStatus emit_pkt7_1(IbWriter &w, enum adreno_pm4_type3_packets opcode, uint32_t value) {
    return w.pkt7(opcode, &value, 1u);
}

// ---- sequences without budget checks (called after ensure_budget) --------------------

EmitStatus seq_vsc_state_save(IbWriter &w, uint64_t state_addr) {
    const uint32_t body[3] = {
        CP_REG_TO_MEM_0_REG(REG_A6XX_VSC_CHANNEL_VISIBILITY(0)) |
            CP_REG_TO_MEM_0_CNT(kA825VscStateSaveCount),
        static_cast<uint32_t>(state_addr),
        static_cast<uint32_t>(state_addr >> 32),
    };
    return w.pkt7(CP_REG_TO_MEM, body, 3u);
}

EmitStatus seq_vsc_sync(IbWriter &w) {
    EmitStatus st = emit_pkt7_0(w, CP_WAIT_MEM_WRITES);
    if (st != EmitStatus::Ok) return st;
    return emit_pkt7_0(w, CP_WAIT_FOR_ME);
}

EmitStatus seq_thread_control(IbWriter &w, A825Thread thread, bool concurrent_bin_disable) {
    uint32_t v = CP_THREAD_CONTROL_0_THREAD(static_cast<enum cp_thread>(thread));
    if (concurrent_bin_disable) v |= CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE;
    return emit_pkt7_1(w, CP_THREAD_CONTROL, v);
}

EmitStatus seq_bv_done_event(IbWriter &w) {
    const fd_reg_pair ev = CP_EVENT_WRITE7_0(.event = DUMMY_EVENT, .inc_bv_count = true);
    EmitStatus st = emit_pkt7_1(w, CP_EVENT_WRITE7, static_cast<uint32_t>(ev.value));
    if (st != EmitStatus::Ok) return st;
    return emit_pkt7_1(w, CP_SET_MARKER, A8XX_CP_SET_MARKER_0_MODE(RM7_BIN_VISIBILITY_END));
}

EmitStatus seq_bv_br_count_op(IbWriter &w, A825PipeCountOp op) {
    return emit_pkt7_1(w, CP_BV_BR_COUNT_OPS,
                       CP_BV_BR_COUNT_OPS_0_OP(static_cast<enum pipe_count_op>(op)));
}

EmitStatus seq_vsc_emit_pseudo(IbWriter &w, const A825VscHandoffAddrs &a) {
    const uint32_t body[9] = {
        A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_PIPE_DATA_DRAW_BASE),
        static_cast<uint32_t>(a.draw_base),
        static_cast<uint32_t>(a.draw_base >> 32),
        A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_SIZE_BASE),
        static_cast<uint32_t>(a.size_base),
        static_cast<uint32_t>(a.size_base >> 32),
        A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_PIPE_DATA_PRIM_BASE),
        static_cast<uint32_t>(a.prim_base),
        static_cast<uint32_t>(a.prim_base >> 32),
    };
    return w.pkt7(CP_SET_PSEUDO_REG, body, 9u);
}

EmitStatus seq_vsc_state_restore(IbWriter &w, uint32_t count, uint32_t offset,
                                 uint64_t state_addr) {
    const uint32_t body[4] = {count, offset, static_cast<uint32_t>(state_addr),
                              static_cast<uint32_t>(state_addr >> 32)};
    return w.pkt7(CP_MEM_TO_SCRATCH_MEM, body, 4u);
}

} // namespace

EmitStatus emit_a825_vsc_mark_all_visible(IbWriter &writer, uint32_t pipe_count) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_pipe_count(pipe_count)) return EmitStatus::InvalidArgument;
    // tu_cs_emit_pkt4(cs, REG_A6XX_VSC_CHANNEL_VISIBILITY(0), pipe_count) + pipe_count x ~0.
    EmitStatus st = writer.ensure_budget(1u + pipe_count);
    if (st != EmitStatus::Ok) return st;
    uint32_t vals[NM_A825_NUM_VSC_PIPES];
    for (uint32_t i = 0; i < pipe_count; ++i) vals[i] = ~0u;
    return writer.pkt4(REG_A6XX_VSC_CHANNEL_VISIBILITY(0), vals, pipe_count);
}

EmitStatus emit_a825_vsc_state_save(IbWriter &writer, uint64_t state_addr) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_va(state_addr)) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(kA825VscStateSaveDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_vsc_state_save(writer, state_addr);
}

EmitStatus emit_a825_vsc_sync(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825VscSyncDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_vsc_sync(writer);
}

EmitStatus emit_a825_thread_control(IbWriter &writer, A825Thread thread,
                                    bool concurrent_bin_disable) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t t = static_cast<uint32_t>(thread);
    if (t < static_cast<uint32_t>(A825Thread::Br) || t > static_cast<uint32_t>(A825Thread::Both)) {
        return EmitStatus::InvalidArgument;
    }
    EmitStatus st = writer.ensure_budget(kA825ThreadControlDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_thread_control(writer, thread, concurrent_bin_disable);
}

EmitStatus emit_a825_bv_done_event(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825BvDoneEventDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_bv_done_event(writer);
}

EmitStatus emit_a825_bv_br_count_op(IbWriter &writer, A825PipeCountOp op) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t o = static_cast<uint32_t>(op);
    if (o < static_cast<uint32_t>(A825PipeCountOp::ClearBvBr) ||
        o > static_cast<uint32_t>(A825PipeCountOp::BvWaitForBr)) {
        return EmitStatus::InvalidArgument;
    }
    EmitStatus st = writer.ensure_budget(kA825BvBrCountOpDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_bv_br_count_op(writer, op);
}

EmitStatus emit_a825_vsc_emit_pseudo(IbWriter &writer, const A825VscHandoffAddrs &addrs) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_addrs(addrs)) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(kA825VscPseudoDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_vsc_emit_pseudo(writer, addrs);
}

EmitStatus emit_a825_vsc_state_restore(IbWriter &writer, uint32_t count, uint32_t offset,
                                       uint64_t state_addr) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_pipe_count(count)) return EmitStatus::InvalidArgument;
    if (offset > 0x3Fu) return EmitStatus::InvalidArgument; // 6-bit field in CP_MEM_TO_SCRATCH_MEM
    if (!valid_va(state_addr)) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(kA825VscStateRestoreDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_vsc_state_restore(writer, count, offset, state_addr);
}

EmitStatus emit_a825_skip_ib2(IbWriter &writer, bool local, bool enable) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825SkipIb2Dwords);
    if (st != EmitStatus::Ok) return st;
    return emit_pkt7_1(writer, local ? CP_SKIP_IB2_ENABLE_LOCAL : CP_SKIP_IB2_ENABLE_GLOBAL,
                       enable ? 1u : 0u);
}

// tu_cmd_buffer.cc:3611-3668 composed handoff.
EmitStatus emit_a825_vsc_state_handoff(IbWriter &writer, bool hw_binning,
                                       const A825VscHandoffAddrs &addrs, uint32_t pipe_count) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_addrs(addrs)) return EmitStatus::InvalidArgument;
    if (!valid_pipe_count(pipe_count)) return EmitStatus::InvalidArgument;

    const uint32_t dwords = hw_binning ? kA825VscHandoffHwDwords : kA825VscHandoffNoHwDwords;
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    st = seq_vsc_state_save(writer, addrs.state_addr);
    if (st != EmitStatus::Ok) return st;
    st = seq_vsc_sync(writer);
    if (st != EmitStatus::Ok) return st;
    if (hw_binning) {
        st = seq_thread_control(writer, A825Thread::Bv, false);
        if (st != EmitStatus::Ok) return st;
        // tu_lrz_after_bv() skipped (no LRZ image view in this port).
        st = seq_bv_done_event(writer);
        if (st != EmitStatus::Ok) return st;
    }
    st = seq_thread_control(writer, A825Thread::Br, false);
    if (st != EmitStatus::Ok) return st;
    if (hw_binning) {
        st = seq_bv_br_count_op(writer, A825PipeCountOp::BrWaitForBv);
        if (st != EmitStatus::Ok) return st;
        st = seq_vsc_emit_pseudo(writer, addrs);
        if (st != EmitStatus::Ok) return st;
    }
    return seq_vsc_state_restore(writer, pipe_count, 0u, addrs.state_addr);
}

} // namespace nm::pm4::a825
