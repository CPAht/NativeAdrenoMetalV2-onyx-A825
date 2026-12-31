// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) VSC state handoff PM4 emitter.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan (A8XX path, concurrent binning
// disabled, no LRZ image view):
//   tu_cmd_buffer.cc:283-303   tu_emit_vsc (A7XX+ CP_SET_PSEUDO_REG path)
//   tu_cmd_buffer.cc:261-274   tu_emit_vis_stream_patchpoint (qw placeholder = offset;
//                              callers here pass the resolved VSC BO addresses)
//   tu_cmd_buffer.cc:3585-3590 CP_SKIP_IB2_ENABLE_GLOBAL / CP_SKIP_IB2_ENABLE_LOCAL
//   tu_cmd_buffer.cc:3594-3605 non-binning all-visible REG_A6XX_VSC_CHANNEL_VISIBILITY
//   tu_cmd_buffer.cc:3611-3668 tu6_tile_render_begin VSC state handoff:
//                              CP_REG_TO_MEM(VSC_CHANNEL_VISIBILITY(0), cnt 32) + qw state,
//                              CP_WAIT_MEM_WRITES, CP_WAIT_FOR_ME, [BV: CP_THREAD_CONTROL(BV),
//                              CP_EVENT_WRITE7(DUMMY_EVENT|INC_BV_COUNT),
//                              CP_SET_MARKER(RM7_BIN_VISIBILITY_END)], CP_THREAD_CONTROL(BR),
//                              [CP_BV_BR_COUNT_OPS(PIPE_BR_WAIT_FOR_BV), CP_SET_PSEUDO_REG x3
//                              streams], CP_MEM_TO_SCRATCH_MEM(num_vsc_pipes, 0, qw state)
//   tu_cs.h:538-542            tu7_thread_control (CP_THREAD_CONTROL_0_THREAD only)
//
// Deliberate scope limits:
//   * no concurrent-binning handshake (tu7_emit_concurrent_binning_gmem /
//     tu7_emit_concurrent_binning_sysmem patchpoints): the handoff here matches
//     use_cb == false;
//   * tu_lrz_after_bv() between CP_THREAD_CONTROL(BV) and the BV-done event is skipped
//     because this port emits the no-LRZ-image form (it would wrap an LRZ_CACHE_FLUSH
//     event in CP_COND_REG_EXEC(PRED_TEST, TU_PREDICATE_CB_ENABLED));
//   * user visibility override (CP_SET_VISIBILITY_OVERRIDE / CP_SET_MODE) sits outside
//     this block in Mesa (binning pass / tile select) and is already emitted by
//     gmem_emit_a825;
//   * LRZ predicates after the handoff (tu_lrz_before_tiles) are out of scope.
//
// All functions validate every argument and reserve the exact dword count with
// IbWriter::ensure_budget() *before* writing, so a refused call leaves the IB untouched.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/pm4_a825_hw.h"

namespace nm::pm4::a825 {

// Exact dword counts of each emitted sequence (segment preamble excluded).
constexpr uint32_t kA825VscStateSaveDwords = 4u;     // CP_REG_TO_MEM (hdr + reg/cnt + qw)
constexpr uint32_t kA825VscSyncDwords = 2u;          // CP_WAIT_MEM_WRITES + CP_WAIT_FOR_ME
constexpr uint32_t kA825ThreadControlDwords = 2u;    // CP_THREAD_CONTROL
constexpr uint32_t kA825BvDoneEventDwords = 4u;      // CP_EVENT_WRITE7(INC_BV_COUNT) + CP_SET_MARKER
constexpr uint32_t kA825BvBrCountOpDwords = 2u;      // CP_BV_BR_COUNT_OPS
constexpr uint32_t kA825VscPseudoDwords = 10u;       // CP_SET_PSEUDO_REG hdr + 3 x (pseudo, lo, hi)
constexpr uint32_t kA825VscStateRestoreDwords = 5u;  // CP_MEM_TO_SCRATCH_MEM (hdr + count, offset, qw)
constexpr uint32_t kA825SkipIb2Dwords = 2u;          // CP_SKIP_IB2_ENABLE_GLOBAL/LOCAL
// Composed handoff (tu6_tile_render_begin, vsc->binning_possible, use_cb=false):
//   save(4) + sync(2) + [thread(BV) 2 + bv_done 4] + thread(BR) 2 + [count_op 2 + pseudo 10]
//   + restore(5)
constexpr uint32_t kA825VscHandoffHwDwords = 31u;
constexpr uint32_t kA825VscHandoffNoHwDwords = 13u;
// Mesa literal CP_REG_TO_MEM_0_CNT(32) in tu6_tile_render_begin (== num_vsc_pipes on FD825).
constexpr uint32_t kA825VscStateSaveCount = 32u;

// Mesa enum cp_thread.
enum class A825Thread : uint32_t {
    Br = 1,
    Bv = 2,
    Both = 3,
};

// Mesa enum pipe_count_op.
enum class A825PipeCountOp : uint32_t {
    ClearBvBr = 1,
    SetBrOffset = 2,
    BrWaitForBv = 3,
    BvWaitForBr = 4,
};

// Resolved VSC BO addresses (Mesa emits these as patchpoints resolved to bo iova + offset).
//   state_addr : vsc_bo iova + vsc_state_offset          (CP_REG_TO_MEM / scratch source)
//   draw_base  : vsc_bo iova + vsc_draw_strm_offset      (VSC_PIPE_DATA_DRAW_BASE)
//   size_base  : vsc_bo iova + vsc_draw_strm_size_offset (VSC_SIZE_BASE)
//   prim_base  : vsc_bo iova + vsc_prim_strm_offset      (VSC_PIPE_DATA_PRIM_BASE)
struct A825VscHandoffAddrs {
    uint64_t state_addr = 0;
    uint64_t draw_base = 0;
    uint64_t size_base = 0;
    uint64_t prim_base = 0;
};

// Non-binning path (tu6_tile_render_begin else-branch when vsc->binning_possible):
// pkt4 write of REG_A6XX_VSC_CHANNEL_VISIBILITY(0) with pipe_count dwords of ~0.
// pipe_count in 1..32 (vsc->pipe_count.width * vsc->pipe_count.height).
EmitStatus emit_a825_vsc_mark_all_visible(IbWriter &writer, uint32_t pipe_count);

// CP_REG_TO_MEM: payload[0] = REG_A6XX_VSC_CHANNEL_VISIBILITY(0) | CNT(32), then qw state_addr.
EmitStatus emit_a825_vsc_state_save(IbWriter &writer, uint64_t state_addr);

// CP_WAIT_MEM_WRITES (0 payload) + CP_WAIT_FOR_ME (0 payload).
EmitStatus emit_a825_vsc_sync(IbWriter &writer);

// CP_THREAD_CONTROL (tu7_thread_control or tu7_set_thread_br_patchpoint emission form):
// payload = THREAD(thread) [| CONCURRENT_BIN_DISABLE].
EmitStatus emit_a825_thread_control(IbWriter &writer, A825Thread thread,
                                    bool concurrent_bin_disable);

// BV-done handshake: CP_EVENT_WRITE7(DUMMY_EVENT | INC_BV_COUNT) then
// CP_SET_MARKER(RM7_BIN_VISIBILITY_END) (A8XX marker, no USES_GMEM).
EmitStatus emit_a825_bv_done_event(IbWriter &writer);

// CP_BV_BR_COUNT_OPS: payload = OP(op).
EmitStatus emit_a825_bv_br_count_op(IbWriter &writer, A825PipeCountOp op);

// tu_emit_vsc<A7XX+>: CP_SET_PSEUDO_REG with (pseudo_reg, lo, hi) for
// VSC_PIPE_DATA_DRAW_BASE, VSC_SIZE_BASE, VSC_PIPE_DATA_PRIM_BASE.
EmitStatus emit_a825_vsc_emit_pseudo(IbWriter &writer, const A825VscHandoffAddrs &addrs);

// CP_MEM_TO_SCRATCH_MEM: count, offset, qw state_addr (Mesa: num_vsc_pipes, 0, patchpoint).
// count 1..32 (CP_MEM_TO_SCRATCH_MEM cnt field is 6 bits), offset 0..63.
EmitStatus emit_a825_vsc_state_restore(IbWriter &writer, uint32_t count, uint32_t offset,
                                       uint64_t state_addr);

// CP_SKIP_IB2_ENABLE_GLOBAL / CP_SKIP_IB2_ENABLE_LOCAL with payload 0 or 1.
EmitStatus emit_a825_skip_ib2(IbWriter &writer, bool local, bool enable);

// Composed VSC state handoff of tu6_tile_render_begin (vsc->binning_possible, use_cb=false,
// no LRZ image). `hw_binning` selects the BV/BR handshake branch (use_binning):
//   save -> sync -> [thread(BV) -> bv_done] -> thread(BR) -> [count_op(BR wait BV) -> pseudo]
//   -> restore
EmitStatus emit_a825_vsc_state_handoff(IbWriter &writer, bool hw_binning,
                                       const A825VscHandoffAddrs &addrs,
                                       uint32_t pipe_count = NM_A825_NUM_VSC_PIPES);

// ---- VSC handoff continuation (T2.6): predicates, LRZ hooks, non-binning thread patchpoint ----

// Mesa tu_common.h:152-161 enum tu_predicate_bit.
enum class A825PredicateBit : uint32_t {
    LoadStore = 0,
    PerfCntrs = 1,
    CbEnabled = 2,
    VtxStatsRunning = 3,
    VtxStatsNotRunning = 4,
    FirstTile = 5,
    FastStore = 6,
    NoFastStore = 7,
};

constexpr uint32_t kA825SetPredBitDwords = 4u;          // CP_REG_TEST: hdr + flags, mask, val
constexpr uint32_t kA825CondRegExecHeaderDwords = 3u;   // CP_COND_REG_EXEC: hdr + cond, dwords
constexpr uint32_t kA825LrzAfterBvDwords = 5u;          // cond header 3 + LRZ_CACHE_FLUSH event 2
constexpr uint32_t kA825LrzBeforeTilesBaseDwords = 4u;  // CP_REG_TEST FIRST_TILE
constexpr uint32_t kA825LrzClearResourceDwords = 4u;    // CP_EVENT_WRITE7(CLEAR_LRZ_RESOURCE) + qw
constexpr uint32_t kA825ThreadBrPatchpointDwords = 2u;  // CP_THREAD_CONTROL BR | CB disable

inline constexpr uint32_t a825_lrz_before_tiles_dwords(bool has_lrz_image, bool use_cb) {
    return kA825LrzBeforeTilesBaseDwords +
           ((has_lrz_image && use_cb) ? kA825LrzClearResourceDwords : 0u);
}

// Dword count of emit_a825_tile_render_begin_vsc (VSC handoff + tu_lrz_before_tiles).
inline constexpr uint32_t a825_tile_render_begin_vsc_dwords(bool binning_possible,
                                                            bool use_binning, bool use_cb,
                                                            bool has_lrz_image) {
    const uint32_t handoff =
        binning_possible
            ? kA825VscStateSaveDwords + kA825VscSyncDwords +
                  (use_binning ? (kA825ThreadControlDwords + kA825LrzAfterBvDwords +
                                  kA825BvDoneEventDwords)
                               : 0u) +
                  kA825ThreadControlDwords +
                  (use_binning ? (kA825BvBrCountOpDwords + kA825VscPseudoDwords) : 0u) +
                  kA825VscStateRestoreDwords
            : kA825ThreadBrPatchpointDwords;
    return handoff + a825_lrz_before_tiles_dwords(has_lrz_image, use_cb);
}

// tu_cs.h:555-558 tu7_set_pred_bit: CP_REG_TEST(3) [
//   A6XX_CP_REG_TEST_0_PRED_UPDATE | A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME,
//   mask = 1 << bit, val ? mask : 0 ].
EmitStatus emit_a825_set_pred_bit(IbWriter &writer, A825PredicateBit bit, bool val);

// tu_lrz.cc:607-620 tu_lrz_after_bv (A7XX+):
//   CP_COND_REG_EXEC(MODE=PRED_TEST | PRED_BIT(CB_ENABLED), dwords=2) { LRZ_CACHE_FLUSH }.
EmitStatus emit_a825_lrz_after_bv(IbWriter &writer);

// tu_lrz.cc:637-679 tu_lrz_before_tiles (A7XX+):
//   CP_REG_TEST(FIRST_TILE = true); if !has_lrz_image return; if use_cb ->
//   CP_EVENT_WRITE7(3)[EVENT(DUMMY_EVENT) | CLEAR_LRZ_RESOURCE, fc_iova lo, hi].
// fc_iova is only validated/emitted when has_lrz_image && use_cb.
// tu_lrz.cc:624-637 tu_lrz_clear_resource on its own: CP_EVENT_WRITE7(CLEAR_LRZ_RESOURCE) + the
// fast-clear iova (4 dword). Used by tu_lrz_before_sysmem_br, which clears the resource without the
// FIRST_TILE predicate that before_tiles wraps around it.
EmitStatus emit_a825_lrz_clear_resource(IbWriter &writer, uint64_t fc_iova);

EmitStatus emit_a825_lrz_before_tiles(IbWriter &writer, bool has_lrz_image, bool use_cb,
                                      uint64_t fc_iova);

// tu_cmd_buffer.cc:458-477 tu7_set_thread_br_patchpoint(cmd, cs, false):
//   CP_THREAD_CONTROL(BR | CONCURRENT_BIN_DISABLE) raw pre-patchpoint value.
EmitStatus emit_a825_thread_br_patchpoint(IbWriter &writer);

// tu6_tile_render_begin VSC block continuation (after CP_SKIP_IB2_ENABLE_GLOBAL):
//   if (vsc->binning_possible) { save; sync; [use_binning: thread BV; tu_lrz_after_bv;
//       bv_done]; thread BR; [use_binning: count_op(BR wait BV); CP_SET_PSEUDO_REG];
//       restore; }
//   else { tu7_set_thread_br_patchpoint(false); }
//   tu_lrz_before_tiles(has_lrz_image, use_cb, fc_iova);
// addrs/pipe_count are validated only when binning_possible; lrz_fc_iova only when
// has_lrz_image && use_cb.
EmitStatus emit_a825_tile_render_begin_vsc(IbWriter &writer, bool binning_possible,
                                           bool use_binning, bool use_cb,
                                           const A825VscHandoffAddrs &addrs, uint32_t pipe_count,
                                           bool has_lrz_image, uint64_t lrz_fc_iova);

} // namespace nm::pm4::a825
