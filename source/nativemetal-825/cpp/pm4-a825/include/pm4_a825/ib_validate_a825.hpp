// SPDX-License-Identifier: BSD-2-Clause-Patent
// Structural PM4 validator for A825 IBs — the "does this stream even parse" gate we
// previously lacked (every existing test compares dwords against a golden, which cannot
// catch a header that is well-formed in the golden but malformed by construction).
//
// Semantics transcribed from the MIT-licensed AdrenoPM4 kit of
// insen01/yupei-adreno825-metal-build (kits/AdrenoPM4/AdrenoPM4.c, AdrenoPM4Plan), vendored
// at reference/insen01-yupei-a825/kits/AdrenoPM4/ — see that directory's NOTICE.md.
//
// Two properties are inherited deliberately:
//   1. Rebuild-and-compare decoding: a header word is accepted only if re-encoding the fields
//      decoded out of it reproduces the *same* word. Wrong parity bits, wrong type, or a
//      payload record whose bits carry information outside the field layout are refused
//      instead of silently masked.
//   2. Validating the whole input and the output capacity before writing any record, and
//      reporting the first offending word index.
//
// Structural only: a successful validation authorises nothing — no register write, no
// address, no opcode meaning, no MMIO, no submission, no completion.
#pragma once

#include <cstddef>
#include <cstdint>

namespace nm::pm4::a825 {

enum class IbValidateStatus : uint32_t {
    Ok = 0,
    InvalidArgument = 1,
    InvalidHeader = 2,
    Truncated = 3,
    Capacity = 4,
};

const char *ib_validate_status_name(IbValidateStatus status);

struct IbPacket {
    std::size_t header_word = 0;
    uint32_t type = 0;        /* 4 (register sequence) or 7 (opcode) */
    uint32_t identifier = 0;  /* register index or opcode */
    uint32_t payload_words = 0;
};

struct IbValidateResult {
    IbValidateStatus status = IbValidateStatus::Ok;
    std::size_t packets = 0;
    std::size_t bad_word = 0; /* index of the first offending word, when status != Ok */
};

// Packet header encoders. Mirror the hardware field layout and refuse anything that does not
// fit: type4 takes an 18-bit register index and 1..127 values (with register+count in range),
// type7 takes a 7-bit opcode and 0..16383 values. A return of 0 means "not encodable" (0 is
// never a valid PM4 header word, since the type nibble would be 0).
uint32_t ib_type4_header(uint32_t reg, uint32_t count);
uint32_t ib_type7_header(uint32_t opcode, uint32_t count);

// Validate a whole logical dword stream. `out`/`capacity` receive the packet plan when the
// caller wants it; both may be null/0 for a pure validity check. On any failure `out` is left
// untouched, `packets` is 0 and `bad_word` points at the first offending dword.
IbValidateResult ib_validate(const uint32_t *words, std::size_t word_count,
                             IbPacket *out, std::size_t capacity);

} // namespace nm::pm4::a825
