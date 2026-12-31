// Host oracle for the FD825 (Adreno 825, 0x44030000) CP_COND_REG_EXEC predicate bodies that
// bracket the GMEM load / store blits, plus the CP_REG_TEST that selects the FAST_STORE /
// NO_FAST_STORE pair per tile.
//
// Line-by-line transcription of Mesa 85fda3b36405 Turnip:
//   tu_cs.h:545-552            tu7_set_pred_mask (raw form, no validation)
//   tu_cs.h:554-558            tu7_set_pred_bit (mask/val special case)
//   tu_cs.h:496-521            tu_cond_exec_start: pkt7(CP_COND_REG_EXEC,2) [cond, PLACEHOLDER]
//   tu_cs.h:521-534            tu_cond_exec_end:   cond_len = cur - dwords_field - 1; patch;
//                              cond_len == 0 -> rewind 3 dwords (packet dropped entirely)
//   tu_clear_blit.cc:5694-5721 tu_begin_load_store_cond_exec / tu_end_load_store_cond_exec
//                              (MODE(PRED_TEST), PRED_BIT left 0 == TU_PREDICATE_LOAD_STORE)
//   tu_clear_blit.cc:6255-6410 tu_store_gmem_attachment A7XX+ envelope:
//                              [cond_store: PRED_TEST{ [has_fdm: FAST_STORE{fast}]
//                                            [has_fdm: NO_FAST_STORE{slow}] }]
//   tu_clear_blit.cc:5768-5800 tu_load_gmem_attachment envelope:
//                              [cond_load: PRED_TEST{load body}]
//   tu_cmd_buffer.cc:1828-1833 FAST_STORE / NO_FAST_STORE pair selection with one CP_REG_TEST
//
// Unlike the emitter (which pre-computes DWORDS and therefore never patches), this oracle runs
// Mesa's real placeholder + patch + empty-body rewind mechanism, so byte equality proves the
// pre-computed form is identical to what tu_cond_exec_* would have produced.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

struct fd_reg_pair {
   uint32_t reg;
   uint64_t value;
   bool is_address;
};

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

/* Minimal transcription of struct tu_cs numbering used by tu_cond_exec_*: `cond_dwords` holds
 * the CS index of the DWORDS field, i.e. the index right after [hdr, cond]. */
struct W {
   std::vector<uint32_t> w;

   void pkt7(uint8_t op, std::initializer_list<uint32_t> body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   void append(const W &o) { w.insert(w.end(), o.w.begin(), o.w.end()); }
};

/* ---- tu_cs.h:496-534 ------------------------------------------------------------------ */

static uint32_t
o_cond_exec_start(W &w, uint32_t cond_flags)
{
   /* assert(mode == PRED_TEST || RENDER_MODE || THREAD_MODE) */
   /* CP_COND_REG_EXEC_0_MODE is a bitfield (low=28, high=31) of adreno_pm4.xml. */
   const uint32_t mode = (cond_flags >> 28) & 0xfu;
   assert(mode == PRED_TEST || mode == RENDER_MODE || mode == THREAD_MODE);
   (void)mode;

   w.pkt7(CP_COND_REG_EXEC, { cond_flags, RENDER_MODE_CP_COND_REG_EXEC_1_DWORDS(0) });
   return static_cast<uint32_t>(w.w.size() - 1); /* index of the DWORDS field */
}

static void
o_cond_exec_end(W &w, uint32_t dwords_idx)
{
   /* subtract one to account for the DWORDS field itself */
   const uint32_t cond_len = static_cast<uint32_t>(w.w.size()) - dwords_idx - 1;
   if (cond_len) {
      w.w[dwords_idx] = cond_len;
   } else {
      /* rewind the CS to drop the empty cond reg packet */
      w.w.resize(w.w.size() - 3);
   }
}

/* ---- tu_cs.h:545-558 ------------------------------------------------------------------ */

/* tu7_set_pred_mask (tu_cs.h:545-552): CP_REG_TEST with PRED_UPDATE | SKIP_WAIT_FOR_ME. */
static void
o_set_pred_mask(W &w, uint32_t mask, uint32_t val)
{
   w.pkt7(CP_REG_TEST, {
      A6XX_CP_REG_TEST_0_PRED_UPDATE | A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME,
      mask,
      val,
   });
}

/* tu7_set_pred_bit (tu_cs.h:554-558). */
static void
o_set_pred_bit(W &w, enum tu_predicate_bit bit, bool val)
{
   const uint32_t mask = 1u << bit;
   o_set_pred_mask(w, mask, val ? mask : 0u);
}

/* tu_cmd_buffer.cc:1828-1833: select the FAST_STORE / NO_FAST_STORE pair for the tile. */
static void
o_set_fast_store_selector(W &w, bool use_fast_store)
{
   o_set_pred_mask(w,
                   (1u << TU_PREDICATE_FAST_STORE) | (1u << TU_PREDICATE_NO_FAST_STORE),
                   (1u << (use_fast_store ? TU_PREDICATE_FAST_STORE
                                          : TU_PREDICATE_NO_FAST_STORE)));
}

/* ---- dummy GMEM load/store bodies ------------------------------------------------------ */
/* One CP_WAIT_MEM_WRITES per dword keeps every body packet-decodable. */
static void
o_body(W &w, uint32_t dwords)
{
   for (uint32_t i = 0; i < dwords; ++i)
      w.pkt7(CP_WAIT_MEM_WRITES, {});
}

/* ---- tu_clear_blit.cc:6255-6410 tu_store_gmem_attachment (A7XX+) ------------------------ */

static W
o_store_gmem(bool fast_path_conditional, bool cond_store, uint32_t fast_body,
             uint32_t slow_body)
{
   W w;

   /* bool cond_exec = cond_exec_allowed && src->cond_store_allowed; */
   uint32_t outer = 0;
   if (cond_store)
      outer = o_cond_exec_start(w, CP_COND_REG_EXEC_0_MODE(PRED_TEST));

   /* use fast path (aligned render area) */
   uint32_t inner = 0;
   if (fast_path_conditional)
      inner = o_cond_exec_start(w, CP_COND_REG_EXEC_0_MODE(PRED_TEST) |
                                      CP_COND_REG_EXEC_0_PRED_BIT(TU_PREDICATE_FAST_STORE));
   o_body(w, fast_body);
   if (fast_path_conditional) {
      o_cond_exec_end(w, inner);
   } else {
      if (cond_store)
         o_cond_exec_end(w, outer);
      return w; /* trace_end_gmem_store + return */
   }

   /* assert(cmd->state.gmem_layout == TU_GMEM_LAYOUT_AVOID_CCU); slow path */
   assert(fast_path_conditional); /* gmem_layout == AVOID_CCU */
   inner = o_cond_exec_start(w, CP_COND_REG_EXEC_0_MODE(PRED_TEST) |
                                    CP_COND_REG_EXEC_0_PRED_BIT(TU_PREDICATE_NO_FAST_STORE));
   o_body(w, slow_body);
   o_cond_exec_end(w, inner);

   if (cond_store)
      o_cond_exec_end(w, outer);

   return w;
}

/* ---- tu_clear_blit.cc:5768-5800 tu_load_gmem_attachment -------------------------------- */

static W
o_load_gmem(bool cond_load, uint32_t body)
{
   W w;
   uint32_t outer = 0;
   if (cond_load)
      outer = o_cond_exec_start(w, CP_COND_REG_EXEC_0_MODE(PRED_TEST));
   o_body(w, body);
   if (cond_load)
      o_cond_exec_end(w, outer);
   return w;
}

/* ---- golden printing ------------------------------------------------------------------- */

static void
print_section(const char *what, const W &w)
{
   if (w.w.empty()) {
      std::printf("  %s (empty)\n", what);
      return;
   }
   std::printf("  %s words=%zu\n", what, w.w.size());
   for (size_t i = 0; i < w.w.size(); ++i) {
      std::printf("    %08x", w.w[i]);
      if ((i + 1) % 12 == 0 || i + 1 == w.w.size())
         std::printf("\n");
      else
         std::printf(" ");
   }
}

static void
print_case(const char *name)
{
   std::printf("case %s\n", name);
}

int
main(void)
{
   std::printf("# oracle: Mesa 85fda3b36405 tu_cs.h tu_cond_exec_start/end (placeholder + patch + "
               "empty-body rewind) / tu7_set_pred_mask / tu_clear_blit.cc tu_store_gmem_attachment "
               "(A7XX+) + tu_load_gmem_attachment cond_exec envelopes\n");

   print_case("unit_set_pred_fast_pair");
   {
      W w;
      o_set_fast_store_selector(w, true);
      print_section("pred", w);
   }
   print_case("unit_set_pred_no_fast_pair");
   {
      W w;
      o_set_fast_store_selector(w, false);
      print_section("pred", w);
   }
   print_case("unit_set_pred_mask_extra_bits");
   {
      W w;
      o_set_pred_mask(w, 0x20u, 0xffffffffu);
      print_section("pred", w);
   }
   print_case("unit_cond_empty_body");
   {
      W w;
      const uint32_t outer = o_cond_exec_start(w, CP_COND_REG_EXEC_0_MODE(PRED_TEST));
      o_cond_exec_end(w, outer);
      print_section("cond", w);
   }
   print_case("unit_cond_predtest_ldst_body4");
   {
      W w;
      const uint32_t outer = o_cond_exec_start(w, CP_COND_REG_EXEC_0_MODE(PRED_TEST));
      o_body(w, 4);
      o_cond_exec_end(w, outer);
      print_section("cond", w);
   }
   print_case("unit_cond_fast_store_body4");
   {
      W w;
      const uint32_t inner = o_cond_exec_start(
         w, CP_COND_REG_EXEC_0_MODE(PRED_TEST) | CP_COND_REG_EXEC_0_PRED_BIT(TU_PREDICATE_FAST_STORE));
      o_body(w, 4);
      o_cond_exec_end(w, inner);
      print_section("cond", w);
   }
   print_case("unit_cond_no_fast_store_body4");
   {
      W w;
      const uint32_t inner = o_cond_exec_start(
         w, CP_COND_REG_EXEC_0_MODE(PRED_TEST) |
               CP_COND_REG_EXEC_0_PRED_BIT(TU_PREDICATE_NO_FAST_STORE));
      o_body(w, 4);
      o_cond_exec_end(w, inner);
      print_section("cond", w);
   }

   struct StoreCase {
      const char *name;
      bool fast_path_conditional, cond_store;
      uint32_t fast_body, slow_body;
   };
   const StoreCase store_cases[] = {
      {"store_cond_fastcond", true, true, 2u, 3u},
      {"store_nocond_fastcond", true, false, 2u, 3u},
      {"store_cond_nofastcond", false, true, 5u, 0u},
      {"store_nocond_nofastcond", false, false, 5u, 0u},
   };
   for (const StoreCase &c : store_cases) {
      print_case(c.name);
      const W w = o_store_gmem(c.fast_path_conditional, c.cond_store, c.fast_body, c.slow_body);
      print_section("store", w);
   }

   print_case("load_cond_body6");
   {
      const W w = o_load_gmem(true, 6u);
      print_section("load", w);
   }
   print_case("load_nocond_body6");
   {
      const W w = o_load_gmem(false, 6u);
      print_section("load", w);
   }

   return 0;
}
