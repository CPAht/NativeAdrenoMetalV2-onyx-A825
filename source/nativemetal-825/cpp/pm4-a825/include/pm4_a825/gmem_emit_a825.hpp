// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) GMEM binning / bin-size / tile-select PM4 emitter.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan/tu_cmd_buffer.cc (A8XX path):
//   tu_set_render_mode<A8XX>          (303-325)
//   tu6_emit_bin_size<A8XX>           (938-1004) + tu6_emit_bin_size_gmem (1499-1531)
//   tu6_emit_window_scissor<A8XX>     (1129-1146)
//   tu6_emit_window_offset<A8XX>      (1148-1163)
//   update_vsc_pipe<A8XX>             (2582-2612)
//   emit_vsc_overflow_test            (2614-2676)
//   tu6_emit_binning_pass<A8XX>       (2678-2790, no-FDM branch)
//   tu6_emit_cond_for_load_stores<A8XX> (1474-1501)
//   tu7_emit_tile_render_begin_regs    (1532-1537) + tu7_emit_sysmem_render_begin_regs (1540-1558)
//   tu6_emit_tile_select<A8XX>        (1559-1859, no-FDM)
//   tu6_emit_lrz_buffer(NULL)         (tu_lrz.cc:113-132 via tu_lrz_before_tile:705-706)
//   tu6_write_lrz_cntl(enable=false)  (tu_lrz.cc:177-194 + tu_lrz_tiling_end:827,853-855)
//   tu6_render_tile tail              (3715-3731: END_OF_DRAWS, cond re-emit, BIN_RESOLVE, WFI,
//                                      BIN_RENDER_END)
//   tu6_tile_render_end               (3748-3784: LRZ disable + FLUSH, reslist overflow event,
//                                      CCU_RESOLVE_CLEAN)
//   tile loop order                   (3928-3982)
//   tu6_lazy_init_vsc stream offsets  (225-258)
//
// FD825 device truth (evidence/T2-a8xx-descriptors/gmem-probe.txt, Mesa
// freedreno_devices.py FD825): num_vsc_pipes=32, has_abs_bin_mask=1,
// has_lrz_feedback=1, has_hw_bin_scaling=1. Every register value is built by the
// pinned Mesa A8XX pack macros (a6xx-pack.xml.h / adreno-pm4-pack.xml.h); no A740/A750
// or A830 constant is referenced.
//
// Deliberate scope limits (mirrors docs/T2-gmem-emit-20261230.md):
//   * no Fragment Density Map (FDM) offsets — Native Metal has no FDM, so
//     tu6_emit_tile_select takes the non-FDM path (gmem_extent 1x1, disable_lrz=false,
//     window scissor = tile rect, no bin_scale_en path);
//   * no LRZ image view: the tile hooks emit Mesa's NULL-LRZ forms
//     (tu6_emit_lrz_buffer(NULL) CRB and tu6_write_lrz_cntl(.enable = false));
//   * no resolve / store blits: tu6_emit_tile_store_cs' RM6_BIN_RESOLVE prologue is emitted by
//     emit_a825_tile_store_begin(), but the resolve/store payload (RB_RESOLVE_OPERATION,
//     CCU_RESOLVE*, RB_CLEAR_TARGET, 2D/3D blit CS) is a later increment;
//   * the binning draw IB (tu_cs_emit_call(cmd->draw_cs)) and the per-tile draw IB between
//     emit_a825_tile_select_ex()/emit_a825_lrz_before_tile_null() and
//     emit_a825_tile_draw_end() are the caller's responsibility; these functions emit the
//     register/packet sequences around them.
//
// All functions validate every argument and reserve the exact dword count with
// IbWriter::ensure_budget() *before* writing, so a refused call leaves the IB untouched.
#pragma once

#include <cstdint>
#include <vector>

#include "pm4_a825/gmem_a825.h"
#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// Mesa tu_device.h VSC_PAD + tu_device.cc:3037-3038 initial VSC stream pitches.
constexpr uint32_t kA825VscPad = 0x40u;
constexpr uint32_t kA825VscDrawPitchDefault = 0x1000u + kA825VscPad;
constexpr uint32_t kA825VscPrimPitchDefault = 0x4000u + kA825VscPad;
// Mesa tu_common.h MAX_VIEWPORT_SIZE (tile-select scissor clamp).
constexpr uint32_t kA825MaxViewportSize = 1u << 14;
// Mesa tu_cmd_buffer.h enum tu_draw_state_group_id: TU_DRAW_STATE_CONST == 10.
constexpr uint32_t kA825DrawStateConst = 10u;

// Exact dword counts of each emitted sequence (segment preamble excluded).
constexpr uint32_t kA825BinSizeDwords = 33u;            // 2 + 2 + 27 (CRB 13) + 2
constexpr uint32_t kA825WindowScissorDwords = 6u;       // 2 + 2 + 2 (two adjacent pkt4 pairs)
constexpr uint32_t kA825WindowOffsetDwords = 11u;       // CRB 5
constexpr uint32_t kA825BinningPassBeginDwords = 66u;
// 15 = CP_SET_DRAW_STATE 4 + VSC_BINNING_END 2 + CACHE_CLEAN 2 + CP_WAIT_FOR_IDLE 1 +
// CP_WAIT_FOR_ME 1 + CP_WAIT_MEM_WRITES 1 + CP_SET_VISIBILITY_OVERRIDE 2 + CP_SET_MODE 2.
constexpr uint32_t kA825BinningPassEndBaseDwords = 15u;
constexpr uint32_t kA825VscOverflowPipeDwords = 18u;    // 2 x (1 hdr + 8 body) CP_COND_WRITE5
constexpr uint32_t kA825TileSelectHwDwords = 67u;
constexpr uint32_t kA825TileSelectNoHwDwords = 62u;
// T2.4 tile begin/end sequences.
constexpr uint32_t kA825TileRenderBeginDwords = 4u;    // RB_BUFFER_CNTL(0) + RB_CLEAR_TARGET(GMEM)
constexpr uint32_t kA825SysmemRenderBeginDwords = 4u;  // RB_BUFFER_CNTL(sysmem) + RB_CLEAR_TARGET(SYSMEM)
constexpr uint32_t kA825LrzBufferNullDwords = 17u;     // CRB: 8 (reg,value) pairs (two 64-bit addrs)
constexpr uint32_t kA825LrzDisableCntlDwords = 4u;     // GRAS_LRZ_CNTL(0) + GRAS_LRZ_CNTL2(0)
constexpr uint32_t kA825CondLoadStoreDwords = 2u;      // CP_REG_TEST
constexpr uint32_t kA825TileStoreBeginDwords = 2u;     // CP_SET_MARKER(RM6_BIN_RESOLVE | GMEM)
constexpr uint32_t kA825TileEndDwords = 3u;            // CP_WAIT_FOR_IDLE + RM6_BIN_RENDER_END
constexpr uint32_t kA825TileRenderEndDwords = 13u;     // lrz_dis 4 + LRZ flush 2 + reslist 5 + CCU 2

// 15 + used_pipes * 18: CP_SET_DRAW_STATE(4) + VSC_BINNING_END(2) + CACHE_CLEAN(2) +
// WFI(1) + WAIT_FOR_ME(1) + 2*used CP_COND_WRITE5(1+8) + WAIT_MEM_WRITES(1) +
// SET_VISIBILITY_OVERRIDE(2) + SET_MODE(2) = 15 + 18*used.
inline constexpr uint32_t a825_binning_pass_end_dwords(uint32_t used_pipes) {
    return kA825BinningPassEndBaseDwords + used_pipes * kA825VscOverflowPipeDwords;
}

// tu6_lazy_init_vsc: VSC stream byte offsets/size inside the VSC BO.
struct A825VscStreamLayout {
    uint32_t prim_offset;
    uint32_t draw_offset;
    uint32_t size_offset;
    uint32_t state_offset;
    uint32_t total_size;
};

// One tile produced by Mesa's serpentine tile walk (tu_cmd_buffer.cc:3928-3982).
struct A825TileGeom {
    uint32_t tx;        // tile column (0..tile_count_w-1)
    uint32_t ty;        // tile row (0..tile_count_h-1)
    uint32_t pipe;      // VSC pipe index
    uint32_t slot;      // bit index of slot_mask == ffs(slot_mask - 1)
    uint32_t slot_mask; // one-hot 1 << slot
};

// VSC BO layout for the given stream pitches (tu6_lazy_init_vsc). Pitches must be
// 64-byte aligned, > kA825VscPad, and the total must fit 32 bits; num_pipes 1..32.
EmitStatus a825_vsc_stream_layout(uint32_t draw_pitch, uint32_t prim_pitch,
                                  A825VscStreamLayout &out,
                                  uint32_t num_pipes = NM_A825_NUM_VSC_PIPES);

// Enumerates every tile in exactly Mesa's serpentine order (odd pipe rows walk pipes
// right-to-left, odd tile rows walk tiles right-to-left). `out` is cleared on entry.
EmitStatus a825_enumerate_tiles(const NmA825GmemTiling &tiling, std::vector<A825TileGeom> &out);

// tu6_emit_bin_size(A8XX) as used for the binning pass: render_mode=BINNING_PASS,
// lrz_feedback=LRZ_FEEDBACK_EARLY_Z_LATE_Z, force_lrz_write_dis=false, force_lrz_dis=false.
EmitStatus emit_a825_bin_size_binning_pass(IbWriter &writer, uint32_t tile_w, uint32_t tile_h);

// tu6_emit_bin_size_gmem(A8XX): render_mode=RENDERING_PASS, tile_w x tile_h (gmem_extent 1x1),
// force_lrz_write_dis=!has_lrz_feedback=false, lrz_feedback =
// hw_binning ? LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z(3) : LRZ_FEEDBACK_EARLY_Z_LATE_Z(2),
// force_lrz_dis=false (no FDM / no scaled bin).
EmitStatus emit_a825_bin_size_gmem(IbWriter &writer, uint32_t tile_w, uint32_t tile_h,
                                   bool hw_binning);

// tu6_emit_window_scissor(A8XX): inclusive [x1,y1]..[x2,y2] for GRAS_SC + GRAS_A2D.
EmitStatus emit_a825_window_scissor(IbWriter &writer, uint32_t x1, uint32_t y1,
                                    uint32_t x2, uint32_t y2);

// tu6_emit_window_offset(A8XX): CP_CONTEXT_REG_BUNCH with RB / RB_RESOLVE / SP /
// TPL1 / TPL1_A2D window offsets.
EmitStatus emit_a825_window_offset(IbWriter &writer, uint32_t x1, uint32_t y1);

// tu6_emit_binning_pass(A8XX) prologue (no-FDM) up to the binning draw IB call:
// window scissor, RM6_BIN_VISIBILITY, visibility override, CP_SET_MODE, WFI,
// VFD_RENDER_MODE=BINNING_PASS, VSC_BIN_SIZE / EXPANDED_BIN_CNTL / 32 PIPE_CONFIG /
// prim+draw stride+length / VSC_UNKNOWN_0D08, VSC_BINNING_START, RB+TPL1 window offset 0.
EmitStatus emit_a825_binning_pass_begin(IbWriter &writer, const NmA825GmemTiling &tiling,
                                        uint32_t fb_w, uint32_t fb_h,
                                        uint32_t draw_pitch, uint32_t prim_pitch);

// tu6_emit_binning_pass(A8XX) epilogue after the binning draw IB call:
// CP_SET_DRAW_STATE(CONST group disabled), VSC_BINNING_END, CACHE_CLEAN, WFI,
// CP_WAIT_FOR_ME, emit_vsc_overflow_test (2 CP_COND_WRITE5 per used pipe, threshold
// pitch - VSC_PAD, write pitch to the overflow VA), CP_WAIT_MEM_WRITES,
// CP_SET_VISIBILITY_OVERRIDE(0), CP_SET_MODE(0).
EmitStatus emit_a825_binning_pass_end(IbWriter &writer, const NmA825GmemTiling &tiling,
                                      uint32_t draw_pitch, uint32_t prim_pitch,
                                      uint64_t draw_overflow_va, uint64_t prim_overflow_va);

// Options that gate the conditional packets in Mesa's tu6_emit_tile_select<A8XX> and
// tu6_render_tile tail. All false reproduces emit_a825_tile_select() exactly.
struct A825TileSelectOpts {
    bool custom_resolve;              // resubmit tu7_emit_tile_render_begin_regs (last subpass)
    bool has_cond_load_store;         // pass->has_cond_load_store (CP_REG_TEST emission)
    bool draw_cs_writes_to_cond_pred; // re-emit CP_REG_TEST after the draw IB
};

// tu6_emit_tile_select(A8XX) (no-FDM) with the optional custom-resolve register block and
// CP_REG_TEST load/store predicate. Ordering per Mesa:
//   marker(RM6_BIN_RENDER_START|GMEM) -> [custom_resolve: RB_BUFFER_CNTL/RB_CLEAR_TARGET]
//   -> 33-dword GMEM bin size -> VFD_RENDER_MODE -> scissor -> window offset
//   -> [hw_binning: CP_WAIT_FOR_ME, CP_SET_MODE(0), 5-dword CP_SET_BIN_DATA5_OFFSET]
//   -> [cond: CP_REG_TEST(pipe, slot, skip_wfm=hw_binning)] when slot_mask is a power of
//      two and tiling.binning_possible && has_cond_load_store
//   -> CP_SET_VISIBILITY_OVERRIDE -> CP_SET_MODE(0) -> [!hw: FOVEAT resets].
EmitStatus emit_a825_tile_select_ex(IbWriter &writer, const NmA825GmemTiling &tiling,
                                    const A825TileGeom &tile, bool hw_binning,
                                    uint32_t draw_pitch, uint32_t prim_pitch,
                                    const A825TileSelectOpts &opts);

// tu6_emit_tile_select(A8XX) with default opts (custom_resolve=false, no cond load/store).
// Backwards-compatible entry used by the T2.3 golden tests.
EmitStatus emit_a825_tile_select(IbWriter &writer, const NmA825GmemTiling &tiling,
                                 const A825TileGeom &tile, bool hw_binning,
                                 uint32_t draw_pitch, uint32_t prim_pitch);

// tu7_emit_tile_render_begin_regs / tu7_emit_sysmem_render_begin_regs: RB_BUFFER_CNTL +
// RB_CLEAR_TARGET (both pkt4 pairs, 4 dwords).
EmitStatus emit_a825_tile_render_begin_regs(IbWriter &writer);
EmitStatus emit_a825_sysmem_render_begin_regs(IbWriter &writer);

// tu6_emit_lrz_buffer<A8XX>(cs, NULL) reached from tu_lrz_before_tile() when the render pass
// has no LRZ image view: CRB of 8 pairs (GRAS_LRZ_BUFFER_BASE lo/hi, _PITCH,
// GRAS_LRZ_FAST_CLEAR_BUFFER_BASE lo/hi (A6XX_ reg), _DEPTH_BUFFER_INFO, _CB_CNTL,
// _BUFFER_SLICE_PITCH), every field zero.
EmitStatus emit_a825_lrz_before_tile_null(IbWriter &writer);

// tu6_write_lrz_cntl(.enable = false) as emitted by tu_lrz_tiling_end() without an LRZ image:
// GRAS_LRZ_CNTL(enable=false) then GRAS_LRZ_CNTL2(disable_on_wrong_dir=false, fc_enable=false).
EmitStatus emit_a825_lrz_disable_cntl(IbWriter &writer);

// tu6_emit_cond_for_load_stores<A8XX> (A7XX+ branch): one CP_REG_TEST packet payload with
// SCRATCH_MEM_OFFSET=pipe, SOURCE=SOURCE_SCRATCH_MEM, BIT=slot, optional SKIP_WAIT_FOR_ME.
// Caller applies Mesa's outer guards (slot_mask power of two, binning_possible, pass flag).
EmitStatus emit_a825_cond_for_load_stores(IbWriter &writer, uint32_t pipe, uint32_t slot,
                                          bool skip_wait_for_me);

// tu6_render_tile tail after the per-tile draw IB:
//   [hw_binning: RM6_BIN_END_OF_DRAWS | GMEM]
//   [draw_cs_writes_to_cond_pred && pow2(slot_mask): CP_REG_TEST(pipe, slot, skip=false)]
EmitStatus emit_a825_tile_draw_end(IbWriter &writer, const NmA825GmemTiling &tiling,
                                   const A825TileGeom &tile, bool hw_binning,
                                   const A825TileSelectOpts &opts);

// tu6_emit_tile_store_cs prologue: RM6_BIN_RESOLVE | GMEM (resolve/store payload follows).
EmitStatus emit_a825_tile_store_begin(IbWriter &writer);

// End of tu6_render_tile after tile_store_cs: CP_WAIT_FOR_IDLE, RM6_BIN_RENDER_END (no GMEM).
EmitStatus emit_a825_tile_end(IbWriter &writer);

// tu6_tile_render_end<A8XX> (no LRZ image view): GRAS_LRZ_CNTL/CNTL2 disable, LRZ_CACHE_FLUSH
// event, 4-dword CP_EVENT_WRITE7 (DUMMY_EVENT | INC_BR_COUNT if hw_binning |
// CLEAR_RENDER_RESOURCE | WRITE_DST=EV_DST_ONCHIP | EV_WRITE_USER_32B | WRITE_ENABLED, onchip
// addr TU_ONCHIP_CB_RESLIST_OVERFLOW=5, value 0), CCU_RESOLVE_CLEAN event.
EmitStatus emit_a825_tile_render_end(IbWriter &writer, bool hw_binning);

} // namespace nm::pm4::a825
