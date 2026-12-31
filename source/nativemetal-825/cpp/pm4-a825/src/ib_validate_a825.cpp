// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 structural PM4 validator. See ib_validate_a825.hpp for provenance and the two
// inherited properties (rebuild-and-compare decoding, validate-before-write).
#include "pm4_a825/ib_validate_a825.hpp"

namespace nm::pm4::a825 {

namespace {

// Returns 1 when the field's population count is even, so that OR-ing it in makes the total
// population odd — the PM4 parity bit.
uint32_t odd_bit(uint32_t field) {
    uint32_t parity = 1u;
    while (field != 0u) {
        parity ^= 1u;
        field &= field - 1u;
    }
    return parity;
}

IbValidateResult fail(IbValidateStatus status, std::size_t word) {
    IbValidateResult result;
    result.status = status;
    result.packets = 0;
    result.bad_word = word;
    return result;
}

IbValidateStatus decode(uint32_t word, IbPacket *packet) {
    packet->type = word >> 28;
    if (packet->type == 4u) {
        packet->identifier = (word >> 8) & 0x3ffffu;
        packet->payload_words = word & 127u;
        if (ib_type4_header(packet->identifier, packet->payload_words) != word) {
            return IbValidateStatus::InvalidHeader;
        }
    } else if (packet->type == 7u) {
        packet->identifier = (word >> 16) & 0x7fu;
        packet->payload_words = word & 0x3fffu;
        if (ib_type7_header(packet->identifier, packet->payload_words) != word) {
            return IbValidateStatus::InvalidHeader;
        }
    } else {
        return IbValidateStatus::InvalidHeader;
    }
    return IbValidateStatus::Ok;
}

} // namespace

const char *ib_validate_status_name(IbValidateStatus status) {
    switch (status) {
    case IbValidateStatus::Ok: return "Ok";
    case IbValidateStatus::InvalidArgument: return "InvalidArgument";
    case IbValidateStatus::InvalidHeader: return "InvalidHeader";
    case IbValidateStatus::Truncated: return "Truncated";
    case IbValidateStatus::Capacity: return "Capacity";
    }
    return "Unknown";
}

uint32_t ib_type4_header(uint32_t reg, uint32_t count) {
    if (reg > 0x3ffffu || count == 0u || count > 127u) return 0u;
    if (count - 1u > 0x3ffffu - reg) return 0u; /* the register sequence must not wrap */
    return 0x40000000u | count | (odd_bit(count) << 7) | (reg << 8) | (odd_bit(reg) << 27);
}

uint32_t ib_type7_header(uint32_t opcode, uint32_t count) {
    if (opcode > 127u || count > 0x3fffu) return 0u;
    return 0x70000000u | count | (odd_bit(count) << 15) | (opcode << 16) | (odd_bit(opcode) << 23);
}

IbValidateResult ib_validate(const uint32_t *words, std::size_t word_count, IbPacket *out,
                             std::size_t capacity) {
    if (word_count != 0u && words == nullptr) return fail(IbValidateStatus::InvalidArgument, 0);
    if (capacity != 0u && out == nullptr) return fail(IbValidateStatus::InvalidArgument, 0);

    /* Pass 1: validity and packet count only, nothing is written. */
    std::size_t at = 0;
    std::size_t packets = 0;
    while (at < word_count) {
        IbPacket packet;
        const IbValidateStatus st = decode(words[at], &packet);
        if (st != IbValidateStatus::Ok) return fail(st, at);
        /* Subtraction form keeps both the bound check and the next offset overflow-free. */
        if (packet.payload_words > word_count - at - 1u) return fail(IbValidateStatus::Truncated, at);
        at += 1u + packet.payload_words;
        ++packets;
    }
    if (packets > capacity) return fail(IbValidateStatus::Capacity, 0);

    /* Pass 2: emit the plan. The input is immutable and already checked. */
    at = 0;
    std::size_t written = 0;
    while (at < word_count) {
        IbPacket packet;
        (void)decode(words[at], &packet);
        packet.header_word = at;
        out[written++] = packet;
        at += 1u + packet.payload_words;
    }

    IbValidateResult result;
    result.status = IbValidateStatus::Ok;
    result.packets = packets;
    result.bad_word = 0;
    return result;
}

} // namespace nm::pm4::a825
