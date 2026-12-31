// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 CP_COND_REG_EXEC predicate bodies for GMEM load / store — see
// include/pm4_a825/store_load_pred_emit_a825.hpp for the Mesa 85fda3b36405 provenance.
//
// Every entry point validates its arguments and reserves its exact dword count with
// IbWriter::ensure_budget() before writing, so a refused call leaves the IB untouched. DWORDS
// fields are computed up front, never patched; the resulting bytes are identical to Mesa's
// tu_cond_exec_start/end placeholder+patch form (empty bodies emit nothing at all).

#include "pm4_a825/store_load_pred_emit_a825.hpp"

namespace nm::pm4::a825 {
namespace {

// tu_cs.h:496-521: pkt7(CP_COND_REG_EXEC, 2) [cond_flags, DWORDS(body)] followed by the body.
// body_dwords == 0 -> nothing at all (tu_cs.h:521-530 rewinds the empty packet).
EmitStatus seq_cond_exec_pred(IbWriter &writer, uint32_t cond_flags, uint32_t body_dwords) {
    if (body_dwords == 0u) return EmitStatus::Ok;
    if (body_dwords > kA825CondExecDwordsFieldMax) return EmitStatus::InvalidArgument;
    const uint32_t payload[2] = {cond_flags, body_dwords};
    return writer.pkt7(CP_COND_REG_EXEC, payload, 2u);
}

// Runs a body emitter and checks it wrote exactly what the caller declared.
EmitStatus run_body(IbWriter &writer, A825PredBodyFn fn, void *ctx, uint32_t expect_dwords) {
    const uint32_t before = writer.word_count();
    const EmitStatus st = fn(writer, ctx);
    if (st != EmitStatus::Ok) return st;
    if (writer.word_count() - before != expect_dwords) return EmitStatus::IoError;
    return EmitStatus::Ok;
}

EmitStatus emit_cond_exec_bit(IbWriter &writer, A825PredicateBit bit, uint32_t body_dwords,
                              A825PredBodyFn body, void *ctx) {
    const uint32_t total = a825_cond_exec_dwords(body_dwords);
    if (total == 0u) return EmitStatus::Ok;
    if (body == nullptr) return EmitStatus::InvalidArgument;
    if (body_dwords > kA825CondExecDwordsFieldMax) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(total);
    if (st != EmitStatus::Ok) return st;
    st = seq_cond_exec_pred(writer, a825_cond_exec_pred_flags(static_cast<uint32_t>(bit)),
                            body_dwords);
    if (st != EmitStatus::Ok) return st;
    return run_body(writer, body, ctx, body_dwords);
}

bool plan_store_valid(const A825GmemStorePredPlan &plan) {
    if (plan.fast_body_dwords == 0u) return false;               // Mesa returns early
    if (plan.fast_path_conditional) {
        if (plan.slow_body_dwords == 0u) return false;           // slow path always stores
        if (!plan.gmem_layout_avoid_ccu) return false;           // Mesa asserts AVOID_CCU
        if (a825_cond_exec_dwords(plan.fast_body_dwords) > kA825CondExecDwordsFieldMax)
            return false;
        if (a825_cond_exec_dwords(plan.slow_body_dwords) > kA825CondExecDwordsFieldMax)
            return false;
        const uint32_t inner = a825_cond_exec_dwords(plan.fast_body_dwords) +
                               a825_cond_exec_dwords(plan.slow_body_dwords);
        if (inner > kA825CondExecDwordsFieldMax) return false;
        return true;
    }
    if (plan.slow_body_dwords != 0u) return false; // unreachable in Mesa
    return true;
}

} // namespace

EmitStatus emit_a825_set_pred_mask(IbWriter &writer, uint32_t mask, uint32_t val) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825SetPredMaskDwords);
    if (st != EmitStatus::Ok) return st;
    const uint32_t flags = A6XX_CP_REG_TEST_0_PRED_UPDATE | A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME;
    const uint32_t payload[3] = {flags, mask, val};
    return writer.pkt7(CP_REG_TEST, payload, 3u);
}

EmitStatus emit_a825_cond_exec_pred(IbWriter &writer, A825PredicateBit bit, uint32_t body_dwords,
                                   A825PredBodyFn body, void *ctx) {
    return emit_cond_exec_bit(writer, bit, body_dwords, body, ctx);
}

EmitStatus emit_a825_cond_exec_load_store(IbWriter &writer, uint32_t body_dwords,
                                          A825PredBodyFn body, void *ctx) {
    return emit_cond_exec_bit(writer, A825PredicateBit::LoadStore, body_dwords, body, ctx);
}

EmitStatus emit_a825_cond_exec_fast_store(IbWriter &writer, uint32_t body_dwords,
                                          A825PredBodyFn body, void *ctx) {
    return emit_cond_exec_bit(writer, A825PredicateBit::FastStore, body_dwords, body, ctx);
}

EmitStatus emit_a825_cond_exec_no_fast_store(IbWriter &writer, uint32_t body_dwords,
                                             A825PredBodyFn body, void *ctx) {
    return emit_cond_exec_bit(writer, A825PredicateBit::NoFastStore, body_dwords, body, ctx);
}

EmitStatus emit_a825_gmem_store_pred_envelope(IbWriter &writer, const A825GmemStorePredPlan &plan,
                                             A825PredBodyFn fast_body, void *fast_ctx,
                                             A825PredBodyFn slow_body, void *slow_ctx) {
    if (!plan_store_valid(plan)) return EmitStatus::InvalidArgument;
    if (fast_body == nullptr) return EmitStatus::InvalidArgument;
    if (plan.fast_path_conditional && slow_body == nullptr) return EmitStatus::InvalidArgument;

    const uint32_t total = a825_gmem_store_pred_dwords(plan);
    if (total > kA825CondExecDwordsFieldMax) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(total);
    if (st != EmitStatus::Ok) return st;

    /* Body of the outer LOAD_STORE bracket: only the fast path is bracketed when the FDM fast
     * path is unconditional, and the slow path is not emitted at all in that case. */
    const uint32_t core =
        plan.fast_path_conditional
            ? a825_cond_exec_dwords(plan.fast_body_dwords) +
                  a825_cond_exec_dwords(plan.slow_body_dwords)
            : plan.fast_body_dwords;
    const uint32_t outer = plan.cond_store
                               ? a825_cond_exec_pred_flags(
                                     static_cast<uint32_t>(A825PredicateBit::LoadStore))
                               : 0u;

    // tu_begin_load_store_cond_exec: PRED_TEST with PRED_BIT 0.
    st = seq_cond_exec_pred(writer, outer, plan.cond_store ? core : 0u);
    if (st != EmitStatus::Ok) return st;

    // fast path: [FAST_STORE{fast}]
    st = seq_cond_exec_pred(writer,
                            a825_cond_exec_pred_flags(
                                static_cast<uint32_t>(A825PredicateBit::FastStore)),
                            plan.fast_path_conditional ? plan.fast_body_dwords : 0u);
    if (st != EmitStatus::Ok) return st;
    st = run_body(writer, fast_body, fast_ctx, plan.fast_body_dwords);
    if (st != EmitStatus::Ok) return st;

    if (!plan.fast_path_conditional) return EmitStatus::Ok; // Mesa returns here

    // slow path: [NO_FAST_STORE{slow}]
    st = seq_cond_exec_pred(writer,
                            a825_cond_exec_pred_flags(
                                static_cast<uint32_t>(A825PredicateBit::NoFastStore)),
                            plan.slow_body_dwords);
    if (st != EmitStatus::Ok) return st;
    return run_body(writer, slow_body, slow_ctx, plan.slow_body_dwords);
}

EmitStatus emit_a825_gmem_load_pred_envelope(IbWriter &writer, const A825GmemLoadPredPlan &plan,
                                             A825PredBodyFn body, void *ctx) {
    if (plan.body_dwords == 0u) return EmitStatus::InvalidArgument; // Mesa returns early
    if (body == nullptr) return EmitStatus::InvalidArgument;
    const uint32_t total = a825_gmem_load_pred_dwords(plan);
    if (total > kA825CondExecDwordsFieldMax) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(total);
    if (st != EmitStatus::Ok) return st;

    st = seq_cond_exec_pred(writer,
                            a825_cond_exec_pred_flags(
                                static_cast<uint32_t>(A825PredicateBit::LoadStore)),
                            plan.cond_load ? plan.body_dwords : 0u);
    if (st != EmitStatus::Ok) return st;
    return run_body(writer, body, ctx, plan.body_dwords);
}

} // namespace nm::pm4::a825
