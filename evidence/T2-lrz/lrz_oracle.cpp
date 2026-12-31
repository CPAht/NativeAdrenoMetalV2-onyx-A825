// SPDX-License-Identifier: BSD-2-Clause-Patent
// Oracle for T2.10: the A825 LRZ enable path, transcribed from Mesa 85fda3b36405 with Mesa's own
// generated register pack headers (a6xx-pack.xml.h A8XX variants) and Mesa's PM4 header encoders.
//
// Emits exactly what the reference implementation emits for:
//   tu_lrz.cc:113-160  tu6_emit_lrz_buffer<A8XX>          (real image + null image)
//   tu_lrz.cc:174-196  tu6_write_lrz_cntl<A8XX>           (CNTL then CNTL2)
//   tu_lrz.cc:197-215  tu6_disable_lrz_via_depth_view
//   freedreno_gpu_event.h + tu_cmd_buffer.cc:165-186      FD_LRZ_CLEAR / FLIP / FLUSH
//
// Build (from the repository root):
//   cd evidence/T2-lrz
//   g++ -std=c++20 -w -I ../../source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//       lrz_oracle.cpp -o /tmp/lrz_oracle && /tmp/lrz_oracle > lrz-golden.txt
#include <cstdio>
#include <cstdint>
#include <vector>

#include <bit>

static constexpr inline uint32_t fui(float f) { return std::bit_cast<uint32_t>(f); }

// The generated pack headers expect this exact pair type.
struct fd_reg_pair {
    uint32_t reg;
    uint64_t value;
    void *bo;
    bool is_address;
    uint32_t bo_offset;
    uint32_t bo_shift;
    uint32_t bo_low;
};

#ifndef TU_CS_H
#define TU_CS_H 1
#endif
#ifndef FD_NO_DEPRECATED_PACK
#define FD_NO_DEPRECATED_PACK 1
#endif
#ifndef __bo_type
#define __bo_type void *
#endif

#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a6xx.xml.h"
#include "a6xx-pack.xml.h"
#include "freedreno_pm4.h"

namespace {

struct Cs {
    std::vector<uint32_t> words;

    void pkt7(uint32_t opcode, uint16_t payload) {
        words.push_back(pm4_pkt7_hdr(opcode, payload));
    }
    void pkt4(uint32_t reg, uint16_t count) {
        // tu_cs_emit_pkt4 == CP_REG_WRITE in type-4 form: (reg, count) header then `count` dwords.
        words.push_back(pm4_pkt4_hdr(reg, count));
    }
    void emit(uint32_t v) { words.push_back(v); }
    void emit_qw(uint64_t v) {
        words.push_back(static_cast<uint32_t>(v));
        words.push_back(static_cast<uint32_t>(v >> 32));
    }
};

// tu_lrz.cc:160-172 tu6_write_lrz_reg, non-quirk path: tu_cs_emit_pkt4(cs, reg, 1) + value.
void write_lrz_reg(Cs &cs, const fd_reg_pair &r) {
    cs.pkt4(r.reg, 1);
    cs.emit(static_cast<uint32_t>(r.value));
}

// tu_cmd_buffer.cc:165-186 tu_emit_raw_event_write<CHIP >= A7XX> with needs_seqno == false.
void emit_event(Cs &cs, vgt_event_type event) {
    cs.pkt7(CP_EVENT_WRITE7, 1);
    // tu_cmd_buffer.cc:175-179 uses the CP_EVENT_WRITE7_0 pack struct; the field macros below are
    // the same bits (event | WRITE_SRC | WRITE_DST | WRITE_ENABLED).
    cs.emit(CP_EVENT_WRITE7_0_EVENT(event) | CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_USER_32B) |
            CP_EVENT_WRITE7_0_WRITE_DST(EV_DST_RAM));
}

// tu_lrz.cc:174-196 tu6_write_lrz_cntl<A8XX>: CNTL with the two wrong-dir/fast-clear bits cleared,
// then the CNTL2 pair carrying them.
void write_lrz_cntl(Cs &cs, struct __GRAS_LRZ_CNTL cntl) {
    const bool fc_enable = cntl.fc_enable;
    const bool disable_on_wrong_dir = cntl.disable_on_wrong_dir;
    const fd_reg_pair cntl2 = GRAS_LRZ_CNTL2(
        A8XX, .disable_on_wrong_dir = disable_on_wrong_dir, .fc_enable = fc_enable);
    // Mesa clears both fields in the CNTL value before emitting it.
    cntl.disable_on_wrong_dir = false;
    cntl.fc_enable = false;
    write_lrz_reg(cs, GRAS_LRZ_CNTL(A8XX, .enable = cntl.enable, .lrz_write = cntl.lrz_write,
                                    .z_write_enable = cntl.z_write_enable,
                                    .z_bounds_enable = cntl.z_bounds_enable, .dir = cntl.dir,
                                    .dir_write = cntl.dir_write, .z_func = cntl.z_func));
    write_lrz_reg(cs, cntl2);
}

// tu_lrz.cc:113-160 tu6_emit_lrz_buffer<A8XX>. tu_crb collects (reg,value) pairs; a 64-bit address
// register contributes two pairs (lo at reg, hi at reg+1).
struct Crb {
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    // A 64-bit register macro expands to two fd_reg_pair values (lo, then a zero-reg hi marker), so
    // callers pass the array the same way tu_cs_emit_regs sees it.
    void addr(const fd_reg_pair (&lo)[2]) {
        pairs.push_back({lo[0].reg, static_cast<uint32_t>(lo[0].value)});
        pairs.push_back({lo[0].reg + 1u, static_cast<uint32_t>(lo[0].value >> 32)});
    }
    void word(const fd_reg_pair &r) { pairs.push_back({r.reg, static_cast<uint32_t>(r.value)}); }
    void flush(Cs &cs) {
        cs.pkt7(CP_CONTEXT_REG_BUNCH, static_cast<uint16_t>(pairs.size() * 2u));
        for (auto &p : pairs) {
            cs.emit(p.first);
            cs.emit(p.second);
        }
    }
};

void emit_lrz_buffer(Cs &cs, uint64_t lrz_iova, uint32_t pitch, uint32_t array_pitch,
                     uint64_t fc_iova, uint32_t depth_format, uint32_t double_buffer_pitch,
                     uint32_t slice_pitch) {
    Crb crb;
    const fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(A8XX, .qword = lrz_iova)};
    const fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = fc_iova)};
    crb.addr(base);
    crb.word(GRAS_LRZ_BUFFER_PITCH(A8XX, .pitch = pitch, .array_pitch = array_pitch));
    crb.addr(fc);
    crb.word(GRAS_LRZ_DEPTH_BUFFER_INFO(
        A8XX, .depth_format = static_cast<a6xx_depth_format>(depth_format)));
    crb.word(GRAS_LRZ_CB_CNTL(A8XX, .double_buffer_pitch = double_buffer_pitch));
    crb.word(GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = slice_pitch));
    crb.flush(cs);
}

void dump(const char *label, const Cs &cs) {
    std::printf("  %s words=%zu\n    ", label, cs.words.size());
    for (size_t i = 0; i < cs.words.size(); ++i) {
        std::printf("%08x", cs.words[i]);
        if (i + 1 != cs.words.size()) std::printf(i % 4 == 3 ? "\n    " : " ");
    }
    std::printf("\n");
}

} // namespace

int main() {
    {
        Cs cs;
        struct __GRAS_LRZ_CNTL cntl = {};
        cntl.enable = true;
        cntl.lrz_write = true;
        cntl.z_write_enable = true;
        cntl.dir_write = true;
        cntl.dir = LRZ_DIR_GE;
        cntl.z_func = adreno_compare_func(2);
        cntl.fc_enable = true;
        cntl.disable_on_wrong_dir = true;
        write_lrz_cntl(cs, cntl);
        std::printf("case lrz_cntl_enable_dir_ge\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        write_lrz_reg(cs, A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0, .layer_count = 1,
                                                   .base_mip_level = 0));
        std::printf("case lrz_view_info_valid\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        write_lrz_reg(cs, A6XX_GRAS_LRZ_VIEW_INFO(
                              .base_layer = 0b11111111111, .layer_count = 0b11111111111,
                              .base_mip_level = 0b1111));
        std::printf("case lrz_view_info_invalid\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        emit_lrz_buffer(cs, 0x0000000123456000ull, 0x200u, 0x4000u, 0x0000000100000000ull, 1u,
                        0x8000u, 0x100u);
        std::printf("case lrz_buffer_desc_real\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        emit_lrz_buffer(cs, 0ull, 0u, 0u, 0ull, 0u, 0u, 0u);
        std::printf("case lrz_buffer_desc_null\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        emit_event(cs, LRZ_FLIP_BUFFER);
        std::printf("case lrz_event_flip\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        emit_event(cs, LRZ_CLEAR);
        emit_event(cs, LRZ_CACHE_FLUSH);
        std::printf("case lrz_clear_then_flush\n");
        dump("as_emitted", cs);
    }
    {
        Cs cs;
        write_lrz_reg(cs, A6XX_GRAS_LRZ_VIEW_INFO(
                              .base_layer = 0b11111111111, .layer_count = 0b11111111111,
                              .base_mip_level = 0b1111));
        struct __GRAS_LRZ_CNTL cntl = {};
        cntl.enable = true;
        cntl.disable_on_wrong_dir = true;
        write_lrz_cntl(cs, cntl);
        emit_event(cs, LRZ_CLEAR);
        emit_event(cs, LRZ_CACHE_FLUSH);
        std::printf("case disable_lrz_via_depth_view\n");
        dump("as_emitted", cs);
    }
    {
        /* tu_lrz.cc:534-600 tu_lrz_tiling_begin, fast-clear + gpu dir tracking path (no reuse
           state, no CB-predicated flip): buffer, view, CNTL pair, depth clear, LRZ_CLEAR. */
        Cs cs;
        emit_lrz_buffer(cs, 0x0000000123456000ull, 0x200u, 0x4000u, 0x0000000100000000ull, 1u,
                        0x8000u, 0x100u);
        write_lrz_reg(cs, A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0, .layer_count = 1,
                                                   .base_mip_level = 0));
        struct __GRAS_LRZ_CNTL cntl = {};
        cntl.enable = true;
        cntl.fc_enable = true;
        cntl.disable_on_wrong_dir = true;
        write_lrz_cntl(cs, cntl);
        write_lrz_reg(cs, GRAS_LRZ_DEPTH_CLEAR(A8XX, .gras_lrz_depth_clear = 0.5f));
        emit_event(cs, LRZ_CLEAR);
        std::printf("case lrz_tiling_begin_fastclear\n");
        dump("as_emitted", cs);
    }
    return 0;
}
