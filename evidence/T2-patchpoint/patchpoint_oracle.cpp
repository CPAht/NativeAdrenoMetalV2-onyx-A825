// Host oracle for the A825 patchpoint / control-point machinery: emit a placeholder dword, record
// where it is, decide at "submit" time what goes there.
//
// Line-by-line transcription of Mesa 85fda3b36405 Turnip:
//   tu_cmd_buffer.cc:458-483   tu7_set_thread_br_patchpoint
//   tu_cmd_buffer.cc:466-478   tu7_set_thread_both_patchpoint (same shape, patch = BOTH)
//   tu_cmd_buffer.h:645-658    struct tu_cb_control_point / enum tu_cb_control_type
//   tu_cmd_buffer.cc:434-456   tu_add_cb_barrier_info (pop after last CB_ENABLED, append BARRIER)
//   tu_queue.cc:305-333        resolution by REVERSE iteration, with one_time_submit freeze
//   tu_cs.h:464-478            tu_cs_patchable_start
//   tu_cs.h:480-490            tu_cs_patchable_end
//   tu_cs.h:538-542            tu7_thread_control
//
// The packet headers and payload field macros come from Mesa's own generated headers, so the parity
// bits printed here are Mesa's, not ours.
//
// Not Mesa: the Va64 row. Mesa patches exactly one u32; we also need to backfill a 64-bit VA into
// two consecutive dwords (CP_RESOURCE_LIST BV address today, CP_WAIT_REG_MEM operand in T2.9c). The
// oracle prints that as an explicit extension row so the golden never claims upstream provenance.
#include <cstdint>
#include <cstdio>
#include <cstring>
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

namespace {

enum CpType { CT_PATCHPOINT, CT_BARRIER, CT_CB_ENABLED };

struct ControlPoint {
   CpType type;
   uint32_t dword_index;    /* cs->cur - words.data(), i.e. absolute dword index */
   uint32_t patch_value;
   uint32_t original_value;
};

struct Cs {
   std::vector<uint32_t> words;
   std::vector<ControlPoint> points; /* stands in for cmd->cb_control_points */

   uint32_t cur() const { return static_cast<uint32_t>(words.size()); }
   void emit(uint32_t v) { words.push_back(v); }
   void pkt7(uint32_t opcode, uint32_t count) {
      words.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(opcode), static_cast<uint16_t>(count)));
   }
   void emit_qw(uint64_t v) {
      words.push_back(static_cast<uint32_t>(v));
      words.push_back(static_cast<uint32_t>(v >> 32));
   }
   void patch(uint32_t index, uint32_t v) { words[index] = v; }
};

/* tu_cs.h:538-542 */
void tu7_thread_control(Cs &cs, uint32_t thread) {
   cs.pkt7(CP_THREAD_CONTROL, 1);
   cs.emit(CP_THREAD_CONTROL_0_THREAD(static_cast<enum cp_thread>(thread)));
}

/* tu_cmd_buffer.cc:458-483 */
void tu7_set_thread_br_patchpoint(Cs &cs, bool force_disable_cb) {
   cs.pkt7(CP_THREAD_CONTROL, 1);
   if (!force_disable_cb) {
      ControlPoint info = {
         .type = CT_PATCHPOINT,
         .dword_index = cs.cur(),
         .patch_value = CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR),
         .original_value = CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR) |
                           CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE,
      };
      cs.points.push_back(info);
   }
   cs.emit(CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR) |
           CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE);
}

/* tu_cmd_buffer.cc:434-456 */
void tu_add_cb_barrier_info(Cs &cs) {
   while (!cs.points.empty() && cs.points.back().type != CT_CB_ENABLED)
      cs.points.pop_back();
   ControlPoint barrier = {.type = CT_BARRIER};
   cs.points.push_back(barrier);
}

/* tu_cs.h:464-478 */
struct PatchableState {
   uint32_t nop_header;
   uint32_t dwords;
   uint32_t enable_patch;
   uint32_t disable_patch;
};

PatchableState tu_cs_patchable_start(Cs &cs, uint32_t reserved_size) {
   (void)reserved_size; /* tu_cs_reserve only grows the CS buffer, no IB dwords */
   PatchableState state = {
      .nop_header = cs.cur(),
      .dwords = 0,
      .enable_patch = pm4_pkt7_hdr(CP_NOP, 0),
      .disable_patch = 0,
   };
   cs.pkt7(CP_NOP, 0);
   return state;
}

/* tu_cs.h:480-490 */
void tu_cs_patchable_end(Cs &cs, bool enabled_by_default, PatchableState *state) {
   state->dwords = cs.cur() - state->nop_header - 1;
   state->disable_patch = pm4_pkt7_hdr(CP_NOP, state->dwords);
   if (!enabled_by_default)
      cs.patch(state->nop_header, state->disable_patch);
}

/* tu_queue.cc:305-333 */
struct ResolveReport {
   uint32_t patched, restored, untouched;
};

ResolveReport resolve(Cs &cs, bool enable_cb, bool one_time_submit) {
   ResolveReport r = {0, 0, 0};
   for (size_t i = cs.points.size(); i-- > 0;) {
      ControlPoint &info = cs.points[i];
      if (info.type == CT_CB_ENABLED) {
         enable_cb = true;
      } else if (info.type == CT_BARRIER) {
         enable_cb = false;
      } else if (enable_cb) {
         cs.patch(info.dword_index, info.patch_value);
         r.patched++;
      } else if (!one_time_submit) {
         cs.patch(info.dword_index, info.original_value);
         r.restored++;
      } else {
         r.untouched++;
      }
   }
   return r;
}

void dump_words(const char *label, const std::vector<uint32_t> &words) {
   std::printf("  %s words=%zu\n", label, words.size());
   std::printf("    ");
   for (size_t i = 0; i < words.size(); ++i) {
      std::printf("%08x", words[i]);
      if (i + 1 != words.size()) std::printf(i % 4 == 3 ? "\n    " : " ");
   }
   std::printf("\n");
}

void dump_points(const char *label, const Cs &cs) {
   std::printf("  %s points=%zu\n", label, cs.points.size());
   for (const ControlPoint &p : cs.points) {
      std::printf("    type=%d idx=%u patch=%08x original=%08x\n", static_cast<int>(p.type),
                  p.dword_index, p.patch_value, p.original_value);
   }
}

void dump_report(const char *label, const ResolveReport &r) {
   std::printf("  %s patched=%u restored=%u untouched=%u\n", label, r.patched, r.restored,
               r.untouched);
}

} // namespace

int main() {
   /* ---- case 1: tu7_set_thread_br_patchpoint, CB may later be enabled ---- */
   {
      Cs cs;
      tu7_set_thread_br_patchpoint(cs, false);
      std::printf("case thread_br_patchpoint\n");
      dump_words("as_emitted", cs.words);
      dump_points("points", cs);
      Cs cb = cs;
      ResolveReport r = resolve(cb, true, false);
      dump_words("resolved_cb_enabled", cb.words);
      dump_report("report_cb_enabled", r);
      Cs no = cs;
      r = resolve(no, false, false);
      dump_words("resolved_cb_disabled_not_one_time", no.words);
      dump_report("report_cb_disabled_not_one_time", r);
      Cs once = cs;
      r = resolve(once, false, true);
      dump_words("resolved_cb_disabled_one_time", once.words);
      dump_report("report_cb_disabled_one_time", r);
   }

   /* ---- case 2: force_disable_cb, no control point at all ---- */
   {
      Cs cs;
      tu7_set_thread_br_patchpoint(cs, true);
      std::printf("case thread_br_patchpoint_force_disable\n");
      dump_words("as_emitted", cs.words);
      dump_points("points", cs);
   }

   /* ---- case 3: patchable region, disabled by default ---- */
   {
      Cs cs;
      PatchableState st = tu_cs_patchable_start(cs, 64);
      tu7_thread_control(cs, CP_SET_THREAD_BOTH);      /* 2 dwords of "real" body */
      cs.pkt7(CP_WAIT_FOR_IDLE, 0);                    /* 1 dword */
      tu_cs_patchable_end(cs, false, &st);
      ControlPoint cp = {
         .type = CT_PATCHPOINT,
         .dword_index = st.nop_header,
         .patch_value = st.enable_patch,
         .original_value = st.disable_patch,
      };
      cs.points.push_back(cp);
      std::printf("case patchable_region_disabled_by_default\n");
      dump_words("as_emitted", cs.words);
      dump_points("points", cs);
      Cs cb = cs;
      ResolveReport r = resolve(cb, true, false);
      dump_words("resolved_cb_enabled", cb.words);
      dump_report("report_cb_enabled", r);
   }

   /* ---- case 4: patchable region, on by default (header stays CP_NOP(0)) ---- */
   {
      Cs cs;
      PatchableState st = tu_cs_patchable_start(cs, 64);
      tu7_thread_control(cs, CP_SET_THREAD_BOTH);
      cs.pkt7(CP_WAIT_FOR_IDLE, 0);
      tu_cs_patchable_end(cs, true, &st);
      std::printf("case patchable_region_enabled_by_default\n");
      dump_words("as_emitted", cs.words);
      std::printf("  enable_patch=%08x disable_patch=%08x\n", st.enable_patch, st.disable_patch);
   }

   /* ---- case 5: CB_ENABLED / BARRIER ordering + pop-after-CB_ENABLED ---- */
   {
      Cs cs;
      tu7_set_thread_br_patchpoint(cs, false);       /* p0 at dword 1 */
      ControlPoint enabled = {.type = CT_CB_ENABLED};
      cs.points.push_back(enabled);
      tu7_set_thread_br_patchpoint(cs, false);       /* p1 at dword 3 */
      tu7_set_thread_br_patchpoint(cs, false);       /* p2 -- must be popped */
      std::printf("case cb_barrier_info_pop\n");
      dump_points("before_info", cs);
      tu_add_cb_barrier_info(cs);
      dump_points("after_info", cs);
      Cs cb = cs;
      ResolveReport r = resolve(cb, false, false); /* enable_cb starts false: CB_ENABLED raises it */
      dump_words("resolved_from_disabled", cb.words);
      dump_report("report_from_disabled", r);
   }

   /* ---- case 7: a BARRIER *before* a later CB_ENABLED keeps the older patchpoint restored ---- */
   {
      Cs cs;
      tu7_set_thread_br_patchpoint(cs, false);          /* p0 at dword 1 */
      ControlPoint barrier = {.type = CT_BARRIER};
      cs.points.push_back(barrier);
      tu7_set_thread_br_patchpoint(cs, false);          /* p1 at dword 3 */
      ControlPoint enabled = {.type = CT_CB_ENABLED};
      cs.points.push_back(enabled);
      std::printf("case barrier_before_cb_enabled\n");
      dump_points("points", cs);
      Cs cb = cs;
      ResolveReport r = resolve(cb, false, false);
      dump_words("resolved_from_disabled", cb.words);
      dump_report("report_from_disabled", r);
   }

   /* ---- case 6 (extension, not Mesa): 64-bit VA backfill in a real packet ---- */
   {
      /* tu_lrz.cc:496-500 BV write form, with the address still a placeholder. */
      Cs cs;
      const uint64_t placeholder = 0x0000000deadb0000ull;
      const uint64_t real_va = 0x00000002c0ffee00ull;
      cs.pkt7(CP_RESOURCE_LIST, 4);
      cs.emit(1); /* BV count */
      const uint32_t va_index = cs.cur(); /* low limb */
      cs.emit_qw(placeholder | CP_BV_RESOURCE_0_WRITE);
      cs.emit(0); /* BR count */
      std::printf("case va64_backfill_extension\n");
      dump_words("as_emitted", cs.words);
      cs.patch(va_index, static_cast<uint32_t>(real_va | CP_BV_RESOURCE_0_WRITE));
      cs.patch(va_index + 1, static_cast<uint32_t>(real_va >> 32));
      dump_words("backfilled", cs.words);
   }

   return 0;
}
