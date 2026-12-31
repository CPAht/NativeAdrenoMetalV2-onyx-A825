// SPDX-License-Identifier: BSD-2-Clause-Patent
// CP_RESOURCE_LIST emitter. See resource_list_emit_a825.hpp for the Mesa line references.
#include "pm4_a825/resource_list_emit_a825.hpp"

#include "a6xx.xml.h"
#include "adreno_pm4.xml.h"
#include "freedreno_pm4.h"

namespace nm::pm4::a825 {

namespace {

// CP_RESOURCE_LIST lives in adreno_pm4_type3_packets (adreno_pm4.xml.h:317).
constexpr uint8_t kCpResourceList = 24u;
// CP_BV_RESOURCE_0_BASE_ADDR sits at shift 1, so bit0 is free for the WRITE flag and bits 62..63 are
// the encoding; an iova that reaches either would silently overwrite a flag.
constexpr uint64_t kBvAddressLimit = UINT64_C(1) << 62;

bool bv_shape_ok(const A825ResourceListPlan &plan) {
    if (plan.bv_count > 1u || plan.br_count > 1u) return false;
    if (plan.bv_count + plan.br_count != 1u) return false;
    if (plan.bv_count != 0u && plan.bv == nullptr) return false;
    if (plan.br_count != 0u && plan.br == nullptr) return false;
    if (plan.br_overflow_onchip && !plan.br_overflow) return false;
    if (plan.br_overflow_onchip && plan.br_overflow_onchip_addr > 7u) return false;
    return true;
}

uint64_t bv_value(const A825BvResource &res) {
    uint64_t v = res.iova;                       // BASE_ADDR at shift 1
    if (res.write) v |= CP_BV_RESOURCE_0_WRITE;  // bit0
    v |= CP_BV_RESOURCE_0_ENCODING(static_cast<cp_bv_resource_encoding>(res.encoding));
    return v;
}

} // namespace

uint32_t a825_resource_list_dwords(const A825ResourceListPlan &plan) {
    (void)plan;
    return A825_RESOURCE_LIST_PAYLOAD_DWORDS;
}

EmitStatus emit_a825_resource_list(IbWriter &writer, const A825ResourceListPlan &plan) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!bv_shape_ok(plan)) return EmitStatus::InvalidArgument;

    // Local safety checks (not Mesa semantics): bit0 of a BV iova is the WRITE flag, so the address
    // itself must be 2-byte aligned and must stay below the encoding bits.
    if (plan.bv_count != 0u) {
        if ((plan.bv->iova & 1u) != 0u) return EmitStatus::InvalidArgument;
        if (plan.bv->iova >= kBvAddressLimit) return EmitStatus::InvalidArgument;
    }
    if (plan.br_count != 0u && (plan.br->iova & 3u) != 0u) return EmitStatus::InvalidArgument;

    const EmitStatus budget = writer.ensure_budget(1u + A825_RESOURCE_LIST_PAYLOAD_DWORDS);
    if (budget != EmitStatus::Ok) return budget;

    uint32_t payload[A825_RESOURCE_LIST_PAYLOAD_DWORDS] = {};
    if (plan.bv_count == 1u) {
        const uint64_t v = bv_value(*plan.bv);
        payload[0] = 1u; /* BV count: plain literal in Mesa (tu_lrz.cc:497) */
        payload[1] = static_cast<uint32_t>(v);
        payload[2] = static_cast<uint32_t>(v >> 32);
        payload[3] = 0u; /* BR count */
    } else {
        uint32_t br_word = CP_RESOURCE_LIST_BR_0_BR_COUNT(1u);
        if (plan.br_overflow) br_word |= CP_RESOURCE_LIST_BR_0_OVERFLOW;
        if (plan.br_overflow_onchip) {
            br_word |= CP_RESOURCE_LIST_BR_0_OVERFLOW_ONCHIP_ADDR(plan.br_overflow_onchip_addr);
        }
        payload[0] = 0u; /* BV count */
        payload[1] = br_word;
        payload[2] = static_cast<uint32_t>(plan.br->iova);
        payload[3] = static_cast<uint32_t>(plan.br->iova >> 32);
    }
    return writer.pkt7_raw(kCpResourceList, payload, A825_RESOURCE_LIST_PAYLOAD_DWORDS);
}

uint32_t a825_lrz_cb_begin_dwords(const A825LrzCbBeginPlan &plan) {
    uint32_t dwords = 1u + A825_RESOURCE_LIST_PAYLOAD_DWORDS; /* the unconditional BV{LRZ} packet */
    if (plan.reuse_previous_state) dwords += 1u + A825_RESOURCE_LIST_PAYLOAD_DWORDS;
    if (plan.store) dwords += 1u + A825_RESOURCE_LIST_PAYLOAD_DWORDS;
    return dwords;
}

EmitStatus emit_a825_lrz_cb_begin(IbWriter &writer, const A825LrzCbBeginPlan &plan) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if ((plan.fc_iova & 1u) != 0u) return EmitStatus::InvalidArgument;
    if (plan.fc_iova >= kBvAddressLimit) return EmitStatus::InvalidArgument;
    if (plan.reuse_previous_state) {
        if ((plan.lrz_iova & 1u) != 0u) return EmitStatus::InvalidArgument;
        if (plan.lrz_iova >= kBvAddressLimit) return EmitStatus::InvalidArgument;
    }
    if (plan.store && (plan.lrz_iova & 3u) != 0u) return EmitStatus::InvalidArgument;

    const EmitStatus budget = writer.ensure_budget(a825_lrz_cb_begin_dwords(plan));
    if (budget != EmitStatus::Ok) return budget;

    // tu_lrz.cc:496-500: reuse_previous_state -> BV{iova | WRITE}
    if (plan.reuse_previous_state) {
        A825ResourceListPlan p;
        A825BvResource bv;
        bv.iova = plan.lrz_iova;
        bv.write = true;
        bv.encoding = A825BvEncoding::Direct;
        p.bv = &bv;
        p.bv_count = 1u;
        const EmitStatus st = emit_a825_resource_list(writer, p);
        if (st != EmitStatus::Ok) return st;
    }
    // tu_lrz.cc:502-511: store -> BR{overflow, on-chip 5}
    if (plan.store) {
        A825ResourceListPlan p;
        A825BrResource br;
        br.iova = plan.lrz_iova;
        p.br = &br;
        p.br_count = 1u;
        p.br_overflow = true;
        p.br_overflow_onchip = true;
        p.br_overflow_onchip_addr = A825_ONCHIP_CB_RESLIST_OVERFLOW;
        const EmitStatus st = emit_a825_resource_list(writer, p);
        if (st != EmitStatus::Ok) return st;
    }
    // tu_lrz.cc:513-517: always -> BV{fc_iova | ENCODING(LRZ)}
    {
        A825ResourceListPlan p;
        A825BvResource bv;
        bv.iova = plan.fc_iova;
        bv.write = false;
        bv.encoding = A825BvEncoding::Lrz;
        p.bv = &bv;
        p.bv_count = 1u;
        const EmitStatus st = emit_a825_resource_list(writer, p);
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
