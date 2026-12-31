// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 synchronization packets. See sync_emit_a825.hpp for the Mesa line map and the honest boundary.
#include "pm4_a825/sync_emit_a825.hpp"

#include "pm4_a825/pm4_a825_hw.h"

namespace nm::pm4::a825 {

namespace {

bool valid_va(uint64_t va) {
    return va != 0u && (va & 3u) == 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;
}

bool valid_onchip(A825OnchipAddr addr) {
    return static_cast<uint32_t>(addr) < A825_ONCHIP_ADDR_COUNT;
}

uint32_t poll_field(A825WaitPoll poll) {
    switch (poll) {
    case A825WaitPoll::OnChip:
        return CP_WAIT_REG_MEM_0_POLL(POLL_ON_CHIP);
    case A825WaitPoll::Memory:
        return CP_WAIT_REG_MEM_0_POLL(POLL_MEMORY);
    }
    return 0xFFFFFFFFu; // unreachable for a valid enum; callers validate first
}

} // namespace

EmitStatus emit_a825_wait_reg_mem(IbWriter &writer, const A825WaitRegMemPlan &plan,
                                  A825OperandDword *operand) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;

    uint64_t addr = 0;
    switch (plan.poll) {
    case A825WaitPoll::OnChip:
        if (!valid_onchip(plan.onchip_addr)) return EmitStatus::InvalidArgument;
        addr = static_cast<uint32_t>(plan.onchip_addr);
        break;
    case A825WaitPoll::Memory:
        // The CP polls one dword of memory; a null or unaligned operand would either never match or
        // poll the wrong word, so it is refused rather than emitted.
        if (!valid_va(plan.mem_iova)) return EmitStatus::InvalidArgument;
        addr = plan.mem_iova;
        break;
    default:
        return EmitStatus::InvalidArgument;
    }

    const uint32_t body[6] = {
        CP_WAIT_REG_MEM_0_FUNCTION(WRITE_EQ) | poll_field(plan.poll),
        static_cast<uint32_t>(addr),
        static_cast<uint32_t>(addr >> 32),
        CP_WAIT_REG_MEM_3_REF(plan.ref),
        CP_WAIT_REG_MEM_4_MASK(plan.mask),
        CP_WAIT_REG_MEM_5_DELAY_LOOP_CYCLES(plan.delay_loop_cycles),
    };
    const uint32_t at = writer.dword_index();
    const EmitStatus st = writer.pkt7(CP_WAIT_REG_MEM, body, 6u);
    if (st != EmitStatus::Ok) return st;
    // Layout: [hdr, cond, lo, hi, ref, mask, delay] -- payload word 0 is the condition word, so the
    // 64-bit operand starts at payload word 1 == dword index at + 2.
    if (operand != nullptr) operand->dword_index = at + 2u;
    return EmitStatus::Ok;
}

EmitStatus emit_a825_wait_onchip_val(IbWriter &writer, A825OnchipAddr addr, uint32_t val,
                                    uint32_t delay_loop_cycles) {
    A825WaitRegMemPlan plan;
    plan.poll = A825WaitPoll::OnChip;
    plan.onchip_addr = addr;
    plan.ref = val;
    plan.mask = 0xFFFFFFFFu;
    plan.delay_loop_cycles = delay_loop_cycles;
    return emit_a825_wait_reg_mem(writer, plan, nullptr);
}

EmitStatus emit_a825_wait_reg_mem_reloc(IbWriter &writer, A825ControlPointLog &log,
                                        const A825WaitRegMemPlan &plan,
                                        uint64_t placeholder_iova) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (plan.poll != A825WaitPoll::Memory) return EmitStatus::InvalidArgument;
    // The placeholder is written into the IB, so it has to satisfy the same constraints the final
    // value does. That is enforced by the substituted plan below (emit_a825_wait_reg_mem validates
    // plan.mem_iova, which is the placeholder at that point) -- an extra check here would be
    // unreachable-by-mutation duplication.
    if (!valid_va(plan.mem_iova)) return EmitStatus::InvalidArgument;

    A825WaitRegMemPlan emitted = plan;
    emitted.mem_iova = placeholder_iova;
    A825OperandDword operand;
    const EmitStatus st = emit_a825_wait_reg_mem(writer, emitted, &operand);
    if (st != EmitStatus::Ok) return st;
    return log.add_va_patchpoint(operand.dword_index, plan.mem_iova, placeholder_iova);
}

EmitStatus emit_a825_wait_onchip_timestamp(IbWriter &writer, A825OnchipAddr addr) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_onchip(addr)) return EmitStatus::InvalidArgument;
    const uint32_t a = static_cast<uint32_t>(addr);
    const uint32_t body[3] = {
        CP_WAIT_TIMESTAMP_0_WAIT_DST(TS_WAIT_ONCHIP) |
            CP_WAIT_TIMESTAMP_0_WAIT_VALUE_SRC(TS_WAIT_GE_TIMESTAMP_SUM),
        a,    // on-chip slot: the 64-bit operand is emitted as qw even though the slot fits in 32 bits
        0u,   // (tu_cs_emit_qw), so the high limb is always zero here
    };
    return writer.pkt7(CP_WAIT_TIMESTAMP, body, 3u);
}

EmitStatus emit_a825_write_onchip_timestamp(IbWriter &writer, A825OnchipAddr addr) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_onchip(addr)) return EmitStatus::InvalidArgument;
    const uint32_t body[2] = {
        CP_EVENT_WRITE7_0_WRITE_DST(EV_DST_ONCHIP) |
            CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_TIMESTAMP_SUM) |
            CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) | CP_EVENT_WRITE7_0_WRITE_ENABLED,
        static_cast<uint32_t>(addr), // a plain dword here, unlike the wait form's qw
    };
    return writer.pkt7(CP_EVENT_WRITE7, body, 2u);
}

EmitStatus emit_a825_modify_timestamp(IbWriter &writer, uint32_t add) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    // Mesa only ever emits ADD(1); the field is 8 bits wide but nothing documents what N != 1 means.
    if (add != 1u) return EmitStatus::InvalidArgument;
    const uint32_t body[1] = {
        CP_MODIFY_TIMESTAMP_0_ADD(add) | CP_MODIFY_TIMESTAMP_0_OP(MODIFY_TIMESTAMP_ADD_LOCAL),
    };
    return writer.pkt7(CP_MODIFY_TIMESTAMP, body, 1u);
}

} // namespace nm::pm4::a825
