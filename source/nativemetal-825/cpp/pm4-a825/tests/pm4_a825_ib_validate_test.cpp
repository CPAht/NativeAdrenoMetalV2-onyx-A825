// SPDX-License-Identifier: BSD-2-Clause-Patent
// Structural validator tests: the borrowed AdrenoPM4 (MIT) rebuild-and-compare semantics, plus
// integration checks that IBs produced by our own emitters parse as well-formed PM4.
//
// The golden fragments below are copied verbatim out of evidence/T2-store-load-pred/ and
// evidence/T2-vsc-pred/, i.e. bytes produced by Mesa itself (through the transcription oracles),
// so acceptance here is also evidence that the validator agrees with Mesa's encoder.

#include "pm4_a825/ib_validate_a825.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/store_load_pred_emit_a825.hpp"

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

uint32_t popcount32(uint32_t v) {
    uint32_t n = 0;
    while (v != 0u) {
        n += v & 1u;
        v >>= 1;
    }
    return n;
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

// Body emitter writing `n` CP_WAIT_FOR_IDLE packets (1 dword each) — a structurally valid filler
// so the brackets are validated as real PM4 rather than dummy words.
struct BodyCtx {
    uint32_t dwords = 0;
    uint32_t calls = 0;
};

EmitStatus fill_body(IbWriter &writer, void *ctx) {
    auto *c = static_cast<BodyCtx *>(ctx);
    ++c->calls;
    for (uint32_t i = 0; i < c->dwords; ++i) {
        const uint32_t body = 0;
        const EmitStatus st = writer.pkt7_raw(0x12u /* CP_WAIT_FOR_IDLE */, &body, 0);
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

void test_header_encoders() {
    const uint32_t regs[] = {0u, 1u, 0x100u, 0x7ffu, 0x3ffffu};
    const uint32_t counts[] = {1u, 2u, 3u, 127u};
    for (uint32_t reg : regs) {
        for (uint32_t count : counts) {
            if (count - 1u > 0x3ffffu - reg) continue;
            const uint32_t h = ib_type4_header(reg, count);
            CHECK(h != 0u);
            CHECK(((h >> 28) & 0xfu) == 4u);
            CHECK((h & 0x7fu) == count);
            CHECK(((h >> 8) & 0x3ffffu) == reg);
            // Population parity: count+parity byte and reg+parity half must both be odd.
            CHECK((popcount32(h & 0xffu) & 1u) == 1u);
            CHECK((popcount32((h >> 8) & 0xfffffu) & 1u) == 1u);
        }
    }
    const uint32_t opcodes[] = {0u, 1u, 0x12u, 0x47u, 0x7fu};
    const uint32_t t7counts[] = {0u, 1u, 3u, 0x3fffu};
    for (uint32_t op : opcodes) {
        for (uint32_t count : t7counts) {
            const uint32_t h = ib_type7_header(op, count);
            CHECK(h != 0u);
            CHECK(((h >> 28) & 0xfu) == 7u);
            CHECK((h & 0x3fffu) == count);
            CHECK(((h >> 16) & 0x7fu) == op);
            CHECK((popcount32(h & 0xffffu) & 1u) == 1u);
            CHECK((popcount32(((h >> 16) & 0x7fu) | (((h >> 23) & 1u) << 7)) & 1u) == 1u);
        }
    }

    // Refusals: never a "best effort" header.
    CHECK(ib_type4_header(0x40000u, 1u) == 0u);          // register index > 18 bits
    CHECK(ib_type4_header(0u, 0u) == 0u);                // zero values
    CHECK(ib_type4_header(0u, 128u) == 0u);              // > 127 values
    CHECK(ib_type4_header(0x3ffffu, 2u) == 0u);           // register sequence would wrap
    CHECK(ib_type4_header(0x3fffeu, 2u) != 0u);           // exact fit is allowed
    CHECK(ib_type7_header(128u, 0u) == 0u);              // opcode > 7 bits
    CHECK(ib_type7_header(0u, 0x4000u) == 0u);           // > 16383 values
    CHECK(ib_type7_header(0x7fu, 0x3fffu) != 0u);        // both maxima still encodable
}

void test_decode_rebuild_and_compare() {
    const uint32_t good = ib_type7_header(0x47u, 2u);
    const uint32_t stream_ok[] = {good, 0x10000000u, 0x00000004u};
    IbPacket packets[2];
    IbValidateResult r = ib_validate(stream_ok, 3u, packets, 2u);
    CHECK(r.status == IbValidateStatus::Ok);
    CHECK(r.packets == 1u);
    CHECK(packets[0].type == 7u);
    CHECK(packets[0].identifier == 0x47u);
    CHECK(packets[0].payload_words == 2u);
    CHECK(packets[0].header_word == 0u);

    // Flip the type-7 count parity bit: the word stays "parseable" but must be refused.
    uint32_t bad_parity[] = {good ^ 0x8000u, 0x10000000u, 0x00000004u};
    r = ib_validate(bad_parity, 3u, packets, 2u);
    CHECK(r.status == IbValidateStatus::InvalidHeader);
    CHECK(r.bad_word == 0u);

    // Wrong type nibble (5 is not a PM4 packet type).
    uint32_t bad_type[] = {good ^ 0x20000000u, 0x10000000u, 0x00000004u};
    r = ib_validate(bad_type, 3u, packets, 2u);
    CHECK(r.status == IbValidateStatus::InvalidHeader);

    // A bad header that is *not* the first word must report the exact word index, so the caller
    // can locate the fault without re-walking the stream.
    uint32_t late_bad[] = {ib_type7_header(0x12u, 0u), ib_type7_header(0x12u, 0u) ^ 0x8000u};
    r = ib_validate(late_bad, 2u, packets, 2u);
    CHECK(r.status == IbValidateStatus::InvalidHeader);
    CHECK(r.bad_word == 1u);
    CHECK(r.packets == 0u);

    // Type-4 with flipped register parity bit.
    uint32_t t4[] = {0u, 0u};
    t4[0] = ib_type4_header(0x8800u, 1u) ^ (1u << 27);
    r = ib_validate(t4, 2u, packets, 2u);
    CHECK(r.status == IbValidateStatus::InvalidHeader);

    // Type-4 declaring 2 values but carrying 3: still valid (extra word starts a new packet),
    // so use the declared-count mismatch instead.
    uint32_t t4_short[] = {ib_type4_header(0x8800u, 3u), 0x11u, 0x22u};
    r = ib_validate(t4_short, 3u, packets, 2u);
    CHECK(r.status == IbValidateStatus::Truncated);
    CHECK(r.bad_word == 0u);
}

void test_truncation_capacity_argument() {
    IbPacket packets[2];
    IbValidateResult r = ib_validate(nullptr, 0u, nullptr, 0u);
    CHECK(r.status == IbValidateStatus::Ok);
    CHECK(r.packets == 0u);

    r = ib_validate(nullptr, 3u, nullptr, 0u);
    CHECK(r.status == IbValidateStatus::InvalidArgument);

    const uint32_t stream[] = {ib_type7_header(0x12u, 0u), ib_type7_header(0x12u, 0u)};
    // A pure validity check (no plan requested) still refuses a stream that cannot fit the
    // caller's zero-capacity output.
    CHECK(ib_validate(stream, 2u, nullptr, 0u).status == IbValidateStatus::Capacity);
    r = ib_validate(stream, 2u, packets, 1u);
    CHECK(r.status == IbValidateStatus::Capacity);
    CHECK(r.packets == 0u);

    // Output untouched on failure.
    IbPacket sentinel[2];
    sentinel[0].type = 0xdeadbeefu;
    sentinel[1].type = 0xcafef00du;
    r = ib_validate(stream, 2u, sentinel, 1u);
    CHECK(r.status == IbValidateStatus::Capacity);
    CHECK(sentinel[0].type == 0xdeadbeefu);
    CHECK(sentinel[1].type == 0xcafef00du);

    // Input is immutable.
    uint32_t copy[2];
    std::memcpy(copy, stream, sizeof(stream));
    r = ib_validate(stream, 2u, packets, 2u);
    CHECK(r.status == IbValidateStatus::Ok);
    CHECK(std::memcmp(copy, stream, sizeof(stream)) == 0);
    CHECK(r.packets == 2u);

    // Status names are stable for diagnosis output.
    CHECK(std::strcmp(ib_validate_status_name(IbValidateStatus::Ok), "Ok") == 0);
    CHECK(std::strcmp(ib_validate_status_name(IbValidateStatus::Truncated), "Truncated") == 0);
}

void test_mesa_golden_fragments() {
    // PCM_START / fast-store bracket material as emitted by Mesa (captured in the T2.7 golden).
    const auto pred = parse_hex("70b98003 82000000 000000c0 00000040");
    CHECK(pred.size() == 4u);
    IbPacket p[4];
    IbValidateResult r = ib_validate(pred.data(), pred.size(), p, 4u);
    CHECK(r.status == IbValidateStatus::Ok);
    CHECK(r.packets == 1u);
    CHECK(p[0].type == 7u && p[0].identifier == 0x39u && p[0].payload_words == 3u);

    // unit_lrz_after_bv: CP_COND_REG_EXEC(PRED_TEST|CB_ENABLED, DWORDS=2){CP_EVENT_WRITE7}.
    const auto bracket = parse_hex("70c70002 10080000 00000002 70460001 00000026");
    IbValidateResult r2 = ib_validate(bracket.data(), bracket.size(), p, 4u);
    CHECK(r2.status == IbValidateStatus::Ok);
    CHECK(r2.packets == 2u);
    CHECK(p[0].payload_words == 2u && p[0].identifier == 0x47u);
    CHECK(p[1].identifier == 0x46u); /* CP_EVENT_WRITE7 (LRZ_CACHE_FLUSH) */

    // A body whose DWORDS field is larger than the words actually present must be refused —
    // this is exactly the class of bug a dword-for-dword golden comparison cannot see.
    const auto overrun = parse_hex("70c70002 10080000 00000002 70460001");
    IbValidateResult r3 = ib_validate(overrun.data(), overrun.size(), p, 4u);
    CHECK(r3.status == IbValidateStatus::Truncated);
    CHECK(r3.bad_word == 3u);
}

void test_emitted_streams_validate() {
    IbLimits limits;
    limits.emit_preamble = false;

    {
        IbWriter w(limits);
        CHECK(w.set_chip(0x44030000u) == EmitStatus::Ok);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_set_pred_mask(w, 0xC0u, 0x40u) == EmitStatus::Ok);
        CHECK(w.end_segment() == EmitStatus::Ok);
        std::vector<IbPacket> packets(w.words().size());
        const IbValidateResult r = ib_validate(w.words().data(), w.words().size(),
                                               packets.data(), packets.size());
        CHECK(r.status == IbValidateStatus::Ok);
        CHECK(r.packets == 1u);
        CHECK(packets[0].identifier == 0x39u);
    }
    {
        // Store envelope: cond_store + FDM fast/slow split, bodies are real PM4 packets.
        A825GmemStorePredPlan plan;
        plan.fast_path_conditional = true;
        plan.cond_store = true;
        plan.gmem_layout_avoid_ccu = true;
        plan.fast_body_dwords = 2u;
        plan.slow_body_dwords = 3u;

        IbWriter w(limits);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        BodyCtx fast{2u, 0u};
        BodyCtx slow{3u, 0u};
        CHECK(emit_a825_gmem_store_pred_envelope(w, plan, fill_body, &fast, fill_body, &slow) ==
              EmitStatus::Ok);
        CHECK(w.word_count() == a825_gmem_store_pred_dwords(plan));
        CHECK(fast.calls == 1u && slow.calls == 1u);
        CHECK(w.end_segment() == EmitStatus::Ok);

        std::vector<IbPacket> packets(w.words().size());
        const IbValidateResult r = ib_validate(w.words().data(), w.words().size(),
                                               packets.data(), packets.size());
        CHECK(r.status == IbValidateStatus::Ok);
        // LOAD_STORE + FAST_STORE + NO_FAST_STORE brackets plus the filler packets.
        CHECK(r.packets == 3u + 2u + 3u);
        CHECK(packets[0].identifier == 0x47u);
        CHECK(packets[1].identifier == 0x47u);
    }
    {
        // Load envelope with a 6-dword body.
        A825GmemLoadPredPlan plan;
        plan.cond_load = true;
        plan.body_dwords = 6u;
        IbWriter w(limits);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        BodyCtx body{6u, 0u};
        CHECK(emit_a825_gmem_load_pred_envelope(w, plan, fill_body, &body) == EmitStatus::Ok);
        CHECK(w.word_count() == a825_gmem_load_pred_dwords(plan));
        CHECK(w.end_segment() == EmitStatus::Ok);
        std::vector<IbPacket> packets(w.words().size());
        const IbValidateResult r = ib_validate(w.words().data(), w.words().size(),
                                               packets.data(), packets.size());
        CHECK(r.status == IbValidateStatus::Ok);
        CHECK(r.packets == 1u + 6u);
    }
    {
        // The writer's own preamble (CP_SET_MARKER) must parse as well.
        IbWriter w;
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(w.nop(3u) == EmitStatus::Ok);
        CHECK(w.end_segment() == EmitStatus::Ok);
        std::vector<IbPacket> packets(w.words().size());
        const IbValidateResult r = ib_validate(w.words().data(), w.words().size(),
                                               packets.data(), packets.size());
        CHECK(r.status == IbValidateStatus::Ok);
        CHECK(r.packets >= 2u);
    }
}

} // namespace

int main() {
    test_header_encoders();
    test_decode_rebuild_and_compare();
    test_truncation_capacity_argument();
    test_mesa_golden_fragments();
    test_emitted_streams_validate();

    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_ib_validate_test: %d checks\n", g_checks);
    return 0;
}
