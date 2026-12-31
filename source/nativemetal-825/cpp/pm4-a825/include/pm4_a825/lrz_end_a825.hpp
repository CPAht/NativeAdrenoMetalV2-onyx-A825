// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) LRZ "end / BR-side" state emitters + their order lint.
//
// T2.20 composed the *begin* half (BV side: buffer regs -> flip -> view/cntl/depth clear -> clear
// event). This file is the other half, which the port had only as loose pieces:
//
//   tu_lrz.cc:700-735  tu_lrz_before_tile        (per-tile: buffer, nested CB_ENABLED+FIRST_TILE flip,
//                                                 FIRST_TILE = false, view info)
//   tu_lrz.cc:808-856  tu_lrz_tiling_end         (BR side: buffer/view/CNTL, then the optional
//                                                 "disable for next RP" tail + LRZ_FLUSH)
//
// The order matters for the same reason as in the begin half, plus two end-specific ones:
//   * FD_LRZ_FLUSH must be the LAST thing: it is what makes the LRZ writes visible to the next
//     command buffer, so anything emitted after it is not covered by the flush.
//   * if the next render pass must not trust this LRZ buffer, Mesa writes the *invalid* view and
//     then LRZ_CLEAR + LRZ_FLUSH; a clear without the invalid view leaves a valid-looking view over
//     cleared LRZ state.
//
// Honest boundary: no hardware. `lrz_track_quirk` (tu_lrz.cc:161-175) would switch every
// GRAS_LRZ_* write from pkt4 to CP_REG_WRITE(TRACK_LRZ); this port emits pkt4 only, i.e. it
// assumes the code path Mesa takes when that property is false. Not verified against the blob.
#pragma once

#include <cstddef>
#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_emit_a825.hpp"

namespace nm::pm4::a825 {

// tu_lrz.cc:722-733: the flip in before_tile is inside *two* predicates, so the body is
// CP_COND_REG_EXEC(3) + CP_COND_REG_EXEC(3) + CP_EVENT_WRITE7(2).
constexpr uint32_t kA825LrzNestedFlipDwords = 8u;
constexpr uint32_t kA825LrzPredClearDwords = 4u;        // CP_REG_TEST(FIRST_TILE = false)
constexpr uint32_t kA825LrzEndFlushDwords = 2u;         // FD_LRZ_FLUSH
constexpr uint32_t kA825LrzEndDisableTailDwords = 6u;   // invalid view(2) + LRZ_CLEAR(2) + flush(2)

// The steps both emitters can produce, in the only order Mesa writes them.
enum class A825LrzEndStep : uint8_t {
    Buffer = 0,      // tu6_emit_lrz_buffer (17 dword CRB; all-zero registers for the null image)
    Flip = 1,        // FD_LRZ_FLIP inside CB_ENABLED{ FIRST_TILE{ } }   (before_tile only)
    PredClear = 2,   // CP_REG_TEST(FIRST_TILE = false)                   (before_tile only)
    View = 3,        // GRAS_LRZ_VIEW_INFO (the real view)
    Cntl = 4,        // GRAS_LRZ_CNTL + GRAS_LRZ_CNTL2
    InvalidView = 5, // GRAS_LRZ_VIEW_INFO(all ones)
    Clear = 6,       // FD_LRZ_CLEAR
    Flush = 7,       // FD_LRZ_FLUSH
};

const char *a825_lrz_end_step_name(A825LrzEndStep step);

enum class A825LrzEndFinding : uint8_t {
    None = 0,
    // E1: no FD_LRZ_FLUSH in a tiling_end trace. Without it this render pass' LRZ writes never
    // become visible to the next command buffer. (before_tile never flushes, so E1 is end-only.)
    MissingFlush = 1,
    // E2: something after FD_LRZ_FLUSH - it is not covered by the flush.
    FlushNotLast = 2,
    // E3: LRZ_CNTL written without the GRAS_LRZ_BUFFER_* registers before it: the hardware would
    // program the enable bits against whatever base/pitch the previous IB left behind.
    CntlWithoutBuffer = 3,
    // E4: FD_LRZ_CLEAR without the invalid view first (tu_lrz.cc:838-845 pairs them).
    ClearWithoutInvalidView = 4,
    // E5: the invalid view without LRZ_CLEAR - the buffer is marked unusable but never cleared.
    InvalidViewWithoutClear = 5,
    // E6: a before_tile flip with no PredClear after it. FIRST_TILE stays set, so the NEXT tile
    // flips again and BR ends up reading the wrong buffer.
    FlipWithoutPredClear = 6,
    // E7: a flip in the end chain. tu_lrz_tiling_end never flips; a flip there moves the buffer the
    // next BR reads without any BV-side pairing.
    FlipInEndChain = 7,
};

const char *a825_lrz_end_finding_name(A825LrzEndFinding finding);
bool a825_lrz_end_finding_is_fatal(A825LrzEndFinding finding);

struct A825LrzEndReport {
    uint32_t steps = 0;
    uint32_t fatal = 0;
    uint32_t warnings = 0;
    A825LrzEndFinding first_finding = A825LrzEndFinding::None;
    std::size_t first_index = 0;
};

// `is_before_tile` selects the trace shape the lint expects: a flip is legal there and illegal in
// tiling_end, and a missing FD_LRZ_FLUSH is only a fault in tiling_end. Both emitters hand their own
// trace over, so the lint checks the real emission.
A825LrzEndReport a825_check_lrz_end_order(const A825LrzEndStep *steps, std::size_t count,
                                          bool is_before_tile);

struct A825LrzEndTrace {
    A825LrzEndStep steps[8] = {};
    std::size_t count = 0;
};

// tu_lrz.cc:700-735 tu_lrz_before_tile(A7XX+).
//   !has_lrz_image        -> null buffer CRB (17), nothing else (Mesa does not clear FIRST_TILE here)
//   has_lrz_image         -> buffer(17) + [flip(8) when !reuse] + FIRST_TILE=false(4) + [view(2)]
struct A825LrzBeforeTilePlan {
    bool has_lrz_image = false;
    A825LrzBufferPlan buffer;          // only used when has_lrz_image
    A825LrzViewInfoPlan view;
    bool reuse_previous_state = false; // Mesa skips the flip in that case
    bool gpu_dir_tracking = false;     // gates the view info write
};

uint32_t a825_lrz_before_tile_dwords(const A825LrzBeforeTilePlan &plan);
EmitStatus emit_a825_lrz_before_tile(IbWriter &writer, const A825LrzBeforeTilePlan &plan,
                                     A825LrzEndTrace *trace = nullptr);

// tu_lrz.cc:808-856 tu_lrz_tiling_end(A7XX+).
//   (fast_clear || gpu_dir_tracking) -> buffer(17) + [view(2) when dir] + CNTL{enable=true}(4)
//   else                              -> CNTL{enable=false}(4) only, no buffer regs
//   then: (dir && disable_for_next_rp) -> invalid view(2) + LRZ_CLEAR(2) + LRZ_FLUSH(2)
//         else                        -> LRZ_FLUSH(2)
struct A825LrzTilingEndPlan {
    A825LrzBufferPlan buffer;      // only used when fast_clear || gpu_dir_tracking
    A825LrzViewInfoPlan view;
    bool fast_clear = false;
    bool gpu_dir_tracking = false;
    bool disable_for_next_rp = false;
};

uint32_t a825_lrz_tiling_end_dwords(const A825LrzTilingEndPlan &plan);
EmitStatus emit_a825_lrz_tiling_end(IbWriter &writer, const A825LrzTilingEndPlan &plan,
                                    A825LrzEndTrace *trace = nullptr);

} // namespace nm::pm4::a825
