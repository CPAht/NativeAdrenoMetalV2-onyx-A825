// SPDX-License-Identifier: BSD-2-Clause-Patent
// IB statistics for A825 IBs — see include/pm4_a825/ib_stats_a825.hpp for the transcription notes.
#include "pm4_a825/ib_stats_a825.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace nm::pm4::a825 {
namespace {

// CP_* type-7 opcode names, index = opcode. Generated from registers/adreno_pm4.xml.h (the enum
// this repo pins); a nullptr entry means the enum has no name for that number, not that the opcode
// is invalid. The opcode field itself is 7 bits wide -- bits 22:16 -- with bit 23 carrying its odd
// parity bit, which is why a header word such as 0x70dc0010 decodes to opcode 0x5c and not 0xdc.
// Several numbers are aliases in the enum (92 = CP_WAIT_UNTIL_READ / CP_CONTEXT_REG_BUNCH,
// 70 = CP_EVENT_WRITE / CP_EVENT_WRITE7); the table names the one this repo emits.
const char *kType7OpcodeNames[kA825Type7OpcodeCount] = {
    /* 0x00 */ nullptr,
    /* 0x01 */ "CP_SET_THREAD_BR",
    /* 0x02 */ "CP_SET_THREAD_BV",
    /* 0x03 */ "CP_SET_THREAD_BOTH",
    /* 0x04 */ nullptr,
    /* 0x05 */ nullptr,
    /* 0x06 */ nullptr,
    /* 0x07 */ nullptr,
    /* 0x08 */ nullptr,
    /* 0x09 */ nullptr,
    /* 0x0a */ nullptr,
    /* 0x0b */ nullptr,
    /* 0x0c */ nullptr,
    /* 0x0d */ nullptr,
    /* 0x0e */ nullptr,
    /* 0x0f */ nullptr,
    /* 0x10 */ "CP_NOP",
    /* 0x11 */ "CP_RECORD_PFP_TIMESTAMP",
    /* 0x12 */ "CP_WAIT_MEM_WRITES",
    /* 0x13 */ "CP_WAIT_FOR_ME",
    /* 0x14 */ "CP_WAIT_MEM_GTE",
    /* 0x15 */ "CP_GLOBAL_TIMESTAMP",
    /* 0x16 */ "CP_LOCAL_TIMESTAMP",
    /* 0x17 */ "CP_THREAD_CONTROL",
    /* 0x18 */ "CP_RESOURCE_LIST",
    /* 0x19 */ "CP_DRAW_PRED_ENABLE_GLOBAL",
    /* 0x1a */ "CP_DRAW_PRED_ENABLE_LOCAL",
    /* 0x1b */ "CP_BV_BR_COUNT_OPS",
    /* 0x1c */ "CP_PREEMPT_ENABLE",
    /* 0x1d */ "CP_SKIP_IB2_ENABLE_GLOBAL",
    /* 0x1e */ "CP_PREEMPT_TOKEN",
    /* 0x1f */ "CP_RESET_CONTEXT_STATE",
    /* 0x20 */ nullptr,
    /* 0x21 */ "CP_REG_RMW",
    /* 0x22 */ "CP_DRAW_INDX",
    /* 0x23 */ "CP_VIZ_QUERY",
    /* 0x24 */ "CP_DRAW_AUTO",
    /* 0x25 */ "CP_SET_STATE",
    /* 0x26 */ "CP_WAIT_FOR_IDLE",
    /* 0x27 */ "CP_IM_LOAD",
    /* 0x28 */ "CP_DRAW_INDIRECT",
    /* 0x29 */ "CP_DRAW_INDX_INDIRECT",
    /* 0x2a */ "CP_DRAW_INDIRECT_MULTI",
    /* 0x2b */ "CP_IM_LOAD_IMMEDIATE",
    /* 0x2c */ "CP_IM_STORE",
    /* 0x2d */ "CP_SET_CONSTANT",
    /* 0x2e */ "CP_LOAD_CONSTANT_CONTEXT",
    /* 0x2f */ "CP_SET_BIN_DATA",
    /* 0x30 */ "CP_LOAD_STATE",
    /* 0x31 */ "CP_RUN_OPENCL",
    /* 0x32 */ "CP_COND_INDIRECT_BUFFER_PFD",
    /* 0x33 */ "CP_EXEC_CS",
    /* 0x34 */ "CP_DRAW_INDX_BIN",
    /* 0x35 */ "CP_DRAW_INDX_2_BIN",
    /* 0x36 */ "CP_DRAW_INDX_2",
    /* 0x37 */ "CP_INDIRECT_BUFFER_PFD",
    /* 0x38 */ "CP_DRAW_INDX_OFFSET",
    /* 0x39 */ "CP_REG_TEST",
    /* 0x3a */ "CP_COND_INDIRECT_BUFFER_PFE",
    /* 0x3b */ "CP_INVALIDATE_STATE",
    /* 0x3c */ "CP_WAIT_REG_MEM",
    /* 0x3d */ "CP_MEM_WRITE",
    /* 0x3e */ "CP_REG_TO_MEM",
    /* 0x3f */ "CP_INDIRECT_BUFFER",
    /* 0x40 */ "CP_INTERRUPT",
    /* 0x41 */ "CP_EXEC_CS_INDIRECT",
    /* 0x42 */ "CP_MEM_TO_REG",
    /* 0x43 */ "CP_SET_DRAW_STATE",
    /* 0x44 */ "CP_COND_EXEC",
    /* 0x45 */ "CP_COND_WRITE",
    /* 0x46 */ "CP_EVENT_WRITE7", /* also CP_EVENT_WRITE */
    /* 0x47 */ "CP_COND_REG_EXEC",
    /* 0x48 */ "CP_ME_INIT",
    /* 0x49 */ "CP_MEM_TO_SCRATCH_MEM",
    /* 0x4a */ "CP_SET_SHADER_BASES",
    /* 0x4b */ "CP_SET_DRAW_INIT_FLAGS",
    /* 0x4c */ "CP_SET_BIN",
    /* 0x4d */ "CP_SCRATCH_TO_REG",
    /* 0x4e */ "CP_DRAW_PRED_SET",
    /* 0x4f */ "CP_MEM_WRITE_CNTR",
    /* 0x50 */ "CP_SET_BIN_MASK",
    /* 0x51 */ "CP_SET_BIN_SELECT",
    /* 0x52 */ "CP_WAIT_REG_EQ",
    /* 0x53 */ "CP_WAIT_REG_GTE",
    /* 0x54 */ "CP_CONTEXT_SWITCH",
    /* 0x55 */ "CP_SET_AMBLE",
    /* 0x56 */ "CP_SET_PSEUDO_REG",
    /* 0x57 */ "CP_SET_PSEUDO_REG", /* also CP_INDIRECT_BUFFER_CHAIN */
    /* 0x58 */ "CP_EVENT_WRITE_SHD",
    /* 0x59 */ "CP_EVENT_WRITE_CFL",
    /* 0x5a */ nullptr,
    /* 0x5b */ "CP_EVENT_WRITE_ZPD",
    /* 0x5c */ "CP_CONTEXT_REG_BUNCH", /* also CP_WAIT_UNTIL_READ */
    /* 0x5d */ "CP_WAIT_IB_PFD_COMPLETE",
    /* 0x5e */ "CP_CONTEXT_UPDATE",
    /* 0x5f */ "CP_SET_PROTECTED_MODE",
    /* 0x60 */ nullptr,
    /* 0x61 */ nullptr,
    /* 0x62 */ "CP_WHERE_AM_I",
    /* 0x63 */ "CP_SET_MODE",
    /* 0x64 */ "CP_SET_VISIBILITY_OVERRIDE",
    /* 0x65 */ "CP_SET_MARKER",
    /* 0x66 */ "CP_SET_SECURE_MODE",
    /* 0x67 */ nullptr,
    /* 0x68 */ nullptr,
    /* 0x69 */ "CP_PREEMPT_ENABLE_GLOBAL",
    /* 0x6a */ "CP_PREEMPT_ENABLE_LOCAL",
    /* 0x6b */ "CP_CONTEXT_SWITCH_YIELD",
    /* 0x6c */ "CP_SET_RENDER_MODE",
    /* 0x6d */ "CP_REG_WRITE",
    /* 0x6e */ "CP_COMPUTE_CHECKPOINT",
    /* 0x6f */ "CP_BOOTSTRAP_UCODE",
    /* 0x70 */ "CP_WAIT_TWO_REGS",
    /* 0x71 */ "CP_TEST_TWO_MEMS",
    /* 0x72 */ "CP_REG_TO_MEM_OFFSET_REG",
    /* 0x73 */ "CP_MEM_TO_MEM",
    /* 0x74 */ "CP_WIDE_REG_WRITE",
    /* 0x75 */ "CP_MEMCPY",
    /* 0x76 */ nullptr,
    /* 0x77 */ nullptr,
    /* 0x78 */ "CP_REG_WR_NO_CTXT",
    /* 0x79 */ nullptr,
    /* 0x7a */ nullptr,
    /* 0x7b */ nullptr,
    /* 0x7c */ nullptr,
    /* 0x7d */ nullptr,
    /* 0x7e */ nullptr,
    /* 0x7f */ "CP_FIXED_STRIDE_DRAW_TABLE",
};

} // namespace

const char *a825_ib_stats_status_name(A825IbStatsStatus status) {
    switch (status) {
    case A825IbStatsStatus::Ok: return "ok";
    case A825IbStatsStatus::InvalidArgument: return "invalid-argument";
    case A825IbStatsStatus::Truncated: return "truncated";
    case A825IbStatsStatus::BadHeader: return "bad-header";
    case A825IbStatsStatus::UnsupportedType: return "unsupported-type";
    case A825IbStatsStatus::SumMismatch: return "sum-mismatch";
    }
    return "unknown";
}

const char *a825_pkt_kind_name(A825PktKind kind) {
    switch (kind) {
    case A825PktKind::Type0: return "type0";
    case A825PktKind::Type2: return "type2";
    case A825PktKind::Type4: return "type4";
    case A825PktKind::Type7: return "type7";
    }
    return "unknown";
}

uint32_t a825_pm4_calc_odd_parity_bit(uint32_t val) {
    const uint32_t folded = 0xfu & (val ^ (val >> 4) ^ (val >> 8) ^ (val >> 12) ^ (val >> 16) ^
                                    (val >> 20) ^ (val >> 24) ^ (val >> 28));
    return (0x9669u >> folded) & 1u;
}

bool a825_pkt_is_type0(uint32_t hdr) { return (hdr & 0xC0000000u) == 0u; }
bool a825_pkt_is_type2(uint32_t hdr) { return hdr == 0x80000000u; }
bool a825_pkt_is_type3(uint32_t hdr) {
    return ((hdr & 0xC0000000u) == 0xC0000000u) && ((hdr & 0x80FEu) == 0u);
}
bool a825_pkt_is_type4(uint32_t hdr) {
    return ((hdr & 0xF0000000u) == 0x40000000u) &&
           (((hdr >> 27) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type4_offset(hdr))) &&
           (((hdr >> 7) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type4_size(hdr)));
}
bool a825_pkt_is_type7(uint32_t hdr) {
    return ((hdr & 0xF0000000u) == 0x70000000u) && ((hdr & 0x0F000000u) == 0u) &&
           (((hdr >> 23) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type7_opcode(hdr))) &&
           (((hdr >> 15) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type7_size(hdr)));
}

uint32_t a825_type0_total_dwords(uint32_t hdr) { return ((hdr >> 16) & 0x3FFFu) + 1u; }
uint32_t a825_type4_offset(uint32_t hdr) { return (hdr >> 8) & 0x7FFFFu; }
uint32_t a825_type4_size(uint32_t hdr) { return hdr & 0x7Fu; }
uint32_t a825_type7_opcode(uint32_t hdr) { return (hdr >> 16) & 0x7Fu; }
uint32_t a825_type7_size(uint32_t hdr) { return hdr & 0x3FFFu; }

const char *a825_type7_opcode_name(uint32_t opcode) {
    if (opcode >= kA825Type7OpcodeCount) return nullptr;
    return kType7OpcodeNames[opcode];
}

A825IbStatsResult compute_a825_ib_stats(const uint32_t *words, std::size_t word_count) {
    A825IbStatsResult result{};
    if (words == nullptr && word_count != 0u) {
        result.status = A825IbStatsStatus::InvalidArgument;
        return result;
    }
    A825IbStats &s = result.stats;
    std::size_t i = 0;
    while (i < word_count) {
        const uint32_t hdr = words[i];
        A825PktKind kind = A825PktKind::Type0;
        std::size_t total = 0;
        uint32_t identifier = 0;
        if (a825_pkt_is_type7(hdr)) {
            kind = A825PktKind::Type7;
            total = static_cast<std::size_t>(a825_type7_size(hdr)) + 1u;
            identifier = a825_type7_opcode(hdr);
        } else if (a825_pkt_is_type4(hdr)) {
            kind = A825PktKind::Type4;
            total = static_cast<std::size_t>(a825_type4_size(hdr)) + 1u;
            identifier = a825_type4_offset(hdr);
        } else if (a825_pkt_is_type2(hdr)) {
            kind = A825PktKind::Type2;
            total = 1u;
        } else if (a825_pkt_is_type0(hdr)) {
            kind = A825PktKind::Type0;
            total = a825_type0_total_dwords(hdr);
        } else if (a825_pkt_is_type3(hdr)) {
            result.status = A825IbStatsStatus::UnsupportedType;
            result.bad_word = i;
            return result;
        } else {
            result.status = A825IbStatsStatus::BadHeader;
            result.bad_word = i;
            return result;
        }
        if (total > word_count - i) {
            result.status = A825IbStatsStatus::Truncated;
            result.bad_word = i;
            return result;
        }

        const auto index = static_cast<std::size_t>(kind);
        s.packets += 1u;
        s.packet_count[index] += 1u;
        s.dwords[index] += total;
        s.max_packet_dwords = std::max(s.max_packet_dwords, total);
        if (kind == A825PktKind::Type7) {
            s.type7_opcode_packets[identifier] += 1u;
            s.type7_opcode_dwords[identifier] += total;
            if (identifier == 16u) s.padding_dwords += total; /* CP_NOP */
            if (identifier == 92u) s.crb_payload_dwords += total - 1u; /* CP_CONTEXT_REG_BUNCH */
        } else if (kind == A825PktKind::Type4) {
            const std::size_t values = total - 1u;
            s.type4_value_dwords += values;
            if (identifier >= 0x8000u && identifier <= 0xBFFFu) s.type4_context_value_dwords += values;
        } else {
            s.padding_dwords += total;
        }
        i += total;
    }

    s.total_dwords = word_count;
    if (check_a825_ib_stats_sum(s) != A825IbStatsStatus::Ok) {
        result.status = A825IbStatsStatus::SumMismatch;
        result.bad_word = word_count;
        return result;
    }
    return result;
}

A825IbStatsStatus check_a825_ib_stats_sum(const A825IbStats &stats) {
    std::size_t sum = 0;
    for (uint32_t k = 0; k < kA825PktKindCount; ++k) sum += stats.dwords[k];
    if (sum != stats.total_dwords) {
        return A825IbStatsStatus::SumMismatch;
    }
    return A825IbStatsStatus::Ok;
}

A825IbStatsResult compute_a825_writer_stats(const IbWriter &writer) {
    A825IbStatsResult result =
        compute_a825_ib_stats(writer.words().data(), writer.words().size());
    if (result.status != A825IbStatsStatus::Ok) return result;

    A825IbStats &s = result.stats;
    const std::vector<IbSegment> &segments = writer.segments();
    if (segments.size() > kA825MaxStatSegments) {
        result.status = A825IbStatsStatus::InvalidArgument;
        return result;
    }
    std::size_t segment_sum = 0;
    for (std::size_t k = 0; k < segments.size(); ++k) {
        s.segment_dwords[k] = segments[k].word_count;
        segment_sum += segments[k].word_count;
    }
    s.segment_count = segments.size();
    if (segment_sum != s.total_dwords) {
        result.status = A825IbStatsStatus::SumMismatch;
        return result;
    }

    const std::vector<IbPass> &passes = writer.passes();
    if (passes.size() > kA825MaxStatPasses) {
        result.status = A825IbStatsStatus::InvalidArgument;
        return result;
    }
    std::size_t pass_sum = 0;
    std::size_t previous_end = 0;
    for (std::size_t k = 0; k < passes.size(); ++k) {
        const std::size_t begin = passes[k].word_offset;
        const std::size_t end = begin + passes[k].word_count;
        if (begin < previous_end || end > s.total_dwords) {
            result.status = A825IbStatsStatus::SumMismatch;
            result.bad_word = begin;
            return result;
        }
        previous_end = end;
        s.pass_dwords[k] = passes[k].word_count;
        pass_sum += passes[k].word_count;
    }
    s.pass_count = passes.size();
    s.outside_pass_dwords = s.total_dwords - pass_sum;
    return result;
}

std::string format_a825_ib_stats_line(const A825IbStats &stats) {
    char buf[320];
    const std::size_t t0 = static_cast<std::size_t>(A825PktKind::Type0);
    const std::size_t t2 = static_cast<std::size_t>(A825PktKind::Type2);
    const std::size_t t4 = static_cast<std::size_t>(A825PktKind::Type4);
    const std::size_t t7 = static_cast<std::size_t>(A825PktKind::Type7);
    std::snprintf(buf, sizeof(buf),
                  "dwords=%zu packets=%zu t0=%zu t2=%zu t4=%zu/%zu t7=%zu/%zu max=%zu pads=%zu "
                  "segs=%zu passes=%zu ctx4=%zu crb=%zu",
                  stats.total_dwords, stats.packets, stats.packet_count[t0], stats.packet_count[t2],
                  stats.packet_count[t4], stats.dwords[t4], stats.packet_count[t7],
                  stats.dwords[t7], stats.max_packet_dwords, stats.padding_dwords,
                  stats.segment_count, stats.pass_count, stats.type4_context_value_dwords,
                  stats.crb_payload_dwords);
    return std::string(buf);
}

std::string format_a825_ib_stats(const A825IbStats &stats, const char *case_name) {
    std::string out;
    char buf[320];
    std::snprintf(buf, sizeof(buf), "case %s\n", case_name != nullptr ? case_name : "(unnamed)");
    out += buf;
    std::snprintf(buf, sizeof(buf),
                  "  total dwords=%zu packets=%zu segments=%zu passes=%zu\n", stats.total_dwords,
                  stats.packets, stats.segment_count, stats.pass_count);
    out += buf;
    out += "  kind      packets    dwords\n";
    for (uint32_t k = 0; k < kA825PktKindCount; ++k) {
        std::snprintf(buf, sizeof(buf), "  %-8s%8zu%10zu\n",
                      a825_pkt_kind_name(static_cast<A825PktKind>(k)), stats.packet_count[k],
                      stats.dwords[k]);
        out += buf;
    }
    std::snprintf(buf, sizeof(buf), "  type4 payload dwords=%zu (context-bank=%zu)\n",
                  stats.type4_value_dwords, stats.type4_context_value_dwords);
    out += buf;
    std::snprintf(buf, sizeof(buf), "  CP_CONTEXT_REG_BUNCH payload dwords=%zu (pairs=%zu)\n",
                  stats.crb_payload_dwords, stats.crb_payload_dwords / 2u);
    out += buf;
    std::snprintf(buf, sizeof(buf), "  padding dwords=%zu max packet dwords=%zu\n",
                  stats.padding_dwords, stats.max_packet_dwords);
    out += buf;

    std::vector<uint32_t> opcodes;
    for (uint32_t op = 0; op < kA825Type7OpcodeCount; ++op) {
        if (stats.type7_opcode_packets[op] != 0u) opcodes.push_back(op);
    }
    std::sort(opcodes.begin(), opcodes.end(), [&stats](uint32_t a, uint32_t b) {
        if (stats.type7_opcode_dwords[a] != stats.type7_opcode_dwords[b])
            return stats.type7_opcode_dwords[a] > stats.type7_opcode_dwords[b];
        return a < b;
    });
    out += "  type7 opcodes (descending dwords):\n";
    for (uint32_t op : opcodes) {
        const char *name = a825_type7_opcode_name(op);
        if (name != nullptr) {
            std::snprintf(buf, sizeof(buf), "    0x%02x %-28s %5zu pkts %6zu dwords\n", op, name,
                          stats.type7_opcode_packets[op], stats.type7_opcode_dwords[op]);
        } else {
            std::snprintf(buf, sizeof(buf), "    0x%02x %-28s %5zu pkts %6zu dwords\n", op,
                          "(unnamed)", stats.type7_opcode_packets[op],
                          stats.type7_opcode_dwords[op]);
        }
        out += buf;
    }
    for (std::size_t k = 0; k < stats.segment_count; ++k) {
        std::snprintf(buf, sizeof(buf), "  segment %zu dwords=%zu\n", k, stats.segment_dwords[k]);
        out += buf;
    }
    for (std::size_t k = 0; k < stats.pass_count; ++k) {
        std::snprintf(buf, sizeof(buf), "  pass %zu dwords=%zu\n", k, stats.pass_dwords[k]);
        out += buf;
    }
    std::snprintf(buf, sizeof(buf), "  outside-pass dwords=%zu\n", stats.outside_pass_dwords);
    out += buf;
    return out;
}

} // namespace nm::pm4::a825
