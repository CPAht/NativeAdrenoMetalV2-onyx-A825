// SPDX-License-Identifier: BSD-2-Clause-Patent
// Patchpoint / control-point log. See ib_patchpoint_a825.hpp for the Mesa line references.
#include "pm4_a825/ib_patchpoint_a825.hpp"

#include "freedreno_pm4.h"
#include "pm4_a825/vsc_state_emit_a825.hpp"

namespace nm::pm4::a825 {

namespace {

uint32_t thread_value(A825Thread thread, bool concurrent_bin_disable) {
    uint32_t v = CP_THREAD_CONTROL_0_THREAD(static_cast<enum cp_thread>(thread));
    if (concurrent_bin_disable) v |= CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE;
    return v;
}

} // namespace

EmitStatus A825ControlPointLog::add_value_patchpoint(uint32_t dword_index, uint32_t patch_value,
                                                    uint32_t original_value) {
    A825ControlPoint p;
    p.type = A825ControlPointType::Patchpoint;
    p.shape = A825PatchShape::ValueWord;
    p.dword_index = dword_index;
    p.patch_value = patch_value;
    p.original_value = original_value;
    points_.push_back(p);
    return EmitStatus::Ok;
}

EmitStatus A825ControlPointLog::add_header_patchpoint(uint32_t dword_index, uint32_t patch_value,
                                                     uint32_t original_value) {
    A825ControlPoint p;
    p.type = A825ControlPointType::Patchpoint;
    p.shape = A825PatchShape::PacketHeader;
    p.dword_index = dword_index;
    p.patch_value = patch_value;
    p.original_value = original_value;
    points_.push_back(p);
    return EmitStatus::Ok;
}

EmitStatus A825ControlPointLog::add_va_patchpoint(uint32_t dword_index, uint64_t patch_va,
                                                 uint64_t original_va) {
    A825ControlPoint p;
    p.type = A825ControlPointType::Patchpoint;
    p.shape = A825PatchShape::Va64;
    p.dword_index = dword_index;
    p.patch_va = patch_va;
    p.original_va = original_va;
    points_.push_back(p);
    return EmitStatus::Ok;
}

EmitStatus A825ControlPointLog::add_cb_enabled() {
    A825ControlPoint p;
    p.type = A825ControlPointType::CbEnabled;
    points_.push_back(p);
    return EmitStatus::Ok;
}

EmitStatus A825ControlPointLog::add_barrier() {
    A825ControlPoint p;
    p.type = A825ControlPointType::Barrier;
    points_.push_back(p);
    return EmitStatus::Ok;
}

void A825ControlPointLog::add_cb_barrier_info() {
    // tu_cmd_buffer.cc:436-445: everything after the last CB_ENABLED can no longer be patched,
    // because a future concurrent bin cannot start before this barrier.
    while (!points_.empty() && points_.back().type != A825ControlPointType::CbEnabled) {
        points_.pop_back();
    }
    A825ControlPoint p;
    p.type = A825ControlPointType::Barrier;
    points_.push_back(p);
}

uint32_t A825ControlPointLog::patchpoint_count() const {
    uint32_t n = 0;
    for (const A825ControlPoint &p : points_) {
        if (p.type == A825ControlPointType::Patchpoint) ++n;
    }
    return n;
}

EmitStatus A825ControlPointLog::resolve(IbWriter &writer, bool enable_cb, bool one_time_submit,
                                        A825ResolveReport *report) {
    A825ResolveReport local;
    // tu_queue.cc:312-331 iterates the control points in reverse; only the *pending* state matters
    // for what gets written, but walking backwards is what makes CB_ENABLED/Barrier ordering work.
    for (std::size_t i = points_.size(); i-- > 0;) {
        const A825ControlPoint &p = points_[i];
        switch (p.type) {
        case A825ControlPointType::CbEnabled:
            // Walking backwards, a CB_ENABLED marker raises the flag for every patchpoint that sits
            // *earlier* in the command buffer.
            enable_cb = true;
            local.skipped += 1u;
            break;
        case A825ControlPointType::Barrier:
            enable_cb = false;
            local.skipped += 1u;
            break;
        case A825ControlPointType::Patchpoint: {
            if (!enable_cb && one_time_submit) {
                // Mesa leaves the placeholder in place for a one-time submit without CB.
                local.left_untouched += 1u;
                break;
            }
            const bool use_patch = enable_cb;
            if (p.shape == A825PatchShape::Va64) {
                const uint64_t v = use_patch ? p.patch_va : p.original_va;
                const EmitStatus lo = writer.patch_u32(p.dword_index, static_cast<uint32_t>(v));
                if (lo != EmitStatus::Ok) return lo;
                const EmitStatus hi =
                    writer.patch_u32(p.dword_index + 1u, static_cast<uint32_t>(v >> 32));
                if (hi != EmitStatus::Ok) return hi;
            } else {
                const uint32_t v = use_patch ? p.patch_value : p.original_value;
                const EmitStatus st = writer.patch_u32(p.dword_index, v);
                if (st != EmitStatus::Ok) return st;
            }
            if (use_patch) {
                local.patched += 1u;
            } else {
                local.restored += 1u;
            }
            break;
        }
        }
    }
    local.entry_enable_cb = enable_cb;
    if (report != nullptr) *report = local;
    return EmitStatus::Ok;
}

EmitStatus resolve_queue(A825QueueResolveItem *items, uint32_t count, bool enable_cb,
                        A825QueueResolveReport *report) {
    A825QueueResolveReport local;
    if (count != 0u && items == nullptr) return EmitStatus::InvalidArgument;

    // tu_queue.cc:309-331: walk the submission backwards.
    for (uint32_t i = count; i-- > 0;) {
        A825QueueResolveItem &item = items[i];
        local.cmdbufs += 1u;
        // tu_queue.cc:313-317: a simultaneous-use command buffer is treated as a CB barrier and its
        // control points are left exactly as emitted.
        if (item.simultaneous_use) {
            enable_cb = false;
            local.simultaneous_skipped += 1u;
            continue;
        }
        if (item.writer == nullptr || item.log == nullptr) return EmitStatus::InvalidArgument;
        A825ResolveReport sub;
        const EmitStatus st = item.log->resolve(*item.writer, enable_cb, item.one_time_submit, &sub);
        if (st != EmitStatus::Ok) return st;
        local.patched += sub.patched;
        local.restored += sub.restored;
        local.left_untouched += sub.left_untouched;
        enable_cb = sub.entry_enable_cb;
    }
    if (report != nullptr) *report = local;
    return EmitStatus::Ok;
}

EmitStatus emit_a825_thread_br_patchpoint(IbWriter &writer, A825ControlPointLog *log,
                                          const A825ThreadBrPatchpointPlan &plan) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const bool record = (log != nullptr) && !plan.force_disable_cb;

    const uint32_t before = writer.dword_index();
    // tu_cmd_buffer.cc:461-462 / 480-482: header + payload are both written before the control
    // point is recorded, and the payload always starts with CB disabled.
    // The 2-dword shape is guaranteed by the callee (CP_THREAD_CONTROL always declares count 1) and
    // is pinned by the golden compare; a runtime assert on it could never fire, so there is none.
    const EmitStatus st = emit_a825_thread_control(writer, A825Thread::Br, true);
    if (st != EmitStatus::Ok) return st;
    if (!record) return EmitStatus::Ok;
    // tu_cmd_buffer.cc:468-476: patchpoint = the payload word; patch clears CONCURRENT_BIN_DISABLE.
    return log->add_value_patchpoint(before + 1u, thread_value(A825Thread::Br, false),
                                     thread_value(A825Thread::Br, true));
}

EmitStatus emit_a825_patchable_start(IbWriter &writer, uint32_t reserved_dwords,
                                     A825PatchableRegion &region) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (reserved_dwords == 0u) return EmitStatus::InvalidArgument;
    // tu_cs.h:468-470: reserve, then write CP_NOP(0) as the placeholder header.
    const EmitStatus budget = writer.ensure_budget(1u + reserved_dwords);
    if (budget != EmitStatus::Ok) return budget;
    region.header_index = writer.dword_index();
    region.reserved_dwords = reserved_dwords;
    return writer.pkt7_raw(static_cast<uint8_t>(CP_NOP), nullptr, 0u);
}

EmitStatus emit_a825_patchable_end(IbWriter &writer, A825ControlPointLog *log,
                                   const A825PatchableRegion &region, bool enabled_by_default) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (region.header_index >= writer.dword_index()) return EmitStatus::InvalidArgument;

    // tu_cs.h:486-487: dwords = cur - header - 1; disable_patch = pkt7_hdr(CP_NOP, dwords).
    const uint32_t dwords = writer.dword_index() - region.header_index - 1u;
    if (dwords == 0u || dwords >= 0x7FFFu) return EmitStatus::InvalidArgument;
    if (dwords > region.reserved_dwords) return EmitStatus::OutOfCapacity;
    const uint32_t disable_patch = pm4_pkt7_hdr(static_cast<uint8_t>(CP_NOP),
                                                static_cast<uint16_t>(dwords));
    const uint32_t enable_patch = pm4_pkt7_hdr(static_cast<uint8_t>(CP_NOP), 0u);

    // tu_cs.h:488-489
    if (!enabled_by_default) {
        const EmitStatus st = writer.patch_u32(region.header_index, disable_patch);
        if (st != EmitStatus::Ok) return st;
    }
    if (log == nullptr) return EmitStatus::Ok;
    return log->add_header_patchpoint(region.header_index, enable_patch, disable_patch);
}

} // namespace nm::pm4::a825
