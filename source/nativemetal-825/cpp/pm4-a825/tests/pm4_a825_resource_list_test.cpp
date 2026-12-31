// SPDX-License-Identifier: BSD-2-Clause-Patent
// CP_RESOURCE_LIST (BV/BR resource declaration) golden + negative/invariant/capacity/split tests.
//
// The golden bytes are produced by evidence/T2-resource-list/resource_list_oracle.cpp, which runs
// Mesa's real field setters and pm4_pkt7_hdr(); see the header comment there for the tu_lrz.cc
// line-for-line mapping. Every case below is compared dword for dword, and every emitted packet is
// also fed through ib_validate so a shape change cannot silently produce an unparseable stream.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "pm4_a825/ib_validate_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/resource_list_emit_a825.hpp"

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

IbLimits no_preamble() {
    IbLimits l;
    l.emit_preamble = false;
    return l;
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
    std::vector<IbPacket> packets(words.size());
    const IbValidateResult r = ib_validate(words.data(), words.size(), packets.data(), packets.size());
    ++g_checks;
    if (r.status != IbValidateStatus::Ok) {
        ++g_failures;
        std::printf("FAIL %s: ib_validate %s at %zu\n", name,
                    ib_validate_status_name(r.status), r.bad_word);
        return;
    }
    for (size_t i = 0; i < r.packets; ++i) {
        ++g_checks;
        if (packets[i].type != 7u || packets[i].payload_words != A825_RESOURCE_LIST_PAYLOAD_DWORDS) {
            ++g_failures;
            std::printf("FAIL %s packet %zu: type %u payload %u\n", name, i, packets[i].type,
                        packets[i].payload_words);
        }
    }
}

void test_golden_cases() {
    const uint64_t lrz = 0x0000000100000000ull;
    const uint64_t fc = 0x0000000200004000ull;

    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825ResourceListPlan p;
        A825BvResource bv;
        bv.iova = lrz;
        bv.write = true;
        bv.encoding = A825BvEncoding::Direct;
        p.bv = &bv;
        p.bv_count = 1u;
        CHECK(a825_resource_list_dwords(p) == 4u);
        CHECK(emit_a825_resource_list(w, p) == EmitStatus::Ok);
        CHECK(w.word_count() == 5u);
        compare("reuse_previous_state", w.words(), "70980004 00000001 00000001 00000001 00000000");
        expect_valid("reuse_previous_state", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825ResourceListPlan p;
        A825BrResource br;
        br.iova = lrz;
        p.br = &br;
        p.br_count = 1u;
        p.br_overflow = true;
        p.br_overflow_onchip = true;
        p.br_overflow_onchip_addr = A825_ONCHIP_CB_RESLIST_OVERFLOW;
        CHECK(emit_a825_resource_list(w, p) == EmitStatus::Ok);
        compare("store_overflow_onchip5", w.words(),
                "70980004 00000000 85000001 00000000 00000001");
        expect_valid("store_overflow_onchip5", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825ResourceListPlan p;
        A825BvResource bv;
        bv.iova = fc;
        bv.encoding = A825BvEncoding::Lrz;
        p.bv = &bv;
        p.bv_count = 1u;
        CHECK(emit_a825_resource_list(w, p) == EmitStatus::Ok);
        compare("bv_lrz_encoding", w.words(), "70980004 00000001 00004000 80000002 00000000");
        expect_valid("bv_lrz_encoding", w.words());
    }
    {
        // tu_lrz_clear_resource with a high address (bits 32+ must land in the HI limb).
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825ResourceListPlan p;
        A825BrResource br;
        br.iova = 0x00000003fffff000ull;
        p.br = &br;
        p.br_count = 1u;
        p.br_overflow = true;
        p.br_overflow_onchip = true;
        p.br_overflow_onchip_addr = A825_ONCHIP_CB_RESLIST_OVERFLOW;
        CHECK(emit_a825_resource_list(w, p) == EmitStatus::Ok);
        compare("clear_resource_high_addr", w.words(),
                "70980004 00000000 85000001 fffff000 00000003");
        expect_valid("clear_resource_high_addr", w.words());
    }
    {
        // Full tu_lrz_cb_begin: reuse + store + unconditional.
        A825LrzCbBeginPlan plan;
        plan.reuse_previous_state = true;
        plan.store = true;
        plan.lrz_iova = lrz;
        plan.fc_iova = fc;
        CHECK(a825_lrz_cb_begin_dwords(plan) == 15u);
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_lrz_cb_begin(w, plan) == EmitStatus::Ok);
        CHECK(w.word_count() == a825_lrz_cb_begin_dwords(plan));
        compare("cb_begin_full", w.words(),
                "70980004 00000001 00000001 00000001 00000000 "
                "70980004 00000000 85000001 00000000 00000001 "
                "70980004 00000001 00004000 80000002 00000000");
        expect_valid("cb_begin_full", w.words());
    }
}

void test_shape_variants() {
    // Only the unconditional packet: the shape a command buffer with LRZ but no reuse/store gets.
    A825LrzCbBeginPlan plan;
    plan.fc_iova = 0x4000u;
    CHECK(a825_lrz_cb_begin_dwords(plan) == 5u);
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_lrz_cb_begin(w, plan) == EmitStatus::Ok);
    CHECK(w.word_count() == 5u);

    // Store only.
    plan.store = true;
    plan.lrz_iova = 0x10000u;
    CHECK(a825_lrz_cb_begin_dwords(plan) == 10u);
    IbWriter w2(no_preamble());
    CHECK(w2.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_lrz_cb_begin(w2, plan) == EmitStatus::Ok);
    CHECK(w2.word_count() == 10u);
    expect_valid("store_only", w2.words());

    // Every BV encoding value must land in bits 62..63 and leave the address intact.
    const A825BvEncoding encodings[] = {A825BvEncoding::Direct, A825BvEncoding::IndirectRead,
                                        A825BvEncoding::Lrz, A825BvEncoding::IndirectWrite};
    for (A825BvEncoding e : encodings) {
        A825ResourceListPlan p;
        A825BvResource bv;
        bv.iova = 0x12340000u;
        bv.encoding = e;
        p.bv = &bv;
        p.bv_count = 1u;
        IbWriter w3(no_preamble());
        CHECK(w3.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_resource_list(w3, p) == EmitStatus::Ok);
        CHECK(w3.words()[2] == 0x12340000u);                     /* LO limb: address only */
        CHECK(w3.words()[3] == (static_cast<uint32_t>(e) << 30)); /* HI limb: encoding at bit62 */
    }
}

void test_negative_and_invariants() {
    // No open segment -> nothing written, refused.
    {
        IbWriter w(no_preamble());
        A825ResourceListPlan p;
        A825BvResource bv;
        bv.iova = 0x4000u;
        p.bv = &bv;
        p.bv_count = 1u;
        CHECK(emit_a825_resource_list(w, p) == EmitStatus::NoOpenSegment);
        CHECK(w.word_count() == 0u);
        A825LrzCbBeginPlan plan;
        CHECK(emit_a825_lrz_cb_begin(w, plan) == EmitStatus::NoOpenSegment);
    }

    // Build each refusing plan explicitly so the field under test stays readable.
    const auto refuse = [](const char *name, A825ResourceListPlan p, IbWriter &w) {
        const uint32_t before = w.word_count();
        const EmitStatus st = emit_a825_resource_list(w, p);
        ++g_checks;
        if (st != EmitStatus::InvalidArgument) {
            ++g_failures;
            std::printf("FAIL %s: expected InvalidArgument got %d\n", name, static_cast<int>(st));
        }
        ++g_checks;
        if (w.word_count() != before) {
            ++g_failures;
            std::printf("FAIL %s: wrote %u dwords on refusal\n", name, w.word_count() - before);
        }
    };

    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    {
        A825BvResource a;
        a.iova = 0x4000u;
        A825BvResource b;
        b.iova = 0x8000u;
        A825BvResource both[2] = {a, b};
        A825ResourceListPlan p;
        p.bv = both;
        p.bv_count = 2u;
        refuse("two_bv", p, w);
    }
    {
        A825ResourceListPlan p; /* 0 BV + 0 BR */
        refuse("empty", p, w);
    }
    {
        A825ResourceListPlan p;
        p.bv_count = 1u; /* bv == nullptr */
        refuse("null_bv", p, w);
    }
    {
        A825ResourceListPlan p;
        p.br_count = 1u; /* br == nullptr */
        refuse("null_br", p, w);
    }
    {
        A825BvResource bv;
        bv.iova = 0x4001u; /* odd: bit0 is the WRITE flag */
        A825ResourceListPlan p;
        p.bv = &bv;
        p.bv_count = 1u;
        refuse("bv_odd_iova", p, w);
    }
    {
        A825BvResource bv;
        bv.iova = UINT64_C(1) << 62; /* would collide with the encoding bits */
        A825ResourceListPlan p;
        p.bv = &bv;
        p.bv_count = 1u;
        refuse("bv_iova_reaches_encoding", p, w);
    }
    {
        A825BrResource br;
        br.iova = 0x4002u; /* 2-aligned but not 4-aligned */
        A825ResourceListPlan p;
        p.br = &br;
        p.br_count = 1u;
        refuse("br_iova_unaligned", p, w);
    }
    {
        A825BrResource br;
        br.iova = 0x4000u;
        A825ResourceListPlan p;
        p.br = &br;
        p.br_count = 1u;
        p.br_overflow_onchip = true; /* on-chip without OVERFLOW: Mesa never does this */
        refuse("onchip_without_overflow", p, w);
    }
    {
        A825BrResource br;
        br.iova = 0x4000u;
        A825ResourceListPlan p;
        p.br = &br;
        p.br_count = 1u;
        p.br_overflow = true;
        p.br_overflow_onchip = true;
        p.br_overflow_onchip_addr = 8u; /* 3-bit field */
        refuse("onchip_addr_too_wide", p, w);
    }
    {
        // A single BV and a single BR in one packet is not a shape Mesa emits.
        A825BvResource bv;
        bv.iova = 0x4000u;
        A825BrResource br;
        br.iova = 0x8000u;
        A825ResourceListPlan p;
        p.bv = &bv;
        p.bv_count = 1u;
        p.br = &br;
        p.br_count = 1u;
        refuse("bv_and_br", p, w);
    }
    {
        A825LrzCbBeginPlan plan;
        plan.fc_iova = 0x4001u; /* odd fast-clear address */
        const uint32_t before = w.word_count();
        CHECK(emit_a825_lrz_cb_begin(w, plan) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == before);
    }
}

void test_capacity_and_split() {
    // A ten-dword sequence can never fit an 8-dword segment -> OutOfCapacity, nothing written.
    // (IbWriter requires max_dwords_per_ib >= 8, so this is the smallest reachable limit.)
    {
        IbLimits limits = no_preamble();
        limits.max_dwords_per_ib = 8u;
        IbWriter w(limits);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LrzCbBeginPlan plan;
        plan.store = true;
        plan.lrz_iova = 0x10000u;
        plan.fc_iova = 0x4000u;
        const EmitStatus st = emit_a825_lrz_cb_begin(w, plan);
        CHECK(st == EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == 0u);
    }
    // A ten-dword sequence cannot fit next to existing content and must open a new segment.
    {
        IbLimits limits = no_preamble();
        limits.max_dwords_per_ib = 12u;
        IbWriter w(limits);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(w.nop(4u) == EmitStatus::Ok);
        const uint32_t before = w.word_count();
        A825LrzCbBeginPlan plan;
        plan.store = true;
        plan.lrz_iova = 0x10000u;
        plan.fc_iova = 0x4000u;
        CHECK(emit_a825_lrz_cb_begin(w, plan) == EmitStatus::Ok);
        CHECK(w.segment_count() >= 2u);
        CHECK(w.word_count() == before + a825_lrz_cb_begin_dwords(plan));
        // The stream must still parse: no packet may straddle the segment boundary.
        expect_valid("split_sequence", w.words());
    }
    // Refusal inside an unsplittable pass must not silently split.
    {
        IbLimits limits = no_preamble();
        limits.max_dwords_per_ib = 8u;
        IbWriter w(limits);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(w.nop(6u) == EmitStatus::Ok);
        CHECK(w.begin_pass(1u, true) == EmitStatus::Ok);
        A825LrzCbBeginPlan plan;
        plan.fc_iova = 0x4000u;
        const uint32_t before = w.word_count();
        const EmitStatus st = emit_a825_lrz_cb_begin(w, plan);
        CHECK(st == EmitStatus::UnsplitPass);
        CHECK(w.word_count() == before); /* the 5-dword packet was reserved atomically */
        CHECK(w.end_pass(1u) == EmitStatus::Ok);
    }
}

} // namespace

int main() {
    test_golden_cases();
    test_shape_variants();
    test_negative_and_invariants();
    test_capacity_and_split();

    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_resource_list_test: %d checks\n", g_checks);
    return 0;
}
