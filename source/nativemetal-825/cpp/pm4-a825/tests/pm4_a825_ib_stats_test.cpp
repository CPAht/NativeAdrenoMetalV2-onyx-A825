// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 IB statistics (T2.11): Mesa's packet-header predicates, stream parse, per-kind /
// per-segment / per-pass volume, opcode histogram, and the refusal paths.
//
// The header words used below are the ones this repo actually emits (48821201 = type4 to 0x8212,
// 70460001 = type7 CP_EVENT_WRITE, 70dc0010 = the 17-dword LRZ context bunch, 70100002 = CP_NOP),
// so a passing test means "the streams we ship parse under Mesa's own predicates".
#include <cstdio>
#include <string>
#include <vector>

#include "pm4_a825/ib_stats_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"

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

A825IbStatsResult parse(const std::vector<uint32_t> &w) {
    return compute_a825_ib_stats(w.data(), w.size());
}

std::size_t kind_index(A825PktKind k) { return static_cast<std::size_t>(k); }

// 1) Mesa predicates accept the four header shapes we emit and reject an even-parity twin.
void run_header_checks() {
    CHECK(a825_pkt_is_type4(0x48821201u)); /* 0x8212 <- 1 value, as emit_a825_lrz_cntl writes */
    CHECK(!a825_pkt_is_type7(0x48821201u));
    CHECK(a825_pkt_is_type7(0x70460001u)); /* CP_EVENT_WRITE(1), the LRZ/CCU event form */
    CHECK(a825_pkt_is_type7(0x70100002u)); /* CP_NOP(2) from IbWriter::nop(2) */
    CHECK(a825_pkt_is_type0(0x00000000u)); /* bare padding dword parses as a 1-dword type0 */
    CHECK(!a825_pkt_is_type0(0x40000000u));
    CHECK(a825_pkt_is_type2(0x80000000u));
    CHECK(!a825_pkt_is_type2(0x80000001u)); /* type2 is exactly one word, not a range */
    CHECK(a825_pkt_is_type3(0xC0000000u));

    /* Field decoders. */
    CHECK(a825_type4_offset(0x48821201u) == 0x8212u);
    CHECK(a825_type4_size(0x48821201u) == 1u);
    CHECK(a825_type7_opcode(0x70460001u) == 0x46u);
    CHECK(a825_type7_size(0x70460001u) == 1u);
    /* 0xdc here is the parity bit (bit 23) plus opcode 0x5c, not an 8-bit opcode: the type-7
     * opcode field is bits 22:16, so a 17-dword CP_CONTEXT_REG_BUNCH header decodes to 0x5c. */
    CHECK(a825_type7_opcode(0x70dc0010u) == 0x5cu);
    CHECK(a825_type7_size(0x70dc0010u) == 16u);
    CHECK(a825_type0_total_dwords(0x00000000u) == 1u);
    CHECK(a825_type0_total_dwords(0x00020000u) == 3u);

    /* The parity bits are load-bearing: clearing them must break the predicate, not just "still
     * parse as something else". Type4 parity lives in bit 27 (register) and bit 7 (size); type7 in
     * bit 23 (opcode) and bit 15 (size). */
    CHECK(!a825_pkt_is_type4(0x48821201u & ~0x08000000u));
    CHECK(!a825_pkt_is_type4(0x48821201u | 0x00000080u)); /* size 1 has parity 0: bit 7 must be 0 */
    CHECK(!a825_pkt_is_type7(0x70460001u | 0x00800000u)); /* opcode 0x46 has parity 0: bit 23 = 0 */
    CHECK(!a825_pkt_is_type7(0x70460001u | 0x00008000u)); /* size 1 has parity 0: bit 15 = 0 */

    /* Parity helper: 0x9669 fold over the four low bits. */
    /* Odd parity: zero folds to bit 0 of 0x9669, which is 1 -- "odd" means the parity bit is set
     * so that the total number of ones is odd. */
    CHECK(a825_pm4_calc_odd_parity_bit(0u) == 1u);
    CHECK(a825_pm4_calc_odd_parity_bit(1u) == 0u);
    CHECK(a825_pm4_calc_odd_parity_bit(2u) == 0u);
    CHECK(a825_pm4_calc_odd_parity_bit(3u) == 1u);

    /* Opcode names come from the pinned enum, and an unnamed number stays unnamed. */
    CHECK(a825_type7_opcode_name(0x10u) != nullptr);
    CHECK(std::string(a825_type7_opcode_name(0x10u)) == "CP_NOP");
    CHECK(a825_type7_opcode_name(0x46u) != nullptr);
    CHECK(std::string(a825_type7_opcode_name(0x46u)) == "CP_EVENT_WRITE7");
    CHECK(a825_type7_opcode_name(0x0u) == nullptr);
    /* Aliases resolve to the name this repo emits, so a CRB-heavy IB is not labelled as a read
     * barrier that it is not. */
    CHECK(a825_type7_opcode_name(0x5cu) != nullptr);
    CHECK(std::string(a825_type7_opcode_name(0x5cu)) == "CP_CONTEXT_REG_BUNCH");
    CHECK(std::string(a825_type7_opcode_name(0x46u)) == "CP_EVENT_WRITE7");
    CHECK(std::string(a825_type7_opcode_name(0x65u)) == "CP_SET_MARKER"); /* preamble 70e50001 */
    CHECK(a825_type7_opcode_name(128u) == nullptr);
    CHECK(std::string(a825_ib_stats_status_name(A825IbStatsStatus::Truncated)) == "truncated");
    CHECK(std::string(a825_pkt_kind_name(A825PktKind::Type7)) == "type7");
}

// 2) Stream-level accounting on hand-built streams.
void run_stream_checks() {
    /* The 17-dword LRZ context bunch: one packet, max packet 17, all of it type4 register values
     * in the context bank. */
    const std::vector<uint32_t> bunch = {0x70dc0010u, 0x00008104u, 0x23456000u, 0x00008105u,
                                         0x00000001u, 0x00008108u, 0x00010008u, 0x00008106u,
                                         0x00000000u, 0x00008107u, 0x00000001u, 0x0000810fu,
                                         0x00000001u, 0x00008101u, 0x00008000u, 0x00008110u,
                                         0x00000100u};
    const A825IbStatsResult crb = parse(bunch);
    CHECK(crb.status == A825IbStatsStatus::Ok);
    CHECK(crb.stats.total_dwords == 17u);
    CHECK(crb.stats.packets == 1u);
    CHECK(crb.stats.packet_count[kind_index(A825PktKind::Type7)] == 1u);
    CHECK(crb.stats.type7_opcode_packets[0x5cu] == 1u);
    CHECK(crb.stats.type7_opcode_dwords[0x5cu] == 17u);
    CHECK(crb.stats.max_packet_dwords == 17u);
    CHECK(crb.stats.padding_dwords == 0u);
    /* The 16 payload dwords are register/value pairs of the bunch, not type-4 writes. */
    CHECK(crb.stats.crb_payload_dwords == 16u);
    CHECK(crb.stats.type4_value_dwords == 0u);

    /* Mixed stream: type0 padding, type2, type4 pair, type7 event, CP_NOP. */
    const std::vector<uint32_t> mixed = {0x00000000u, 0x80000000u, 0x48821201u, 0x00001193u,
                                         0x40810b01u, 0x00000003u, 0x70460001u, 0x00000024u,
                                         0x70100002u, 0x00000000u, 0x00000000u};
    const A825IbStatsResult mx = parse(mixed);
    CHECK(mx.status == A825IbStatsStatus::Ok);
    CHECK(mx.stats.total_dwords == mixed.size());
    CHECK(mx.stats.packets == 6u);
    CHECK(mx.stats.packet_count[kind_index(A825PktKind::Type0)] == 1u);
    CHECK(mx.stats.packet_count[kind_index(A825PktKind::Type2)] == 1u);
    CHECK(mx.stats.packet_count[kind_index(A825PktKind::Type4)] == 2u);
    CHECK(mx.stats.packet_count[kind_index(A825PktKind::Type7)] == 2u);
    CHECK(mx.stats.dwords[kind_index(A825PktKind::Type0)] == 1u);
    CHECK(mx.stats.dwords[kind_index(A825PktKind::Type2)] == 1u);
    CHECK(mx.stats.dwords[kind_index(A825PktKind::Type4)] == 4u);
    CHECK(mx.stats.dwords[kind_index(A825PktKind::Type7)] == 5u);
    CHECK(mx.stats.type4_value_dwords == 2u); /* one value dword per single-register packet */
    CHECK(mx.stats.type4_context_value_dwords == 2u);
    /* padding = type0 (1) + type2 (1) + CP_NOP packet (1 header + 2 payload). */
    CHECK(mx.stats.padding_dwords == 5u);
    CHECK(mx.stats.max_packet_dwords == 3u);
    CHECK(mx.stats.type7_opcode_packets[0x46u] == 1u);
    CHECK(mx.stats.type7_opcode_packets[0x10u] == 1u);

    /* A non-context register write (0x0000..0x7FFF) must not be counted as context-bank. */
    /* A valid type4 header for a plain register (0x1234) rather than a context-bank one. */
    const std::vector<uint32_t> low_reg = {0x40123401u, 0x00000000u};
    const A825IbStatsResult lr = parse(low_reg);
    CHECK(lr.status == A825IbStatsStatus::Ok);
    CHECK(lr.stats.type4_value_dwords == 1u);
    CHECK(lr.stats.type4_context_value_dwords == 0u);

    /* Empty stream is a valid, empty statistic; a null buffer with a length is not. */
    const A825IbStatsResult empty = compute_a825_ib_stats(nullptr, 0u);
    CHECK(empty.status == A825IbStatsStatus::Ok);
    CHECK(empty.stats.total_dwords == 0u);
    CHECK(empty.stats.packets == 0u);
    const A825IbStatsResult null_sized = compute_a825_ib_stats(nullptr, 4u);
    CHECK(null_sized.status == A825IbStatsStatus::InvalidArgument);

    /* Refusals carry the first offending word index. */
    /* size 15 needs bit 15 set (odd parity of 15), otherwise the header is not a packet at all:
     * 0x7046800f claims 16 dwords in a 2-dword buffer. */
    const std::vector<uint32_t> truncated = {0x7046800fu, 0x00000000u};
    const A825IbStatsResult tr = parse(truncated);
    CHECK(tr.status == A825IbStatsStatus::Truncated);
    CHECK(tr.bad_word == 0u);

    const std::vector<uint32_t> bad_parity = {0x48821201u, 0x00000000u, 0x48821201u & ~0x08000000u};
    const A825IbStatsResult bp = parse(bad_parity);
    CHECK(bp.status == A825IbStatsStatus::BadHeader);
    CHECK(bp.bad_word == 2u);

    const std::vector<uint32_t> legacy = {0xC0000000u};
    const A825IbStatsResult lg = parse(legacy);
    CHECK(lg.status == A825IbStatsStatus::UnsupportedType);
    CHECK(lg.bad_word == 0u);

    /* A truncated packet must not have been half-counted: the report is abandoned whole. */
    CHECK(tr.stats.packets == 0u);
    CHECK(tr.stats.total_dwords == 0u);
}

// 2b) Field widths that only a wide or foreign packet exposes. Each of these header words was
// computed with Mesa's own encoders (pm4_pkt4_hdr / pm4_pkt7_hdr); they are here because a decoder
// mask that is one bit too narrow still parses every stream this repo emits today.
void run_wide_field_checks() {
    /* A type-0 header with bit 29 set: still type 0 (the predicate only looks at bits 31:30), and
     * that bit is part of the size field, so the packet is 8193 dwords long. */
    std::vector<uint32_t> wide_type0 = {0x20000000u};
    wide_type0.insert(wide_type0.end(), 8192u, 0u);
    const A825IbStatsResult t0 = parse(wide_type0);
    CHECK(t0.status == A825IbStatsStatus::Ok);
    CHECK(t0.stats.packet_count[kind_index(A825PktKind::Type0)] == 1u);
    CHECK(t0.stats.total_dwords == 8193u);
    CHECK(t0.stats.padding_dwords == 8193u);

    /* A type-3 word carrying bit 0 is still a type-3 header under Mesa's payload mask (0x80FE),
     * which is why the walker refuses the type outright instead of decoding it. */
    const std::vector<uint32_t> type3_low_bit = {0xC0000001u};
    const A825IbStatsResult t3 = parse(type3_low_bit);
    CHECK(t3.status == A825IbStatsStatus::UnsupportedType);

    /* Type-4 register index is read as 19 bits (0x7FFFF) even though the encoder writes 18: a
     * foreign stream can carry bit 18, and dropping it would turn a valid packet into a parity
     * failure. */
    const std::vector<uint32_t> wide_reg = {0x44000001u, 0x00000000u};
    CHECK(a825_pkt_is_type4(wide_reg[0]));
    CHECK(a825_type4_offset(wide_reg[0]) == 0x40000u);
    const A825IbStatsResult wr = parse(wide_reg);
    CHECK(wr.status == A825IbStatsStatus::Ok);
    CHECK(wr.stats.packets == 1u);

    /* A 65-value register packet: the type-4 size field is 7 bits, so 0x41 must not be truncated
     * to 0x01. */
    std::vector<uint32_t> wide_size = {0x401234c1u};
    wide_size.insert(wide_size.end(), 65u, 0u);
    CHECK(a825_type4_size(wide_size[0]) == 0x41u);
    const A825IbStatsResult ws = parse(wide_size);
    CHECK(ws.status == A825IbStatsStatus::Ok);
    CHECK(ws.stats.total_dwords == 66u);
    CHECK(ws.stats.max_packet_dwords == 66u);
    CHECK(ws.stats.packet_count[kind_index(A825PktKind::Type4)] == 1u);

    /* A maximum-size type-7 packet: 0x3FFF payload dwords, 16384 in total. */
    std::vector<uint32_t> huge = {0x7010bfffu};
    huge.insert(huge.end(), 16383u, 0u);
    CHECK(a825_type7_size(huge[0]) == 0x3FFFu);
    const A825IbStatsResult hg = parse(huge);
    CHECK(hg.status == A825IbStatsStatus::Ok);
    CHECK(hg.stats.total_dwords == 16384u);
    CHECK(hg.stats.max_packet_dwords == 16384u);
    CHECK(hg.stats.padding_dwords == 16384u); /* CP_NOP with a full payload */

    /* Bits 27:24 of a type-7 header are reserved and must be zero: carrying 0x1 makes the word a
     * non-packet, not a packet with extra bits. */
    const std::vector<uint32_t> reserved = {0x71108000u};
    const A825IbStatsResult rs = parse(reserved);
    CHECK(rs.status == A825IbStatsStatus::BadHeader);
    CHECK(rs.bad_word == 0u);
}

// 2c) The context-bank range is closed at 0xBFFF, the sum cross-check works in both directions,
// and the CP_CONTEXT_REG_BUNCH pair count in the detail report is payload/2.
void run_crosscheck_checks() {
    /* 0xC000 is outside the context bank even though the type-4 offset mask (0x7FFFF) can encode
     * it: widening the upper bound to 0xFFFF would silently reclassify these values. */
    const std::vector<uint32_t> high_reg = {0x48C00001u, 0x00000000u};
    CHECK(a825_pkt_is_type4(high_reg[0]));
    CHECK(a825_type4_offset(high_reg[0]) == 0xC000u);
    const A825IbStatsResult hr = parse(high_reg);
    CHECK(hr.status == A825IbStatsStatus::Ok);
    CHECK(hr.stats.type4_value_dwords == 1u);
    CHECK(hr.stats.type4_context_value_dwords == 0u);

    /* The sum cross-check is usable on a hand-assembled record, and it fires in both directions
     * (too little / too much), not only when the parts fall short of the total. */
    A825IbStats hand;
    hand.dwords[kind_index(A825PktKind::Type0)] = 3u;
    hand.dwords[kind_index(A825PktKind::Type2)] = 4u;
    hand.total_dwords = 7u;
    CHECK(check_a825_ib_stats_sum(hand) == A825IbStatsStatus::Ok);
    hand.total_dwords = 6u;
    CHECK(check_a825_ib_stats_sum(hand) == A825IbStatsStatus::SumMismatch);
    hand.total_dwords = 8u;
    CHECK(check_a825_ib_stats_sum(hand) == A825IbStatsStatus::SumMismatch);
    hand.dwords[kind_index(A825PktKind::Type7)] = 1u;
    hand.total_dwords = 8u;
    CHECK(check_a825_ib_stats_sum(hand) == A825IbStatsStatus::Ok);

    /* 16 payload dwords of a bunch are 8 register/value pairs, and the report says so. */
    const std::vector<uint32_t> bunch = {0x70dc0010u, 0x00008104u, 0x23456000u, 0x00008105u,
                                         0x00000001u, 0x00008108u, 0x00010008u, 0x00008106u,
                                         0x00000000u, 0x00008107u, 0x00000001u, 0x0000810fu,
                                         0x00000001u, 0x00008101u, 0x00008000u, 0x00008110u,
                                         0x00000100u};
    const std::string detail = format_a825_ib_stats(parse(bunch).stats, "crb_detail");
    CHECK(detail.find("CP_CONTEXT_REG_BUNCH payload dwords=16 (pairs=8)") != std::string::npos);
}

// 3) Writer-level: segments, passes, preamble, split.
void run_writer_checks() {
    IbLimits limits = no_preamble();
    limits.max_dwords_per_ib = 16u;
    IbWriter w(limits);
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(w.begin_pass(1u, false) == EmitStatus::Ok);
    CHECK(w.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(w.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(w.end_pass(1u) == EmitStatus::Ok);
    CHECK(w.begin_pass(2u, true) == EmitStatus::Ok);
    const std::pair<uint32_t, uint32_t> pairs[2] = {{0x810au, 0x00010000u}, {0x8212u, 0x00000001u}};
    CHECK(w.context_reg_bunch(pairs, 2) == EmitStatus::Ok);
    CHECK(w.nop(3) == EmitStatus::Ok);
    CHECK(w.end_pass(2u) == EmitStatus::Ok);
    CHECK(w.end_segment() == EmitStatus::Ok);

    CHECK(w.word_count() == 2u + 5u + 4u);
    CHECK(w.passes().size() == 2u);
    CHECK(w.passes()[0].word_offset == 0u);
    CHECK(w.passes()[0].word_count == 2u);
    CHECK(w.passes()[0].unsplittable == false);
    CHECK(w.passes()[1].word_offset == 2u);
    CHECK(w.passes()[1].word_count == 9u);
    CHECK(w.passes()[1].unsplittable == true);

    const A825IbStatsResult st = compute_a825_writer_stats(w);
    CHECK(st.status == A825IbStatsStatus::Ok);
    CHECK(st.stats.total_dwords == 11u);
    CHECK(st.stats.segment_count == 1u);
    CHECK(st.stats.segment_dwords[0] == 11u);
    CHECK(st.stats.pass_count == 2u);
    CHECK(st.stats.pass_dwords[0] == 2u);
    CHECK(st.stats.pass_dwords[1] == 9u);
    CHECK(st.stats.outside_pass_dwords == 0u);
    CHECK(st.stats.max_packet_dwords == 5u);
    CHECK(st.stats.type7_opcode_packets[0x46u] == 2u);
    CHECK(st.stats.type7_opcode_packets[0x10u] == 1u);
    CHECK(st.stats.padding_dwords == 4u);
    /* context_reg_bunch rides a type-7 packet: nothing here is a type-4 context write. */
    CHECK(st.stats.type4_context_value_dwords == 0u);
    CHECK(st.stats.crb_payload_dwords == 4u);

    /* A pass that spans a segment split keeps one span, and the segments split around it. */
    IbLimits split_limits = no_preamble();
    split_limits.max_dwords_per_ib = 8u;
    split_limits.max_segments = 4u;
    IbWriter s(split_limits);
    CHECK(s.begin_segment() == EmitStatus::Ok);
    CHECK(s.begin_pass(1u, false) == EmitStatus::Ok);
    CHECK(s.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok); /* 1 dword */
    CHECK(s.nop(6) == EmitStatus::Ok);                     /* 7 dwords, exactly fills 8 */
    CHECK(s.ensure_budget(2u) == EmitStatus::Ok);          /* opens segment 1 */
    CHECK(s.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(s.end_pass(1u) == EmitStatus::Ok);
    CHECK(s.end_segment() == EmitStatus::Ok);
    CHECK(s.segment_count() == 2u);
    CHECK(s.passes().size() == 1u);
    CHECK(s.passes()[0].word_offset == 0u);
    CHECK(s.passes()[0].word_count == 9u);

    const A825IbStatsResult st2 = compute_a825_writer_stats(s);
    CHECK(st2.status == A825IbStatsStatus::Ok);
    CHECK(st2.stats.total_dwords == 9u);
    CHECK(st2.stats.segment_count == 2u);
    CHECK(st2.stats.segment_dwords[0] == 8u);
    CHECK(st2.stats.segment_dwords[1] == 1u);
    CHECK(st2.stats.pass_dwords[0] == 9u);
    CHECK(st2.stats.outside_pass_dwords == 0u);

    /* Dwords emitted outside any pass are reported separately, not silently attributed. */
    IbWriter o(no_preamble());
    CHECK(o.begin_segment() == EmitStatus::Ok);
    CHECK(o.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(o.begin_pass(4u, false) == EmitStatus::Ok);
    CHECK(o.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(o.end_pass(4u) == EmitStatus::Ok);
    CHECK(o.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(o.end_segment() == EmitStatus::Ok);
    const A825IbStatsResult st3 = compute_a825_writer_stats(o);
    CHECK(st3.status == A825IbStatsStatus::Ok);
    CHECK(st3.stats.pass_dwords[0] == 1u);
    CHECK(st3.stats.outside_pass_dwords == 2u);

    /* Refused begin_pass must not record a span. */
    IbWriter r(no_preamble());
    CHECK(r.begin_segment() == EmitStatus::Ok);
    CHECK(r.begin_pass(0u, false) == EmitStatus::InvalidArgument);
    CHECK(r.passes().empty());
    CHECK(r.begin_pass(1u, false) == EmitStatus::Ok);
    CHECK(r.begin_pass(2u, false) == EmitStatus::InvalidArgument);
    CHECK(r.passes().size() == 1u);
    CHECK(r.end_pass(2u) == EmitStatus::InvalidArgument);
    CHECK(r.passes().size() == 1u);
    CHECK(r.passes()[0].word_count == 0u); /* still open: span not yet closed */
    CHECK(r.end_pass(1u) == EmitStatus::Ok);
    CHECK(r.end_segment() == EmitStatus::Ok);

    /* The preamble is counted like any other packet, so its absence is observable in the stats. */
    IbWriter with_pre; /* default limits: emit_preamble = true */
    CHECK(with_pre.begin_segment() == EmitStatus::Ok);
    CHECK(with_pre.end_segment() == EmitStatus::Ok);
    const A825IbStatsResult pre = compute_a825_writer_stats(with_pre);
    CHECK(pre.status == A825IbStatsStatus::Ok);
    CHECK(pre.stats.total_dwords == 2u);
    CHECK(pre.stats.packets == 1u);
    CHECK(pre.stats.type7_opcode_packets[0x65u] == 1u); /* CP_SET_MARKER, mask 0x7f of 0xe5 */
}

// 4) Report formatting is stable and complete.
void run_format_checks() {
    const std::vector<uint32_t> stream = {0x48821201u, 0x00001193u, 0x70460001u,
                                          0x00000024u, 0x70100002u, 0x00000000u,
                                          0x00000000u};
    const A825IbStatsResult st = parse(stream);
    CHECK(st.status == A825IbStatsStatus::Ok);

    const std::string line = format_a825_ib_stats_line(st.stats);
    CHECK(line.find("dwords=7") != std::string::npos);
    CHECK(line.find("packets=3") != std::string::npos);
    CHECK(line.find("t4=1/2") != std::string::npos);
    CHECK(line.find("t7=2/5") != std::string::npos);
    CHECK(line.find("pads=3") != std::string::npos);
    CHECK(line.find("ctx4=1") != std::string::npos);
    CHECK(line.find("crb=0") != std::string::npos);

    const std::string detail = format_a825_ib_stats(st.stats, "fmt_case");
    CHECK(detail.find("case fmt_case") != std::string::npos);
    CHECK(detail.find("total dwords=7 packets=3") != std::string::npos);
    CHECK(detail.find("CP_EVENT_WRITE7") != std::string::npos);
    CHECK(detail.find("CP_NOP") != std::string::npos);
    CHECK(detail.find("type4 payload dwords=1 (context-bank=1)") != std::string::npos);
    CHECK(detail.find("CP_CONTEXT_REG_BUNCH payload dwords=0 (pairs=0)") != std::string::npos);
    CHECK(detail.find("segment 0 dwords=7") == std::string::npos); /* no writer metadata */
    CHECK(format_a825_ib_stats(st.stats, "fmt_case") == detail);  /* byte-for-byte stable */
    CHECK(format_a825_ib_stats(st.stats, nullptr).find("(unnamed)") != std::string::npos);

    /* Descending dwords: CP_NOP (3 dwords) must be listed before CP_EVENT_WRITE (2). */
    const std::size_t nop_at = detail.find("CP_NOP");
    const std::size_t ev_at = detail.find("CP_EVENT_WRITE7");
    CHECK(nop_at != std::string::npos);
    CHECK(ev_at != std::string::npos);
    CHECK(nop_at < ev_at);

    /* Writer metadata shows up in the detail report. */
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(w.begin_pass(9u, false) == EmitStatus::Ok);
    CHECK(w.pkt7_raw(0x46u, nullptr, 0) == EmitStatus::Ok);
    CHECK(w.end_pass(9u) == EmitStatus::Ok);
    CHECK(w.end_segment() == EmitStatus::Ok);
    const A825IbStatsResult wst = compute_a825_writer_stats(w);
    CHECK(wst.status == A825IbStatsStatus::Ok);
    const std::string wdetail = format_a825_ib_stats(wst.stats, "writer_case");
    CHECK(wdetail.find("segments=1 passes=1") != std::string::npos);
    CHECK(wdetail.find("segment 0 dwords=1") != std::string::npos);
    CHECK(wdetail.find("pass 0 dwords=1") != std::string::npos);
    CHECK(wdetail.find("outside-pass dwords=0") != std::string::npos);
}

} // namespace

int main() {
    run_header_checks();
    run_stream_checks();
    run_wide_field_checks();
    run_crosscheck_checks();
    run_writer_checks();
    run_format_checks();

    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_ib_stats_test: %d checks\n", g_checks);
    return 0;
}
