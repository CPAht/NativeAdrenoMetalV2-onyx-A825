// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 (Gen8, 0x44030000) CP_RESOURCE_LIST emitter: the BV/BR resource lists that declare to the
// command processor which buffers a bin will write (BV) and which it must not read while another
// bin writes (BR).
//
// Transcribed from Mesa 85fda3b36405 Turnip `tu_lrz.cc`:
//   tu_lrz.cc:487-517  tu_lrz_cb_begin       (three CP_RESOURCE_LIST forms, emitted per command buffer)
//   tu_lrz.cc:948-956  tu_lrz_clear_resource (overflow-onchip form after CP_THREAD_CONTROL(BV))
//   tu_common.h:167-175 TU_ONCHIP_CB_RESLIST_OVERFLOW == 5
//   adreno_pm4.xml      CP_RESOURCE_LIST = 24; CP_BV_RESOURCE_0_WRITE = bit0; BASE_ADDR at shift 1;
//                       ENCODING at shift 62 (BV_RES_LRZ = 2); BR_0_BR_COUNT at shift 0 (24 bits);
//                       BR_0_OVERFLOW = bit31; BR_0_OVERFLOW_ONCHIP_ADDR at shift 24 (3 bits)
//
// Packet shape (Mesa always declares count = 4, so the packet is always 5 words). The two shapes
// are exclusive in Mesa's code, and each one happens to fill the 4 payload dwords exactly:
//   1 BV, 0 BR: [ hdr(CP_RESOURCE_LIST,4), bv_count=1, bv.lo, bv.hi, br_count=0 ]
//               bv.lo/hi = iova | WRITE | ENCODING
//   0 BV, 1 BR: [ hdr(CP_RESOURCE_LIST,4), bv_count=0, br_count|OVERFLOW|ONCHIP, br.lo, br.hi ]
//               BR flags live in the *count* word; the value word is a plain VA.
//
// Honest boundary: Mesa only ever emits exactly one resource per packet (or none, for a no-op it
// never writes), so `bv_count + br_count == 1` is the only accepted shape; anything else is refused
// rather than guessed, because a wider list would need a different declared count and nothing in
// the pinned Mesa proves what the hardware does with it. `write` only exists on BV (the BR
// value word has no WRITE bit in the register database). Alignment checks are local safety checks,
// not Mesa semantics. Nothing here is hardware-verified.
#ifndef NATIVE_METAL_PM4_A825_RESOURCE_LIST_EMIT_A825_HPP
#define NATIVE_METAL_PM4_A825_RESOURCE_LIST_EMIT_A825_HPP

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// enum cp_bv_resource_encoding (adreno_pm4.xml.h:605-610)
enum class A825BvEncoding : uint8_t {
    Direct = 0,
    IndirectRead = 1,
    Lrz = 2,
    IndirectWrite = 3,
};

// TU_ONCHIP_CB_RESLIST_OVERFLOW from tu_common.h enum tu_onchip_addr (0-based: BR timestamp 0,
// BV timestamp 1, BV determination 2, BV disabled 3, barrier 4, reslist overflow 5).
constexpr uint32_t A825_ONCHIP_CB_RESLIST_OVERFLOW = 5u;

struct A825BvResource {
    uint64_t iova = 0;
    bool write = false;               // CP_BV_RESOURCE_0_WRITE
    A825BvEncoding encoding = A825BvEncoding::Direct;
};

struct A825BrResource {
    uint64_t iova = 0;                // plain VA in the BR value word
};

struct A825ResourceListPlan {
    const A825BvResource *bv = nullptr;
    uint32_t bv_count = 0;
    const A825BrResource *br = nullptr;
    uint32_t br_count = 0;
    bool br_overflow = false;                   // CP_RESOURCE_LIST_BR_0_OVERFLOW (bit31)
    bool br_overflow_onchip = false;            // ...OVERFLOW_ONCHIP_ADDR (implies br_overflow)
    uint32_t br_overflow_onchip_addr = A825_ONCHIP_CB_RESLIST_OVERFLOW;
};

// Always 4 payload dwords (1 count word + 64-bit value + 1 count word); the shape decides which
// two of the four words carry the value.
constexpr uint32_t A825_RESOURCE_LIST_PAYLOAD_DWORDS = 4u;
uint32_t a825_resource_list_dwords(const A825ResourceListPlan &plan);

// One CP_RESOURCE_LIST packet, reserved atomically through ensure_budget.
EmitStatus emit_a825_resource_list(IbWriter &writer, const A825ResourceListPlan &plan);

// tu_lrz_cb_begin: (a) reuse_previous_state -> BV{iova|WRITE}, (b) store -> BR overflow-onchip,
// (c) always -> BV{fc_iova|ENCODING(LRZ)}. Packets are emitted in that order, 4 dwords each.
struct A825LrzCbBeginPlan {
    bool reuse_previous_state = false;
    bool store = false;
    uint64_t lrz_iova = 0;
    uint64_t fc_iova = 0;
};

uint32_t a825_lrz_cb_begin_dwords(const A825LrzCbBeginPlan &plan);
EmitStatus emit_a825_lrz_cb_begin(IbWriter &writer, const A825LrzCbBeginPlan &plan);

} // namespace nm::pm4::a825

#endif // NATIVE_METAL_PM4_A825_RESOURCE_LIST_EMIT_A825_HPP
