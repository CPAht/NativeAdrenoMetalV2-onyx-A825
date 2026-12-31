// Host oracle for the VSC state handoff continuation on FD825 (Adreno 825, 0x44030000):
// predicate helpers and the remaining tu6_tile_render_begin / tu_lrz blocks around the VSC
// state handoff emitted by Mesa 85fda3b36405 Turnip.
//
// Line-by-line transcription of:
//   tu_cs.h:548-558            tu7_set_pred_mask / tu7_set_pred_bit (CP_REG_TEST PRED_UPDATE)
//   tu_cs.h:496-534            tu_cond_exec_start / tu_cond_exec_end (PRED_TEST bodies)
//   tu_cmd_buffer.cc:607-620   tu_lrz_after_bv (A7XX+: cond PRED_TEST CB_ENABLED { LRZ_CACHE_FLUSH })
//   tu_lrz.cc:624-637         tu_lrz_clear_resource (CP_EVENT_WRITE7 CLEAR_LRZ_RESOURCE + qw)
//   tu_lrz.cc:637-679         tu_lrz_before_tiles (A7XX+: set FIRST_TILE; no image -> return;
//                              use_cb -> clear resource)
//   tu_cmd_buffer.cc:458-477   tu7_set_thread_br_patchpoint(false): BR |
//                              CONCURRENT_BIN_DISABLE (raw pre-patchpoint value)
//   tu_cmd_buffer.cc:3611-3668 tu6_tile_render_begin VSC state handoff (save / sync /
//                              [BV + lrz_after_bv + bv_done] / BR / [count_op + pseudo] /
//                              restore, else thread BR patchpoint)
//   tu_cmd_buffer.cc:105-112 + freedreno_gpu_event.h: FD_LRZ_FLUSH/LRZ_CACHE_FLUSH raw event
//
// Predicate bit values mirror src/freedreno/vulkan/tu_common.h enum tu_predicate_bit.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cassert>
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

/* enum tu_predicate_bit (tu_common.h:152-161) */
enum tu_predicate_bit {
   TU_PREDICATE_LOAD_STORE = 0,
   TU_PREDICATE_PERFCNTRS = 1,
   TU_PREDICATE_CB_ENABLED = 2,
   TU_PREDICATE_VTX_STATS_RUNNING = 3,
   TU_PREDICATE_VTX_STATS_NOT_RUNNING = 4,
   TU_PREDICATE_FIRST_TILE = 5,
   TU_PREDICATE_FAST_STORE = 6,
   TU_PREDICATE_NO_FAST_STORE = 7,
};

struct W {
   std::vector<uint32_t> w;
   void pkt7(uint8_t op, std::initializer_list<uint32_t> body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   void pkt7_vec(uint8_t op, const std::vector<uint32_t> &body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   void append(const W &o) { w.insert(w.end(), o.w.begin(), o.w.end()); }
};

/* ---- Mesa transcriptions ------------------------------------------------------------- */

/* tu_cmd_buffer.cc:105-112 / freedreno_pm4: A7XX+ needs_seqno=false raw event write */
static void
o_emit_event(W &w, enum vgt_event_type event)
{
   const fd_reg_pair r = CP_EVENT_WRITE7_0(.event = event, .write_src = EV_WRITE_USER_32B,
                                           .write_dst = EV_DST_RAM, .write_enabled = false);
   w.pkt7(CP_EVENT_WRITE7, { static_cast<uint32_t>(r.value) });
}

/* tu_cs.h:538-542 tu7_thread_control */
static void
o_thread_control(W &w, enum cp_thread thread)
{
   w.pkt7(CP_THREAD_CONTROL, { static_cast<uint32_t>(CP_THREAD_CONTROL_0_THREAD(thread)) });
}

/* tu_cs.h:555-558 tu7_set_pred_bit */
static void
o_set_pred_bit(W &w, enum tu_predicate_bit bit, bool val)
{
   uint32_t mask = 1u << bit;
   w.pkt7(CP_REG_TEST, {
      A6XX_CP_REG_TEST_0_PRED_UPDATE | A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME,
      mask,
      val ? mask : 0u,
   });
}

/* tu_cs.h:496-534 tu_cond_exec_start/end for a fixed body (PRED_TEST). */
static void
o_cond_pred(W &w, enum tu_predicate_bit bit, bool skip_wait_for_me, const W &body)
{
   if (body.w.empty())
      return;
   uint32_t flags = CP_COND_REG_EXEC_0_MODE(PRED_TEST) |
                    CP_COND_REG_EXEC_0_PRED_BIT(bit) |
                    (skip_wait_for_me ? CP_COND_REG_EXEC_0_SKIP_WAIT_FOR_ME : 0u);
   w.pkt7(CP_COND_REG_EXEC, { flags, static_cast<uint32_t>(body.w.size()) });
   w.append(body);
}

/* tu_lrz.cc:607-620 tu_lrz_after_bv (A7XX+) */
static void
o_lrz_after_bv(W &w)
{
   W body;
   o_emit_event(body, LRZ_CACHE_FLUSH);
   o_cond_pred(w, TU_PREDICATE_CB_ENABLED, false, body);
}

/* tu_lrz.cc:624-637 tu_lrz_clear_resource */
static void
o_lrz_clear_resource(W &w, uint64_t fc_iova)
{
   uint32_t flags = static_cast<uint32_t>(CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT)) |
                    CP_EVENT_WRITE7_0_CLEAR_LRZ_RESOURCE;
   w.pkt7(CP_EVENT_WRITE7, {
      flags,
      static_cast<uint32_t>(fc_iova),
      static_cast<uint32_t>(fc_iova >> 32),
   });
}

/* tu_lrz.cc:637-679 tu_lrz_before_tiles (A7XX+) */
static void
o_lrz_before_tiles(W &w, bool has_lrz_image, bool use_cb, uint64_t fc_iova)
{
   o_set_pred_bit(w, TU_PREDICATE_FIRST_TILE, true);
   if (!has_lrz_image)
      return;
   if (use_cb)
      o_lrz_clear_resource(w, fc_iova);
}

/* tu_cmd_buffer.cc:458-477 tu7_set_thread_br_patchpoint(cmd, cs, false) */
static void
o_set_thread_br_patchpoint(W &w)
{
   w.pkt7(CP_THREAD_CONTROL, { static_cast<uint32_t>(
      CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR) |
      CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE) });
}

/* tu_cmd_buffer.cc:3585-3590 / 3594-3668 VSC handoff primitives (same as T2.5a oracle) */
static void
o_vsc_save(W &w, uint64_t state_addr)
{
   w.pkt7(CP_REG_TO_MEM, {
      CP_REG_TO_MEM_0_REG(REG_A6XX_VSC_CHANNEL_VISIBILITY(0)) |
         CP_REG_TO_MEM_0_CNT(32),
      static_cast<uint32_t>(state_addr),
      static_cast<uint32_t>(state_addr >> 32),
   });
}

static void
o_vsc_sync(W &w)
{
   w.pkt7(CP_WAIT_MEM_WRITES, {});
   w.pkt7(CP_WAIT_FOR_ME, {});
}

static void
o_bv_done(W &w)
{
   const fd_reg_pair ev = CP_EVENT_WRITE7_0(.event = DUMMY_EVENT, .inc_bv_count = true);
   w.pkt7(CP_EVENT_WRITE7, { static_cast<uint32_t>(ev.value) });
   w.pkt7(CP_SET_MARKER, { A8XX_CP_SET_MARKER_0_MODE(RM7_BIN_VISIBILITY_END) });
}

static void
o_count_op(W &w, enum pipe_count_op op)
{
   w.pkt7(CP_BV_BR_COUNT_OPS, { CP_BV_BR_COUNT_OPS_0_OP(op) });
}

struct Addrs {
   uint64_t state_addr, draw_base, size_base, prim_base;
};

static void
o_vsc_pseudo(W &w, const Addrs &a)
{
   w.pkt7(CP_SET_PSEUDO_REG, {
      A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_PIPE_DATA_DRAW_BASE),
      static_cast<uint32_t>(a.draw_base), static_cast<uint32_t>(a.draw_base >> 32),
      A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_SIZE_BASE),
      static_cast<uint32_t>(a.size_base), static_cast<uint32_t>(a.size_base >> 32),
      A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG(VSC_PIPE_DATA_PRIM_BASE),
      static_cast<uint32_t>(a.prim_base), static_cast<uint32_t>(a.prim_base >> 32),
   });
}

static void
o_vsc_restore(W &w, uint32_t count, uint64_t state_addr)
{
   w.pkt7(CP_MEM_TO_SCRATCH_MEM, {
      count, 0u,
      static_cast<uint32_t>(state_addr),
      static_cast<uint32_t>(state_addr >> 32),
   });
}

/* tu6_tile_render_begin VSC state handoff + tu_lrz_before_tiles (after CP_SKIP_IB2). */
static void
o_tile_render_begin_vsc(W &w, bool binning_possible, bool use_binning, bool use_cb,
                        const Addrs &a, uint32_t pipe_count, bool has_lrz_image,
                        uint64_t fc_iova)
{
   if (binning_possible) {
      o_vsc_save(w, a.state_addr);
      o_vsc_sync(w);
      if (use_binning) {
         o_thread_control(w, CP_SET_THREAD_BV);
         o_lrz_after_bv(w);
         o_bv_done(w);
      }
      o_thread_control(w, CP_SET_THREAD_BR);
      if (use_binning) {
         o_count_op(w, PIPE_BR_WAIT_FOR_BV);
         o_vsc_pseudo(w, a);
      }
      o_vsc_restore(w, pipe_count, a.state_addr);
   } else {
      o_set_thread_br_patchpoint(w);
   }
   o_lrz_before_tiles(w, has_lrz_image, use_cb, fc_iova);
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

int main() {
   std::printf("# oracle: Mesa 85fda3b36405 tu_cs.h predicates / tu_lrz.cc after_bv+before_tiles / "
               "tu_cmd_buffer.cc tu6_tile_render_begin VSC handoff continuation, A8XX pack macros "
               "(T2.6 VSC handoff continuation + CP_COND_REG_EXEC predicates)\n");

   const Addrs addrs = {0x040a1080ull, 0x04000000ull, 0x040a1000ull, 0x00400000ull};
   const uint64_t fc_iova = 0x040a1080ull;

   print_case("unit_set_pred_first_tile_true");
   {
      W w;
      o_set_pred_bit(w, TU_PREDICATE_FIRST_TILE, true);
      print_section("pred", w);
   }
   print_case("unit_set_pred_first_tile_false");
   {
      W w;
      o_set_pred_bit(w, TU_PREDICATE_FIRST_TILE, false);
      print_section("pred", w);
   }
   print_case("unit_lrz_after_bv");
   {
      W w;
      o_lrz_after_bv(w);
      print_section("cond", w);
   }
   print_case("unit_lrz_before_tiles_noimg");
   {
      W w;
      o_lrz_before_tiles(w, false, true, fc_iova);
      print_section("lrz", w);
   }
   print_case("unit_lrz_before_tiles_img_nocb");
   {
      W w;
      o_lrz_before_tiles(w, true, false, fc_iova);
      print_section("lrz", w);
   }
   print_case("unit_lrz_before_tiles_img_cb");
   {
      W w;
      o_lrz_before_tiles(w, true, true, fc_iova);
      print_section("lrz", w);
   }
   print_case("unit_thread_br_patchpoint");
   {
      W w;
      o_set_thread_br_patchpoint(w);
      print_section("thread", w);
   }

   struct Case {
      const char *name;
      bool binning_possible, use_binning, use_cb, has_img;
   };
   const Case cases[] = {
      {"tile_vsc_hw_nocb_noimg", true, true, false, false},
      {"tile_vsc_hw_nocb_img", true, true, false, true},
      {"tile_vsc_hw_cb_img", true, true, true, true},
      {"tile_vsc_nohw_nocb_noimg", true, false, false, false},
      {"tile_vsc_nohw_cb_img", true, false, true, true},
      {"tile_vsc_not_possible_nocb_noimg", false, true, false, false},
      {"tile_vsc_not_possible_cb_img", false, true, true, true},
   };
   for (const Case &c : cases) {
      print_case(c.name);
      W w;
      o_tile_render_begin_vsc(w, c.binning_possible, c.use_binning, c.use_cb, addrs, 32,
                              c.has_img, fc_iova);
      print_section("vsc", w);
   }
   return 0;
}
