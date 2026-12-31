// SPDX-License-Identifier: BSD-2-Clause-Patent
// IB statistics for A825 IBs (T2.11): packet-type mix, dword volume, per-segment and per-pass
// volume, plus a type-7 opcode histogram.
//
// The point is not "prettier logs". Every test in this repo compares dwords against a golden; a
// golden that is self-consistently wrong (all tests emitted from the same broken helper) still
// proves nothing about the *stream*. This module re-reads a finished stream with the packet
// header predicates Mesa itself uses to walk a command stream, so it answers three questions no
// golden comparison can: does the stream parse as packets at all, what is its size, and where does
// that size go.
//
// Packet header parsing is transcribed from Mesa src/freedreno/common/freedreno_pm4.h at the repo
// pin (85fda3b36405, MIT):
//   pm4_calc_odd_parity_bit / pkt_is_type0 / pkt_is_type2 / pkt_is_type3 / pkt_is_type4 /
//   pkt_is_type7 / type0_pkt_size / type3_pkt_size / type4_pkt_offset / type4_pkt_size /
//   cp_type7_opcode / type7_pkt_size
// and the CP_TYPE* constants from registers/adreno_pm4.xml.h. The odd-parity helper here is the
// parser's form (0x9669 fold); Mesa's builder form (pm4_odd_parity_bit, ~0x6996) is its complement
// and both agree, which is why a header written by pm4_pkt4_hdr/pm4_pkt7_hdr passes these checks.
//
// Structural accounting only: a successful parse authorises nothing — no register write, no
// address, no opcode meaning, no MMIO, no submission, no completion.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

enum class A825IbStatsStatus : uint32_t {
    Ok = 0,
    InvalidArgument = 1,  /* null buffer with a non-zero length, or too many segments/passes */
    Truncated = 2,        /* a packet header claims more dwords than the stream still has */
    BadHeader = 3,        /* no packet predicate matched (bad type, or an even-parity header) */
    UnsupportedType = 4,  /* type-3 (CP_TYPE3_PKT): legacy, never emitted on the A8XX CP path */
    SumMismatch = 5,      /* per-kind / per-segment / per-pass sums do not add up to the total */
};

const char *a825_ib_stats_status_name(A825IbStatsStatus status);


enum class A825PktKind : uint32_t { Type0 = 0, Type2 = 1, Type4 = 2, Type7 = 3 };
constexpr uint32_t kA825PktKindCount = 4u;
constexpr uint32_t kA825Type7OpcodeCount = 128u;
constexpr uint32_t kA825MaxStatSegments = 32u;
constexpr uint32_t kA825MaxStatPasses = 32u;

const char *a825_pkt_kind_name(A825PktKind kind);

/* --- Mesa packet-header predicates and field decoders --------------------- */
uint32_t a825_pm4_calc_odd_parity_bit(uint32_t val);
bool a825_pkt_is_type0(uint32_t hdr);
bool a825_pkt_is_type2(uint32_t hdr);
bool a825_pkt_is_type3(uint32_t hdr);
bool a825_pkt_is_type4(uint32_t hdr);
bool a825_pkt_is_type7(uint32_t hdr);
uint32_t a825_type0_total_dwords(uint32_t hdr); /* includes the header dword */
/* Type-3 has no length or opcode accessor on purpose: the walker refuses the type before it would
 * decode either field, so a decoder here would be dead code (and untestable, as the T2.11 mutation
 * run showed). Only the predicate is kept, because it is what makes the refusal possible. */
uint32_t a825_type4_offset(uint32_t hdr);
uint32_t a825_type4_size(uint32_t hdr); /* payload dwords; total = size + 1 */
uint32_t a825_type7_opcode(uint32_t hdr);
uint32_t a825_type7_size(uint32_t hdr); /* payload dwords; total = size + 1 */

/* Name of a type-7 opcode (CP_* from adreno_pm4.xml.h), or nullptr when the enum has no name. */
const char *a825_type7_opcode_name(uint32_t opcode);

/* --- aggregates ---------------------------------------------------------- */
struct A825IbStats {
    std::size_t total_dwords = 0;
    std::size_t packets = 0;
    std::size_t packet_count[kA825PktKindCount] = {};
    std::size_t dwords[kA825PktKindCount] = {};
    std::size_t type7_opcode_packets[kA825Type7OpcodeCount] = {};
    std::size_t type7_opcode_dwords[kA825Type7OpcodeCount] = {};
    /* Type-4 payload dwords: all of them, and the subset whose register index is a context-bank
     * register (0x8000..0xBFFF, the range CP_CONTEXT_REG_BUNCH accepts). */
    std::size_t type4_value_dwords = 0;
    std::size_t type4_context_value_dwords = 0;
    /* Payload dwords of CP_CONTEXT_REG_BUNCH (opcode 0x5c) packets. Those pairs -- register, value --
     * are payload of a type-7 packet, not type-4 register packets, so they are counted here and not
     * in type4_value_dwords. Each pair is 2 dwords; the reporter assumes nothing about their
     * alignment beyond that. */
    std::size_t crb_payload_dwords = 0;
    /* Type-0/type-2 packets and CP_NOP (opcode 0x10) type-7 packets, header included: the part of
     * the stream that carries no command. */
    std::size_t padding_dwords = 0;
    std::size_t max_packet_dwords = 0;
    std::size_t segment_count = 0;
    std::size_t segment_dwords[kA825MaxStatSegments] = {};
    std::size_t pass_count = 0;
    std::size_t pass_dwords[kA825MaxStatPasses] = {};
    std::size_t outside_pass_dwords = 0;
};

/* The per-kind sums must add up to total_dwords. Both stream and writer entry points go through
 * here, and it is exposed so a caller that assembles an A825IbStats by hand can validate it. */
A825IbStatsStatus check_a825_ib_stats_sum(const A825IbStats &stats);

struct A825IbStatsResult {
    A825IbStatsStatus status = A825IbStatsStatus::Ok;
    std::size_t bad_word = 0;
    A825IbStats stats{};
};

/* Walk a logical dword stream. Segment/pass breakdowns stay zero. */
A825IbStatsResult compute_a825_ib_stats(const uint32_t *words, std::size_t word_count);

/* Same, plus the segment and pass spans the writer recorded, cross-checked against the total. */
A825IbStatsResult compute_a825_writer_stats(const IbWriter &writer);

/* One machine-parseable line (used by the tests, the probe and the baseline tool):
 *   dwords=<n> packets=<n> t0=<pkts> t2=<pkts> t4=<pkts>/<dwords> t7=<pkts>/<dwords> max=<n>
 *   pads=<n> segs=<n> passes=<n> ctx4=<n>                                              */
std::string format_a825_ib_stats_line(const A825IbStats &stats);

/* Multi-line detail: kind table, type-7 opcode histogram (named, descending by dwords), segments,
 * passes. Deterministic byte-for-byte so it can be diffed as a baseline. */
std::string format_a825_ib_stats(const A825IbStats &stats, const char *case_name);

} // namespace nm::pm4::a825
