// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 patchpoint / control-point log: emit a placeholder now, write the real dword later, and let
// the decision be taken at submission time.
//
// This is the mechanism Mesa uses for concurrent binning (CB): whether a command buffer may run BV
// concurrently is only known when the queue is about to submit, so Turnip emits "concurrent binning
// disabled" placeholders while recording where they are, then patches them in `tu_queue_submit()`.
// Two shapes exist upstream:
//
//   value-word patch   tu_cmd_buffer.cc:458-483  tu7_set_thread_br_patchpoint
//   header patch       tu_cs.h:464-490           tu_cs_patchable_start / tu_cs_patchable_end
//
// Transcribed from Mesa 85fda3b36405 Turnip:
//   tu_cmd_buffer.cc:458-483   tu7_set_thread_br_patchpoint: pkt7(CP_THREAD_CONTROL,1) then
//                              payload THREAD(BR)|CONCURRENT_BIN_DISABLE; records the payload word
//                              with patch = THREAD(BR), original = THREAD(BR)|DISABLE
//   tu_cmd_buffer.h:645-658    struct tu_cb_control_point {type, patchpoint, patch_value,
//                              original_value}
//   tu_cmd_buffer.cc:434-456   tu_add_cb_barrier_info: pop trailing PATCHPOINTs after the last
//                              CB_ENABLED, then append a BARRIER
//   tu_queue.cc:305-333        resolution: iterate control points in REVERSE; CB_ENABLED sets
//                              enable_cb, BARRIER clears it, a PATCHPOINT is written with
//                              patch_value when enable_cb, else with original_value unless the
//                              command buffer is ONE_TIME_SUBMIT (then it is left untouched)
//   tu_cs.h:464-478            tu_cs_patchable_start: reserve, write CP_NOP(0) as the placeholder
//                              header, enable_patch = pkt7_hdr(CP_NOP,0)
//   tu_cs.h:480-490            tu_cs_patchable_end: dwords = cur - header - 1,
//                              disable_patch = pkt7_hdr(CP_NOP,dwords); if !enabled_by_default the
//                              placeholder header is overwritten with disable_patch
//
// Local extension (NOT Mesa): `add_va_patchpoint` records a 64-bit address as one control point
// (two consecutive dwords). Mesa only ever patches a single u32; we need this to backfill a BO
// address into CP_WAIT_REG_MEM / CP_WAIT_TIMESTAMP forms whose operand is a 64-bit VA.
//
// Honest boundary: the log models the *decision* logic, not the queue. Nothing here has been run
// on hardware, and `resolve()` does not re-run `ib_validate` for you - callers must.
#ifndef NATIVE_METAL_PM4_A825_IB_PATCHPOINT_A825_HPP
#define NATIVE_METAL_PM4_A825_IB_PATCHPOINT_A825_HPP

#include <cstdint>
#include <vector>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// enum tu_cb_control_type (tu_cmd_buffer.h:645-649)
enum class A825ControlPointType : uint8_t {
    Patchpoint = 0,
    Barrier = 1,
    CbEnabled = 2,
};

enum class A825PatchShape : uint8_t {
    ValueWord = 0,   // one payload dword (tu7_set_thread_br_patchpoint)
    PacketHeader = 1, // a CP_NOP header (tu_cs_patchable_*)
    Va64 = 2,        // two consecutive dwords (local extension)
};

struct A825ControlPoint {
    A825ControlPointType type = A825ControlPointType::Patchpoint;
    A825PatchShape shape = A825PatchShape::ValueWord;
    uint32_t dword_index = 0;
    uint32_t patch_value = 0;
    uint32_t original_value = 0;
    uint64_t patch_va = 0;
    uint64_t original_va = 0;
};

// What one resolve() call did, so a caller can assert on it instead of trusting a bool.
struct A825ResolveReport {
    uint32_t patched = 0;      // written with patch_value / patch_va
    uint32_t restored = 0;     // written with original_value / original_va
    uint32_t left_untouched = 0; // one-time submit without CB: placeholder stays
    uint32_t skipped = 0;        // barriers / CB_ENABLED markers
    // Value of `enable_cb` once the reverse walk reached the *beginning* of this command buffer,
    // i.e. the state a submit-order predecessor inherits (tu_queue.cc:307-331 carries it across
    // cmdbufs; this field is how the queue layer gets it back).
    bool entry_enable_cb = false;
};

class A825ControlPointLog {
public:
    // dword_index must point at an already-emitted word; it is only checked when the write happens,
    // because a patchpoint may legitimately be recorded before later emissions finish.
    EmitStatus add_value_patchpoint(uint32_t dword_index, uint32_t patch_value,
                                    uint32_t original_value);
    EmitStatus add_header_patchpoint(uint32_t dword_index, uint32_t patch_value,
                                     uint32_t original_value);
    EmitStatus add_va_patchpoint(uint32_t dword_index, uint64_t patch_va, uint64_t original_va);
    EmitStatus add_cb_enabled();
    EmitStatus add_barrier();
    // tu_add_cb_barrier_info (tu_cmd_buffer.cc:434-456).
    void add_cb_barrier_info();

    uint32_t size() const { return static_cast<uint32_t>(points_.size()); }
    const A825ControlPoint *at(uint32_t index) const {
        return index < points_.size() ? &points_[index] : nullptr;
    }
    uint32_t patchpoint_count() const;

    // tu_queue.cc:305-333, reverse iteration. `one_time_submit` mirrors
    // VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT.
    EmitStatus resolve(IbWriter &writer, bool enable_cb, bool one_time_submit,
                       A825ResolveReport *report = nullptr);

    void clear() { points_.clear(); }

private:
    std::vector<A825ControlPoint> points_;
};

// One command buffer in submit order (tu_queue.cc:305-333): the writer to patch, its control points,
// and the two usage flags that change the decision.
struct A825QueueResolveItem {
    IbWriter *writer = nullptr;
    A825ControlPointLog *log = nullptr;
    bool one_time_submit = false;
    bool simultaneous_use = false;
};

struct A825QueueResolveReport {
    uint32_t cmdbufs = 0;        // items visited
    uint32_t simultaneous_skipped = 0; // items whose control points were not touched
    uint32_t patched = 0;
    uint32_t restored = 0;
    uint32_t left_untouched = 0;
};

// tu_queue.cc:305-333, across command buffers. Iterates `items` in REVERSE (last submitted first),
// carries `enable_cb` from one command buffer into the previous one, and drops every command buffer
// submitted with SIMULTANEOUS_USE (Mesa treats it as a hard CB barrier rather than patching it).
EmitStatus resolve_queue(A825QueueResolveItem *items, uint32_t count, bool enable_cb,
                         A825QueueResolveReport *report = nullptr);

// tu7_set_thread_br_patchpoint (tu_cmd_buffer.cc:458-483): 2 dwords.
// `log == nullptr` behaves like force_disable_cb (nothing to patch later).
struct A825ThreadBrPatchpointPlan {
    bool force_disable_cb = false;
};

constexpr uint32_t A825_THREAD_BR_PATCHPOINT_DWORDS = 2u;
EmitStatus emit_a825_thread_br_patchpoint(IbWriter &writer, A825ControlPointLog *log,
                                          const A825ThreadBrPatchpointPlan &plan);

// tu_cs_patchable_start / tu_cs_patchable_end (tu_cs.h:464-490). The region is "on" by default:
// the header stays CP_NOP(0) and the body executes. Recording a control point lets a later
// resolve() either keep it on (patch_value) or turn it into CP_NOP(dwords) (original_value).
struct A825PatchableRegion {
    uint32_t header_index = 0;
    uint32_t reserved_dwords = 0;
};

EmitStatus emit_a825_patchable_start(IbWriter &writer, uint32_t reserved_dwords,
                                     A825PatchableRegion &region);
EmitStatus emit_a825_patchable_end(IbWriter &writer, A825ControlPointLog *log,
                                   const A825PatchableRegion &region, bool enabled_by_default);

} // namespace nm::pm4::a825

#endif // NATIVE_METAL_PM4_A825_IB_PATCHPOINT_A825_HPP
