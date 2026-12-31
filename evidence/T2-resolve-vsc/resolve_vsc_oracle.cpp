// Host oracle for FD825 (Adreno 825, 0x44030000) resolve/store blit payloads and
// VSC state handoff (A7XX+ CP packets) emitted from Mesa 85fda3b36405 Turnip.
//
// Line-by-line transcription of:
//   tu_clear_blit.cc:2282-2315  event_blit_setup
//   tu_clear_blit.cc:2341-2390  event_blit_run (2D color + D32S8 depth / separate stencil)
//   tu_image.cc:144-169         tu_layer_address / tu_layer_flag_address /
//                               tu_cs_image_ref_2d(A7XX+) / tu_cs_image_flag_ref
//   tu_clear_blit.cc:4090-4105  tu_emit_resolve_group (CCU_END_RESOLVE_GROUP)
//   tu_clear_blit.cc:5467-5538  tu_emit_blit fast-path prologue (BLIT_EVENT_STORE_AND_CLEAR
//                               clear-color block)
//   tu_cmd_buffer.cc:1095-1127  tu6_emit_blit_scissor
//   tu_cmd_buffer.cc:165-189    tu_emit_raw_event_write / tu_emit_event_write (A7XX+ rows
//                               from freedreno_gpu_event.h: CCU_RESOLVE, CCU_END_RESOLVE_GROUP
//                               are needs_seqno=false raw events)
//   tu_cmd_buffer.cc:283-303    tu_emit_vsc (A7XX+ CP_SET_PSEUDO_REG path)
//   tu_cmd_buffer.cc:3585-3668  tu6_tile_render_begin VSC state handoff guard:
//                               CP_SKIP_IB2_ENABLE_GLOBAL/LOCAL, REG_A6XX_VSC_CHANNEL_VISIBILITY
//                               all-visible, CP_REG_TO_MEM, CP_WAIT_MEM_WRITES, CP_WAIT_FOR_ME,
//                               CP_THREAD_CONTROL, CP_EVENT_WRITE7(INC_BV_COUNT),
//                               RM7_BIN_VISIBILITY_END, CP_BV_BR_COUNT_OPS,
//                               CP_MEM_TO_SCRATCH_MEM.
//
// View-derived dwords (RB_RESOLVE_SYSTEM_BUFFER_INFO, pitches, addresses) are caller inputs
// here, matching Mesa where they come from struct fdl6_view (T2.1 descriptor layer); the
// sequence itself is emitted with the generated Mesa pack macros.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <string>
#include <vector>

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
   void pkt4v(uint32_t reg, const std::vector<uint32_t> &vals) {
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(vals.size())));
      for (uint32_t v : vals) w.push_back(v);
   }
   void pkt4(uint32_t reg, std::initializer_list<uint32_t> vals) {
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(vals.size())));
      for (uint32_t v : vals) w.push_back(v);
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
   void qw(uint64_t v) {
      w.push_back(static_cast<uint32_t>(v));
      w.push_back(static_cast<uint32_t>(v >> 32));
   }
};

/* ---- blit state ---------------------------------------------------------------------- */

struct BltView {
   /* fdl6_view fields used by event_blit_run / tu_cs_image_ref_2d. */
   uint32_t info;         /* RB_RESOLVE_SYSTEM_BUFFER_INFO (dword) */
   uint64_t base_addr;
   uint64_t layer_size;
   uint32_t pitch;
   uint64_t ubwc_addr;
   uint64_t ubwc_layer_size;
   uint32_t flag_pitch;
   bool is_d32s8;
   uint64_t depth_addr;
   uint32_t depth_pitch;
   uint64_t stencil_addr;
   uint32_t stencil_pitch;
};

struct BltAtt {
   uint32_t samples;       /* VkSampleCountFlagBits (power of two) */
   bool is_int;
   bool is_depth_or_stencil;
   uint32_t gmem_depth_offset;
   uint32_t gmem_stencil_offset;
   bool has_att;
};

/* tu_util.h:159-164 tu_msaa_samples */
static enum a3xx_msaa_samples
o_msaa_samples(uint32_t samples)
{
   assert(__builtin_popcount(samples) == 1);
   return (enum a3xx_msaa_samples) __builtin_ctz(samples);
}

/* tu_image.h tu_fdl_view_{depth,stencil}: pkt_field_set(COLOR_FORMAT, view->info, FMT) */
static uint32_t
o_set_color_format(uint32_t info, enum a6xx_format fmt)
{
   return (info & ~A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT__MASK) |
          A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT(fmt);
}

/* tu_clear_blit.cc:2282-2315 event_blit_setup */
static void
o_event_blit_setup(W &w, const BltAtt &att, enum a6xx_blit_event_type type,
                   uint32_t clear_mask, uint32_t buffer_id)
{
   w.reg(A6XX_RB_RESOLVE_GMEM_BUFFER_INFO(o_msaa_samples(att.samples)));
   w.pkt4(REG_A6XX_RB_RESOLVE_CNTL_0, { 0 });
   w.reg(A6XX_RB_RESOLVE_OPERATION(.type = type,
                                   .sample_0 = att.is_int || att.is_depth_or_stencil,
                                   .depth = att.is_depth_or_stencil,
                                   .clear_mask = clear_mask,
                                   .buffer_id = buffer_id));
}

/* tu_clear_blit.cc:2341-2390 event_blit_run (+ tu_image.cc:144-169 for layers) */
static void
o_event_blit_run(W &w, const BltView &v, uint32_t layer, const BltAtt &att, bool separate_stencil)
{
   if (v.is_d32s8) {
      if (!separate_stencil) {
         uint64_t addr = v.depth_addr;
         w.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO, {
            o_set_color_format(v.info, FMT6_32_FLOAT),
            static_cast<uint32_t>(addr), static_cast<uint32_t>(addr >> 32),
            static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(v.depth_pitch).value) });
         w.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_FLAG_BUFFER_BASE, {
            static_cast<uint32_t>(v.ubwc_addr + v.ubwc_layer_size * layer),
            static_cast<uint32_t>((v.ubwc_addr + v.ubwc_layer_size * layer) >> 32),
            v.flag_pitch });
      } else {
         uint64_t addr = v.stencil_addr;
         uint32_t info = o_set_color_format(v.info, FMT6_8_UINT) &
                         ~A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_FLAGS;
         w.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO, {
            info,
            static_cast<uint32_t>(addr), static_cast<uint32_t>(addr >> 32),
            static_cast<uint32_t>(A6XX_RB_RESOLVE_SYSTEM_BUFFER_PITCH(v.stencil_pitch).value) });
      }
   } else {
      uint64_t addr = v.base_addr + v.layer_size * layer;
      w.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO, {
         v.info,
         static_cast<uint32_t>(addr), static_cast<uint32_t>(addr >> 32),
         static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(v.pitch).value) });
      uint64_t faddr = v.ubwc_addr + v.ubwc_layer_size * layer;
      w.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_FLAG_BUFFER_BASE, {
         static_cast<uint32_t>(faddr), static_cast<uint32_t>(faddr >> 32), v.flag_pitch });
   }

   if (att.has_att) {
      if (v.is_d32s8 && separate_stencil)
         w.reg(A6XX_RB_RESOLVE_GMEM_BUFFER_BASE(.dword = att.gmem_stencil_offset));
      else
         w.reg(A6XX_RB_RESOLVE_GMEM_BUFFER_BASE(.dword = att.gmem_depth_offset));
   }

   /* tu_emit_event_write<A7XX>(FD_CCU_RESOLVE): raw CCU_RESOLVE, needs_seqno=false */
   w.pkt7(CP_EVENT_WRITE7, { CP_EVENT_WRITE7_0(.event = CCU_RESOLVE,
                                               .write_src = EV_WRITE_USER_32B,
                                               .write_dst = EV_DST_RAM,
                                               .write_enabled = false).value });
}

/* tu_clear_blit.cc:4090-4105 tu_emit_resolve_group (CHIP != A6XX, pending_resolves) */
static void
o_emit_resolve_group(W &w)
{
   w.pkt7(CP_EVENT_WRITE7, { CP_EVENT_WRITE7_0(.event = CCU_END_RESOLVE_GROUP,
                                               .write_src = EV_WRITE_USER_32B,
                                               .write_dst = EV_DST_RAM,
                                               .write_enabled = false).value });
}

/* tu_cmd_buffer.cc:1095-1127 tu6_emit_blit_scissor (gmem_align 64x32 on FD825) */
static void
o_emit_blit_scissor(W &w, uint32_t gmem_align_w, uint32_t gmem_align_h,
                    uint32_t ox, uint32_t oy, uint32_t ew, uint32_t eh, bool align)
{
   if (ew == 0 || eh == 0)
      return;
   uint32_t x1 = ox, y1 = oy;
   uint32_t x2 = x1 + ew - 1, y2 = y1 + eh - 1;
   if (align) {
      x1 = x1 & ~(gmem_align_w - 1);
      y1 = y1 & ~(gmem_align_h - 1);
      x2 = ((x2 + 1 + gmem_align_w - 1) & ~(gmem_align_w - 1)) - 1;
      y2 = ((y2 + 1 + gmem_align_h - 1) & ~(gmem_align_h - 1)) - 1;
   }
   w.regs2(A6XX_RB_RESOLVE_CNTL_1(.x = x1, .y = y1),
           A6XX_RB_RESOLVE_CNTL_2(.x = x2, .y = y2));
}

/* tu_clear_blit.cc:5504-5506: BLIT_EVENT_STORE_AND_CLEAR clear-color block */
static void
o_emit_clear_color(W &w, const uint32_t vals[4])
{
   w.pkt4(REG_A6XX_RB_RESOLVE_CLEAR_COLOR_DW0, { vals[0], vals[1], vals[2], vals[3] });
}

/* ---- VSC state handoff --------------------------------------------------------------- */

/* tu_cmd_buffer.cc:3594-3605: non-binning path marks all VSC pipes visible */
static void
o_vsc_mark_all_visible(W &w, uint32_t pipe_count)
{
   std::vector<uint32_t> vals(pipe_count, ~0u);
   w.pkt4v(REG_A6XX_VSC_CHANNEL_VISIBILITY(0), vals);
}

/* tu_cmd_buffer.cc:3611-3618: CP_REG_TO_MEM(VSC_CHANNEL_VISIBILITY(0), cnt 32) + qw address */
static void
o_vsc_save(W &w, uint64_t state_addr)
{
   w.pkt7(CP_REG_TO_MEM, { CP_REG_TO_MEM_0_REG(REG_A6XX_VSC_CHANNEL_VISIBILITY(0)) |
                              CP_REG_TO_MEM_0_CNT(32),
                           static_cast<uint32_t>(state_addr),
                           static_cast<uint32_t>(state_addr >> 32) });
}

static void
o_vsc_sync(W &w)
{
   w.pkt7(CP_WAIT_MEM_WRITES, {});
   w.pkt7(CP_WAIT_FOR_ME, {});
}

/* tu_cs.h:538-542 tu7_thread_control / tu7_set_thread_br_patchpoint emission */
static void
o_thread_control(W &w, enum cp_thread thread, bool concurrent_bin_disable)
{
   uint32_t v = CP_THREAD_CONTROL_0_THREAD(thread);
   if (concurrent_bin_disable)
      v |= CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE;
   w.pkt7(CP_THREAD_CONTROL, { v });
}

/* tu_cmd_buffer.cc:3640-3648: BV done event + RM7_BIN_VISIBILITY_END marker */
static void
o_bv_done(W &w)
{
   w.pkt7(CP_EVENT_WRITE7, { CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) |
                             CP_EVENT_WRITE7_0_INC_BV_COUNT });
   w.pkt7(CP_SET_MARKER, { A8XX_CP_SET_MARKER_0_MODE(RM7_BIN_VISIBILITY_END) });
}

static void
o_bv_br_count_op(W &w, enum pipe_count_op op)
{
   w.pkt7(CP_BV_BR_COUNT_OPS, { CP_BV_BR_COUNT_OPS_0_OP(op) });
}

/* tu_cmd_buffer.cc:288-301 tu_emit_vsc<A7XX+> */
static void
o_emit_vsc_pseudo(W &w, uint64_t draw_base, uint64_t size_base, uint64_t prim_base)
{
   w.pkt7(CP_SET_PSEUDO_REG, {
      A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_PIPE_DATA_DRAW_BASE),
      static_cast<uint32_t>(draw_base), static_cast<uint32_t>(draw_base >> 32),
      A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_SIZE_BASE),
      static_cast<uint32_t>(size_base), static_cast<uint32_t>(size_base >> 32),
      A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_PIPE_DATA_PRIM_BASE),
      static_cast<uint32_t>(prim_base), static_cast<uint32_t>(prim_base >> 32) });
}

/* tu_cmd_buffer.cc:3664-3668: CP_MEM_TO_SCRATCH_MEM(count, offset, qw address) */
static void
o_vsc_restore(W &w, uint32_t count, uint32_t offset, uint64_t state_addr)
{
   w.pkt7(CP_MEM_TO_SCRATCH_MEM, { count, offset,
                                   static_cast<uint32_t>(state_addr),
                                   static_cast<uint32_t>(state_addr >> 32) });
}

static void
o_skip_ib2(W &w, bool local, bool enable)
{
   w.pkt7(local ? CP_SKIP_IB2_ENABLE_LOCAL : CP_SKIP_IB2_ENABLE_GLOBAL, { enable ? 1u : 0u });
}

/* ---- output helpers ------------------------------------------------------------------ */

static void
print_section(const char *name, const std::vector<uint32_t> &w)
{
   printf("  %s words=%zu\n", name, w.size());
   for (size_t i = 0; i < w.size(); i += 12) {
      printf("   ");
      for (size_t j = i; j < w.size() && j < i + 12; j++)
         printf(" %08x", w[j]);
      printf("\n");
   }
}

static void
emit_blit_case(const char *name, const BltView &v, uint32_t layer, const BltAtt &att,
               enum a6xx_blit_event_type type, bool store_and_clear, uint32_t clear_mask,
               uint32_t buffer_id, bool separate_stencil, bool has_dst,
               uint32_t gmem_align_w, uint32_t gmem_align_h,
               uint32_t ox, uint32_t oy, uint32_t ew, uint32_t eh, bool align_scissor)
{
   printf("case %s event=%u samples=%u separate_stencil=%d buffer_id=%u\n",
          name, (unsigned)type, att.samples, separate_stencil ? 1 : 0, buffer_id);

   W clear;
   if (store_and_clear) {
      const uint32_t vals[4] = { 0x3f800000u, 0x00000000u, 0x40490fdbu, 0x7f800000u };
      o_emit_clear_color(clear, vals);
   }
   print_section("clearcolor", clear.w);

   W setup;
   o_event_blit_setup(setup, att, type, clear_mask, buffer_id);
   print_section("blitsetup", setup.w);

   W scissor;
   o_emit_blit_scissor(scissor, gmem_align_w, gmem_align_h, ox, oy, ew, eh, align_scissor);
   print_section("scissor", scissor.w);

   W dst;
   if (has_dst)
      o_event_blit_run(dst, v, layer, att, separate_stencil);
   print_section("blitdst", dst.w);

   W grp;
   o_emit_resolve_group(grp);
   print_section("group", grp.w);
}

static void
emit_unit_case(const char *name, const std::vector<uint32_t> &w, const char *section)
{
   printf("case %s\n", name);
   print_section(section, w);
}

int main(void)
{
   printf("# FD825 device: gmem_align=64x32 num_vsc_pipes=32 (fd_dev_info_raw 0x44030000)\n");
   printf("# oracle: Mesa 85fda3b36405 tu_clear_blit.cc / tu_image.cc / tu_cmd_buffer.cc transcription, A8XX pack macros (T2.5 resolve/store blit payload + VSC state handoff)\n");

   /* ---- blit cases --------------------------------------------------------------- */
   BltView rgba8 = {};
   rgba8.info = A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_TILE_MODE(TILE6_LINEAR) |
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_SAMPLES(MSAA_ONE) |
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT(FMT6_8_8_8_8_UNORM) |
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_SWAP(WZYX);
   rgba8.base_addr = 0x10000000ull;
   rgba8.layer_size = 0x4000ull;
   rgba8.pitch = 0x100u;
   rgba8.ubwc_addr = 0x11000000ull;
   rgba8.ubwc_layer_size = 0x400ull;
   rgba8.flag_pitch = 0x1000u;
   rgba8.is_d32s8 = false;

   BltAtt a_rgba8 = {};
   a_rgba8.samples = 1;
   a_rgba8.is_int = false;
   a_rgba8.is_depth_or_stencil = false;
   a_rgba8.gmem_depth_offset = 0x0;
   a_rgba8.gmem_stencil_offset = 0x0;
   a_rgba8.has_att = true;

   emit_blit_case("store_rgba8_msaa1", rgba8, 0, a_rgba8, BLIT_EVENT_STORE, false, 0, 0,
                  false, true, 64, 32, 0, 0, 128, 128, false);

   BltView rgba8_msaa4 = rgba8;
   rgba8_msaa4.info = A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_TILE_MODE(TILE6_3) |
                      A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_FLAGS |
                      A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_SAMPLES(MSAA_FOUR) |
                      A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT(FMT6_8_8_8_8_UNORM) |
                      A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_SWAP(WZYX);
   rgba8_msaa4.base_addr = 0x20000000ull;
   rgba8_msaa4.layer_size = 0x10000ull;
   rgba8_msaa4.pitch = 0x200u;
   rgba8_msaa4.ubwc_addr = 0x21000000ull;
   rgba8_msaa4.ubwc_layer_size = 0x800ull;
   rgba8_msaa4.flag_pitch = 0x2000u;

   BltAtt a_msaa4 = a_rgba8;
   a_msaa4.samples = 4;
   a_msaa4.gmem_depth_offset = 0x12340;

   emit_blit_case("resolve_rgba8_msaa4_layer1", rgba8_msaa4, 1, a_msaa4, BLIT_EVENT_STORE, false,
                  0, 0, false, true, 64, 32, 3, 5, 61, 57, true);

   emit_blit_case("store_and_clear_rgba8", rgba8, 0, a_rgba8, BLIT_EVENT_STORE_AND_CLEAR, true,
                  0x0000000fu, 2, false, true, 64, 32, 10, 20, 0, 0, false);

   BltView d32s8 = {};
   d32s8.info = A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_TILE_MODE(TILE6_LINEAR) |
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_SAMPLES(MSAA_ONE) |
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT(FMT6_32_FLOAT) |
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_SWAP(WZYX);
   d32s8.base_addr = 0x30000000ull;
   d32s8.layer_size = 0x8000ull;
   d32s8.pitch = 0x300u;
   d32s8.ubwc_addr = 0x31000000ull;
   d32s8.ubwc_layer_size = 0x600ull;
   d32s8.flag_pitch = 0x3000u;
   d32s8.is_d32s8 = true;
   d32s8.depth_addr = 0x30000000ull;
   d32s8.depth_pitch = 0x300u;
   d32s8.stencil_addr = 0x32000000ull;
   d32s8.stencil_pitch = 0x80u;

   BltAtt a_d32s8 = a_rgba8;
   a_d32s8.is_depth_or_stencil = true;
   a_d32s8.gmem_depth_offset = 0x4000;
   a_d32s8.gmem_stencil_offset = 0x8000;

   emit_blit_case("store_d32s8_depth", d32s8, 0, a_d32s8, BLIT_EVENT_STORE, false, 0, 0x8,
                  false, true, 64, 32, 0, 0, 64, 64, false);

   emit_blit_case("store_d32s8_stencil", d32s8, 0, a_d32s8, BLIT_EVENT_STORE, false, 0, 0x9,
                  true, true, 64, 32, 0, 0, 64, 64, false);

   BltAtt a_noatt = a_rgba8;
   a_noatt.has_att = false;
   emit_blit_case("resolve_to_sysmem_texture", rgba8, 0, a_noatt, BLIT_EVENT_STORE, false, 0, 1,
                  false, true, 64, 32, 0, 0, 128, 128, false);

   /* ---- VSC state handoff unit sequences ----------------------------------------- */
   emit_unit_case("unit_markall_pipes32", [&] {
      W w; o_vsc_mark_all_visible(w, 32); return w.w;
   }(), "markall");

   emit_unit_case("unit_vsc_save", [&] {
      W w; o_vsc_save(w, 0x40a1080ull); return w.w;
   }(), "save");

   emit_unit_case("unit_vsc_sync", [&] {
      W w; o_vsc_sync(w); return w.w;
   }(), "sync");

   emit_unit_case("unit_thread_bv", [&] {
      W w; o_thread_control(w, CP_SET_THREAD_BV, false); return w.w;
   }(), "thread");

   emit_unit_case("unit_thread_br", [&] {
      W w; o_thread_control(w, CP_SET_THREAD_BR, false); return w.w;
   }(), "thread");

   emit_unit_case("unit_thread_br_nocb", [&] {
      W w; o_thread_control(w, CP_SET_THREAD_BR, true); return w.w;
   }(), "thread");

   emit_unit_case("unit_thread_both", [&] {
      W w; o_thread_control(w, CP_SET_THREAD_BOTH, false); return w.w;
   }(), "thread");

   emit_unit_case("unit_bv_done", [&] {
      W w; o_bv_done(w); return w.w;
   }(), "bv_done");

   emit_unit_case("unit_count_br_wait_bv", [&] {
      W w; o_bv_br_count_op(w, PIPE_BR_WAIT_FOR_BV); return w.w;
   }(), "count_op");

   emit_unit_case("unit_count_bv_wait_br", [&] {
      W w; o_bv_br_count_op(w, PIPE_BV_WAIT_FOR_BR); return w.w;
   }(), "count_op");

   emit_unit_case("unit_vsc_pseudo", [&] {
      W w; o_emit_vsc_pseudo(w, 0x408080ull, 0x40a1000ull, 0x400000ull);
      return w.w;
   }(), "pseudo");

   emit_unit_case("unit_vsc_restore", [&] {
      W w; o_vsc_restore(w, 32, 0, 0x40a1080ull); return w.w;
   }(), "restore");

   emit_unit_case("unit_skip_global_off", [&] {
      W w; o_skip_ib2(w, false, false); return w.w;
   }(), "skip");

   emit_unit_case("unit_skip_global_on", [&] {
      W w; o_skip_ib2(w, false, true); return w.w;
   }(), "skip");

   emit_unit_case("unit_skip_local_on", [&] {
      W w; o_skip_ib2(w, true, true); return w.w;
   }(), "skip");

   /* composed handoff, hw binning: save -> sync -> [BV -> bv_done+marker] -> BR ->
    * [count BR wait BV -> pseudo] -> restore */
   printf("case vsc_handoff_hw_binning pipes=32 state_addr=40a1080\n");
   {
      W w;
      o_vsc_save(w, 0x40a1080ull);
      o_vsc_sync(w);
      o_thread_control(w, CP_SET_THREAD_BV, false);
      o_bv_done(w);
      o_thread_control(w, CP_SET_THREAD_BR, false);
      o_bv_br_count_op(w, PIPE_BR_WAIT_FOR_BV);
      o_emit_vsc_pseudo(w, 0x408080ull, 0x40a1000ull, 0x400000ull);
      o_vsc_restore(w, 32, 0, 0x40a1080ull);
      print_section("handoff", w.w);
   }

   /* composed handoff, no hw binning (vsc->binning_possible still true) */
   printf("case vsc_handoff_no_binning pipes=32 state_addr=40a1080\n");
   {
      W w;
      o_vsc_save(w, 0x40a1080ull);
      o_vsc_sync(w);
      o_thread_control(w, CP_SET_THREAD_BR, false);
      o_vsc_restore(w, 32, 0, 0x40a1080ull);
      print_section("handoff", w.w);
   }

   return 0;
}
