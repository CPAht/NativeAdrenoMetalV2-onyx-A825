// SPDX-License-Identifier: BSD-2-Clause-Patent
// Patchpoint / control-point log golden + resolve-matrix + negative/invariant/split tests.
//
// The golden bytes come from evidence/T2-patchpoint/patchpoint_oracle.cpp, which transcribes
// tu7_set_thread_br_patchpoint (tu_cmd_buffer.cc:458-483), tu_add_cb_barrier_info
// (tu_cmd_buffer.cc:434-456), tu_cs_patchable_* (tu_cs.h:464-490) and the resolve loop
// (tu_queue.cc:305-333) using Mesa's own headers for every header/field value.
#include <cstdio>
#include <cstring>
#include <vector>

#include "pm4_a825/ib_patchpoint_a825.hpp"
#include "pm4_a825/ib_validate_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/resource_list_emit_a825.hpp"
#include "pm4_a825/vsc_state_emit_a825.hpp"

using namespace nm::pm4::a825;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++g_checks;                                                                                \
        if (!(cond)) {                                                                             \
            ++g_failures;                                                                          \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                            \
        }                                                                                          \
    } while (0)

namespace {

IbLimits no_preamble() {
    IbLimits l;
    l.emit_preamble = false;
    return l;
}

void compare(const char *name, const std::vector<uint32_t> &got, const std::vector<uint32_t> &want) {
    if (got.size() != want.size()) {
        ++g_failures;
        std::printf("FAIL %s: size %zu != %zu\n", name, got.size(), want.size());
        return;
    }
    for (size_t i = 0; i < want.size(); ++i) {
        ++g_checks;
        if (got[i] != want[i]) {
            ++g_failures;
            std::printf("FAIL %s dword %zu: %08x != %08x\n", name, i, got[i], want[i]);
        }
    }
}

void expect_valid(const char *name, const std::vector<uint32_t> &words) {
    std::vector<IbPacket> packets(words.size() + 1u);
    const IbValidateResult r = ib_validate(words.data(), words.size(), packets.data(), packets.size());
    ++g_checks;
    if (r.status != IbValidateStatus::Ok) {
        ++g_failures;
        std::printf("FAIL %s: ib_validate %s at %zu\n", name, ib_validate_status_name(r.status),
                    r.bad_word);
    }
}

// ---------------------------------------------------------------- golden: thread BR patchpoint
void test_thread_br_golden() {
    const std::vector<uint32_t> placeholder = {0x70970001u, 0x08000001u};
    const std::vector<uint32_t> patched = {0x70970001u, 0x00000001u};

    IbWriter w(no_preamble());
    A825ControlPointLog log;
    CHECK(w.begin_segment() == EmitStatus::Ok);
    A825ThreadBrPatchpointPlan plan;
    CHECK(emit_a825_thread_br_patchpoint(w, &log, plan) == EmitStatus::Ok);
    CHECK(w.word_count() == A825_THREAD_BR_PATCHPOINT_DWORDS);
    compare("thread_br_placeholder", w.words(), placeholder);
    expect_valid("thread_br_placeholder", w.words());
    CHECK(log.size() == 1u);
    CHECK(log.patchpoint_count() == 1u);
    const A825ControlPoint *cp = log.at(0);
    CHECK(cp != nullptr);
    CHECK(cp != nullptr && cp->type == A825ControlPointType::Patchpoint);
    CHECK(cp != nullptr && cp->shape == A825PatchShape::ValueWord);
    CHECK(cp != nullptr && cp->dword_index == 1u);
    CHECK(cp != nullptr && cp->patch_value == 0x00000001u);
    CHECK(cp != nullptr && cp->original_value == 0x08000001u);

    // enable_cb: patch_value (CB allowed) -- CONCURRENT_BIN_DISABLE cleared.
    A825ResolveReport rep;
    CHECK(log.resolve(w, true, false, &rep) == EmitStatus::Ok);
    compare("thread_br_cb_enabled", w.words(), patched);
    CHECK(rep.patched == 1u && rep.restored == 0u && rep.left_untouched == 0u);
    expect_valid("thread_br_cb_enabled", w.words());

    // No CB, not one-time: original_value back in place.
    CHECK(log.resolve(w, false, false, &rep) == EmitStatus::Ok);
    compare("thread_br_cb_disabled", w.words(), placeholder);
    CHECK(rep.patched == 0u && rep.restored == 1u && rep.left_untouched == 0u);

    // No CB, one-time submit: Mesa leaves the placeholder exactly as emitted.
    CHECK(log.resolve(w, false, true, &rep) == EmitStatus::Ok);
    compare("thread_br_one_time", w.words(), placeholder);
    CHECK(rep.patched == 0u && rep.restored == 0u && rep.left_untouched == 1u);

    // Patching after the segment is closed must still work: relocation happens at submit time, long
    // after the command buffer stopped being written.
    CHECK(w.end_segment() == EmitStatus::Ok);
    CHECK(!w.segment_open());
    CHECK(log.resolve(w, true, false, &rep) == EmitStatus::Ok);
    compare("thread_br_after_end_segment", w.words(), patched);

    // Idempotent: applying twice is the same as applying once.
    CHECK(log.resolve(w, true, false, &rep) == EmitStatus::Ok);
    compare("thread_br_resolve_twice", w.words(), patched);
}

void test_thread_br_force_disable() {
    IbWriter w(no_preamble());
    A825ControlPointLog log;
    CHECK(w.begin_segment() == EmitStatus::Ok);
    A825ThreadBrPatchpointPlan plan;
    plan.force_disable_cb = true;
    CHECK(emit_a825_thread_br_patchpoint(w, &log, plan) == EmitStatus::Ok);
    // Same two dwords as the patchable form -- only the recorded control point differs.
    compare("thread_br_force", w.words(), std::vector<uint32_t>{0x70970001u, 0x08000001u});
    CHECK(log.size() == 0u);
    expect_valid("thread_br_force", w.words());

    // A null log is the other spelling of "never patch this".
    IbWriter w2(no_preamble());
    CHECK(w2.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w2, nullptr, A825ThreadBrPatchpointPlan{}) ==
          EmitStatus::Ok);
    compare("thread_br_null_log", w2.words(), std::vector<uint32_t>{0x70970001u, 0x08000001u});

    // No open segment: refuses and writes nothing.
    IbWriter w3(no_preamble());
    CHECK(emit_a825_thread_br_patchpoint(w3, &log, plan) == EmitStatus::NoOpenSegment);
    CHECK(w3.word_count() == 0u);
}

// ------------------------------------------------------------- golden: patchable NOP region
void test_patchable_region() {
    // Oracle case 3: start(64) + CP_THREAD_CONTROL(BOTH) + CP_WAIT_FOR_IDLE + end(false).
    const std::vector<uint32_t> disabled = {0x70108003u, 0x70970001u, 0x00000003u, 0x70268000u};
    const std::vector<uint32_t> enabled = {0x70108000u, 0x70970001u, 0x00000003u, 0x70268000u};

    {
        IbWriter w(no_preamble());
        A825ControlPointLog log;
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825PatchableRegion region;
        CHECK(emit_a825_patchable_start(w, 64u, region) == EmitStatus::Ok);
        CHECK(region.header_index == 0u);
        CHECK(emit_a825_thread_control(w, A825Thread::Both, false) == EmitStatus::Ok);
        CHECK(w.pkt7(CP_WAIT_FOR_IDLE, nullptr, 0u) == EmitStatus::Ok);
        CHECK(emit_a825_patchable_end(w, &log, region, false) == EmitStatus::Ok);
        compare("patchable_disabled", w.words(), disabled);
        expect_valid("patchable_disabled", w.words());
        CHECK(log.size() == 1u);
        const A825ControlPoint *cp = log.at(0);
        CHECK(cp != nullptr && cp->shape == A825PatchShape::PacketHeader);
        CHECK(cp != nullptr && cp->patch_value == 0x70108000u);   // CP_NOP(0)
        CHECK(cp != nullptr && cp->original_value == 0x70108003u); // CP_NOP(3) swallows the body

        // Enabling CB turns the region back into real commands.
        A825ResolveReport rep;
        CHECK(log.resolve(w, true, false, &rep) == EmitStatus::Ok);
        compare("patchable_enabled_by_cb", w.words(), enabled);
        CHECK(rep.patched == 1u);
        expect_valid("patchable_enabled_by_cb", w.words());
    }
    {
        // Oracle case 4: enabled_by_default leaves CP_NOP(0) in place from the start.
        IbWriter w(no_preamble());
        A825ControlPointLog log;
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825PatchableRegion region;
        CHECK(emit_a825_patchable_start(w, 64u, region) == EmitStatus::Ok);
        CHECK(emit_a825_thread_control(w, A825Thread::Both, false) == EmitStatus::Ok);
        CHECK(w.pkt7(CP_WAIT_FOR_IDLE, nullptr, 0u) == EmitStatus::Ok);
        CHECK(emit_a825_patchable_end(w, &log, region, true) == EmitStatus::Ok);
        compare("patchable_default_on", w.words(), enabled);
        CHECK(log.size() == 1u);
        const A825ControlPoint *cp = log.at(0);
        CHECK(cp != nullptr && cp->patch_value == 0x70108000u);
        CHECK(cp != nullptr && cp->original_value == 0x70108003u);
        // resolve(false, one_time=true) must leave the region on, untouched.
        A825ResolveReport rep;
        CHECK(log.resolve(w, false, true, &rep) == EmitStatus::Ok);
        compare("patchable_default_on_one_time", w.words(), enabled);
        CHECK(rep.left_untouched == 1u);
    }
}

// ------------------------------------------- CB_ENABLED / BARRIER ordering and pop semantics
void test_cb_barrier_info() {
    // Oracle case 5.
    IbWriter w(no_preamble());
    A825ControlPointLog log;
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(log.add_cb_enabled() == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(log.size() == 4u);
    CHECK(log.patchpoint_count() == 3u);

    log.add_cb_barrier_info(); // pops the two patchpoints after CB_ENABLED, then appends a BARRIER
    CHECK(log.size() == 3u);
    CHECK(log.patchpoint_count() == 1u);
    CHECK(log.at(2) != nullptr && log.at(2)->type == A825ControlPointType::Barrier);

    // Starting from "CB disabled", only the patchpoint before the barrier is patched.
    A825ResolveReport rep;
    CHECK(log.resolve(w, false, false, &rep) == EmitStatus::Ok);
    compare("cb_barrier_resolved", w.words(),
            std::vector<uint32_t>{0x70970001u, 0x00000001u, 0x70970001u, 0x08000001u, 0x70970001u,
                                  0x08000001u});
    CHECK(rep.patched == 1u && rep.restored == 0u && rep.left_untouched == 0u);
    expect_valid("cb_barrier_resolved", w.words());

    // An empty log still gains exactly one barrier.
    A825ControlPointLog empty;
    empty.add_cb_barrier_info();
    CHECK(empty.size() == 1u);
    CHECK(empty.at(0) != nullptr && empty.at(0)->type == A825ControlPointType::Barrier);
    CHECK(empty.patchpoint_count() == 0u);

    // tu_add_cb_barrier_info pops *everything* after the last CB_ENABLED, barriers included, so an
    // earlier BARRIER does not survive: only CB_ENABLED stops the pop.
    A825ControlPointLog twice;
    twice.add_barrier();
    twice.add_cb_barrier_info();
    CHECK(twice.size() == 1u);
    CHECK(twice.at(0) != nullptr && twice.at(0)->type == A825ControlPointType::Barrier);
}

// ------------------------------------- BARRIER before a later CB_ENABLED (oracle case 7)
void test_barrier_before_cb_enabled() {
    IbWriter w(no_preamble());
    A825ControlPointLog log;
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(log.add_barrier() == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(log.add_cb_enabled() == EmitStatus::Ok);

    // Reverse iteration reads CB_ENABLED first and so enables only the patchpoint that comes *after*
    // the barrier; the earlier one falls back to its original value. Without the BARRIER state
    // transition both would be patched.
    A825ResolveReport rep;
    CHECK(log.resolve(w, false, false, &rep) == EmitStatus::Ok);
    compare("barrier_before_cb", w.words(),
            std::vector<uint32_t>{0x70970001u, 0x08000001u, 0x70970001u, 0x00000001u});
    CHECK(rep.patched == 1u && rep.restored == 1u && rep.left_untouched == 0u);
    expect_valid("barrier_before_cb", w.words());
}

// ------------------------------- 64-bit VA backfill (local extension) vs direct emission
void test_va64_backfill() {
    const uint64_t placeholder = 0x0000000deadb0000ull;
    const uint64_t real_va = 0x00000002c0ffee00ull;

    // Direct path: the real address is known when the packet is emitted.
    IbWriter direct(no_preamble());
    CHECK(direct.begin_segment() == EmitStatus::Ok);
    A825LrzCbBeginPlan real_plan;
    real_plan.reuse_previous_state = true;
    real_plan.lrz_iova = real_va;
    real_plan.fc_iova = 0x0000000300004000ull;
    CHECK(emit_a825_lrz_cb_begin(direct, real_plan) == EmitStatus::Ok);

    // Patch path: emit with a placeholder, then backfill the 64-bit operand.
    IbWriter patched(no_preamble());
    A825ControlPointLog log;
    CHECK(patched.begin_segment() == EmitStatus::Ok);
    A825LrzCbBeginPlan placeholder_plan;
    placeholder_plan.reuse_previous_state = true;
    placeholder_plan.lrz_iova = placeholder;
    placeholder_plan.fc_iova = real_plan.fc_iova;
    CHECK(emit_a825_lrz_cb_begin(patched, placeholder_plan) == EmitStatus::Ok);
    CHECK(patched.word_count() == direct.word_count());

    // The BV operand lives at dword 2 of the first packet: [hdr, bv_count, bv.lo, bv.hi, br_count].
    // The patch value carries the whole operand including the WRITE flag, exactly like the emitter
    // forms it at emit time.
    CHECK(log.add_va_patchpoint(2u, real_va | 1u, placeholder | 1u) == EmitStatus::Ok);
    CHECK(log.resolve(patched, true, false, nullptr) == EmitStatus::Ok);
    compare("va64_vs_direct", patched.words(), direct.words());
    expect_valid("va64_backfilled", patched.words());
    CHECK(patched.words()[2] == 0xc0ffee01u);
    CHECK(patched.words()[3] == 0x00000002u);

    // Restoring puts the placeholder operand back, and the packet stays parseable.
    A825ResolveReport rep;
    CHECK(log.resolve(patched, false, false, &rep) == EmitStatus::Ok);
    CHECK(rep.restored == 1u);
    CHECK(patched.words()[2] == 0xeadb0001u);
    CHECK(patched.words()[3] == 0x0000000du);
    expect_valid("va64_restored", patched.words());
}

// --------------------------------------------------------------- negative / invariant cases
void test_negative_and_invariants() {
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(w.nop(1u) == EmitStatus::Ok); // 2 dwords at indices 0..1

    // Patches outside the written range are refused, and refuse without touching anything.
    CHECK(w.patch_u32(2u, 0xdeadbeefu) == EmitStatus::InvalidArgument);
    CHECK(w.patch_u32(0xffffffffu, 0xdeadbeefu) == EmitStatus::InvalidArgument);
    CHECK(w.word_count() == 2u);

    // A control point that points outside the IB fails at resolve time, not at record time: the
    // recording API cannot know where later emissions will stop.
    A825ControlPointLog bad;
    CHECK(bad.add_value_patchpoint(1u, 0x1u, 0x2u) == EmitStatus::Ok);
    A825ControlPointLog bad2;
    CHECK(bad2.add_va_patchpoint(1u, 0xbeefbeefull, 0x2u) == EmitStatus::Ok); // hi limb (2) is absent
    IbWriter tiny(no_preamble());
    CHECK(tiny.begin_segment() == EmitStatus::Ok);
    CHECK(tiny.pkt7(CP_WAIT_FOR_IDLE, nullptr, 0u) == EmitStatus::Ok); // dword 0
    CHECK(tiny.pkt7(CP_WAIT_FOR_IDLE, nullptr, 0u) == EmitStatus::Ok); // dword 1
    CHECK(tiny.word_count() == 2u);
    CHECK(bad.resolve(tiny, true, false, nullptr) == EmitStatus::Ok); // single dword at index 1: ok
    CHECK(tiny.words()[1] == 0x00000001u);
    // A Va64 whose high limb fell off the end fails, and the low limb is already written when it
    // does -- InvalidArgument is fatal for the caller, it is not a "nothing happened" result.
    CHECK(bad2.resolve(tiny, true, false, nullptr) == EmitStatus::InvalidArgument);
    CHECK(tiny.words()[1] == 0xbeefbeefu);
    CHECK(bad2.resolve(tiny, true, false, nullptr) == EmitStatus::InvalidArgument);

    // patchable_start refuses a zero reserve and writes nothing.
    IbWriter pw(no_preamble());
    CHECK(pw.begin_segment() == EmitStatus::Ok);
    A825PatchableRegion region;
    CHECK(emit_a825_patchable_start(pw, 0u, region) == EmitStatus::InvalidArgument);
    CHECK(pw.word_count() == 0u);

    // patchable_end with an empty region (dwords == 0) is refused: CP_NOP(0) is the enable form and
    // would make a no-op region indistinguishable from an enabled one.
    CHECK(emit_a825_patchable_start(pw, 4u, region) == EmitStatus::Ok);
    CHECK(emit_a825_patchable_end(pw, nullptr, region, false) == EmitStatus::InvalidArgument);

    // A region that grew past its reservation is refused rather than silently mis-swallowing dwords.
    IbWriter ow(no_preamble());
    CHECK(ow.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_patchable_start(ow, 2u, region) == EmitStatus::Ok);
    CHECK(ow.nop(1u) == EmitStatus::Ok);
    CHECK(ow.nop(1u) == EmitStatus::Ok);
    CHECK(ow.nop(1u) == EmitStatus::Ok); // 1 + 2 + 1 + 1 = 5 > 1 + 2
    CHECK(emit_a825_patchable_end(ow, nullptr, region, false) == EmitStatus::OutOfCapacity);

    // A header_index that was never written is refused.
    IbWriter hw(no_preamble());
    CHECK(hw.begin_segment() == EmitStatus::Ok);
    A825PatchableRegion bogus;
    bogus.header_index = 7u;
    bogus.reserved_dwords = 8u;
    CHECK(emit_a825_patchable_end(hw, nullptr, bogus, false) == EmitStatus::InvalidArgument);
    CHECK(hw.word_count() == 0u);

    // No open segment: every entry point refuses without writing.
    IbWriter cw(no_preamble());
    CHECK(emit_a825_patchable_start(cw, 4u, region) == EmitStatus::NoOpenSegment);
    A825PatchableRegion ok_region;
    ok_region.header_index = 0u;
    ok_region.reserved_dwords = 4u;
    CHECK(emit_a825_patchable_end(cw, nullptr, ok_region, false) == EmitStatus::NoOpenSegment);
    CHECK(cw.word_count() == 0u);

    // nop(0) is not a valid CP_NOP: Mesa's pkt7_hdr count field would need to be 0 and a zero-length
    // NOP is not what the patchable machinery emits.
    IbWriter dw(no_preamble());
    CHECK(dw.begin_segment() == EmitStatus::Ok);
    CHECK(dw.nop(0u) == EmitStatus::InvalidArgument);
}

// ------------------------------------------------------------- capacity / segment splitting
void test_capacity_and_split() {
    IbLimits l = no_preamble();
    l.max_dwords_per_ib = 8u;

    // The 2-dword patchpoint fits, but the next one forces a new segment; the earlier control point
    // keeps pointing at the right absolute dword after the split.
    IbWriter w(l);
    A825ControlPointLog log;
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(w.nop(5u) == EmitStatus::Ok); // 6 dwords used of 8
    CHECK(w.ensure_budget(2u) == EmitStatus::Ok);
    CHECK(w.segment_count() == 2u);
    CHECK(w.word_count() == 8u);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(w.word_count() == 10u);
    CHECK(log.patchpoint_count() == 2u);
    const A825ControlPoint *p0 = log.at(0);
    const A825ControlPoint *p1 = log.at(1);
    CHECK(p0 != nullptr && p0->dword_index == 1u);
    CHECK(p1 != nullptr && p1->dword_index == 9u);
    CHECK(w.words()[1] == 0x08000001u);
    CHECK(w.words()[9] == 0x08000001u);

    CHECK(log.resolve(w, true, false, nullptr) == EmitStatus::Ok);
    CHECK(w.words()[1] == 0x00000001u);
    CHECK(w.words()[9] == 0x00000001u);
    // Both patched dwords still sit inside a real segment, and the whole IB still validates.
    for (const IbSegment &s : w.segments()) {
        ++g_checks;
        if (s.word_offset > 9u || s.word_offset + s.word_count < 2u) {
            ++g_failures;
            std::printf("FAIL segment %u..%u does not cover patched dwords\n", s.word_offset,
                        s.word_offset + s.word_count);
        }
    }
    expect_valid("split_patched", w.words());

    // A patchpoint that no longer fits the segment is refused atomically: no half-written packet,
    // no control point recorded.
    IbLimits tight = no_preamble();
    tight.max_dwords_per_ib = 2u; // minimum allowed by begin_segment is 8, so this rejects begin
    IbWriter t(tight);
    CHECK(t.begin_segment() != EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(t, &log, A825ThreadBrPatchpointPlan{}) != EmitStatus::Ok);
    CHECK(t.word_count() == 0u);
}

} // namespace

int main() {
    test_thread_br_golden();
    test_thread_br_force_disable();
    test_patchable_region();
    test_cb_barrier_info();
    test_barrier_before_cb_enabled();
    test_va64_backfill();
    test_negative_and_invariants();
    test_capacity_and_split();

    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_patchpoint_test: %d checks\n", g_checks);
    return 0;
}
