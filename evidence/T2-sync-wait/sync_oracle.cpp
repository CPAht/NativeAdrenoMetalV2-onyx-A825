// Host oracle for the A825 synchronization packets and for the queue-level control-point resolve.
//
// Line-by-line transcription of Mesa 85fda3b36405 Turnip:
//   tu_cs.h:560-569   tu7_write_onchip_timestamp   CP_EVENT_WRITE7(2)
//   tu_cs.h:571-579   tu7_wait_onchip_timestamp    CP_WAIT_TIMESTAMP(3)
//   tu_cs.h:581-595   tu7_wait_onchip_val          CP_WAIT_REG_MEM(6) with POLL_ON_CHIP
//   tu_cmd_buffer.cc:113-118 / tu_cs_breadcrumbs.cc:210-217 / tu_event.cc:169-175
//                     CP_WAIT_REG_MEM(6) with POLL_MEMORY (the 64-bit operand is a buffer VA)
//   tu_lrz.cc:941-943 tu7_modify_timestamp_local   CP_MODIFY_TIMESTAMP(1)
//   tu_lrz.cc:935-962 tu7_lrz_disable_predraw_bv   the whole BV pre-render block that ties the four
//                     packets together with CP_RESOURCE_LIST / CP_THREAD_CONTROL
//   tu_queue.cc:305-333  queue-level resolve across command buffers
//
// Packet headers and payload field macros all come from Mesa's generated headers, so the parity bits
// printed here are Mesa's, not ours.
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

static constexpr uint32_t TU_ONCHIP_CB_BV_TIMESTAMP = 1;      /* tu_common.h enum tu_onchip_addr */
static constexpr uint32_t TU_ONCHIP_CB_RESLIST_OVERFLOW = 5;

namespace {

enum CpType { CT_PATCHPOINT, CT_BARRIER, CT_CB_ENABLED };

struct ControlPoint {
   CpType type;
   uint32_t dword_index;
   uint32_t patch_value;
   uint32_t original_value;
};

struct Cs {
   std::vector<uint32_t> words;
   std::vector<ControlPoint> points;
   bool one_time_submit;
   bool simultaneous_use;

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

/* tu_cs.h:560-569 */
void tu7_write_onchip_timestamp(Cs &cs, uint32_t onchip_addr) {
   cs.pkt7(CP_EVENT_WRITE7, 2);
   cs.emit(CP_EVENT_WRITE7_0_WRITE_DST(EV_DST_ONCHIP) |
           CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_TIMESTAMP_SUM) |
           CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) |
           CP_EVENT_WRITE7_0_WRITE_ENABLED);
   cs.emit(onchip_addr);
}

/* tu_cs.h:571-579 */
void tu7_wait_onchip_timestamp(Cs &cs, uint32_t onchip_addr) {
   cs.pkt7(CP_WAIT_TIMESTAMP, 3);
   cs.emit(CP_WAIT_TIMESTAMP_0_WAIT_DST(TS_WAIT_ONCHIP) |
           CP_WAIT_TIMESTAMP_0_WAIT_VALUE_SRC(TS_WAIT_GE_TIMESTAMP_SUM));
   cs.emit_qw(onchip_addr);
}

/* tu_cs.h:581-595 */
void tu7_wait_onchip_val(Cs &cs, uint32_t onchip_addr, uint32_t val) {
   cs.pkt7(CP_WAIT_REG_MEM, 6);
   cs.emit(CP_WAIT_REG_MEM_0_FUNCTION(WRITE_EQ) | CP_WAIT_REG_MEM_0_POLL(POLL_ON_CHIP));
   cs.emit_qw(onchip_addr);
   cs.emit(CP_WAIT_REG_MEM_3_REF(val));
   cs.emit(CP_WAIT_REG_MEM_4_MASK(~0));
   cs.emit(CP_WAIT_REG_MEM_5_DELAY_LOOP_CYCLES(0));
}

/* tu_cmd_buffer.cc:113-118 (POLL_MEMORY twin; same shape, delay loop 2 there) */
void tu7_wait_mem(Cs &cs, uint64_t iova, uint32_t ref, uint32_t delay) {
   cs.pkt7(CP_WAIT_REG_MEM, 6);
   cs.emit(CP_WAIT_REG_MEM_0_FUNCTION(WRITE_EQ) | CP_WAIT_REG_MEM_0_POLL(POLL_MEMORY));
   cs.emit_qw(iova);
   cs.emit(CP_WAIT_REG_MEM_3_REF(ref));
   cs.emit(CP_WAIT_REG_MEM_4_MASK(~0u));
   cs.emit(CP_WAIT_REG_MEM_5_DELAY_LOOP_CYCLES(delay));
}

/* tu_lrz.cc:941-943 */
void tu7_modify_timestamp_local(Cs &cs) {
   cs.pkt7(CP_MODIFY_TIMESTAMP, 1);
   cs.emit(CP_MODIFY_TIMESTAMP_0_ADD(1) | CP_MODIFY_TIMESTAMP_0_OP(MODIFY_TIMESTAMP_ADD_LOCAL));
}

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

/* tu_lrz.cc:496-500 BV write form */
void emit_bv_write(Cs &cs, uint64_t iova) {
   cs.pkt7(CP_RESOURCE_LIST, 4);
   cs.emit(1);
   cs.emit_qw(iova | CP_BV_RESOURCE_0_WRITE);
   cs.emit(0);
}

/* tu_lrz.cc:502-511 BR overflow form */
void emit_br_overflow(Cs &cs, uint64_t iova) {
   cs.pkt7(CP_RESOURCE_LIST, 4);
   cs.emit(0);
   cs.emit(CP_RESOURCE_LIST_BR_0_BR_COUNT(1) | CP_RESOURCE_LIST_BR_0_OVERFLOW |
           CP_RESOURCE_LIST_BR_0_OVERFLOW_ONCHIP_ADDR(TU_ONCHIP_CB_RESLIST_OVERFLOW));
   cs.emit_qw(iova);
}

struct ResolveReport {
   uint32_t patched, restored, untouched;
};

/* tu_queue.cc:305-333 for one command buffer; `enable_cb` is in/out like Mesa's local */
ResolveReport resolve(Cs &cs, bool &enable_cb) {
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
      } else if (!cs.one_time_submit) {
         cs.patch(info.dword_index, info.original_value);
         r.restored++;
      } else {
         r.untouched++;
      }
   }
   return r;
}

/* tu_queue.cc:309-331 across command buffers, in submit order */
void resolve_queue(std::vector<Cs> &cmdbufs, bool enable_cb) {
   for (size_t i = cmdbufs.size(); i-- > 0;) {
      Cs &cs = cmdbufs[i];
      std::printf("  cmdbuf %zu simultaneous=%d one_time=%d\n", i, cs.simultaneous_use ? 1 : 0,
                  cs.one_time_submit ? 1 : 0);
      if (cs.simultaneous_use) {
         enable_cb = false;
         std::printf("    skipped (SIMULTANEOUS_USE)\n");
         continue;
      }
      ResolveReport r = resolve(cs, enable_cb);
      std::printf("    patched=%u restored=%u untouched=%u entry_enable_cb=%d\n", r.patched,
                  r.restored, r.untouched, enable_cb ? 1 : 0);
   }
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

} // namespace

int main() {
   const uint64_t lrz = 0x0000000100000000ull;
   const uint64_t bc = 0x0000000abc000000ull;

   {
      Cs cs = {};
      tu7_modify_timestamp_local(cs);
      std::printf("case modify_timestamp_local_add1\n");
      dump_words("as_emitted", cs.words);
   }
   {
      Cs cs = {};
      tu7_write_onchip_timestamp(cs, TU_ONCHIP_CB_BV_TIMESTAMP);
      std::printf("case write_onchip_timestamp_bv\n");
      dump_words("as_emitted", cs.words);
   }
   {
      Cs cs = {};
      tu7_wait_onchip_timestamp(cs, TU_ONCHIP_CB_BV_TIMESTAMP);
      std::printf("case wait_onchip_timestamp_bv\n");
      dump_words("as_emitted", cs.words);
   }
   {
      Cs cs = {};
      tu7_wait_onchip_val(cs, TU_ONCHIP_CB_RESLIST_OVERFLOW, 0);
      std::printf("case wait_onchip_val_reslist_overflow\n");
      dump_words("as_emitted", cs.words);
   }
   {
      Cs cs = {};
      tu7_wait_mem(cs, bc, 1, 20);
      std::printf("case wait_mem_poll_memory\n");
      dump_words("as_emitted", cs.words);
   }
   {
      /* tu_lrz.cc:935-962: the whole BV pre-render block. */
      Cs cs = {};
      tu7_thread_control(cs, CP_SET_THREAD_BOTH);
      tu7_modify_timestamp_local(cs);
      tu7_thread_control(cs, CP_SET_THREAD_BV);
      tu7_wait_onchip_val(cs, TU_ONCHIP_CB_RESLIST_OVERFLOW, 0);
      emit_br_overflow(cs, lrz);
      tu7_write_onchip_timestamp(cs, TU_ONCHIP_CB_BV_TIMESTAMP);
      tu7_set_thread_br_patchpoint(cs, false);
      tu7_wait_onchip_timestamp(cs, TU_ONCHIP_CB_BV_TIMESTAMP);
      std::printf("case lrz_disable_predraw_bv_block\n");
      dump_words("as_emitted", cs.words);
      std::printf("  points=%zu patch_idx=%u\n", cs.points.size(),
                  cs.points.empty() ? 0u : cs.points[0].dword_index);
   }
   {
      /* Three command buffers, CB_ENABLED in the middle one. */
      std::vector<Cs> q;
      for (int i = 0; i < 3; i++) {
         Cs cs = {};
         cs.one_time_submit = false;
         cs.simultaneous_use = false;
         tu7_set_thread_br_patchpoint(cs, false);
         q.push_back(cs);
      }
      ControlPoint enabled = {.type = CT_CB_ENABLED};
      q[1].points.push_back(enabled);
      std::printf("case queue_three_cmdbufs\n");
      resolve_queue(q, false);
      for (size_t i = 0; i < q.size(); ++i) {
         char label[32];
         std::snprintf(label, sizeof(label), "cmdbuf%zu", i);
         dump_words(label, q[i].words);
      }
   }
   {
      /* Same, but the middle command buffer is SIMULTANEOUS_USE. */
      std::vector<Cs> q;
      for (int i = 0; i < 3; i++) {
         Cs cs = {};
         cs.one_time_submit = false;
         cs.simultaneous_use = false;
         tu7_set_thread_br_patchpoint(cs, false);
         q.push_back(cs);
      }
      ControlPoint enabled = {.type = CT_CB_ENABLED};
      q[1].points.push_back(enabled);
      q[1].simultaneous_use = true;
      std::printf("case queue_simultaneous_middle\n");
      resolve_queue(q, false);
      for (size_t i = 0; i < q.size(); ++i) {
         char label[32];
         std::snprintf(label, sizeof(label), "cmdbuf%zu", i);
         dump_words(label, q[i].words);
      }
   }
   {
      /* CB_ENABLED in the LAST command buffer, SIMULTANEOUS_USE in the middle. Walking backwards the
         last buffer enables CB, the middle buffer is skipped and must also clear enable_cb, so the
         first buffer has to be restored -- the case that proves the simultaneous branch breaks the
         chain rather than only skipping itself. */
      std::vector<Cs> q;
      for (int i = 0; i < 3; i++) {
         Cs cs = {};
         cs.one_time_submit = false;
         cs.simultaneous_use = false;
         tu7_set_thread_br_patchpoint(cs, false);
         q.push_back(cs);
      }
      ControlPoint enabled = {.type = CT_CB_ENABLED};
      q[2].points.push_back(enabled);
      q[1].simultaneous_use = true;
      std::printf("case queue_simultaneous_after_cb\n");
      resolve_queue(q, false);
      for (size_t i = 0; i < q.size(); ++i) {
         char label[32];
         std::snprintf(label, sizeof(label), "cmdbuf%zu", i);
         dump_words(label, q[i].words);
      }
   }
   {
      /* One-time submit without CB: placeholders must survive untouched. */
      std::vector<Cs> q;
      Cs cs = {};
      cs.one_time_submit = true;
      cs.simultaneous_use = false;
      tu7_set_thread_br_patchpoint(cs, false);
      q.push_back(cs);
      std::printf("case queue_one_time_submit\n");
      resolve_queue(q, false);
      dump_words("cmdbuf0", q[0].words);
   }
   return 0;
}
