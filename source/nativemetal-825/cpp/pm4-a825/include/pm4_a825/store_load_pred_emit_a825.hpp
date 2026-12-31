// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) CP_COND_REG_EXEC predicate bodies for GMEM load /
// store, plus the CP_REG_TEST that picks the FAST_STORE / NO_FAST_STORE pair per tile.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan:
//   tu_cs.h:545-552             tu7_set_pred_mask (CP_REG_TEST PRED_UPDATE | SKIP_WAIT_FOR_ME)
//   tu_cs.h:554-558             tu7_set_pred_bit
//   tu_cs.h:496-534             tu_cond_exec_start / tu_cond_exec_end: DWORDS placeholder,
//                               patched at end; an empty body rewinds the 3 header dwords and
//                               the packet disappears
//   tu_cmd_buffer.cc:1828-1833  per-tile FAST_STORE / NO_FAST_STORE selection (one CP_REG_TEST)
//   tu_clear_blit.cc:5694-5721  tu_begin_load_store_cond_exec / tu_end_load_store_cond_exec
//                               (MODE(PRED_TEST) with PRED_BIT left 0 = TU_PREDICATE_LOAD_STORE,
//                               identical for load=true and load=false; the flag only selects
//                               the TU_DEBUG(LOG_SKIP_GMEM_OPS) MEM_TO_MEM probe)
//   tu_clear_blit.cc:6255-6410  tu_store_gmem_attachment A7XX+ envelope
//   tu_clear_blit.cc:5768-5800  tu_load_gmem_attachment cond_exec envelope
//
// The emitter pre-computes every DWORDS field from the plan, so no packet is ever patched and no
// IB word is rewritten. That form is byte-identical to Mesa's placeholder+patch form, including
// the empty-body case (nothing is emitted), which the host oracle
// evidence/T2-store-load-pred/store_load_pred_oracle.cpp verifies by running Mesa's real
// start/end/rewind mechanism.
//
// Deliberate scope limits:
//   * only MODE(PRED_TEST) bodies are emitted; REG_COMPARE / RENDER_MODE / THREAD_MODE brackets
//     carry a different second dword (REG1 / mode mask) and are out of scope here;
//   * the bodies themselves are supplied by the caller (fast store 2D blit from
//     blit_emit_a825, slow path 3D blit, load 2D/3D blit). Those blit sequences, the
//     RB_CLEAR_TARGET switching and the MRT/descriptor state wiring are still open (see
//     docs/GAP-ANALYSIS.md), so this module only guarantees the predicate scaffolding and its
//     exact dword accounting;
//   * the TU_DEBUG(LOG_SKIP_GMEM_OPS) CP_MEM_TO_MEM probe inside
//     tu_begin_load_store_cond_exec is debug-only and not emitted.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/pm4_a825_hw.h"
#include "pm4_a825/vsc_state_emit_a825.hpp" // A825PredicateBit

namespace nm::pm4::a825 {

// Mesa enum compare_mode (adreno_pm4.xml CP_COND_REG_EXEC_0_MODE, bits 28..31).
enum class A825CompareMode : uint32_t {
    PredTest = 1,
    RegCompare = 2,
    RenderMode = 3,
    RegCompareImm = 4,
    ThreadMode = 5,
};

constexpr uint32_t kA825CondExecBracketDwords = 3u;      // hdr + cond flags + DWORDS field
constexpr uint32_t kA825CondExecDwordsFieldMax = 0xFFFFFFu; // CP_COND_REG_EXEC_1_DWORDS bits 0..23
constexpr uint32_t kA825SetPredMaskDwords = 4u;           // CP_REG_TEST hdr + flags + mask + val

// CP_COND_REG_EXEC_0 flags for a PRED_TEST body: MODE(PRED_TEST) | PRED_BIT(bit) << 18.
// pred_bit is the 5-bit PRED_BIT field, i.e. enum tu_predicate_bit (0..7 in Mesa).
inline constexpr uint32_t a825_cond_exec_pred_flags(uint32_t pred_bit) {
    return static_cast<uint32_t>(CP_COND_REG_EXEC_0_MODE(PRED_TEST)) |
           static_cast<uint32_t>(CP_COND_REG_EXEC_0_PRED_BIT(pred_bit & 0x1fu));
}

// Dword count of a bracketed body: 0 when the body is empty (Mesa rewinds the whole packet),
// otherwise the 3-dword header plus the body.
inline constexpr uint32_t a825_cond_exec_dwords(uint32_t body_dwords) {
    return body_dwords == 0u ? 0u : kA825CondExecBracketDwords + body_dwords;
}

// tu7_set_pred_mask: CP_REG_TEST(3) [PRED_UPDATE | SKIP_WAIT_FOR_ME, mask, val].
// Bits of `val` outside `mask` are ignored by the hardware (PRED_REG = (PRED_REG & ~mask) |
// (val & mask)); no extra validation is performed, matching Mesa.
EmitStatus emit_a825_set_pred_mask(IbWriter &writer, uint32_t mask, uint32_t val);

// Body emitter used by the brackets and the composed envelopes. It must write exactly the dword
// count declared next to it; the emitter verifies the delta and reports IoError on a mismatch.
using A825PredBodyFn = EmitStatus (*)(IbWriter &writer, void *ctx);

// tu_cond_exec_start/end around `body` (body_dwords must match what it writes), gated on one
// PRED_TEST bit. body_dwords == 0 emits nothing at all and skips the body, like Mesa's
// empty-body rewind; a null `body` with body_dwords != 0 is refused.
EmitStatus emit_a825_cond_exec_pred(IbWriter &writer, A825PredicateBit bit, uint32_t body_dwords,
                                   A825PredBodyFn body, void *ctx);

// tu_begin_load_store_cond_exec / tu_end_load_store_cond_exec: PRED_TEST with PRED_BIT 0
// (identical for load=true / load=false).
EmitStatus emit_a825_cond_exec_load_store(IbWriter &writer, uint32_t body_dwords,
                                          A825PredBodyFn body, void *ctx);

// fast / slow store selection brackets (PRED_BIT 6 / 7).
EmitStatus emit_a825_cond_exec_fast_store(IbWriter &writer, uint32_t body_dwords,
                                          A825PredBodyFn body, void *ctx);
EmitStatus emit_a825_cond_exec_no_fast_store(IbWriter &writer, uint32_t body_dwords,
                                             A825PredBodyFn body, void *ctx);

// tu_store_gmem_attachment (A7XX+) envelope plan:
//   fast path taken:   [cond_store: PRED_TEST{ [fast_path_conditional: FAST_STORE{fast}]
//                                          [fast_path_conditional: NO_FAST_STORE{slow}] }]
//   fast path skipped: [cond_store: PRED_TEST{ fast }]        (Mesa returns right after it, the
//                                                              slow path is not emitted)
// fast_path_conditional mirrors cmd->state.pass->has_fdm (A7XX+ only), and Mesa asserts
// gmem_layout == TU_GMEM_LAYOUT_AVOID_CCU in that case.
struct A825GmemStorePredPlan {
    bool fast_path_conditional = false;
    bool cond_store = false;
    bool gmem_layout_avoid_ccu = false;
    uint32_t fast_body_dwords = 0;
    uint32_t slow_body_dwords = 0;
};

// Dword count of a bracket that is only emitted when `gated` is set.
inline constexpr uint32_t a825_cond_exec_dwords_if(bool gated, uint32_t body_dwords) {
    return gated ? a825_cond_exec_dwords(body_dwords) : body_dwords;
}

// Exact dword count of emit_a825_gmem_store_pred_envelope for a valid plan: the outer
// LOAD_STORE bracket (when cond_store) around the fast body ([FAST_STORE]-bracketed when
// fast_path_conditional) and, in that same case, the [NO_FAST_STORE]-bracketed slow body.
inline constexpr uint32_t a825_gmem_store_pred_dwords(const A825GmemStorePredPlan &p) {
    const uint32_t fast =
        a825_cond_exec_dwords_if(p.fast_path_conditional, p.fast_body_dwords);
    const uint32_t slow =
        p.fast_path_conditional ? a825_cond_exec_dwords(p.slow_body_dwords) : 0u;
    return a825_cond_exec_dwords_if(p.cond_store, fast + slow);
}

// Emits the store envelope and runs the body emitters inside it. The whole sequence is reserved
// with a single ensure_budget() before anything is written, so a refused plan leaves the IB
// untouched. Refused (InvalidArgument): fast_body_dwords == 0 (Mesa returns before emitting),
// fast_path_conditional with slow_body_dwords == 0, !fast_path_conditional with
// slow_body_dwords != 0, fast_path_conditional without gmem_layout_avoid_ccu, a body or the
// outer DWORDS exceeding 24 bits, or a null emitter for a body that will run.
EmitStatus emit_a825_gmem_store_pred_envelope(IbWriter &writer, const A825GmemStorePredPlan &plan,
                                              A825PredBodyFn fast_body, void *fast_ctx,
                                              A825PredBodyFn slow_body, void *slow_ctx);

// tu_load_gmem_attachment envelope: [cond_load: PRED_TEST{body}] (no fast/slow split on load).
struct A825GmemLoadPredPlan {
    bool cond_load = false;
    uint32_t body_dwords = 0;
};

inline constexpr uint32_t a825_gmem_load_pred_dwords(const A825GmemLoadPredPlan &p) {
    return a825_cond_exec_dwords(p.body_dwords);
}

// Refused (InvalidArgument): body_dwords == 0 (Mesa returns before emitting), body_dwords beyond
// 24 bits, or a null emitter.
EmitStatus emit_a825_gmem_load_pred_envelope(IbWriter &writer, const A825GmemLoadPredPlan &plan,
                                             A825PredBodyFn body, void *ctx);

} // namespace nm::pm4::a825
