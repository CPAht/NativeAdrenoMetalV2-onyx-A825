// Host oracle for FD825 (Adreno 825, 0x44030000) sysmem (direct) 3D render pass framing
// and MSAA / MRT state packets emitted from Mesa 85fda3b36405 Turnip.
//
// Line-by-line transcription of:
//   tu_cmd_buffer.cc:1282-1303 tu6_emit_msaa<A8XX>            (CRB 6 pairs TPL1/GRAS/RB)
//   tu_cmd_buffer.cc:1306-1320 tu6_update_msaa<A8XX>          (samples == 0 -> 1x)
//   tu_cmd_buffer.cc:1086-1092 tu6_emit_render_cntl<A8XX>     (empty specialization)
//   tu_cmd_buffer.cc:938-1004  tu6_emit_bin_size<A8XX>        (sysmem call: bin 0x0, SYSMEM,
//                                                              LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z)
//   tu_cmd_buffer.cc:600-625   tu_emit_cache_flush_ccu<A8XX>  (CCU state switch to SYSMEM:
//                                                              invalidate/clean flush event subset,
//                                                              RB_CCU_CACHE_CNTL, VPC attr buf)
//   tu_cmd_buffer.cc:155-189   tu_emit_raw_event_write / tu_emit_event_write<A7XX+> using the
//                              freedreno_gpu_event.h A7XX+ table (needs_seqno = false rows)
//   tu_cmd_buffer.cc:303-325   tu_set_render_mode<A8XX>
//   tu_cmd_buffer.cc:1129-1163 tu6_emit_window_scissor / tu6_emit_window_offset<A8XX>
//   tu_cmd_buffer.cc:3247-3307 tu6_sysmem_render_begin<A8XX>  (no FDM, no LRZ image,
//                                                              use_cb == false)
//   tu_cmd_buffer.cc:3309-3355 tu6_sysmem_render_end<A8XX>    (no FDM, no resolves emitted)
//   tu_cmd_buffer.cc:1879-1966 tu6_emit_sysmem_resolves / tu6_emit_sysmem_unresolves preambles
//   tu_lrz.cc:861-915          tu_lrz_sysmem_begin/end (has_lrz_feedback == 1 -> tiling_begin/end;
//                              no LRZ image -> begin emits nothing, end emits LRZ disable + flush)
//
// The sysmem CCU / VPC attr-buf configuration comes from the linked Mesa
// fd_dev_info_raw(0x44030000) + fd6_calc_gmem_cache_offsets(info, 0x260000, ...), not hardcoded.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <string>
#include <vector>

static inline uint32_t fui(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

#include "common/freedreno_dev_info.h"
#include "common/fd6_gmem_cache.h"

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

static constexpr uint32_t kOnchipCbReslistOverflow = 5; /* tu_common.h enum tu_onchip_addr */

struct W {
   std::vector<uint32_t> w;
   void pkt7(uint8_t op, std::initializer_list<uint32_t> body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   void reg(const fd_reg_pair &r) {
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(r.reg), 1));
      w.push_back(static_cast<uint32_t>(r.value));
   }
   void regs2(const fd_reg_pair &a, const fd_reg_pair &b) {
      assert(b.reg == a.reg + 1);
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(a.reg), 2));
      w.push_back(static_cast<uint32_t>(a.value));
      w.push_back(static_cast<uint32_t>(b.value));
   }
   void crb(const std::vector<fd_reg_pair> &regs) {
      w.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(CP_CONTEXT_REG_BUNCH),
                               static_cast<uint16_t>(regs.size() * 2)));
      for (const auto &r : regs) {
         w.push_back(r.reg);
         w.push_back(static_cast<uint32_t>(r.value));
      }
   }
};

/* ---- Mesa transcriptions ------------------------------------------------------------- */

/* tu_util.h:159-164 tu_msaa_samples */
static enum a3xx_msaa_samples
o_msaa_samples(uint32_t vk_samples)
{
   assert(__builtin_popcount(vk_samples) == 1);
   return (enum a3xx_msaa_samples) __builtin_ctz(vk_samples);
}

/* tu_cmd_buffer.cc:165-189 tu_emit_raw_event_write<A7XX+>(needs_seqno = false) */
static void
o_emit_event(W &w, enum vgt_event_type event)
{
   const fd_reg_pair r = CP_EVENT_WRITE7_0(.event = event, .write_src = EV_WRITE_USER_32B,
                                           .write_dst = EV_DST_RAM, .write_enabled = false);
   w.pkt7(CP_EVENT_WRITE7, { static_cast<uint32_t>(r.value) });
}

/* tu_cs.h:358-361 tu_cs_emit_wfi */
static void
o_emit_wfi(W &w)
{
   w.pkt7(CP_WAIT_FOR_IDLE, {});
}

/* tu_cmd_buffer.cc:1282-1303 tu6_emit_msaa<A8XX> */
static void
o_emit_msaa(W &w, uint32_t vk_samples, bool msaa_disable)
{
   const enum a3xx_msaa_samples samples = o_msaa_samples(vk_samples);
   msaa_disable = msaa_disable || (samples == MSAA_ONE);

   std::vector<fd_reg_pair> crb;
   crb.push_back(A6XX_TPL1_RAS_MSAA_CNTL(samples));
   crb.push_back(A6XX_TPL1_DEST_MSAA_CNTL(.samples = samples, .msaa_disable = msaa_disable));
   crb.push_back(GRAS_SC_RAS_MSAA_CNTL(A8XX, samples));
   crb.push_back(GRAS_SC_DEST_MSAA_CNTL(A8XX, .samples = samples, .msaa_disable = msaa_disable));
   crb.push_back(A6XX_RB_RAS_MSAA_CNTL(samples));
   crb.push_back(A6XX_RB_DEST_MSAA_CNTL(.samples = samples, .msaa_disable = msaa_disable));
   assert(crb.size() == 6);
   w.crb(crb);
}

/* tu_cmd_buffer.cc:1306-1320 tu6_update_msaa<A8XX> */
static void
o_update_msaa(W &w, uint32_t rasterization_samples, bool msaa_disable)
{
   uint32_t samples = rasterization_samples;
   if (samples == 0)
      samples = 1;
   o_emit_msaa(w, samples, msaa_disable);
}

/* tu_cmd_buffer.cc:1086-1092 tu6_emit_render_cntl<A8XX>: empty. */
static void
o_emit_render_cntl(W &, bool)
{
}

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
      crb.push_back(RB_MRT_GMEM_DIMENSION_REG(A8XX, i, .width = bin_w, .height = bin_h));
   }
   crb.push_back(RB_DEPTH_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h));
   crb.push_back(RB_STENCIL_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h));
   w.crb(crb);

   w.reg(RB_RESOLVE_CNTL_3(A8XX, .binw = bin_w, .binh = bin_h));
}

/* tu_cmd_buffer.cc:600-625 emit_rb_ccu_cntl<A8XX> (sysmem: gmem == false) */
static void
o_emit_rb_ccu_cntl_sysmem(W &w, const struct fd6_gmem_config &cfg)
{
   w.reg(RB_CCU_CACHE_CNTL(A8XX,
                           .depth_cache_size = (enum a6xx_ccu_cache_size)cfg.depth_cache_fraction,
                           .depth_offset = cfg.depth_ccu_offset,
                           .color_cache_size = (enum a6xx_ccu_cache_size)cfg.color_cache_fraction,
                           .color_offset = cfg.color_ccu_offset));
}

/* tu_cmd_buffer.cc:580-598 emit_vpc_attr_buf<A8XX> (sysmem: gmem == false) */
static void
o_emit_vpc_attr_buf_sysmem(W &w, const struct fd_dev_info *info,
                           const struct fd6_gmem_config &cfg)
{
   if (!info->props.has_gmem_vpc_attr_buf)
      return;
   std::vector<fd_reg_pair> crb;
   crb.push_back(VPC_ATTR_BUF_GMEM_SIZE(A8XX, cfg.vpc_attr_buf_size));
   crb.push_back(VPC_ATTR_BUF_GMEM_BASE(A8XX, cfg.vpc_attr_buf_offset));
   crb.push_back(PC_ATTR_BUF_GMEM_SIZE(A8XX, cfg.vpc_attr_buf_size));
   crb.push_back(VPC_POS_BUF_GMEM_SIZE(A8XX, cfg.vpc_pos_buf_size));
   crb.push_back(VPC_POS_BUF_GMEM_BASE(A8XX, cfg.vpc_pos_buf_offset));
   crb.push_back(PC_POS_BUF_GMEM_SIZE(A8XX, cfg.vpc_pos_buf_size));
   crb.push_back(VPC_BV_POS_BUF_GMEM_BASE(A8XX, cfg.vpc_bv_pos_buf_offset));
   crb.push_back(VPC_BV_POS_BUF_GMEM_SIZE(A8XX, cfg.vpc_bv_pos_buf_size));
   crb.push_back(PC_BV_POS_BUF_GMEM_SIZE(A8XX, cfg.vpc_bv_pos_buf_size));
   assert(crb.size() == 9);
   w.crb(crb);
}

/* tu_cmd_buffer.cc:701-752 tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM) with pending
 * cache->flush_bits == 0 and previous CCU state `prev` (0 = UNKNOWN, 1 = GMEM, 2 = SYSMEM). */
static void
o_cache_flush_ccu_sysmem(W &w, const struct fd_dev_info *info,
                         const struct fd6_gmem_config &cfg, int prev, bool has_vpc)
{
   assert(prev >= 0 && prev <= 2);
   if (prev == 2)
      return; /* ccu_state already SYSMEM: filter_bits unchanged, flush_bits == 0 -> no packets */

   /* tu_emit_cache_flush_ccu: if (state != TU_CMD_CCU_GMEM) clean color+depth;
    * always invalidate color+depth; tu_emit_flushes order (freedreno_gpu_event A7XX+ rows,
    * all needs_seqno == false). */
   if (prev != 1) {
      o_emit_event(w, CCU_CLEAN_COLOR);
      o_emit_event(w, CCU_CLEAN_DEPTH);
   }
   o_emit_event(w, CCU_INVALIDATE_COLOR);
   o_emit_event(w, CCU_INVALIDATE_DEPTH);

   o_emit_rb_ccu_cntl_sysmem(w, cfg);

   if (info->props.has_gmem_vpc_attr_buf && has_vpc) {
      /* tu7_thread_control(cs, CP_SET_THREAD_BOTH) */
      w.pkt7(CP_THREAD_CONTROL, { static_cast<uint32_t>(CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BOTH)) });
      o_emit_vpc_attr_buf_sysmem(w, info, cfg);
      /* tu7_set_thread_br_patchpoint(cmd, cs, false): emitted original value
       * THREAD(BR) | CONCURRENT_BIN_DISABLE (later patched to THREAD(BR) if CB enabled). */
      w.pkt7(CP_THREAD_CONTROL, { static_cast<uint32_t>(
         CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR) |
         CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE) });
   }
}

/* tu_cmd_buffer.cc:3247-3307 tu6_sysmem_render_begin<A8XX> (no FDM, no LRZ image,
 * use_cb == false, no autotune). prev: see o_cache_flush_ccu_sysmem. */
static void
o_sysmem_render_begin(W &w, const struct fd_dev_info *info,
                      const struct fd6_gmem_config &cfg, uint32_t fb_w, uint32_t fb_h,
                      int prev, bool has_vpc)
{
   /* tu_lrz_sysmem_begin -> tu_lrz_tiling_begin: !lrz.image_view -> return (0 dwords). */
   o_emit_window_scissor(w, 0, 0, fb_w - 1, fb_h - 1);
   o_emit_window_offset(w, 0, 0);
   o_emit_bin_size(w, 0, 0, {
      .render_mode = RENDERING_PASS,
      .force_lrz_write_dis = !info->props.has_lrz_feedback,
      .buffers_location = BUFFERS_IN_SYSMEM,
      .lrz_feedback_zmode_mask = info->props.has_lrz_feedback
         ? LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z : LRZ_FEEDBACK_NONE,
      .force_lrz_dis = false,
   });
   /* tu7_emit_sysmem_render_begin_regs<A8XX> */
   w.reg(RB_BUFFER_CNTL(A8XX, .z_sysmem = true, .s_sysmem = true,
                        .rt0_sysmem = true, .rt1_sysmem = true, .rt2_sysmem = true,
                        .rt3_sysmem = true, .rt4_sysmem = true, .rt5_sysmem = true,
                        .rt6_sysmem = true, .rt7_sysmem = true));
   w.reg(RB_CLEAR_TARGET(A8XX, .clear_mode = CLEAR_MODE_SYSMEM));
   o_set_render_mode(w, RM6_DIRECT_RENDER, false);
   w.pkt7(CP_SKIP_IB2_ENABLE_GLOBAL, { 0x0 });
   o_cache_flush_ccu_sysmem(w, info, cfg, prev, has_vpc);
   w.pkt7(CP_SET_VISIBILITY_OVERRIDE, { 0x1 });
   w.pkt7(CP_SET_MODE, { 0x0 });
   if (info->props.has_hw_bin_scaling) {
      w.reg(GRAS_BIN_FOVEAT(A8XX, .binscaleen = false));
      w.reg(RB_BIN_FOVEAT(A8XX, .binscaleen = false));
   }
}

/* tu_lrz.cc:810-856 tu_lrz_tiling_end<A8XX> without LRZ image view, as reached from
 * tu_lrz_sysmem_end when has_lrz_feedback == 1. */
static void
o_lrz_tiling_end_no_image(W &w)
{
   /* tu6_write_lrz_cntl(.enable = false): FD825 lrz_track_quirk == 0 -> pkt4. */
   w.reg(GRAS_LRZ_CNTL(A8XX, .enable = false));
   w.reg(GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = false, .fc_enable = false));
   o_emit_event(w, LRZ_CACHE_FLUSH);
}

/* tu_cmd_buffer.cc:3309-3355 tu6_sysmem_render_end<A8XX> (no resolves, no FDM, no autotune) */
static void
o_sysmem_render_end(W &w)
{
   w.pkt7(CP_SKIP_IB2_ENABLE_GLOBAL, { 0x0 });
   o_lrz_tiling_end_no_image(w);
   uint32_t flags = CP_EVENT_WRITE7_0(.event = DUMMY_EVENT,
                                      .write_src = EV_WRITE_USER_32B,
                                      .write_dst = EV_DST_ONCHIP,
                                      .write_enabled = true).value;
   flags |= CP_EVENT_WRITE7_0_CLEAR_RENDER_RESOURCE;
   w.pkt7(CP_EVENT_WRITE7, { flags, kOnchipCbReslistOverflow, 0u, 0u });
}

/* tu_cmd_buffer.cc:1879-1923 tu6_emit_sysmem_resolves preamble (resolve_count > 0) */
static void
o_sysmem_resolve_begin(W &w, bool resolve_depth_stencil)
{
   o_emit_event(w, CCU_CLEAN_COLOR);
   if (resolve_depth_stencil)
      o_emit_event(w, CCU_CLEAN_DEPTH);
   o_emit_event(w, CACHE_INVALIDATE7);
   o_emit_wfi(w);
}

/* tu_cmd_buffer.cc:1926-1966 tu6_emit_sysmem_unresolves preamble + epilogue */
static void
o_sysmem_unresolve_begin(W &w)
{
   o_emit_event(w, CCU_CLEAN_COLOR);
   o_emit_event(w, CACHE_INVALIDATE7);
   o_emit_wfi(w);
}

static void
o_sysmem_unresolve_end(W &w, bool unresolve_ds)
{
   o_emit_event(w, CCU_CLEAN_COLOR);
   o_emit_event(w, CCU_INVALIDATE_COLOR);
   if (unresolve_ds) {
      o_emit_event(w, CCU_CLEAN_DEPTH);
      o_emit_event(w, CCU_INVALIDATE_DEPTH);
   }
   o_emit_wfi(w);
}

/* ---- golden output ------------------------------------------------------------------- */

static void
print_words(const W &w)
{
   for (size_t i = 0; i < w.w.size(); ++i) {
      if (i % 12 == 0) std::printf("    ");
      std::printf("%08x", w.w[i]);
      if (i + 1 == w.w.size() || (i % 12) == 11) std::printf("\n");
      else std::printf(" ");
   }
   if (w.w.empty()) std::printf("    (empty)\n");
}

static void
print_section(const char *label, const W &w)
{
   std::printf("  %s words=%zu\n", label, w.w.size());
   print_words(w);
}

static void
print_case(const char *name)
{
   std::printf("case %s\n", name);
}

static W
concat(std::initializer_list<const W *> parts)
{
   W out;
   for (const W *p : parts)
      out.w.insert(out.w.end(), p->w.begin(), p->w.end());
   return out;
}

int main() {
   struct fd_dev_id id = {};
   id.chip_id = 0x44030000u;
   const struct fd_dev_info *info = fd_dev_info_raw(&id);
   if (!info) {
      std::printf("no FD825 dev info\n");
      return 1;
   }
   const unsigned gmemsize = 0x260000u;
   struct fd6_gmem_config gmem = {}, sysmem = {};
   fd6_calc_gmem_cache_offsets(info, gmemsize, &gmem, &sysmem);

   std::printf("# FD825 device: gmem_align=64x32 num_vsc_pipes=32 (fd_dev_info_raw 0x44030000)\n");
   std::printf("# sysmem cfg: color_ccu_offset=0x%x depth_ccu_offset=0x%x color_fraction=%u "
               "depth_fraction=%u vpc_attr=0x%x@0x%x vpc_pos=0x%x@0x%x vpc_bv_pos=0x%x@0x%x "
               "has_gmem_vpc_attr_buf=%d\n",
               sysmem.color_ccu_offset, sysmem.depth_ccu_offset, sysmem.color_cache_fraction,
               sysmem.depth_cache_fraction, sysmem.vpc_attr_buf_size,
               sysmem.vpc_attr_buf_offset, sysmem.vpc_pos_buf_size, sysmem.vpc_pos_buf_offset,
               sysmem.vpc_bv_pos_buf_size, sysmem.vpc_bv_pos_buf_offset,
               (int)info->props.has_gmem_vpc_attr_buf);
   std::printf("# oracle: Mesa 85fda3b36405 tu_cmd_buffer.cc / tu_lrz.cc transcription, "
               "A8XX pack macros (T2.5 sysmem_3d direct pass framing + MSAA state)\n");

   /* ---- MSAA / MRT state ---- */
   struct MsaaCase { const char *name; uint32_t samples; bool disable; bool update_zero; };
   const MsaaCase msaa_cases[] = {
      { "msaa_1x", 1, false, false },
      { "msaa_2x", 2, false, false },
      { "msaa_4x", 4, false, false },
      { "msaa_8x", 8, false, false },
      { "msaa_4x_disable", 4, true, false },
      { "msaa_1x_disable_input", 1, true, false },
      { "update_msaa_zero", 0, false, true },
      { "update_msaa_4x", 4, false, true },
   };
   for (const MsaaCase &c : msaa_cases) {
      print_case(c.name);
      W w;
      if (c.update_zero) o_update_msaa(w, c.samples, c.disable);
      else o_emit_msaa(w, c.samples, c.disable);
      print_section("msaa", w);
   }

   print_case("render_cntl_binning");
   {
      W w;
      o_emit_render_cntl(w, true);
      print_section("render_cntl", w);
   }
   print_case("render_cntl_draw");
   {
      W w;
      o_emit_render_cntl(w, false);
      print_section("render_cntl", w);
   }

   /* ---- sysmem bin size ---- */
   print_case("sysmem_bin_size");
   {
      W w;
      o_emit_bin_size(w, 0, 0, {
         .render_mode = RENDERING_PASS,
         .force_lrz_write_dis = !info->props.has_lrz_feedback,
         .buffers_location = BUFFERS_IN_SYSMEM,
         .lrz_feedback_zmode_mask = info->props.has_lrz_feedback
            ? LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z : LRZ_FEEDBACK_NONE,
         .force_lrz_dis = false,
      });
      print_section("binsize", w);
   }

   /* ---- CCU switch to sysmem ---- */
   struct CcuCase { const char *name; int prev; bool vpc; };
   const CcuCase ccu_cases[] = {
      { "ccu_sysmem_prev_gmem", 1, true },
      { "ccu_sysmem_prev_unknown", 0, true },
      { "ccu_sysmem_prev_sysmem", 2, true },
      { "ccu_sysmem_prev_gmem_novpc", 1, false },
   };
   for (const CcuCase &c : ccu_cases) {
      print_case(c.name);
      W w;
      o_cache_flush_ccu_sysmem(w, info, sysmem, c.prev, c.vpc);
      print_section("ccu", w);
   }

   /* ---- sysmem render begin (full sequence) ---- */
   struct BeginCase { const char *name; uint32_t w; uint32_t h; int prev; bool vpc; };
   const BeginCase begin_cases[] = {
      { "sysmem_begin_prev_gmem", 1280, 2772, 1, true },
      { "sysmem_begin_prev_unknown", 1280, 2772, 0, true },
      { "sysmem_begin_prev_sysmem", 1280, 2772, 2, true },
      { "sysmem_begin_novpc_prev_gmem", 1280, 2772, 1, false },
   };
   for (const BeginCase &c : begin_cases) {
      print_case(c.name);
      W w;
      o_sysmem_render_begin(w, info, sysmem, c.w, c.h, c.prev, c.vpc);
      print_section("all", w);
   }

   /* ---- sysmem render end ---- */
   print_case("sysmem_end");
   {
      W w;
      o_sysmem_render_end(w);
      print_section("all", w);
   }

   /* ---- resolve / unresolve preambles ---- */
   print_case("resolve_begin_color");
   {
      W w;
      o_sysmem_resolve_begin(w, false);
      print_section("resolve_begin", w);
   }
   print_case("resolve_begin_ds");
   {
      W w;
      o_sysmem_resolve_begin(w, true);
      print_section("resolve_begin", w);
   }
   print_case("unresolve_begin");
   {
      W w;
      o_sysmem_unresolve_begin(w);
      print_section("unresolve_begin", w);
   }
   print_case("unresolve_end_color");
   {
      W w;
      o_sysmem_unresolve_end(w, false);
      print_section("unresolve_end", w);
   }
   print_case("unresolve_end_ds");
   {
      W w;
      o_sysmem_unresolve_end(w, true);
      print_section("unresolve_end", w);
   }

   /* ---- composed: full sysmem pass frame (begin prev_gmem + end) ---- */
   print_case("sysmem_pass_begin_end_prev_gmem");
   {
      W b;
      o_sysmem_render_begin(b, info, sysmem, 1280, 2772, 1, true);
      W e;
      o_sysmem_render_end(e);
      W all = concat({ &b, &e });
      print_section("all", all);
   }

   return 0;
}
