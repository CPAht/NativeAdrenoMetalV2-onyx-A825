// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 LRZ enable path: buffer descriptor, GRAS_LRZ_CNTL/CNTL2, GRAS_LRZ_VIEW_INFO,
// and the LRZ_* events that make the state take effect.
//
// Transcription map (Mesa pinned at 85fda3b36405, src/freedreno/vulkan):
//   tu_lrz.cc:160-172   tu6_write_lrz_reg   -> pkt4 register write (the !lrz_track_quirk path;
//                                              the quirk path's CP_REG_WRITE(3)+TRACKER is NOT
//                                              modelled, A825 does not need it)
//   tu_lrz.cc:174-196   tu6_write_lrz_cntl  -> CNTL (without fc_enable/disable_on_wrong_dir) then
//                                              CNTL2 carrying those two bits (A7XX+ split)
//   tu_lrz.cc:197-215   tu6_disable_lrz_via_depth_view -> invalid view + CNTL + LRZ_CLEAR + FLUSH
//   tu_lrz.cc:113-160   tu6_emit_lrz_buffer -> 6 register pairs (BASE, PITCH, FC_BASE,
//                                              DEPTH_BUFFER_INFO, CB_CNTL, SLICE_PITCH); the
//                                              null-image branch emits the same six with zeros
//   freedreno_gpu_event.h:88-122  FD_LRZ_CLEAR/FLIP/FLUSH -> LRZ_CLEAR / LRZ_FLIP_BUFFER /
//                                              LRZ_CACHE_FLUSH
//   tu_cmd_buffer.cc:165-186  tu_emit_raw_event_write -> CP_EVENT_WRITE7(1) with
//                                              EVENT(e) | WRITE_SRC(EV_WRITE_USER_32B) |
//                                              WRITE_DST(EV_DST_RAM) | !WRITE_ENABLED
//
// Honest boundary: the *policy* (tu6_calculate_lrz_state's enable/lrz_write/z_func derivation,
// gpu direction tracking, fast-clear sub-allocation) is NOT transcribed here -- the caller passes
// the already-decided field values. tu6_pipe2depth's VkFormat->field table is likewise not
// transcribed: `depth_format` is the field value, and the caller is responsible for it.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// enum a6xx_lrz_dir_status (a6xx.xml.h:95-97), LRZ_DIR_UNKNOWN == 0.
enum class A825LrzDir : uint32_t { Unknown = 0, Le = 1, Ge = 2, Invalid = 3 };

// The three FD_LRZ_* events that matter to the enable path.
// CacheClean = FD_CACHE_CLEAN (tu_lrz.cc:766, the before_sysmem_br errata workaround).
enum class A825LrzEvent : uint8_t { Clear, Flip, CacheFlush, CacheClean };

struct A825LrzCntlPlan {
    bool enable = false;
    bool lrz_write = false;
    bool z_write_enable = false;
    bool z_bounds_enable = false;
    bool dir_write = false;
    // These two live in GRAS_LRZ_CNTL2 on A7XX+ (tu6_write_lrz_cntl clears them in CNTL first).
    bool fc_enable = false;
    bool disable_on_wrong_dir = false;
    A825LrzDir dir = A825LrzDir::Unknown;
    uint32_t z_func = 0u; // enum adreno_compare_func, 3 bits
};

struct A825LrzViewInfoPlan {
    uint32_t base_layer = 0u;    // 11 bits
    uint32_t layer_count = 1u;   // 11 bits
    uint32_t base_mip_level = 0u; // 4 bits
};

struct A825LrzBufferPlan {
    uint64_t lrz_iova = 0u;          // GRAS_LRZ_BUFFER_BASE (qword)
    uint32_t pitch = 0u;             // bytes, lrz_pitch * sizeof(uint16_t)
    uint32_t array_pitch = 0u;       // lrz_layer_size
    uint64_t lrz_fc_iova = 0u;       // A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE; 0 when no FC buffer
    uint32_t depth_format = 0u;      // GRAS_LRZ_DEPTH_BUFFER_INFO.depth_format (tu6_pipe2depth)
    uint32_t double_buffer_pitch = 0u; // GRAS_LRZ_CB_CNTL.double_buffer_pitch = lrz_buffer_size
    uint32_t slice_pitch = 0u;       // A8XX- GRAS_LRZ_BUFFER_SLICE_PITCH = lrz_slice_pitch
};

constexpr uint32_t kA825LrzCntlDwords = 4u;        // CNTL(2) + CNTL2(2)
constexpr uint32_t kA825LrzViewInfoDwords = 2u;
constexpr uint32_t kA825LrzBufferDwords = 17u;     // CP_CONTEXT_REG_BUNCH: 8 (reg,value) pairs
constexpr uint32_t kA825LrzEventDwords = 2u;
constexpr uint32_t kA825LrzClearFlushDwords = 4u;
constexpr uint32_t kA825LrzDisableViaViewDwords = 10u; // view(2) + cntl(4) + clear/flush(4)
constexpr uint32_t kA825LrzDepthClearDwords = 2u;
// tu_lrz.cc:534-600 tu_lrz_tiling_begin, fast-clear + gpu-dir-tracking, no reuse and no CB cond:
// buffer(17) + view(2) + cntl(4) + DEPTH_CLEAR(2) + LRZ_CLEAR(2).
constexpr uint32_t kA825LrzTilingBeginDwords = 27u;

constexpr uint32_t kA825LrzViewFieldMax = 0x7FFu;   // 11 bits
constexpr uint32_t kA825LrzViewMipMax = 0xFu;       // 4 bits

// GRAS_LRZ_CNTL + GRAS_LRZ_CNTL2, in the order tu6_write_lrz_cntl emits them on A7XX+.
EmitStatus emit_a825_lrz_cntl(IbWriter &writer, const A825LrzCntlPlan &plan);
EmitStatus emit_a825_lrz_view_info(IbWriter &writer, const A825LrzViewInfoPlan &plan);
// The invalid view tu6_disable_lrz_via_depth_view writes (base_layer/layer_count 0x7ff, mip 0xf).
EmitStatus emit_a825_lrz_view_info_invalid(IbWriter &writer);
EmitStatus emit_a825_lrz_buffer(IbWriter &writer, const A825LrzBufferPlan &plan);
EmitStatus emit_a825_lrz_event(IbWriter &writer, A825LrzEvent event);
// GRAS_LRZ_DEPTH_CLEAR: the fast-clear depth value written before LRZ_CLEAR (tu_lrz.cc:584-586).
EmitStatus emit_a825_lrz_depth_clear(IbWriter &writer, float depth_clear_value);
// One-shot transcription of the tu_lrz_tiling_begin state block (see kA825LrzTilingBeginDwords).
EmitStatus emit_a825_lrz_tiling_begin(IbWriter &writer, const A825LrzViewInfoPlan &view,
                                      const A825LrzCntlPlan &cntl,
                                      const A825LrzBufferPlan &buffer, float depth_clear_value);
EmitStatus emit_a825_lrz_clear_then_flush(IbWriter &writer);
EmitStatus emit_a825_disable_lrz_via_depth_view(IbWriter &writer);

} // namespace nm::pm4::a825
