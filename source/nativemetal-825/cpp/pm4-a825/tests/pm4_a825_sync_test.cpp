// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 synchronization packets (on-chip timestamps, CP_MODIFY_TIMESTAMP, CP_WAIT_TIMESTAMP,
// CP_WAIT_REG_MEM both polls) + queue-level control-point resolve: golden, relocation round-trip,
// negative/invariant/capacity tests.
//
// Golden bytes come from evidence/T2-sync-wait/sync_oracle.cpp, which transcribes tu_cs.h:560-595,
// tu_cmd_buffer.cc:113-118 (POLL_MEMORY twin), tu_lrz.cc:941-943 and the whole tu_lrz.cc:935-962
// BV pre-render block using Mesa's own headers for every header and field value.
#include <cstdio>
#include <cstring>
#include <vector>

#include "pm4_a825/ib_patchpoint_a825.hpp"
#include "pm4_a825/ib_validate_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/resource_list_emit_a825.hpp"
#include "pm4_a825/sync_emit_a825.hpp"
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

std::vector<uint32_t> parse_hex(const char *text) {
    std::vector<uint32_t> out;
    const char *p = text;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\n' || *p == '\t') ++p;
        if (*p == '\0') break;
        char *end = nullptr;
        const unsigned long v = std::strtoul(p, &end, 16);
        if (end == p) break;
        out.push_back(static_cast<uint32_t>(v));
        p = end;
    }
    return out;
}

void compare(const char *name, const std::vector<uint32_t> &got, const char *golden_text) {
    const std::vector<uint32_t> want = parse_hex(golden_text);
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
    const IbValidateResult r =
        ib_validate(words.data(), words.size(), packets.data(), packets.size());
    ++g_checks;
    if (r.status != IbValidateStatus::Ok) {
        ++g_failures;
        std::printf("FAIL %s: ib_validate %s at %zu\n", name, ib_validate_status_name(r.status),
                    r.bad_word);
        return;
    }
    ++g_checks;
    if (r.packets != words.size() / 1u && r.packets == 0u) {
        ++g_failures;
        std::printf("FAIL %s: no packets parsed\n", name);
    }
}

// --------------------------------------------------------------------- golden: single packets
void test_packet_golden() {
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_modify_timestamp(w, 1u) == EmitStatus::Ok);
        CHECK(w.word_count() == A825_MODIFY_TIMESTAMP_DWORDS);
        compare("modify_timestamp", w.words(), "701c0001 20000001");
        expect_valid("modify_timestamp", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_write_onchip_timestamp(w, A825OnchipAddr::BvTimestamp) == EmitStatus::Ok);
        CHECK(w.word_count() == A825_WRITE_ONCHIP_TS_DWORDS);
        compare("write_onchip_ts", w.words(), "70460002 09200001 00000001");
        expect_valid("write_onchip_ts", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_wait_onchip_timestamp(w, A825OnchipAddr::BvTimestamp) == EmitStatus::Ok);
        CHECK(w.word_count() == A825_WAIT_TIMESTAMP_DWORDS);
        compare("wait_onchip_ts", w.words(), "70948003 00000012 00000001 00000000");
        expect_valid("wait_onchip_ts", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_wait_onchip_val(w, A825OnchipAddr::ReslistOverflow, 0u) == EmitStatus::Ok);
        CHECK(w.word_count() == A825_WAIT_REG_MEM_DWORDS);
        compare("wait_onchip_val", w.words(),
                "70bc8006 00000033 00000005 00000000 00000000 ffffffff 00000000");
        expect_valid("wait_onchip_val", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825WaitRegMemPlan plan;
        plan.poll = A825WaitPoll::Memory;
        plan.mem_iova = 0x0000000abc000000ull;
        plan.ref = 1u;
        plan.mask = 0xFFFFFFFFu;
        plan.delay_loop_cycles = 20u;
        A825OperandDword operand;
        CHECK(emit_a825_wait_reg_mem(w, plan, &operand) == EmitStatus::Ok);
        CHECK(w.word_count() == A825_WAIT_REG_MEM_DWORDS);
        CHECK(operand.dword_index == 2u); // [hdr, cond, lo, hi, ref, mask, delay]: lo is dword 2
        compare("wait_mem", w.words(),
                "70bc8006 00000013 bc000000 0000000a 00000001 ffffffff 00000014");
        expect_valid("wait_mem", w.words());
    }
}

// ------------------------------------------------- golden: the whole tu_lrz.cc:935-962 BV block
void test_lrz_block_golden() {
    const uint64_t lrz = 0x0000000100000000ull;

    IbWriter w(no_preamble());
    A825ControlPointLog log;
    A825LrzCbBeginPlan cb;
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_thread_control(w, A825Thread::Both, false) == EmitStatus::Ok);
    CHECK(emit_a825_modify_timestamp(w, 1u) == EmitStatus::Ok);
    CHECK(emit_a825_thread_control(w, A825Thread::Bv, false) == EmitStatus::Ok);
    CHECK(emit_a825_wait_onchip_val(w, A825OnchipAddr::ReslistOverflow, 0u) == EmitStatus::Ok);
    cb.store = true;
    cb.lrz_iova = lrz;
    A825ResourceListPlan rl;
    A825BrResource br;
    br.iova = lrz;
    rl.br = &br;
    rl.br_count = 1u;
    rl.br_overflow = true;
    rl.br_overflow_onchip = true;
    rl.br_overflow_onchip_addr = A825_ONCHIP_CB_RESLIST_OVERFLOW;
    CHECK(emit_a825_resource_list(w, rl) == EmitStatus::Ok);
    CHECK(emit_a825_write_onchip_timestamp(w, A825OnchipAddr::BvTimestamp) == EmitStatus::Ok);
    CHECK(emit_a825_thread_br_patchpoint(w, &log, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
    CHECK(emit_a825_wait_onchip_timestamp(w, A825OnchipAddr::BvTimestamp) == EmitStatus::Ok);

    CHECK(w.word_count() == 27u);
    compare("lrz_block", w.words(),
            "70970001 00000003 701c0001 20000001 "
            "70970001 00000002 70bc8006 00000033 "
            "00000005 00000000 00000000 ffffffff "
            "00000000 70980004 00000000 85000001 "
            "00000000 00000001 70460002 09200001 "
            "00000001 70970001 08000001 70948003 "
            "00000012 00000001 00000000");
    expect_valid("lrz_block", w.words());
    // The one patchpoint in the block sits at dword 22, exactly where the oracle says.
    CHECK(log.patchpoint_count() == 1u);
    const A825ControlPoint *cp = log.at(0);
    CHECK(cp != nullptr && cp->dword_index == 22u);
    CHECK(cp != nullptr && cp->original_value == 0x08000001u);

    A825ResolveReport rep;
    CHECK(log.resolve(w, true, false, &rep) == EmitStatus::Ok);
    CHECK(w.words()[22] == 0x00000001u);
    CHECK(rep.patched == 1u);
    expect_valid("lrz_block_cb", w.words());
}

// ------------------------------------- POLL_MEMORY relocation round-trip (Va64 patchpoint)
void test_wait_mem_reloc() {
    const uint64_t placeholder = 0x0000000dead00000ull;
    const uint64_t final_va = 0x0000000abc000000ull;

    IbWriter direct(no_preamble());
    CHECK(direct.begin_segment() == EmitStatus::Ok);
    A825WaitRegMemPlan plan;
    plan.poll = A825WaitPoll::Memory;
    plan.mem_iova = final_va;
    plan.ref = 1u;
    plan.delay_loop_cycles = 20u;
    CHECK(emit_a825_wait_reg_mem(direct, plan, nullptr) == EmitStatus::Ok);

    IbWriter reloc(no_preamble());
    A825ControlPointLog log;
    CHECK(reloc.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_wait_reg_mem_reloc(reloc, log, plan, placeholder) == EmitStatus::Ok);
    CHECK(reloc.word_count() == direct.word_count());
    CHECK(reloc.words()[2] == 0xead00000u); // placeholder low limb is what the IB carries

    CHECK(log.patchpoint_count() == 1u);
    const A825ControlPoint *cp = log.at(0);
    CHECK(cp != nullptr && cp->shape == A825PatchShape::Va64);
    CHECK(cp != nullptr && cp->dword_index == 2u);

    CHECK(log.resolve(reloc, true, false, nullptr) == EmitStatus::Ok);
    compare("wait_mem_relocated", reloc.words(), "70bc8006 00000013 bc000000 0000000a "
                                                  "00000001 ffffffff 00000014");
    expect_valid("wait_mem_relocated", reloc.words());
    // Placeholder path and eager path agree dword for dword only after the backfill.
    for (size_t i = 0; i < direct.words().size(); ++i) {
        ++g_checks;
        if (direct.words()[i] != reloc.words()[i]) ++g_failures;
    }

    // Restoring puts the placeholder operand back and the packet stays parseable.
    CHECK(log.resolve(reloc, false, false, nullptr) == EmitStatus::Ok);
    CHECK(reloc.words()[2] == 0xead00000u);
    CHECK(reloc.words()[3] == 0x0000000du);
    expect_valid("wait_mem_restored", reloc.words());

    // Relocation is refused on the on-chip shape: that operand is a 5-bit slot, not an address.
    A825ControlPointLog log2;
    A825WaitRegMemPlan onchip;
    onchip.poll = A825WaitPoll::OnChip;
    onchip.mem_iova = final_va; // a valid address must not make relocation of a slot legal
    IbWriter w2(no_preamble());
    CHECK(w2.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_wait_reg_mem_reloc(w2, log2, onchip, placeholder) ==
          EmitStatus::InvalidArgument);
    CHECK(w2.word_count() == 0u);

    // The placeholder lands in the IB verbatim, so it has to pass the same operand checks the final
    // address does -- a null or unaligned placeholder would leave an unparseable packet behind.
    const uint64_t bad_placeholders[3] = {0ull, placeholder + 2ull, 0x1ull << NM_A825_VA_INPUT_BITS};
    for (uint64_t bad : bad_placeholders) {
        A825ControlPointLog log3;
        IbWriter w3(no_preamble());
        CHECK(w3.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_wait_reg_mem_reloc(w3, log3, plan, bad) == EmitStatus::InvalidArgument);
        CHECK(w3.word_count() == 0u);
        CHECK(log3.patchpoint_count() == 0u);
    }
}

// ---------------------------------------------------------------- queue-level resolve (tu_queue)
void test_queue_resolve() {
    // Oracle case queue_three_cmdbufs: CB_ENABLED lives in the middle command buffer, so walking
    // backwards the last one keeps its placeholder while the first two may run concurrently.
    {
        IbWriter w0(no_preamble()), w1(no_preamble()), w2(no_preamble());
        A825ControlPointLog l0, l1, l2;
        CHECK(w0.begin_segment() == EmitStatus::Ok);
        CHECK(w1.begin_segment() == EmitStatus::Ok);
        CHECK(w2.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w0, &l0, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w1, &l1, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w2, &l2, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(l1.add_cb_enabled() == EmitStatus::Ok);

        A825QueueResolveItem items[3];
        items[0] = A825QueueResolveItem{&w0, &l0, false, false};
        items[1] = A825QueueResolveItem{&w1, &l1, false, false};
        items[2] = A825QueueResolveItem{&w2, &l2, false, false};
        A825QueueResolveReport rep;
        CHECK(resolve_queue(items, 3u, false, &rep) == EmitStatus::Ok);
        CHECK(rep.cmdbufs == 3u && rep.simultaneous_skipped == 0u);
        CHECK(rep.patched == 2u && rep.restored == 1u && rep.left_untouched == 0u);
        CHECK(w0.words()[1] == 0x00000001u);
        CHECK(w1.words()[1] == 0x00000001u);
        CHECK(w2.words()[1] == 0x08000001u); // never enabled: restored to its original value
        expect_valid("queue_cmdbuf0", w0.words());
        expect_valid("queue_cmdbuf2", w2.words());
    }
    // Oracle case queue_simultaneous_middle: the simultaneous-use buffer is skipped entirely and
    // also breaks the CB chain, so nothing after it (in submit order) gets patched.
    {
        IbWriter w0(no_preamble()), w1(no_preamble()), w2(no_preamble());
        A825ControlPointLog l0, l1, l2;
        CHECK(w0.begin_segment() == EmitStatus::Ok);
        CHECK(w1.begin_segment() == EmitStatus::Ok);
        CHECK(w2.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w0, &l0, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w1, &l1, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w2, &l2, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(l1.add_cb_enabled() == EmitStatus::Ok);

        A825QueueResolveItem items[3];
        items[0] = A825QueueResolveItem{&w0, &l0, false, false};
        items[1] = A825QueueResolveItem{&w1, &l1, false, true}; // SIMULTANEOUS_USE
        items[2] = A825QueueResolveItem{&w2, &l2, false, false};
        A825QueueResolveReport rep;
        CHECK(resolve_queue(items, 3u, false, &rep) == EmitStatus::Ok);
        CHECK(rep.simultaneous_skipped == 1u);
        CHECK(rep.patched == 0u && rep.restored == 2u);
        CHECK(w0.words()[1] == 0x08000001u);
        CHECK(w1.words()[1] == 0x08000001u); // skipped: untouched
        CHECK(w2.words()[1] == 0x08000001u);
    }
    // Oracle case queue_simultaneous_after_cb: CB_ENABLED sits in the last buffer, SIMULTANEOUS_USE
    // in the middle one. Walking backwards the last buffer both enables CB and gets patched; the
    // middle buffer is skipped *and* has to clear enable_cb, so the first buffer is restored. Without
    // the clear the first buffer would be patched, which is what this case pins down.
    {
        IbWriter w0(no_preamble()), w1(no_preamble()), w2(no_preamble());
        A825ControlPointLog l0, l1, l2;
        CHECK(w0.begin_segment() == EmitStatus::Ok);
        CHECK(w1.begin_segment() == EmitStatus::Ok);
        CHECK(w2.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w0, &l0, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w1, &l1, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w2, &l2, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        CHECK(l2.add_cb_enabled() == EmitStatus::Ok);

        A825QueueResolveItem items[3];
        items[0] = A825QueueResolveItem{&w0, &l0, false, false};
        items[1] = A825QueueResolveItem{&w1, &l1, false, true}; // SIMULTANEOUS_USE
        items[2] = A825QueueResolveItem{&w2, &l2, false, false};
        A825QueueResolveReport rep;
        CHECK(resolve_queue(items, 3u, false, &rep) == EmitStatus::Ok);
        CHECK(rep.simultaneous_skipped == 1u);
        // cmdbuf2 patched, cmdbuf1 skipped (not counted), cmdbuf0 restored.
        CHECK(rep.patched == 1u && rep.restored == 1u && rep.left_untouched == 0u);
        CHECK(w0.words()[1] == 0x08000001u); // enable_cb was cleared by the skipped buffer
        CHECK(w1.words()[1] == 0x08000001u);
        CHECK(w2.words()[1] == 0x00000001u);
        expect_valid("queue_cb_last_0", w0.words());
        expect_valid("queue_cb_last_2", w2.words());
    }

    // Oracle case queue_one_time_submit: a one-time buffer without CB keeps its placeholder and the
    // report says so (not "restored": Mesa literally does not write).
    {
        IbWriter w(no_preamble());
        A825ControlPointLog l;
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_thread_br_patchpoint(w, &l, A825ThreadBrPatchpointPlan{}) == EmitStatus::Ok);
        A825QueueResolveItem items[1];
        items[0] = A825QueueResolveItem{&w, &l, true, false};
        A825QueueResolveReport rep;
        CHECK(resolve_queue(items, 1u, false, &rep) == EmitStatus::Ok);
        CHECK(rep.left_untouched == 1u && rep.patched == 0u && rep.restored == 0u);
        CHECK(w.words()[1] == 0x08000001u);
    }
    // An empty submission is fine; a null item in a non-empty one is not.
    {
        A825QueueResolveReport rep;
        CHECK(resolve_queue(nullptr, 0u, false, &rep) == EmitStatus::Ok);
        CHECK(rep.cmdbufs == 0u);
        A825QueueResolveItem bad[1];
        bad[0] = A825QueueResolveItem{nullptr, nullptr, false, false};
        CHECK(resolve_queue(bad, 1u, false, nullptr) == EmitStatus::InvalidArgument);
    }
}

// ------------------------------------------------------ negative / invariant / capacity
void test_negative_and_capacity() {
    // Memory poll with a null or unaligned operand is refused, and refuses without writing.
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825WaitRegMemPlan plan;
        plan.poll = A825WaitPoll::Memory;
        plan.mem_iova = 0u;
        CHECK(emit_a825_wait_reg_mem(w, plan, nullptr) == EmitStatus::InvalidArgument);
        plan.mem_iova = 0x1002u; // 2-byte aligned: the CP would poll the wrong dword
        CHECK(emit_a825_wait_reg_mem(w, plan, nullptr) == EmitStatus::InvalidArgument);
        plan.mem_iova = 1ull << (NM_A825_VA_INPUT_BITS + 1); // beyond the VA window
        CHECK(emit_a825_wait_reg_mem(w, plan, nullptr) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }
    // An on-chip slot outside the enum range is refused even though the enum "can" hold it.
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        const A825OnchipAddr bogus = static_cast<A825OnchipAddr>(A825_ONCHIP_ADDR_COUNT);
        CHECK(emit_a825_wait_onchip_val(w, bogus, 0u) == EmitStatus::InvalidArgument);
        CHECK(emit_a825_wait_onchip_timestamp(w, bogus) == EmitStatus::InvalidArgument);
        CHECK(emit_a825_write_onchip_timestamp(w, bogus) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }
    // Mesa only ever emits ADD(1); anything else is undocumented and refused.
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_modify_timestamp(w, 0u) == EmitStatus::InvalidArgument);
        CHECK(emit_a825_modify_timestamp(w, 2u) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }
    // A bad placeholder is refused too: the "before" state must itself be a legal packet.
    {
        IbWriter w(no_preamble());
        A825ControlPointLog log;
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825WaitRegMemPlan plan;
        plan.poll = A825WaitPoll::Memory;
        plan.mem_iova = 0x1000u;
        CHECK(emit_a825_wait_reg_mem_reloc(w, log, plan, 0u) == EmitStatus::InvalidArgument);
        CHECK(log.size() == 0u);
        CHECK(w.word_count() == 0u);
    }
    // No open segment: every entry point refuses without writing.
    {
        IbWriter w(no_preamble());
        A825ControlPointLog log;
        A825WaitRegMemPlan plan;
        plan.poll = A825WaitPoll::Memory;
        plan.mem_iova = 0x1000u;
        CHECK(emit_a825_wait_reg_mem(w, plan, nullptr) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_wait_onchip_val(w, A825OnchipAddr::Barrier, 0u) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_wait_onchip_timestamp(w, A825OnchipAddr::Barrier) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_write_onchip_timestamp(w, A825OnchipAddr::Barrier) ==
              EmitStatus::NoOpenSegment);
        CHECK(emit_a825_modify_timestamp(w, 1u) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_wait_reg_mem_reloc(w, log, plan, 0x2000u) == EmitStatus::NoOpenSegment);
        CHECK(w.word_count() == 0u);
    }
    // Capacity: the sync emitters never split a segment themselves (same rule as the rest of the
    // series), so a packet that does not fit is refused atomically instead of half-written.
    {
        IbLimits l = no_preamble();
        l.max_dwords_per_ib = 8u;
        IbWriter w(l);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(w.nop(2u) == EmitStatus::Ok); // 3 dwords used, 5 left
        CHECK(emit_a825_wait_onchip_val(w, A825OnchipAddr::Barrier, 0u) ==
              EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == 3u);
        CHECK(w.ensure_budget(A825_WAIT_REG_MEM_DWORDS) == EmitStatus::Ok);
        CHECK(w.segment_count() == 2u);
        CHECK(emit_a825_wait_onchip_val(w, A825OnchipAddr::Barrier, 0u) == EmitStatus::Ok);
        CHECK(w.word_count() == 10u);
        expect_valid("split_wait", w.words());
    }
    // The 27-dword LRZ block needs a single reservation when it must stay in one segment.
    {
        IbLimits l = no_preamble();
        l.max_dwords_per_ib = 32u;
        IbWriter w(l);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(w.ensure_budget(27u) == EmitStatus::Ok);
        CHECK(w.pkt7(CP_WAIT_FOR_IDLE, nullptr, 0u) == EmitStatus::Ok);
    }
}

} // namespace

int main() {
    test_packet_golden();
    test_lrz_block_golden();
    test_wait_mem_reloc();
    test_queue_resolve();
    test_negative_and_capacity();

    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_sync_test: %d checks\n", g_checks);
    return 0;
}
