// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 synchronization packets: on-chip timestamps, timestamp arithmetic, and the two wait forms the
// concurrent-binning handshake is built from.
//
// Transcribed from Mesa 85fda3b36405 Turnip (all of these live in tu_cs.h unless noted):
//   tu_cs.h:560-569   tu7_write_onchip_timestamp   CP_EVENT_WRITE7(2)
//                       [WRITE_DST(EV_DST_ONCHIP) | WRITE_SRC(EV_WRITE_TIMESTAMP_SUM) |
//                        EVENT(DUMMY_EVENT) | WRITE_ENABLED, onchip_addr]
//   tu_cs.h:571-579   tu7_wait_onchip_timestamp    CP_WAIT_TIMESTAMP(3)
//                       [WAIT_DST(TS_WAIT_ONCHIP) | WAIT_VALUE_SRC(TS_WAIT_GE_TIMESTAMP_SUM),
//                        onchip_addr.lo, onchip_addr.hi]
//   tu_cs.h:581-595   tu7_wait_onchip_val          CP_WAIT_REG_MEM(6)
//                       [FUNCTION(WRITE_EQ) | POLL(POLL_ON_CHIP), addr.lo, addr.hi,
//                        REF(val), MASK(~0), DELAY_LOOP_CYCLES(0)]
//   tu_lrz.cc:941-943 tu7_modify_timestamp_local   CP_MODIFY_TIMESTAMP(1)
//                       [ADD(1) | OP(MODIFY_TIMESTAMP_ADD_LOCAL)]
//   tu_cmd_buffer.cc:113-118 / tu_cs_breadcrumbs.cc:210-217 / tu_event.cc:169-175
//                     the POLL_MEMORY twin of CP_WAIT_REG_MEM: identical packet, address is a real
//                     64-bit buffer VA and POLL is POLL_MEMORY instead of POLL_ON_CHIP
//   tu_common.h:167-175 enum tu_onchip_addr -> A825OnchipAddr
//
// Why this is here: the concurrent-binning handshake is built entirely out of these four packets
// (see tu_lrz.cc:935-962 and tu_cmd_buffer.cc:515-560), and the POLL_MEMORY form is the one whose
// 64-bit operand has to be backfilled at submit time -- that is the real consumer of
// `A825ControlPointLog::add_va_patchpoint()` from T2.9b.
//
// Honest boundary: none of this has been executed on hardware, and the two "wait" packets are the
// CP's blocking primitives -- a wrong bit here hangs or corrupts a bin instead of producing a
// readable fault. Treat any deviation from these four shapes as a bug, not as a tuning knob.
#ifndef NATIVE_METAL_PM4_A825_SYNC_EMIT_A825_HPP
#define NATIVE_METAL_PM4_A825_SYNC_EMIT_A825_HPP

#include <cstdint>

#include "pm4_a825/ib_patchpoint_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// tu_common.h:167-175 enum tu_onchip_addr (values are part of the PM4 ABI, not a local choice).
enum class A825OnchipAddr : uint32_t {
    BrTimestamp = 0,
    BvTimestamp = 1,
    BvDetermination = 2,
    BvDisabled = 3,
    Barrier = 4,
    ReslistOverflow = 5, // == A825_ONCHIP_CB_RESLIST_OVERFLOW (resource_list_emit_a825.hpp)
};
constexpr uint32_t A825_ONCHIP_ADDR_COUNT = 6u;

// enum poll_memory_type: POLL_MEMORY = 1, POLL_ON_CHIP = 3.
enum class A825WaitPoll : uint8_t {
    Memory = 0, // POLL_MEMORY
    OnChip = 1, // POLL_ON_CHIP
};

// One CP_WAIT_REG_MEM(6). `onchip_addr` is used for OnChip, `mem_iova` for Memory -- exactly one of
// the two, which is why the plan carries both fields but each shape only reads one.
struct A825WaitRegMemPlan {
    A825WaitPoll poll = A825WaitPoll::OnChip;
    A825OnchipAddr onchip_addr = A825OnchipAddr::Barrier;
    uint64_t mem_iova = 0;
    uint32_t ref = 0;
    uint32_t mask = 0xFFFFFFFFu;
    uint32_t delay_loop_cycles = 0;
};

constexpr uint32_t A825_WAIT_REG_MEM_DWORDS = 7u;    // hdr + 6 payload
constexpr uint32_t A825_WAIT_TIMESTAMP_DWORDS = 4u;  // hdr + 3 payload
constexpr uint32_t A825_WRITE_ONCHIP_TS_DWORDS = 3u; // hdr + 2 payload
constexpr uint32_t A825_MODIFY_TIMESTAMP_DWORDS = 2u; // hdr + 1 payload

// Where the 64-bit operand of the emitted packet landed (absolute dword index), so a caller can
// register its own patchpoint without re-deriving the packet layout.
struct A825OperandDword {
    uint32_t dword_index = 0;
};

EmitStatus emit_a825_wait_reg_mem(IbWriter &writer, const A825WaitRegMemPlan &plan,
                                  A825OperandDword *operand = nullptr);

// tu7_wait_onchip_val: CP_WAIT_REG_MEM with POLL_ON_CHIP, REF = val. 7 dwords.
EmitStatus emit_a825_wait_onchip_val(IbWriter &writer, A825OnchipAddr addr, uint32_t val,
                                    uint32_t delay_loop_cycles = 0);

// Same packet, but the memory operand is emitted as `placeholder_iova` and a Va64 control point is
// registered so `A825ControlPointLog::resolve()` can put `plan.mem_iova` in at submit time. This is
// the POLL_MEMORY shape with deferred relocation; `plan.mem_iova` is the final address, and it is
// validated exactly like the eager form.
EmitStatus emit_a825_wait_reg_mem_reloc(IbWriter &writer, A825ControlPointLog &log,
                                        const A825WaitRegMemPlan &plan, uint64_t placeholder_iova);

// tu7_wait_onchip_timestamp: CP_WAIT_TIMESTAMP(3). 4 dwords.
EmitStatus emit_a825_wait_onchip_timestamp(IbWriter &writer, A825OnchipAddr addr);

// tu7_write_onchip_timestamp: CP_EVENT_WRITE7(2) writing the timestamp sum to an on-chip slot.
EmitStatus emit_a825_write_onchip_timestamp(IbWriter &writer, A825OnchipAddr addr);

// tu7_modify_timestamp (MODIFY_TIMESTAMP_ADD_LOCAL). Mesa only ever emits ADD(1); `add` is exposed
// so the value is visible in the call rather than buried, but anything but 1 is rejected: the
// off-by-N semantics of the field are not documented anywhere we can verify.
EmitStatus emit_a825_modify_timestamp(IbWriter &writer, uint32_t add);

} // namespace nm::pm4::a825

#endif // NATIVE_METAL_PM4_A825_SYNC_EMIT_A825_HPP
