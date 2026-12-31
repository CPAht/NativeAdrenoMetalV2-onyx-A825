// Host oracle for FD825 (Adreno 825, 0x44030000) GMEM binning / bin-size / tile-select PM4.
//
// Line-by-line transcription of Mesa 85fda3b36405 src/freedreno/vulkan/tu_cmd_buffer.cc:
//   tu_set_render_mode<A8XX>            (tu_cmd_buffer.cc:303-325)
//   tu6_emit_bin_size<A8XX>             (tu_cmd_buffer.cc:938-1004)
//   tu6_emit_bin_size_gmem<A8XX>        (tu_cmd_buffer.cc:1499-1531)
//   tu6_emit_window_scissor<A8XX>       (tu_cmd_buffer.cc:1129-1146)
//   tu6_emit_window_offset<A8XX>        (tu_cmd_buffer.cc:1148-1163)
//   update_vsc_pipe<A8XX>               (tu_cmd_buffer.cc:2582-2612)
//   emit_vsc_overflow_test              (tu_cmd_buffer.cc:2614-2676)
//   tu6_emit_binning_pass<A8XX> no-FDM  (tu_cmd_buffer.cc:2678-2790)
//   tu6_emit_tile_select<A8XX> no-FDM   (tu_cmd_buffer.cc:1559-1859; FDM patchpoints skipped)
//   tu6_emit_cond_for_load_stores<A8XX> (tu_cmd_buffer.cc:1474-1501)
//   tu7_emit_tile_render_begin_regs     (tu_cmd_buffer.cc:1532-1537)
//   tu7_emit_sysmem_render_begin_regs   (tu_cmd_buffer.cc:1540-1558)
//   tu6_emit_lrz_buffer(NULL)           (tu_lrz.cc:113-132, called by tu_lrz_before_tile:705-706)
//   tu6_write_lrz_cntl(enable=false)    (tu_lrz.cc:177-194 + tu_lrz_tiling_end:827,853-855)
//   tu6_render_tile tail                (tu_cmd_buffer.cc:3715-3735)
//   tu6_tile_render_end                 (tu_cmd_buffer.cc:3748-3784)
//   tile loop order                     (tu_cmd_buffer.cc:3928-3982)
//   tu6_lazy_init_vsc stream offsets    (tu_cmd_buffer.cc:225-258)
//
// Device facts (num_vsc_pipes, has_abs_bin_mask, has_lrz_feedback, has_hw_bin_scaling) come
// from the linked Mesa fd_dev_info_raw(0x44030000), not hardcoded. All register fields and
// packet bodies are produced by the generated Mesa pack macros (a6xx-pack.xml.h /
// adreno-pm4-pack.xml.h) exactly as Turnip does.
//
// Tiling inputs (tile0, tile_count, pipe0, pipe_count, binning flags, pipe_config[],
// pipe_sizes[]) are read from the verified T2.2 planner golden (gmem-planner-golden.txt),
// so this oracle is purely an emitter transcription.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <string>
#include <vector>
#include <map>
#include <algorithm>

#include "common/freedreno_dev_info.h"

static inline uint32_t fui(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

#ifndef TU_CS_H
#define TU_CS_H 1
#endif
#ifndef FD_NO_DEPRECATED_PACK
#define FD_NO_DEPRECATED_PACK 1
#endif
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

struct fd_reg_pair {
   uint32_t reg;
   uint64_t value;
   bool is_address;
};

#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a6xx.xml.h"
#include "a6xx-pack.xml.h"
#include "adreno-pm4-pack.xml.h"
#include "freedreno_pm4.h"

#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

/* ---- constants transcribed from Mesa ------------------------------------------------ */
static constexpr uint32_t kVscPad = 0x40;                 /* tu_device.h: VSC_PAD */
static constexpr uint32_t kMaxViewportSize = (1 << 14);   /* tu_common.h: MAX_VIEWPORT_SIZE */
static constexpr uint32_t kTuDrawStateConst = 10;         /* tu_cmd_buffer.h enum order */
static constexpr uint32_t kVscDrawPitchDefault = 0x1000 + kVscPad; /* tu_device.cc:3037 */
static constexpr uint32_t kVscPrimPitchDefault = 0x4000 + kVscPad; /* tu_device.cc:3038 */
static constexpr uint32_t kOnchipCbReslistOverflow = 5;  /* tu_common.h enum tu_onchip_addr */

struct W {
   std::vector<uint32_t> w;
   void pkt7(uint8_t op, std::initializer_list<uint32_t> body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   void pkt7v(uint8_t op, const std::vector<uint32_t> &body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   /* tu_cs_emit_regs(cs, single) */
   void reg(const fd_reg_pair &r) {
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(r.reg), 1));
      w.push_back(static_cast<uint32_t>(r.value));
   }
   /* tu_cs_emit_regs(cs, a, b): Mesa asserts regs[0].reg + i == regs[i].reg */
   void regs2(const fd_reg_pair &a, const fd_reg_pair &b) {
      assert(b.reg == a.reg + 1);
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(a.reg), 2));
      w.push_back(static_cast<uint32_t>(a.value));
      w.push_back(static_cast<uint32_t>(b.value));
   }
   /* tu_crb(cs, n): CP_CONTEXT_REG_BUNCH with n (reg,value) pairs */
   void crb(const std::vector<fd_reg_pair> &regs) {
      w.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(CP_CONTEXT_REG_BUNCH),
                               static_cast<uint16_t>(regs.size() * 2)));
      for (const auto &r : regs) {
         w.push_back(r.reg);
         w.push_back(static_cast<uint32_t>(r.value));
      }
   }
};

struct Tiling {
   uint32_t tile_w = 0, tile_h = 0;
   uint32_t tc_w = 0, tc_h = 0;
   uint32_t p0_w = 0, p0_h = 0;
   uint32_t pc_w = 0, pc_h = 0;
   uint32_t used = 0;
   bool possible = false, binf = false, binp = false;
   uint32_t pcfg[32] = {};
   uint32_t psize[32] = {};
};

/* ---- Mesa transcriptions ------------------------------------------------------------- */

/* tu_cmd_buffer.cc:303-325 tu_set_render_mode<A8XX> */
static void
o_set_render_mode(W &w, enum a6xx_marker mode, bool uses_gmem)
{
   w.pkt7(CP_SET_MARKER, { static_cast<uint32_t>(
      A8XX_CP_SET_MARKER_0_MODE(mode) | (uses_gmem ? A8XX_CP_SET_MARKER_0_USES_GMEM : 0u)) });
}

/* tu_cmd_buffer.cc:1129-1146 tu6_emit_window_scissor<A8XX> */
static void
o_emit_window_scissor(W &w, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2)
{
   w.regs2(GRAS_SC_WINDOW_SCISSOR_TL(A8XX, .x = x1, .y = y1),
           GRAS_SC_WINDOW_SCISSOR_BR(A8XX, .x = x2, .y = y2));
   w.regs2(GRAS_A2D_SCISSOR_TL(A8XX, .x = x1, .y = y1),
           GRAS_A2D_SCISSOR_BR(A8XX, .x = x2, .y = y2));
}

/* tu_cmd_buffer.cc:1148-1163 tu6_emit_window_offset<A8XX> */
static void
o_emit_window_offset(W &w, uint32_t x1, uint32_t y1)
{
   std::vector<fd_reg_pair> regs;
   regs.push_back(A6XX_RB_WINDOW_OFFSET(.x = x1, .y = y1));
   regs.push_back(A6XX_RB_RESOLVE_WINDOW_OFFSET(.x = x1, .y = y1));
   regs.push_back(SP_WINDOW_OFFSET(A8XX, .x = x1, .y = y1));
   regs.push_back(A6XX_TPL1_WINDOW_OFFSET(.x = x1, .y = y1));
   regs.push_back(TPL1_A2D_WINDOW_OFFSET(A8XX, .x = x1, .y = y1));
   w.crb(regs);
}

/* tu_cmd_buffer.cc:938-1004 tu6_emit_bin_size<A8XX> */
struct BinSizeParams {
   enum a6xx_render_mode render_mode;
   bool force_lrz_write_dis;
   enum a6xx_buffers_location buffers_location;
   enum a6xx_lrz_feedback_mask lrz_feedback_zmode_mask;
   bool force_lrz_dis;
};

static void
o_emit_bin_size(W &w, uint32_t bin_w, uint32_t bin_h, const BinSizeParams &p)
{
   w.reg(GRAS_SC_BIN_CNTL(A8XX, .binw = bin_w, .binh = bin_h,
                          .render_mode = p.render_mode,
                          .force_lrz_write_dis = p.force_lrz_write_dis,
                          .buffers_location = p.buffers_location,
                          .lrz_feedback_zmode_mask = p.lrz_feedback_zmode_mask,
                          .force_lrz_dis = p.force_lrz_dis));
   w.reg(RB_CNTL(A8XX, .binw = bin_w, .binh = bin_h,
                 .render_mode = p.render_mode,
                 .force_lrz_write_dis = p.force_lrz_write_dis,
                 .buffers_location = p.buffers_location,
                 .lrz_feedback_zmode_mask = p.lrz_feedback_zmode_mask));

   std::vector<fd_reg_pair> crb;
   crb.push_back(TPL1_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h));
   crb.push_back(TPL1_A2D_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h));
   crb.push_back(SP_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h));
   for (int i = 0; i < 8; i++) {
      /* Mesa gen8 TODO: 0x0 if !cbuf_cpp[i] -- Mesa 85fda3b emits bin_w/bin_h unconditionally. */
      crb.push_back(RB_MRT_GMEM_DIMENSION_REG(A8XX, i, .width = bin_w, .height = bin_h));
   }
   /* Mesa gen8 TODO: 0x0 if !zsbuf_cpp[0] */
   crb.push_back(RB_DEPTH_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h));
   /* Mesa gen8 TODO: 0x0 if !(zsbuf_cpp[0] || zsbuf_cpp[1]) */
   crb.push_back(RB_STENCIL_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h));
   w.crb(crb);

   /* no flag for RB_RESOLVE_CNTL_3 */
   w.reg(RB_RESOLVE_CNTL_3(A8XX, .binw = bin_w, .binh = bin_h));
}

/* tu_cmd_buffer.cc:1499-1531 tu6_emit_bin_size_gmem<A8XX> */
static void
o_emit_bin_size_gmem(W &w, const struct fd_dev_info *info,
                     const Tiling &t, bool hw_binning, bool disable_lrz)
{
   o_emit_bin_size(w, t.tile_w, t.tile_h,
      {
         .render_mode = RENDERING_PASS,
         .force_lrz_write_dis = !info->props.has_lrz_feedback,
         .buffers_location = BUFFERS_IN_GMEM,
         .lrz_feedback_zmode_mask =
            info->props.has_lrz_feedback
               ? (hw_binning ? LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z
                             : LRZ_FEEDBACK_EARLY_Z_LATE_Z)
               : LRZ_FEEDBACK_NONE,
         .force_lrz_dis = disable_lrz,
      });
}

/* tu_cmd_buffer.cc:191-199 + freedreno_gpu_event.h (FD_VSC_BINNING_START/END, FD_CACHE_CLEAN
 * all map to needs_seqno=false, and for A8XX use CP_EVENT_WRITE7 with EV_WRITE_USER_32B /
 * EV_DST_RAM / write_enabled=false). */
static void
o_emit_event(W &w, enum vgt_event_type event)
{
   fd_reg_pair r = CP_EVENT_WRITE7_0(.event = event, .write_src = EV_WRITE_USER_32B,
                                     .write_dst = EV_DST_RAM, .write_enabled = false);
   w.pkt7(CP_EVENT_WRITE7, { static_cast<uint32_t>(r.value) });
}

/* tu_cmd_buffer.cc:2582-2612 update_vsc_pipe<A8XX> */
static void
o_update_vsc_pipe(W &w, const Tiling &t, uint32_t num_vsc_pipes,
                  uint32_t prim_pitch, uint32_t draw_pitch)
{
   w.reg(VSC_BIN_SIZE(A8XX, .binw = t.tile_w, .binh = t.tile_h));
   w.reg(A6XX_VSC_EXPANDED_BIN_CNTL(.nx = t.tc_w, .ny = t.tc_h));
   w.w.push_back(pm4_pkt4_hdr(REG_A6XX_VSC_PIPE_CONFIG_REG(0),
                              static_cast<uint16_t>(num_vsc_pipes)));
   for (uint32_t i = 0; i < num_vsc_pipes; i++) w.w.push_back(t.pcfg[i]);
   w.regs2(A6XX_VSC_PIPE_DATA_PRIM_STRIDE(.dword = prim_pitch),
           A6XX_VSC_PIPE_DATA_PRIM_LENGTH(.dword = prim_pitch - kVscPad));
   w.regs2(A6XX_VSC_PIPE_DATA_DRAW_STRIDE(.dword = draw_pitch),
           A6XX_VSC_PIPE_DATA_DRAW_LENGTH(.dword = draw_pitch - kVscPad));
   w.reg(VSC_UNKNOWN_0D08(A8XX, 0));
}

/* tu_cmd_buffer.cc:2614-2676 emit_vsc_overflow_test */
static void
o_emit_vsc_overflow_test(W &w, const Tiling &t, uint32_t draw_pitch, uint32_t prim_pitch,
                         uint64_t draw_ovf_va, uint64_t prim_ovf_va)
{
   const uint32_t cw0 = CP_COND_WRITE5_0_FUNCTION(WRITE_GE) | CP_COND_WRITE5_0_WRITE_MEMORY;
   for (uint32_t i = 0; i < t.used; i++) {
      w.pkt7(CP_COND_WRITE5, {
         cw0,
         REG_A6XX_VSC_PIPE_DATA_DRAW_SIZE(i),
         0u,
         CP_COND_WRITE5_3_REF(draw_pitch - kVscPad),
         CP_COND_WRITE5_4_MASK(~0u),
         static_cast<uint32_t>(draw_ovf_va & 0xFFFFFFFFu),
         static_cast<uint32_t>(draw_ovf_va >> 32),
         CP_COND_WRITE5_7_WRITE_DATA(draw_pitch),
      });
      w.pkt7(CP_COND_WRITE5, {
         cw0,
         REG_A6XX_VSC_PIPE_DATA_PRIM_SIZE(i),
         0u,
         CP_COND_WRITE5_3_REF(prim_pitch - kVscPad),
         CP_COND_WRITE5_4_MASK(~0u),
         static_cast<uint32_t>(prim_ovf_va & 0xFFFFFFFFu),
         static_cast<uint32_t>(prim_ovf_va >> 32),
         CP_COND_WRITE5_7_WRITE_DATA(prim_pitch),
      });
   }
   w.pkt7(CP_WAIT_MEM_WRITES, {});
}

/* tu_cmd_buffer.cc:2678-2790 tu6_emit_binning_pass<A8XX> (no-FDM branch, no concurrent binning,
 * no tracepoints; tu_cs_emit_call(cmd->draw_cs) is the caller's binning-draw IB boundary). */
static void
o_emit_binning_pass_begin(W &w, const struct fd_dev_info *info, const Tiling &t,
                          uint32_t fb_w, uint32_t fb_h,
                          uint32_t draw_pitch, uint32_t prim_pitch)
{
   o_emit_window_scissor(w, 0, 0, fb_w - 1, fb_h - 1);
   o_set_render_mode(w, RM6_BIN_VISIBILITY, false);
   w.pkt7(CP_SET_VISIBILITY_OVERRIDE, { 0x1u });
   w.pkt7(CP_SET_MODE, { 0x1u });
   w.pkt7(CP_WAIT_FOR_IDLE, {});
   w.reg(A6XX_VFD_RENDER_MODE(.render_mode = BINNING_PASS));
   o_update_vsc_pipe(w, t, info->num_vsc_pipes, prim_pitch, draw_pitch);
   o_emit_event(w, VSC_BINNING_START);
   w.reg(A6XX_RB_WINDOW_OFFSET(.x = 0, .y = 0));
   w.reg(A6XX_TPL1_WINDOW_OFFSET(.x = 0, .y = 0));
}

static void
o_emit_binning_pass_end(W &w, const Tiling &t, uint32_t draw_pitch, uint32_t prim_pitch,
                        uint64_t draw_ovf_va, uint64_t prim_ovf_va)
{
   fd_reg_pair ds = CP_SET_DRAW_STATE__0(0, .count = 0, .disable = true,
                                         .group_id = kTuDrawStateConst);
   w.pkt7(CP_SET_DRAW_STATE, { static_cast<uint32_t>(ds.value), 0u, 0u });
   o_emit_event(w, VSC_BINNING_END);
   o_emit_event(w, CACHE_CLEAN);
   w.pkt7(CP_WAIT_FOR_IDLE, {});
   w.pkt7(CP_WAIT_FOR_ME, {});
   o_emit_vsc_overflow_test(w, t, draw_pitch, prim_pitch, draw_ovf_va, prim_ovf_va);
   w.pkt7(CP_SET_VISIBILITY_OVERRIDE, { 0x0u });
   w.pkt7(CP_SET_MODE, { 0x0u });
}

/* tu_cmd_buffer.cc:1532-1537 tu7_emit_tile_render_begin_regs */
static void
o_emit_tile_render_begin_regs(W &w)
{
   w.reg(RB_BUFFER_CNTL(A8XX, 0x0));
   w.reg(RB_CLEAR_TARGET(A8XX, .clear_mode = CLEAR_MODE_GMEM));
}

/* tu_cmd_buffer.cc:1540-1558 tu7_emit_sysmem_render_begin_regs */
static void
o_emit_sysmem_render_begin_regs(W &w)
{
   w.reg(RB_BUFFER_CNTL(A8XX, .z_sysmem = true, .s_sysmem = true,
                        .rt0_sysmem = true, .rt1_sysmem = true,
                        .rt2_sysmem = true, .rt3_sysmem = true,
                        .rt4_sysmem = true, .rt5_sysmem = true,
                        .rt6_sysmem = true, .rt7_sysmem = true));
   w.reg(RB_CLEAR_TARGET(A8XX, .clear_mode = CLEAR_MODE_SYSMEM));
}

/* tu_lrz.cc:113-132 tu6_emit_lrz_buffer<A8XX>(cs, NULL): CRB 8 pairs (two 64-bit
 * addresses expand to lo/hi pairs via tu_crb::add(reg_lo, reg_hi)). */
static void
o_emit_lrz_buffer_null(W &w)
{
   std::vector<fd_reg_pair> regs;
   auto add = [&](const fd_reg_pair &single) { regs.push_back(single); };
   auto add64 = [&](const fd_reg_pair &lo) {
      assert(lo.is_address);
      regs.push_back(lo);
      regs.push_back(fd_reg_pair{ lo.reg + 1u, lo.value >> 32, false });
   };
   fd_reg_pair base[2] = { GRAS_LRZ_BUFFER_BASE(A8XX, 0) };
   add64(base[0]);
   add(GRAS_LRZ_BUFFER_PITCH(A8XX, 0));
   fd_reg_pair fc[2] = { A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(0) };
   add64(fc[0]);
   add(GRAS_LRZ_DEPTH_BUFFER_INFO(A8XX));
   add(GRAS_LRZ_CB_CNTL(A8XX));
   add(GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX));
   assert(regs.size() == 8);
   w.crb(regs);
}

/* tu_lrz.cc:177-194 tu6_write_lrz_cntl<A8XX>({.enable = false}) as reached from
 * tu_lrz_tiling_end:827 when there is no LRZ image view. FD825 lrz_track_quirk == 0 so
 * tu6_write_lrz_reg emits pkt4 (reg,1)+value for GRAS_LRZ_CNTL then GRAS_LRZ_CNTL2. */
static void
o_emit_lrz_disable_cntl(W &w)
{
   w.reg(GRAS_LRZ_CNTL(A8XX, .enable = false));
   w.reg(GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = false, .fc_enable = false));
}

/* tu_cmd_buffer.cc:1474-1501 tu6_emit_cond_for_load_stores<A8XX> (A7XX+ branch) */
static void
o_emit_cond_for_load_stores(W &w, const Tiling &t, bool has_cond_load_store,
                            uint32_t pipe, uint32_t slot, bool skip_wfm)
{
   if (!(t.binp && has_cond_load_store))
      return;
   uint32_t v = A6XX_CP_REG_TEST_0_SCRATCH_MEM_OFFSET(pipe) |
                A6XX_CP_REG_TEST_0_SOURCE(SOURCE_SCRATCH_MEM) |
                A6XX_CP_REG_TEST_0_BIT(slot);
   if (skip_wfm)
      v |= A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME;
   w.pkt7(CP_REG_TEST, { v });
}

/* tu_cmd_buffer.cc:1559-1859 tu6_emit_tile_select<A8XX> (no-FDM). The trailing
 * GRAS/RB_BIN_FOVEAT(0) reset is emitted only in the !hw_binning && has_hw_bin_scaling
 * branch, as in Mesa; custom_resolve re-emits the tile render begin regs. */
static void
o_emit_tile_select_ex(W &w, const struct fd_dev_info *info, const Tiling &t, bool hw_binning,
                      uint32_t tx, uint32_t ty, uint32_t pipe, uint32_t slot, uint32_t slot_mask,
                      uint32_t draw_pitch, uint32_t prim_pitch,
                      bool custom_resolve, bool has_cond_load_store)
{
   o_set_render_mode(w, RM6_BIN_RENDER_START, true);
   if (custom_resolve)
      o_emit_tile_render_begin_regs(w);
   o_emit_bin_size_gmem(w, info, t, hw_binning, false);
   w.reg(A6XX_VFD_RENDER_MODE(.render_mode = RENDERING_PASS));

   const uint32_t x1 = t.tile_w * tx;
   const uint32_t y1 = t.tile_h * ty;
   const uint32_t x2 = std::min(x1 + t.tile_w, kMaxViewportSize);
   const uint32_t y2 = std::min(y1 + t.tile_h, kMaxViewportSize);
   o_emit_window_scissor(w, x1, y1, x2 - 1, y2 - 1);
   o_emit_window_offset(w, x1, y1);

   if (hw_binning) {
      w.pkt7(CP_WAIT_FOR_ME, {});
      w.pkt7(CP_SET_MODE, { 0x0u });
      const uint32_t w0 = t.psize[pipe] |
                          CP_SET_BIN_DATA5_0_VSC_N(slot) |
                          CP_SET_BIN_DATA5_0_VSC_MASK(slot_mask >> slot) |
                          CP_SET_BIN_DATA5_0_ABS_MASK(ABS_MASK);
      w.pkt7(CP_SET_BIN_DATA5_OFFSET, {
         w0,
         slot_mask,
         pipe * draw_pitch,
         pipe * 4,
         pipe * prim_pitch,
      });
   }
   if (__builtin_popcount(slot_mask) == 1)
      o_emit_cond_for_load_stores(w, t, has_cond_load_store, pipe, slot, hw_binning);

   w.pkt7(CP_SET_VISIBILITY_OVERRIDE, { hw_binning ? 0u : 1u });
   w.pkt7(CP_SET_MODE, { 0x0u });

   if (!hw_binning && info->props.has_hw_bin_scaling) {
      /* Mesa emits the FOVEAT reset only in the !hw_binning branch. */
      w.reg(GRAS_BIN_FOVEAT(A8XX, 0));
      w.reg(RB_BIN_FOVEAT(A8XX, 0));
   }
}

static void
o_emit_tile_select(W &w, const struct fd_dev_info *info, const Tiling &t, bool hw_binning,
                   uint32_t tx, uint32_t ty, uint32_t pipe, uint32_t slot, uint32_t slot_mask,
                   uint32_t draw_pitch, uint32_t prim_pitch)
{
   o_emit_tile_select_ex(w, info, t, hw_binning, tx, ty, pipe, slot, slot_mask,
                         draw_pitch, prim_pitch, false, false);
}

/* tu_cmd_buffer.cc:3715-3722 tu6_render_tile after the draw IB call */
static void
o_emit_tile_draw_end(W &w, const Tiling &t, bool hw_binning, bool has_cond_load_store,
                     bool draw_cs_writes_to_cond_pred,
                     uint32_t pipe, uint32_t slot, uint32_t slot_mask)
{
   if (hw_binning)
      o_set_render_mode(w, RM6_BIN_END_OF_DRAWS, true);
   if (draw_cs_writes_to_cond_pred && __builtin_popcount(slot_mask) == 1)
      o_emit_cond_for_load_stores(w, t, has_cond_load_store, pipe, slot, false);
}

/* tu_cmd_buffer.cc:2106 tu6_emit_tile_store_cs: RM6_BIN_RESOLVE | USES_GMEM */
static void
o_emit_tile_store_begin(W &w)
{
   o_set_render_mode(w, RM6_BIN_RESOLVE, true);
}

/* tu_cmd_buffer.cc:3728-3731 after tile_store_cs */
static void
o_emit_tile_end(W &w)
{
   w.pkt7(CP_WAIT_FOR_IDLE, {});
   o_set_render_mode(w, RM6_BIN_RENDER_END, false);
}

/* tu_cmd_buffer.cc:3748-3784 tu6_tile_render_end<A8XX> (no LRZ image view, no autotune) */
static void
o_emit_tile_render_end(W &w, bool hw_binning)
{
   o_emit_lrz_disable_cntl(w);
   o_emit_event(w, LRZ_CACHE_FLUSH);
   uint32_t flags = CP_EVENT_WRITE7_0(.event = DUMMY_EVENT,
                                      .write_src = EV_WRITE_USER_32B,
                                      .write_dst = EV_DST_ONCHIP,
                                      .write_enabled = true).value;
   flags |= CP_EVENT_WRITE7_0_CLEAR_RENDER_RESOURCE;
   if (hw_binning)
      flags |= CP_EVENT_WRITE7_0_INC_BR_COUNT;
   w.pkt7(CP_EVENT_WRITE7, { flags,
                             kOnchipCbReslistOverflow,
                             0u,
                             0u });
   o_emit_event(w, CCU_RESOLVE_CLEAN);
}

/* ---- input parsing (planner golden) ------------------------------------------------- */
static std::map<std::string, Tiling> g_tiling;
static std::map<std::string, std::pair<uint32_t, uint32_t>> g_fb;

static void
parse_planner_golden(const char *path)
{
   FILE *fp = std::fopen(path, "r");
   if (!fp) { std::fprintf(stderr, "cannot open %s\n", path); std::exit(2); }
   std::string cur_case;
   std::string cur_key;
   bool in_pcfg = false, in_psize = false;
   char line[8192];
   while (std::fgets(line, sizeof(line), fp)) {
      char name[256];
      unsigned w, h, layers, natt;
      if (std::sscanf(line, "case %255s w=%u h=%u", name, &w, &h) == 3) {
         cur_case = name;
         g_fb[cur_case] = { w, h };
         in_pcfg = in_psize = false;
         continue;
      }
      unsigned lay, div, poss, tw, th, tcw, tch, binf, binp, p0w, p0h, pcw, pch, used;
      if (std::sscanf(line, " tiling layout=%u div=%u possible=%u tile=%ux%u tiles=%ux%u binf=%u binp=%u pipe0=%ux%u pipecount=%ux%u usedpipes=%u",
                      &lay, &div, &poss, &tw, &th, &tcw, &tch, &binf, &binp,
                      &p0w, &p0h, &pcw, &pch, &used) == 14) {
         Tiling t;
         t.tile_w = tw; t.tile_h = th;
         t.tc_w = tcw; t.tc_h = tch;
         t.p0_w = p0w; t.p0_h = p0h;
         t.pc_w = pcw; t.pc_h = pch;
         t.used = used;
         t.possible = poss != 0; t.binf = binf != 0; t.binp = binp != 0;
         cur_key = cur_case + "|" + std::to_string(lay) + "|" + std::to_string(div);
         g_tiling[cur_key] = t;
         in_pcfg = in_psize = false;
         continue;
      }
      if (cur_key.empty()) continue;
      if (std::strstr(line, "    pcfg")) {
         Tiling &t = g_tiling[cur_key];
         const char *p = line + 8;
         for (int i = 0; i < 32; i++) {
            char *end = nullptr;
            unsigned long v = std::strtoul(p, &end, 16);
            if (end == p) { std::fprintf(stderr, "bad pcfg line\n"); std::exit(2); }
            t.pcfg[i] = static_cast<uint32_t>(v);
            p = end;
         }
         in_pcfg = true; in_psize = false;
         continue;
      }
      if (std::strstr(line, "    psize")) {
         Tiling &t = g_tiling[cur_key];
         const char *p = line + 9;
         for (int i = 0; i < 32; i++) {
            char *end = nullptr;
            unsigned long v = std::strtoul(p, &end, 16);
            if (end == p) { std::fprintf(stderr, "bad psize line\n"); std::exit(2); }
            t.psize[i] = static_cast<uint32_t>(v);
            p = end;
         }
         in_psize = true; in_pcfg = false;
         continue;
      }
      if (line[0] != ' ') { in_pcfg = in_psize = false; cur_key.clear(); }
   }
   (void)in_pcfg; (void)in_psize;
   std::fclose(fp);
}

/* ---- golden output ------------------------------------------------------------------- */
static void
dump_words(const std::vector<uint32_t> &w)
{
   for (size_t i = 0; i < w.size(); i += 12) {
      std::printf("   ");
      for (size_t j = i; j < w.size() && j < i + 12; j++) std::printf(" %08x", w[j]);
      std::printf("\n");
   }
}

struct TileGeom { uint32_t tx, ty, pipe, slot, mask; };

static std::vector<TileGeom>
tile_geoms(const Tiling &t)
{
   std::vector<TileGeom> out;
   for (uint32_t py = 0; py < t.pc_h; py++) {
      const uint32_t pipe_row = py * t.pc_w;
      for (uint32_t pri = 0; pri < t.pc_w; pri++) {
         const uint32_t px = (py & 1) ? (t.pc_w - 1 - pri) : pri;
         const uint32_t pipe = pipe_row + px;
         const uint32_t tx1 = px * t.p0_w;
         const uint32_t ty1 = py * t.p0_h;
         const uint32_t tx2 = std::min(tx1 + t.p0_w, t.tc_w);
         const uint32_t ty2 = std::min(ty1 + t.p0_h, t.tc_h);
         const uint32_t tile_row_stride = tx2 - tx1;
         uint32_t slot_row = 0;
         for (uint32_t ty = ty1; ty < ty2; ty++) {
            for (uint32_t tri = 0; tri < tile_row_stride; tri++) {
               const uint32_t tx = (ty & 1) ? (tile_row_stride - 1 - tri) : tri;
               const uint32_t slot_idx = slot_row + tx;
               TileGeom g;
               g.tx = tx1 + tx;
               g.ty = ty;
               g.pipe = pipe;
               g.slot = static_cast<uint32_t>(__builtin_ctz(1u << slot_idx));
               g.mask = 1u << slot_idx;
               out.push_back(g);
            }
            slot_row += tile_row_stride;
         }
      }
   }
   return out;
}

struct SelCase {
   const char *planner;
   const char *name;
   int layout;
   int divisor;
   int hw_binning;
   uint32_t draw_pitch;
   uint32_t prim_pitch;
   uint64_t draw_ovf;
   uint64_t prim_ovf;
};

int
main(int argc, char **argv)
{
   const bool tileend = argc > 1 && std::strcmp(argv[1], "tileend") == 0;
   const char *golden = tileend ? (argc > 2 ? argv[2] : "gmem-planner-golden.txt")
                                : (argc > 1 ? argv[1] : "gmem-planner-golden.txt");
   parse_planner_golden(golden);

   struct fd_dev_id id = {};
   id.chip_id = 0x44030000u;
   const struct fd_dev_info *info = fd_dev_info_raw(&id);
   if (!info) { std::fprintf(stderr, "no fd_dev_info for 0x44030000\n"); return 1; }
   std::printf("# FD825 device: num_vsc_pipes=%u has_abs_bin_mask=%u has_lrz_feedback=%u "
               "has_hw_bin_scaling=%u\n",
               info->num_vsc_pipes, (unsigned)info->props.has_abs_bin_mask,
               (unsigned)info->props.has_lrz_feedback, (unsigned)info->props.has_hw_bin_scaling);
   std::printf("# oracle: Mesa 85fda3b36405 tu_cmd_buffer.cc transcription, A8XX pack macros%s\n",
               tileend ? " (tileend mode: T2.4 tile begin/end sequences)" : "");

   const SelCase cases[] = {
      { "1280x2772_rgba8", "rgba8_L0_D1", 0, 1, 1,
        kVscDrawPitchDefault, kVscPrimPitchDefault, 0x100002000ULL, 0x100002004ULL },
      { "1280x2772_rgba8", "rgba8_L0_D2_scaled", 0, 2, 1,
        0x2040u, 0x8040u, 0x200000100ULL, 0x200000104ULL },
      { "1280x2772_rgba8", "rgba8_L1_D2", 1, 2, 1,
        kVscDrawPitchDefault, kVscPrimPitchDefault, 0x300000200ULL, 0x300000204ULL },
      { "1280x2772_bgra8_d32s8_msaa4", "d32s8_msaa4_L0_D1", 0, 1, 1,
        kVscDrawPitchDefault, kVscPrimPitchDefault, 0x400000300ULL, 0x400000304ULL },
      { "1280x2772_rgba8_d32f", "d32f_L0_D1", 0, 1, 1,
        kVscDrawPitchDefault, kVscPrimPitchDefault, 0x500000400ULL, 0x500000404ULL },
      { "1280x2772_sysmem_only", "sysmem_only_L0_D1", 0, 1, 1,
        kVscDrawPitchDefault, kVscPrimPitchDefault, 0x600000500ULL, 0x600000504ULL },
      { "128x128_r8_layers6", "r8_layers6_L0_D1_nohw", 0, 1, 0,
        kVscDrawPitchDefault, kVscPrimPitchDefault, 0x700000600ULL, 0x700000604ULL },
   };

   for (const SelCase &sc : cases) {
      const std::string key = std::string(sc.planner) + "|" + std::to_string(sc.layout) + "|" +
                              std::to_string(sc.divisor);
      auto it = g_tiling.find(key);
      if (it == g_tiling.end()) { std::fprintf(stderr, "missing tiling %s\n", key.c_str()); return 2; }
      Tiling t = it->second;
      const auto fb = g_fb[std::string(sc.planner)];
      const uint32_t fb_w = fb.first, fb_h = fb.second;
      const bool hw = sc.hw_binning != 0;
      if (hw) assert(t.possible && t.binp && t.binf && t.used <= info->num_vsc_pipes);
      assert(info->props.has_abs_bin_mask);  /* A8XX + a7xx_gen3 prop, verified in gmem_probe */

      /* tu6_lazy_init_vsc stream offsets (tu_cmd_buffer.cc:250-257) */
      const uint32_t prim_size = sc.prim_pitch * info->num_vsc_pipes;
      const uint32_t draw_size = sc.draw_pitch * info->num_vsc_pipes;
      const uint32_t prim_off = 0;
      const uint32_t draw_off = prim_size;
      const uint32_t size_off = draw_off + draw_size;
      const uint32_t state_off = size_off + 4 * info->num_vsc_pipes;
      const uint32_t total = state_off + 4 * info->num_vsc_pipes;

      std::printf("case %s planner=%s layout=%d divisor=%d fb=%ux%u tile=%ux%u hw_binning=%d "
                  "tiles=%ux%u pipe0=%ux%u pipecount=%ux%u usedpipes=%u draw_pitch=%x "
                  "prim_pitch=%x draw_ovf=%llx prim_ovf=%llx\n",
                  sc.name, sc.planner, sc.layout, sc.divisor, fb_w, fb_h, t.tile_w, t.tile_h,
                  sc.hw_binning, t.tc_w, t.tc_h, t.p0_w, t.p0_h, t.pc_w, t.pc_h, t.used,
                  sc.draw_pitch, sc.prim_pitch,
                  (unsigned long long)sc.draw_ovf, (unsigned long long)sc.prim_ovf);
      std::printf("  vsc prim_off=%x draw_off=%x size_off=%x state_off=%x total=%x\n",
                  prim_off, draw_off, size_off, state_off, total);
      std::printf("  pcfg");
      for (unsigned i = 0; i < 32; i++) std::printf(" %x", t.pcfg[i]);
      std::printf("\n");
      std::printf("  psize");
      for (unsigned i = 0; i < 32; i++) std::printf(" %x", t.psize[i]);
      std::printf("\n");

      /* binning-pass bin size (tu_cmd_buffer.cc:3564-3573) */
      W w_bs;
      o_emit_bin_size(w_bs, t.tile_w, t.tile_h,
         {
            .render_mode = BINNING_PASS,
            .force_lrz_write_dis = false,
            .buffers_location = BUFFERS_IN_GMEM,
            .lrz_feedback_zmode_mask = info->props.has_lrz_feedback
               ? LRZ_FEEDBACK_EARLY_Z_LATE_Z : LRZ_FEEDBACK_NONE,
            .force_lrz_dis = false,
         });
      std::printf("  binsize words=%zu\n", w_bs.w.size());
      dump_words(w_bs.w);

      if (hw) {
         W w_bb;
         o_emit_binning_pass_begin(w_bb, info, t, fb_w, fb_h, sc.draw_pitch, sc.prim_pitch);
         std::printf("  binbegin words=%zu\n", w_bb.w.size());
         dump_words(w_bb.w);

         W w_be;
         o_emit_binning_pass_end(w_be, t, sc.draw_pitch, sc.prim_pitch, sc.draw_ovf, sc.prim_ovf);
         std::printf("  binend words=%zu\n", w_be.w.size());
         dump_words(w_be.w);
      }

      const std::vector<TileGeom> geoms = tile_geoms(t);
      std::printf("  tiles_geom %zu\n", geoms.size());
      for (size_t i = 0; i < geoms.size(); i++) {
         const TileGeom &g = geoms[i];
         std::printf("    %zu tx=%u ty=%u pipe=%u slot=%u mask=%x\n",
                     i, g.tx, g.ty, g.pipe, g.slot, g.mask);
      }

      /* subset of tiles with full PM4 dump */
      std::vector<size_t> sel;
      const size_t n = geoms.size();
      auto add = [&](size_t i) { if (i < n) sel.push_back(i); };
      if (n <= 32) {
         for (size_t i = 0; i < n; i++) add(i);
      } else {
         add(0); add(1); add(2); add(n - 1); add(n - 2); add(n / 2);
         unsigned trans = 0;
         for (size_t i = 1; i < n && trans < 8; i++) {
            if (geoms[i].pipe != geoms[i - 1].pipe) { add(i); trans++; }
         }
         add(n - 3); add(n / 3); add((2 * n) / 3);
      }
      std::sort(sel.begin(), sel.end());
      sel.erase(std::unique(sel.begin(), sel.end()), sel.end());
      for (size_t idx : sel) {
         const TileGeom &g = geoms[idx];
         W w_ts;
         o_emit_tile_select(w_ts, info, t, hw, g.tx, g.ty, g.pipe, g.slot, g.mask,
                            sc.draw_pitch, sc.prim_pitch);
         std::printf("  tiledump idx=%zu words=%zu\n", idx, w_ts.w.size());
         dump_words(w_ts.w);
      }

      if (tileend) {
         W w;
         o_emit_tile_render_begin_regs(w);
         std::printf("  tirbegin words=%zu\n", w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_sysmem_render_begin_regs(w);
         std::printf("  tirbegin_sys words=%zu\n", w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_lrz_buffer_null(w);
         std::printf("  lrz_null words=%zu\n", w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_lrz_disable_cntl(w);
         std::printf("  lrz_dis words=%zu\n", w.w.size());
         dump_words(w.w);

         const uint32_t cpipe = 7, cslot = 3;
         w = W{};
         o_emit_cond_for_load_stores(w, t, true, cpipe, cslot, false);
         std::printf("  cond_noskip pipe=%u slot=%u words=%zu\n", cpipe, cslot, w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_cond_for_load_stores(w, t, true, cpipe, cslot, true);
         std::printf("  cond_skip pipe=%u slot=%u words=%zu\n", cpipe, cslot, w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_cond_for_load_stores(w, t, false, cpipe, cslot, false);
         std::printf("  cond_disabled words=%zu\n", w.w.size());
         dump_words(w.w);

         for (int rh = 1; rh >= 0; rh--) {
            w = W{};
            o_emit_tile_render_end(w, rh != 0);
            std::printf("  renderend hw_binning=%d words=%zu\n", rh, w.w.size());
            dump_words(w.w);
         }

         const TileGeom &g0 = geoms[0];
         w = W{};
         o_emit_tile_select_ex(w, info, t, hw, g0.tx, g0.ty, g0.pipe, g0.slot, g0.mask,
                               sc.draw_pitch, sc.prim_pitch, true, true);
         std::printf("  tile_begin_ex idx=0 custom=1 cond=1 words=%zu\n", w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_tile_select_ex(w, info, t, hw, g0.tx, g0.ty, g0.pipe, g0.slot, g0.mask,
                               sc.draw_pitch, sc.prim_pitch, true, true);
         o_emit_lrz_buffer_null(w);
         std::printf("  tile_begin_chain idx=0 custom=1 cond=1 words=%zu\n", w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_tile_draw_end(w, t, hw, true, true, g0.pipe, g0.slot, g0.mask);
         std::printf("  tile_draw_end idx=0 hw_binning=%d draw_cond=1 words=%zu\n",
                     sc.hw_binning, w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_tile_store_begin(w);
         std::printf("  tile_store_begin words=%zu\n", w.w.size());
         dump_words(w.w);

         w = W{};
         o_emit_tile_end(w);
         std::printf("  tile_end words=%zu\n", w.w.size());
         dump_words(w.w);
      }
   }
   return 0;
}
