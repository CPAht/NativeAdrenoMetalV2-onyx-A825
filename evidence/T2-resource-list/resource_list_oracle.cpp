// Host oracle for the FD825 (Adreno 825, 0x44030000) CP_RESOURCE_LIST sequences that
// tu_lrz_cb_begin emits at the start of every command buffer, plus the tu_lrz_clear_resource
// overflow-list form.
//
// Line-by-line transcription of Mesa 85fda3b36405 Turnip:
//   tu_lrz.cc:487-517   tu_lrz_cb_begin:
//       (a) reuse_previous_state -> pkt7(CP_RESOURCE_LIST,4)
//             emit(1) /* BV count */
//             emit_qw(iova | CP_BV_RESOURCE_0_WRITE)
//             emit(0) /* BR count */
//       (b) store -> pkt7(CP_RESOURCE_LIST,4)
//             emit(0) /* BV count */
//             emit(CP_RESOURCE_LIST_BR_0_BR_COUNT(1) | CP_RESOURCE_LIST_BR_0_OVERFLOW |
//                  CP_RESOURCE_LIST_BR_0_OVERFLOW_ONCHIP_ADDR(TU_ONCHIP_CB_RESLIST_OVERFLOW))
//             emit_qw(iova)
//       (c) unconditional -> pkt7(CP_RESOURCE_LIST,4)
//             emit(1) /* BV count */
//             emit_qw(CP_BV_RESOURCE_0_ENCODING(BV_RES_LRZ) | fc_iova)
//             emit(0) /* BR count */
//   tu_lrz.cc:948-956   tu_lrz_clear_resource: same (b) shape with lrz_iova after
//       CP_THREAD_CONTROL(BV) + tu7_wait_onchip_val(RESLIST_OVERFLOW, 0)
//   tu_common.h:167-175 enum tu_onchip_addr -> TU_ONCHIP_CB_RESLIST_OVERFLOW == 5
//   adreno_pm4.xml     CP_RESOURCE_LIST = 24, CP_BV_RESOURCE_0_WRITE = bit0,
//                      CP_BV_RESOURCE_0_BASE_ADDR at shift 1, ENCODING at shift 62,
//                      BV_RES_LRZ = 2, BR_0_BR_COUNT at shift 0 (24 bits),
//                      BR_0_OVERFLOW = bit31, BR_0_OVERFLOW_ONCHIP_ADDR at shift 24 (3 bits)
//
// The packet header comes from Mesa's own pm4_pkt7_hdr(), so the parity bits are Mesa's.
// The 64-bit VA limbs are printed as [lo, hi] exactly as tu_cs_emit_qw() writes them.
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

static constexpr uint32_t TU_ONCHIP_CB_RESLIST_OVERFLOW = 5; /* tu_common.h enum tu_onchip_addr */

namespace {

struct Cs {
   std::vector<uint32_t> words;
   void emit(uint32_t v) { words.push_back(v); }
   void pkt7(uint32_t opcode, uint32_t count) {
      words.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(opcode), static_cast<uint16_t>(count)));
   }
   void emit_qw(uint64_t v) {
      words.push_back(static_cast<uint32_t>(v));
      words.push_back(static_cast<uint32_t>(v >> 32));
   }
   void dump(const char *name) const {
      std::printf("case %s\n", name);
      std::printf("  words=%zu\n", words.size());
      std::printf("    ");
      for (size_t i = 0; i < words.size(); ++i) {
         std::printf("%08x", words[i]);
         if (i + 1 != words.size()) std::printf(i % 4 == 3 ? "\n    " : " ");
      }
      std::printf("\n");
   }
};

// tu_lrz.cc:496-500
void emit_bv_write(Cs &cs, uint64_t iova) {
   cs.pkt7(CP_RESOURCE_LIST, 4);
   cs.emit(1); /* BV count: plain literal in Mesa, no field macro */
   cs.emit_qw(iova | CP_BV_RESOURCE_0_WRITE);
   cs.emit(0); /* BR count */
}

// tu_lrz.cc:502-511 and tu_lrz.cc:948-956
void emit_br_overflow(Cs &cs, uint64_t iova) {
   cs.pkt7(CP_RESOURCE_LIST, 4);
   cs.emit(0); /* BV count */
   cs.emit(CP_RESOURCE_LIST_BR_0_BR_COUNT(1) | CP_RESOURCE_LIST_BR_0_OVERFLOW |
             CP_RESOURCE_LIST_BR_0_OVERFLOW_ONCHIP_ADDR(TU_ONCHIP_CB_RESLIST_OVERFLOW));
   cs.emit_qw(iova);
}

// tu_lrz.cc:513-517
void emit_bv_lrz(Cs &cs, uint64_t fc_iova) {
   cs.pkt7(CP_RESOURCE_LIST, 4);
   cs.emit(1); /* BV count */
   cs.emit_qw(CP_BV_RESOURCE_0_ENCODING(BV_RES_LRZ) | fc_iova);
   cs.emit(0); /* BR count */
}

} // namespace

int main() {
   const uint64_t lrz = 0x0000000100000000ull;  /* LRZ buffer, 4K aligned */
   const uint64_t fc = 0x0000000200004000ull;   /* fast-clear buffer */
   const uint64_t alt = 0x00000003fffff000ull;  /* worst-case high address */

   {
      Cs cs;
      emit_bv_write(cs, lrz);
      cs.dump("cb_begin_reuse_previous_state");
   }
   {
      Cs cs;
      emit_br_overflow(cs, lrz);
      cs.dump("cb_begin_store_overflow_onchip5");
   }
   {
      Cs cs;
      emit_bv_lrz(cs, fc);
      cs.dump("cb_begin_bv_lrz_encoding");
   }
   {
      Cs cs;
      emit_br_overflow(cs, alt);
      cs.dump("clear_resource_overflow_high_addr");
   }
   {
      // A full cb_begin with both reuse and store set: three packets back to back.
      Cs cs;
      emit_bv_write(cs, lrz);
      emit_br_overflow(cs, lrz);
      emit_bv_lrz(cs, fc);
      cs.dump("cb_begin_reuse_and_store_full");
   }
   return 0;
}
