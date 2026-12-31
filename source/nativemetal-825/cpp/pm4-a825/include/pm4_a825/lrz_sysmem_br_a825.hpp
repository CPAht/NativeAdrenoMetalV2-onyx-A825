// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) -- tu_lrz_before_sysmem_br.
//
// This is the one LRZ entry point that exists *only* because of a hardware errata, and it is the
// sysmem-mode mirror of tu_lrz_before_tile. Mesa (src/freedreno/vulkan/tu_lrz.cc:735-806):
//
//   !image_view              -> null buffer CRB (17), nothing else
//   has image                -> clear_resource(4) + buffer(17) + view(2)
//      !reuse_previous_state -> FD_LRZ_FLIP(2) + [fast_clear ? GRAS_LRZ_DEPTH_CLEAR(2)]
//      reuse                 -> the errata workaround (and *no* flip -- the buffer choice is BV's):
//                                 FD_CACHE_CLEAN(2), WFI(1), CP_WAIT_FOR_ME(1),
//                                 CP_COND_EXEC(7) { CP_MEM_TO_REG(4) }, CP_NOP(5),
//                                 CP_MEM_TO_REG(4)
//
// Why the register write instead of the clear value: "we should be able to clear LRZ on BV and
// then BR should use the clear value written by BV, but there seems to be a HW errata where the
// value from the register instead of the clear value is sometimes used when LRZ writes are
// disabled" (Mesa comment in place, dEQP-VK.pipeline.monolithic.color_write_enable.alpha_channel).
// In the reuse case the clear value is not known on the CPU, so it is copied out of the fast-clear
// layout in memory -- and since there are two double-buffered clear values, CP_COND_EXEC picks
// between them with the `br_cur_buffer` flag, which LRZ_FLIP_BUFFER keeps flipping in memory.
//
// Honest boundary: the CP_COND_EXEC payload layout is *not* described by adreno_pm4.xml (only the
// opcode 68); this module reproduces Mesa's six payload dwords verbatim and documents them as
// (br_cur_buffer_addr, br_cur_buffer_addr, 2, if_dwords + 1) without claiming to know what the
// hardware does with the middle pair. Likewise CP_MEM_TO_REG is emitted with CNT = 0 / SHIFT = 0,
// exactly as Mesa does, i.e. "copy one dword from memory into the register field".
#pragma once

#include <cstddef>
#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_emit_a825.hpp"

namespace nm::pm4::a825 {

// Field offsets inside fd_lrzfc_layout<A8XX>, in bytes.
//
// These are not free-floating numbers: the same derivation applied to fd_lrzfc_layout<A7XX>
// reproduces Mesa's own static_asserts (sizeof == 0x1800, fc2 @ 0x1000), which is what makes the
// A8XX numbers (no static_asserts upstream) trustworthy. See
// evidence/T2-sysmem-br/fc_layout_offsets.cpp and the test's static_asserts.
struct A825LrzFcOffsets {
    uint32_t fc2 = 0;
    uint32_t metadata = 0;
    uint32_t depth_clear_val[2] = {0u, 0u}; // buffer[0], buffer[1]
    uint32_t br_cur_buffer = 0;
};

constexpr A825LrzFcOffsets kA825LrzFcOffsets{
    4096u, 8192u, {8252u, 9280u}, 11272u};

// Per-piece dword counts (all from the Mesa emission above).
constexpr uint32_t kA825LrzBrFlipDwords = 2u;         // CP_EVENT_WRITE7(1) LRZ_FLIP_BUFFER
constexpr uint32_t kA825LrzBrDepthClearDwords = 2u;   // pkt4 GRAS_LRZ_DEPTH_CLEAR
constexpr uint32_t kA825LrzBrCacheCleanDwords = 2u;   // CP_EVENT_WRITE7(1) CACHE_CLEAN
constexpr uint32_t kA825LrzBrWaitForIdleDwords = 1u;  // CP_WAIT_FOR_IDLE, no payload
constexpr uint32_t kA825LrzBrWaitForMeDwords = 1u;    // CP_WAIT_FOR_ME, no payload
constexpr uint32_t kA825LrzBrCondExecDwords = 7u;     // CP_COND_EXEC: hdr + 6 payload
constexpr uint32_t kA825LrzBrMemToRegDwords = 4u;     // CP_MEM_TO_REG: hdr + reg/cnt + qword
constexpr uint32_t kA825LrzBrNopSkipDwords = 5u;      // CP_NOP(4): hdr + 4 payload

// What the emitter actually wrote, in order. Used by the lint and by the tests; the emitters hand
// their own trace over, so the lint never checks a hand-written ideal.
enum class A825LrzBrStep : uint8_t {
    NullBuffer = 0,   // the all-zero 17-dword CRB
    ClearResource = 1,// CP_EVENT_WRITE7(CLEAR_LRZ_RESOURCE)
    Buffer = 2,       // the real 17-dword CRB
    View = 3,         // GRAS_LRZ_VIEW_INFO
    Flip = 4,         // FD_LRZ_FLIP
    DepthClear = 5,   // GRAS_LRZ_DEPTH_CLEAR = the CPU-side clear value
    CacheClean = 6,   // FD_CACHE_CLEAN (the errata workaround starts here)
    WaitForIdle = 7,  // WFI
    WaitForMe = 8,    // CP_WAIT_FOR_ME
    CondExec = 9,     // CP_COND_EXEC on br_cur_buffer
    MemToRegIf = 10,  // the buffer[1] clear value
    NopSkip = 11,     // CP_NOP(4), the "else" skip
    MemToRegElse = 12,// the buffer[0] clear value
};

const char *a825_lrz_br_step_name(A825LrzBrStep step);

// All fatal: each of these makes the errata workaround silently wrong, and none of them changes a
// dword count.
enum class A825LrzBrFinding : uint8_t {
    None = 0,
    // F1: the reuse branch does not clean the cache first, so the clear value read below may be a
    // stale one that never reached memory.
    MissingCacheClean = 1,
    // F2: the memory read starts before CACHE_CLEAN + WFI + CP_WAIT_FOR_ME have retired.
    ReadBeforeSync = 2,
    // F3: CP_MEM_TO_REG without the CP_COND_EXEC in front: the wrong buffer's clear value is used.
    ReadWithoutCondExec = 3,
    // F4: no CP_NOP between the two reads: after the "if" branch runs, the "else" read runs too and
    // overwrites GRAS_LRZ_DEPTH_CLEAR.
    MissingNopSkip = 4,
    // F5: only one of the two double-buffered clear values is read.
    MissingSecondRead = 5,
    // F6: something is emitted after the flip. The flip hands the buffer over to BV, which runs next;
    // whatever this BR still had to say had to be said before it. (A flip with no depth clear is
    // *legal* when the image is not fast-cleared, so that combination is not a finding.)
    FlipNotTerminal = 6,
    // F7: a view/flip chain on the null image -- Mesa writes only the CRB there.
    WorkaroundOnNullImage = 7,
};

const char *a825_lrz_br_finding_name(A825LrzBrFinding finding);
bool a825_lrz_br_finding_is_fatal(A825LrzBrFinding finding);

struct A825LrzBrReport {
    uint32_t steps = 0;
    uint32_t fatal = 0;
    uint32_t warnings = 0;
    A825LrzBrFinding first_finding = A825LrzBrFinding::None;
    std::size_t first_index = 0;
};

struct A825LrzBrTrace {
    A825LrzBrStep steps[13] = {};
    std::size_t count = 0;
};

A825LrzBrReport a825_check_lrz_sysmem_br_order(const A825LrzBrStep *steps, std::size_t count);

struct A825LrzBeforeSysmemBrPlan {
    bool has_lrz_image = false;
    A825LrzBufferPlan buffer;   // only used when has_lrz_image
    A825LrzViewInfoPlan view;   // only used when has_lrz_image
    bool reuse_previous_state = false;
    bool fast_clear = false;
    float depth_clear_value = 0.0f;
    uint64_t lrz_fc_iova = 0;   // image->iova + lrz_layout.lrz_fc_offset
    A825LrzFcOffsets offsets = kA825LrzFcOffsets;
};

// 17 (null) / 25 / 27 (non-reuse, +/- fast clear) / 47 (reuse, the errata workaround).
uint32_t a825_lrz_before_sysmem_br_dwords(const A825LrzBeforeSysmemBrPlan &plan);

// `trace` may be null. On any failure the IB is restored to its pre-call length only when the
// failure happened before the first dword (capacity/argument checks); every Mesa-faithful refusal
// is decided in front of the first write.
EmitStatus emit_a825_lrz_before_sysmem_br(IbWriter &writer, const A825LrzBeforeSysmemBrPlan &plan,
                                          A825LrzBrTrace *trace = nullptr);

} // namespace nm::pm4::a825
