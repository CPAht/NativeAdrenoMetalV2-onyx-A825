// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) LRZ "begin" chain composer + its order lint.
//
// This is the sequence the previous modules could not see: T2.17 computes the LRZ layout, T2.19
// clears the LRZ buffer with r2d, T2.18 writes the GRAS_LRZ_* enable registers, T2.10 declares the
// BV/BR resource lists -- and nothing put them in Mesa's order, because that order lives in one
// function body, not in any single packet.
//
// Transcribed from Mesa 85fda3b36405 src/freedreno/vulkan:
//   tu_lrz.cc:475-517   tu_lrz_cb_begin            (CP_RESOURCE_LIST x 0..3, before the IB body)
//   tu_lrz.cc:534-604   tu_lrz_tiling_begin        (the whole chain below)
//   tu_lrz.cc:177-194   tu6_write_lrz_cntl         (CNTL / CNTL2 split on A7XX+)
//   tu_lrz.cc:196-214   tu6_disable_lrz_via_depth_view
//   tu_lrz.cc:113-160   tu6_emit_lrz_buffer        (17 dword CRB)
//   tu_clear_blit.cc:2461-2509  tu6_clear_lrz     (T2.19)
//   tu_clear_blit.cc:2511-2547  tu6_dirty_lrz_fc  (the 41-dword FC dirtying)
//   freedreno/common/freedreno_lrz.h:112-190      fd_lrzfc_layout<A8XX> (fc1 @0, fc2 @0x1000)
//
// The order in tu_lrz_tiling_begin is NOT "clear then enable". It is:
//   buffer regs -> [A7XX: FLIP under CB_ENABLED] -> [reuse: view info, done]
//     -> [invalid: disable via depth view + view info 0, done]
//     -> view info (dir tracking) -> LRZ_CNTL(enable, fc_enable=fast_clear) -> DEPTH_CLEAR
//     -> FD_LRZ_CLEAR (clears the FAST-CLEAR BITMAP in hardware)
//     -> [if !fast_clear: tu6_clear_lrz (the slow r2d clear) -> tu6_dirty_lrz_fc]
// Two independent clear mechanisms, one per branch, which is why lint rule L2 below is fatal:
// emitting the slow clear while LRZ_CNTL asks the hardware to fast clear the same buffer is a
// contradiction Mesa never produces.
//
// Honest boundary: no hardware. The lint proves that an emitted sequence matches the order Mesa
// writes; it does not prove the hardware tolerates it. `reuse_previous_state` asserts
// gpu_dir_tracking in Mesa (tu_lrz.cc:551); here it is refused instead of asserted.
#pragma once

#include <cstddef>
#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_emit_a825.hpp"
#include "pm4_a825/lrz_layout_a825.hpp"

namespace nm::pm4::a825 {

// fd_lrzfc_layout<A8XX>: fc1 sits at offset 0, fc2 at 0x1000, each 2 * FC_SIZE (2048) = 4096 B.
constexpr uint32_t kA825LrzFc1Offset = 0u;
constexpr uint32_t kA825LrzFc2Offset = 0x1000u;
constexpr uint32_t kA825LrzFcBankBytes = 4096u;
// tu6_dirty_lrz_fc: dst pitch = sizeof(fc1) (bytes), coords width = sizeof(fc1) / 4, height 1.
constexpr uint32_t kA825LrzFcPitchBytes = kA825LrzFcBankBytes;
constexpr uint32_t kA825LrzFcWidthDwords = kA825LrzFcBankBytes / 4u;
// 28 dwords per r2d clear (T2.19) and 13 more for the second bank (dst + coords + CP_BLIT).
constexpr uint32_t kA825LrzFcOneBankDwords = 28u;
constexpr uint32_t kA825LrzDirtyFcDwords = 41u;                 // fc1 + fc2 (HAS_BIDIR on A8XX)
constexpr uint32_t kA825LrzDirtyFcNoBidirDwords = kA825LrzFcOneBankDwords;

// The steps of the chain, in the only order Mesa emits them in. The lint works on this list, so
// the composer can hand its own trace over and the test can hand hand-made sequences over.
enum class A825LrzBeginStep : uint8_t {
    ResourceList = 0,   // CP_RESOURCE_LIST (BV/BR), tu_lrz_cb_begin
    LrzBuffer = 1,      // GRAS_LRZ_BUFFER_* CRB, tu6_emit_lrz_buffer
    LrzFlip = 2,        // FD_LRZ_FLIP, inside CP_COND_REG_EXEC(CB_ENABLED)
    ViewInfo = 3,       // GRAS_LRZ_VIEW_INFO (the real view)
    DisableView = 4,    // tu6_disable_lrz_via_depth_view (10 dword)
    ViewInfoZero = 5,   // GRAS_LRZ_VIEW_INFO = 0, right after DisableView
    LrzCntl = 6,        // GRAS_LRZ_CNTL + GRAS_LRZ_CNTL2
    DepthClear = 7,     // GRAS_LRZ_DEPTH_CLEAR
    ClearEvent = 8,     // FD_LRZ_CLEAR (hardware fast-clear bitmap clear)
    SlowClear = 9,      // tu6_clear_lrz (2 x r2d Z16), T2.19
    DirtyFc = 10,       // tu6_dirty_lrz_fc (fc1 + fc2)
};

const char *a825_lrz_begin_step_name(A825LrzBeginStep step);

enum class A825LrzBeginFinding : uint8_t {
    None = 0,
    // L1: an LRZ state write before the GRAS_LRZ_BUFFER_* registers: the hardware would act on a
    // stale base/pitch. Mesa always writes tu6_emit_lrz_buffer first (tu_lrz.cc:542).
    MissingBufferSetup = 1,
    // L2: the slow r2d clear together with LRZ_CNTL.fc_enable. Mesa's two clears are exclusive
    // (tu_lrz.cc:588 vs 597: `if (lrz->fast_clear)` / `if (!lrz->fast_clear)`).
    SlowClearWithFcEnable = 2,
    // L3: slow clear without the preceding FD_LRZ_CLEAR. Mesa emits DEPTH_CLEAR + LRZ_CLEAR before
    // it (tu_lrz.cc:584-590) and tu6_clear_lrz's own comment assumes the LRZ cache was invalidated.
    SlowClearBeforeClearEvent = 3,
    // L4: tu6_dirty_lrz_fc without tu6_clear_lrz. The FC dirtying exists only to tell later
    // command buffers that the slow clear happened (tu_lrz.cc:591-602).
    DirtyFcWithoutSlowClear = 4,
    // L5: FD_LRZ_FLIP after LRZ_CNTL: the flip would move the buffer *after* the state that names
    // it. Mesa flips before the view/cntl writes (tu_lrz.cc:545-556).
    FlipAfterEnable = 5,
    // L6: the resource lists after the LRZ body: they declare the BV/BR hazard before the writes
    // they order (tu_lrz.cc:474-517 is called from the command buffer, not from tiling_begin).
    ResourceListAfterBody = 6,
    // L7: disable-via-depth-view without the following zero view: the invalid view is what makes
    // later LRZ comparisons fail, and view 0 would undo it (tu_lrz.cc:589-592).
    DisableWithoutZeroView = 7,
    // L8: both branches at once (disable *and* the enable tail): Mesa returns after either.
    DisableAndEnable = 8,
};

const char *a825_lrz_begin_finding_name(A825LrzBeginFinding finding);
bool a825_lrz_begin_finding_is_fatal(A825LrzBeginFinding finding);

struct A825LrzBeginReport {
    uint32_t steps = 0;
    uint32_t fatal = 0;
    uint32_t warnings = 0;
    A825LrzBeginFinding first_finding = A825LrzBeginFinding::None;
    std::size_t first_index = 0;
};

// Sequence lint. `fc_enable` says whether the LRZ_CNTL in this trace asks the hardware for fast
// clear (i.e. the plan had fast_clear == true); it is what makes L2 decidable.
A825LrzBeginReport a825_check_lrz_begin_order(const A825LrzBeginStep *steps, std::size_t count,
                                             bool fc_enable);

// tu6_dirty_lrz_fc: setup(R32_UINT) -> clear 0xffffffff -> fc1 -> run -> fc2 -> run.
// `fc_iova` is the base of fd_lrzfc_layout (fc1 at +0, fc2 at +0x1000).
EmitStatus emit_a825_dirty_lrz_fc(IbWriter &writer, uint64_t fc_iova, bool has_bidir = true);

struct A825LrzBeginPlan {
    bool has_lrz_image = false;    // no LRZ image => nothing at all is emitted
    A825LrzLayout layout;          // from a825_lrz_layout(); total_size 0 with has_lrz_image is refused
    uint64_t lrz_iova = 0;         // image iova + lrz_offset (must be 4-byte aligned, non-zero)
    uint64_t lrz_fc_iova = 0;      // image iova + lrz_fc_offset (4-byte aligned)
    A825LrzViewInfoPlan view;
    uint32_t depth_format = 0;     // GRAS_LRZ_DEPTH_BUFFER_INFO.depth_format
    bool reuse_previous_state = false; // command buffer inherits LRZ state (implies dir tracking)
    bool valid_at_start = true;
    bool fast_clear = true;
    bool gpu_dir_tracking = false;
    bool store = false;            // tu_lrz_cb_begin's BR overflow-onchip form
    bool has_bidir = true;         // fd_lrzfc_layout<A8XX>::HAS_BIDIR
    float depth_clear_value = 1.0f;
};

uint32_t a825_lrz_begin_dwords(const A825LrzBeginPlan &plan);

struct A825LrzBeginTrace {
    A825LrzBeginStep steps[16] = {};
    std::size_t count = 0;
};

// Emits the whole chain. Fills `trace` (when non-null) with exactly the steps it wrote, so a test
// can run the lint over the real emission instead of a hand-written expectation.
EmitStatus emit_a825_lrz_begin(IbWriter &writer, const A825LrzBeginPlan &plan,
                               A825LrzBeginTrace *trace = nullptr);

} // namespace nm::pm4::a825
