// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.20 tests: the LRZ begin chain composer and its order lint (A825 = 0x44030000).
//
// The expected dword counts below are derived from the same Mesa functions the composer calls
// (tu_lrz.cc:475-604 + tu_clear_blit.cc:2461-2547), not from the composer's own arithmetic: each
// case states the sum of the pieces Mesa emits for that branch, so a wrong `a825_lrz_begin_dwords`
// and a wrong emission cannot cancel out.
#include <cstdio>
#include <cstring>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_begin_a825.hpp"
#include "lrz_begin_golden_a825.hpp"

using namespace nm::pm4::a825;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            ++g_failures;                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

static constexpr uint32_t kChip = 0x44030000u;
static constexpr uint64_t kLrzIova = 0x0000'0002'4000'0000ull;
static constexpr uint64_t kFcIova = 0x0000'0002'5000'0000ull;

static IbWriter make_writer() {
    IbWriter w;
    w.set_chip(kChip);
    return w;
}

// A depth image whose LRZ layout is realistic for this panel: 1280x2772, 1 sample, 2 slices.
static A825LrzLayout make_layout(bool fast_clear) {
    A825LrzLayoutParams p;
    p.width0 = 1280;
    p.height0 = 2772;
    p.array_layers = 1;
    p.samples = 1;
    p.num_slices = 2;
    p.base_offset = 0;
    p.enable_lrz_fast_clear = fast_clear;
    p.has_lrz_dir_tracking = true;
    A825LrzLayout layout;
    CHECK(a825_lrz_layout(p, &layout) == A825LrzLayoutStatus::Ok);
    CHECK(layout.total_size > 0);
    CHECK(layout.buffer_count == 2);
    CHECK(fast_clear ? layout.fc_size > 0 : layout.fc_size == 0);
    return layout;
}

static A825LrzBeginPlan make_plan(bool fast_clear = true, bool gpu_dir = true) {
    A825LrzBeginPlan plan;
    plan.has_lrz_image = true;
    plan.layout = make_layout(fast_clear);
    plan.lrz_iova = kLrzIova;
    plan.lrz_fc_iova = fast_clear ? kFcIova : kFcIova;
    plan.view.base_layer = 0;
    plan.view.layer_count = 1;
    plan.view.base_mip_level = 0;
    plan.depth_format = 3; // enum a6xx_depth_format: Z32_FLOAT-ish slot, only the field width matters
    plan.fast_clear = fast_clear;
    plan.gpu_dir_tracking = gpu_dir;
    plan.depth_clear_value = 1.0f;
    return plan;
}

struct RunResult {
    IbWriter writer;
    A825LrzBeginTrace trace;
    EmitStatus status = EmitStatus::Ok;
    uint32_t emitted = 0;
};

static RunResult run_chain(const A825LrzBeginPlan &plan, bool open_segment = true) {
    RunResult r;
    r.writer = make_writer();
    if (open_segment) {
        r.status = r.writer.begin_segment();
        CHECK(r.status == EmitStatus::Ok);
    }
    const uint32_t before = r.writer.word_count();
    r.status = emit_a825_lrz_begin(r.writer, plan, &r.trace);
    r.emitted = r.writer.word_count() - before;
    return r;
}

static A825LrzBeginReport lint(const A825LrzBeginTrace &trace, bool fc_enable) {
    return a825_check_lrz_begin_order(trace.steps, trace.count, fc_enable);
}

// ---------------------------------------------------------------- counts per branch

static constexpr uint32_t kCbPacket = 5;   // CP_RESOURCE_LIST: 1 type7 header + 4 payload
static constexpr uint32_t kBufferCrb = 17; // tu6_emit_lrz_buffer
static constexpr uint32_t kFlip = 5;       // CP_COND_REG_EXEC(3) + FD_LRZ_FLIP(2)
static constexpr uint32_t kView = 2;
static constexpr uint32_t kCntl = 4;
static constexpr uint32_t kDepthClear = 2;
static constexpr uint32_t kClearEvent = 2;
static constexpr uint32_t kDisableView = 10;
static constexpr uint32_t kR2dClear = 28;
static constexpr uint32_t kDirtyFc = 41;

static void test_counts() {
    std::printf("counts:\n");

    { // no LRZ image: nothing at all
        A825LrzBeginPlan plan;
        plan.has_lrz_image = false;
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == 0);
        CHECK(r.trace.count == 0);
        CHECK(a825_lrz_begin_dwords(plan) == 0);
    }

    { // reuse_previous_state: cb(2) + buffer + view, no flip, no cntl
        A825LrzBeginPlan plan = make_plan();
        plan.reuse_previous_state = true;
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == 2 * kCbPacket + kBufferCrb + kView);
        CHECK(a825_lrz_begin_dwords(plan) == r.emitted);
    }

    { // fast clear, dir tracking: cb + buffer + flip + view + cntl + depth clear + lrz clear
        A825LrzBeginPlan plan = make_plan();
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + kView + kCntl + kDepthClear +
                                kClearEvent);
        CHECK(a825_lrz_begin_dwords(plan) == r.emitted);
        CHECK(lint(r.trace, true).fatal == 0);
    }

    { // fast clear, no dir tracking: no view info
        A825LrzBeginPlan plan = make_plan(true, false);
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + kCntl + kDepthClear + kClearEvent);
        CHECK(lint(r.trace, true).fatal == 0);
    }

    { // invalid at start: disable via depth view + zero view, and stop
        A825LrzBeginPlan plan = make_plan();
        plan.valid_at_start = false;
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + kDisableView + kView);
        CHECK(r.trace.count == 5);
        CHECK(lint(r.trace, true).fatal == 0);
    }

    { // invalid at start without dir tracking: just the zero view
        A825LrzBeginPlan plan = make_plan(true, false);
        plan.valid_at_start = false;
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + kView);
        CHECK(lint(r.trace, true).fatal == 0);
    }

    { // store: an extra BR packet
        A825LrzBeginPlan plan = make_plan();
        plan.store = true;
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == 2 * kCbPacket + kBufferCrb + kFlip + kView + kCntl + kDepthClear +
                                kClearEvent);
        CHECK(lint(r.trace, true).fatal == 0);
    }

    { // reuse + store: three resource lists
        A825LrzBeginPlan plan = make_plan();
        plan.reuse_previous_state = true;
        plan.store = true;
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == 3 * kCbPacket + kBufferCrb + kView);
    }

    { // slow branch: 2 x 28 dword r2d clear + 41 dword FC dirty
        A825LrzBeginPlan plan = make_plan(/*fast_clear=*/false);
        plan.layout = make_layout(true); // slow clear with an FC buffer present (Mesa's dir-tracking case)
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + kView + kCntl + kDepthClear +
                                kClearEvent + 2 * kR2dClear + kDirtyFc);
        CHECK(a825_lrz_begin_dwords(plan) == r.emitted);
        CHECK(lint(r.trace, false).fatal == 0);
    }

    { // slow branch without dir tracking: cntl+depth clear are still emitted (fast_clear is false
      // but lrz->depth_clear_value is written by every !fast_clear branch too? No: Mesa writes the
      // tail when (fast_clear || gpu_dir_tracking) - so here it is skipped.)
        A825LrzBeginPlan plan = make_plan(/*fast_clear=*/false, /*gpu_dir=*/false);
        plan.layout = make_layout(true);
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + 2 * kR2dClear + kDirtyFc);
        CHECK(lint(r.trace, false).fatal == 0);
    }

    { // slow branch with no FC buffer at all: no dirtying
        A825LrzBeginPlan plan = make_plan(/*fast_clear=*/false);
        // make_layout(false) => fc_size == 0
        RunResult r = run_chain(plan);
        CHECK(r.status == EmitStatus::Ok);
        CHECK(r.emitted == kCbPacket + kBufferCrb + kFlip + kView + kCntl + kDepthClear +
                                kClearEvent + 2 * kR2dClear);
        CHECK(lint(r.trace, false).fatal == 0);
    }
}

// ---------------------------------------------------------------- trace shape

static void test_traces() {
    std::printf("traces:\n");
    {
        A825LrzBeginPlan plan = make_plan();
        RunResult r = run_chain(plan);
        const A825LrzBeginStep want[] = {A825LrzBeginStep::ResourceList,
                                         A825LrzBeginStep::LrzBuffer,
                                         A825LrzBeginStep::LrzFlip,
                                         A825LrzBeginStep::ViewInfo,
                                         A825LrzBeginStep::LrzCntl,
                                         A825LrzBeginStep::DepthClear,
                                         A825LrzBeginStep::ClearEvent};
        CHECK(r.trace.count == sizeof(want) / sizeof(want[0]));
        for (std::size_t i = 0; i < r.trace.count && i < sizeof(want) / sizeof(want[0]); i++) {
            CHECK(r.trace.steps[i] == want[i]);
        }
    }
    {
        A825LrzBeginPlan plan = make_plan(false);
        plan.layout = make_layout(true);
        RunResult r = run_chain(plan);
        CHECK(r.trace.count == 9);
        CHECK(r.trace.steps[7] == A825LrzBeginStep::SlowClear);
        CHECK(r.trace.steps[8] == A825LrzBeginStep::DirtyFc);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.valid_at_start = false;
        RunResult r = run_chain(plan);
        CHECK(r.trace.count == 5);
        CHECK(r.trace.steps[0] == A825LrzBeginStep::ResourceList);
        CHECK(r.trace.steps[1] == A825LrzBeginStep::LrzBuffer);
        CHECK(r.trace.steps[2] == A825LrzBeginStep::LrzFlip);
        CHECK(r.trace.steps[3] == A825LrzBeginStep::DisableView);
        CHECK(r.trace.steps[4] == A825LrzBeginStep::ViewInfoZero);
    }
}

// ---------------------------------------------------------------- emitted values

static void test_values() {
    std::printf("values:\n");
    // The invalid-at-start branch must write GRAS_LRZ_VIEW_INFO = 0 after the disable block:
    // tu_lrz.cc:589-592 writes an all-zero view so later comparisons fail deterministically.
    A825LrzBeginPlan plan = make_plan();
    plan.valid_at_start = false;
    RunResult r = run_chain(plan);
    CHECK(r.status == EmitStatus::Ok);
    // walk the words: the last two dwords are the zero view (pkt4 header + value)
    const uint32_t n = r.writer.word_count();
    CHECK(r.writer.words()[n - 1] == 0u);
    CHECK(((r.writer.words()[n - 2] >> 8) & 0x3FFFFu) == 0x810au); // GRAS_LRZ_VIEW_INFO

    // The reuse branch is exactly buffer regs then view info: its last two dwords carry the view.
    A825LrzBeginPlan reuse = make_plan();
    reuse.reuse_previous_state = true;
    reuse.view.base_layer = 2;
    reuse.view.layer_count = 3;
    reuse.view.base_mip_level = 1;
    RunResult rr = run_chain(reuse);
    CHECK(rr.status == EmitStatus::Ok);
    const uint32_t m = rr.writer.word_count();
    CHECK(((rr.writer.words()[m - 2] >> 8) & 0x3FFFFu) == 0x810au);
    // base_layer @0, layer_count @16, base_mip_level @28 (a6xx-pack.xml.h A6XX_GRAS_LRZ_VIEW_INFO)
    CHECK(rr.writer.words()[m - 1] == (2u | (3u << 16) | (1u << 28)));

    // dirty_lrz_fc: full 41-dword golden from evidence/T2-lrz-begin/dirty_fc_oracle.cpp.
    IbWriter w = make_writer();
    CHECK(w.begin_segment() == EmitStatus::Ok);
    const uint32_t before = w.word_count();
    CHECK(emit_a825_dirty_lrz_fc(w, kFcIova, true) == EmitStatus::Ok);
    CHECK(w.word_count() - before == kGoldenDirtyLrzFc_count);
    CHECK(w.word_count() - before == kDirtyFc);
    CHECK(std::memcmp(w.words().data() + before, kGoldenDirtyLrzFc,
                      kGoldenDirtyLrzFc_count * 4) == 0);
    if (std::memcmp(w.words().data() + before, kGoldenDirtyLrzFc,
                    kGoldenDirtyLrzFc_count * 4) != 0) {
        for (uint32_t i = 0; i < kGoldenDirtyLrzFc_count; i++) {
            const uint32_t got = w.words()[before + i];
            if (got != kGoldenDirtyLrzFc[i]) {
                std::printf("    dirty_fc first diff @%u: got 0x%08x want 0x%08x\n", i, got,
                            kGoldenDirtyLrzFc[i]);
                break;
            }
        }
    }

    // no_bidir: fc2 is not written (28 dwords only)
    IbWriter w2 = make_writer();
    CHECK(w2.begin_segment() == EmitStatus::Ok);
    const uint32_t before2 = w2.word_count();
    CHECK(emit_a825_dirty_lrz_fc(w2, kFcIova, false) == EmitStatus::Ok);
    CHECK(w2.word_count() - before2 == kA825LrzDirtyFcNoBidirDwords);
}

// ---------------------------------------------------------------- lint rules

static void test_lint() {
    std::printf("lint:\n");
    {
        // L1: view info before the buffer registers
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::ResourceList,
                                          A825LrzBeginStep::ViewInfo,
                                          A825LrzBeginStep::LrzBuffer};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 3, true);
        CHECK(r.fatal > 0);
        CHECK(r.first_finding == A825LrzBeginFinding::MissingBufferSetup);
        CHECK(r.first_index == 1);
    }
    {
        // L2: slow clear with fc_enable set
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::LrzFlip,
                                          A825LrzBeginStep::LrzCntl,
                                          A825LrzBeginStep::ClearEvent,
                                          A825LrzBeginStep::SlowClear};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 5, true);
        CHECK(r.fatal > 0);
        CHECK(r.first_finding == A825LrzBeginFinding::SlowClearWithFcEnable);
        CHECK(r.first_index == 4);
        // ... and is clean when fc_enable is false
        CHECK(a825_check_lrz_begin_order(steps, 5, false).fatal == 0);
    }
    {
        // L3: slow clear without the FD_LRZ_CLEAR event
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::LrzFlip,
                                          A825LrzBeginStep::LrzCntl,
                                          A825LrzBeginStep::SlowClear};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 4, false);
        CHECK(r.first_finding == A825LrzBeginFinding::SlowClearBeforeClearEvent);
    }
    {
        // L4: dirtying the FC bitmap without a slow clear
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::DirtyFc};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 2, false);
        CHECK(r.first_finding == A825LrzBeginFinding::DirtyFcWithoutSlowClear);
    }
    {
        // L5: flip after the enable
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::LrzCntl,
                                          A825LrzBeginStep::LrzFlip};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 3, false);
        CHECK(r.first_finding == A825LrzBeginFinding::FlipAfterEnable);
        CHECK(r.first_index == 1);
    }
    {
        // L6: resource lists after the body
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::ResourceList};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 2, false);
        CHECK(r.first_finding == A825LrzBeginFinding::ResourceListAfterBody);
    }
    {
        // L7: disable without the zero view
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::DisableView};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 2, false);
        CHECK(r.first_finding == A825LrzBeginFinding::DisableWithoutZeroView);
    }
    {
        // L8: both branches
        const A825LrzBeginStep steps[] = {A825LrzBeginStep::LrzBuffer,
                                          A825LrzBeginStep::DisableView,
                                          A825LrzBeginStep::ViewInfoZero,
                                          A825LrzBeginStep::LrzCntl};
        A825LrzBeginReport r = a825_check_lrz_begin_order(steps, 4, false);
        CHECK(r.first_finding == A825LrzBeginFinding::DisableAndEnable);
    }
    {
        // empty / null inputs are defined
        CHECK(a825_check_lrz_begin_order(nullptr, 0, true).fatal == 0);
        const A825LrzBeginStep one[] = {A825LrzBeginStep::LrzBuffer};
        CHECK(a825_check_lrz_begin_order(one, 1, true).fatal == 0);
        CHECK(a825_check_lrz_begin_order(one, 1, true).steps == 1);
    }
}

// ---------------------------------------------------------------- refusals

static void expect_refused(const char *name, const A825LrzBeginPlan &plan) {
    RunResult r = run_chain(plan);
    std::printf("  refuse %s -> %s\n", name, emit_status_name(r.status));
    CHECK(r.status != EmitStatus::Ok);
    CHECK(r.emitted == 0); // refused calls leave the IB untouched
}

static void test_refusals() {
    std::printf("refusals:\n");
    { // no open segment
        A825LrzBeginPlan plan = make_plan();
        RunResult r = run_chain(plan, /*open_segment=*/false);
        CHECK(r.status == EmitStatus::NoOpenSegment);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.layout.total_size = 0;
        expect_refused("total_size 0", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.layout.pitch = 0;
        expect_refused("pitch 0", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.layout.height = 0;
        expect_refused("height 0", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.layout.buffer_count = 0;
        expect_refused("buffer_count 0", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.layout.buffer_count = 3;
        expect_refused("buffer_count 3", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.lrz_iova = 0;
        expect_refused("lrz_iova 0", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.lrz_iova = kLrzIova + 2;
        expect_refused("lrz_iova unaligned", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.lrz_fc_iova = kFcIova + 1;
        expect_refused("fc_iova unaligned", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.reuse_previous_state = true;
        plan.gpu_dir_tracking = false;
        expect_refused("reuse without dir tracking", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.depth_format = 8;
        expect_refused("depth_format 8", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.view.layer_count = 0;
        expect_refused("layer_count 0", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.view.layer_count = 0x800;
        expect_refused("layer_count 0x800", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.view.base_layer = 0x800;
        expect_refused("base_layer 0x800", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.view.base_mip_level = 0x10;
        expect_refused("base_mip 0x10", plan);
    }
    {
        A825LrzBeginPlan plan = make_plan();
        plan.lrz_fc_iova = 0; // fc_size > 0 but no FC buffer
        expect_refused("fc buffer missing", plan);
    }
    {
        // capacity: one dword short of the chain
        A825LrzBeginPlan plan = make_plan();
        const uint32_t total = a825_lrz_begin_dwords(plan);
        IbLimits limits;
        limits.max_dwords_per_ib = total - 1; // one dword short: refused before anything is written
        IbWriter w(limits);
        w.set_chip(kChip);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        const uint32_t before = w.word_count();
        A825LrzBeginTrace trace;
        const EmitStatus st = emit_a825_lrz_begin(w, plan, &trace);
        std::printf("  capacity (total %u) -> %s\n", total, emit_status_name(st));
        CHECK(st == EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == before);
        CHECK(trace.count == 0);
    }
}


// ---------------------------------------------------------------------------------------------
// The whole fast-clear begin chain against an independent oracle
//
// evidence/T2-lrz-begin/lrz_begin_oracle.cpp rebuilds these 37 dwords straight from
// tu_lrz.cc:534-604 + tu_clear_blit.cc, not by calling the composer. Comparing the full stream
// (rather than just its shape) is what pins the packet *contents* that shape tests cannot see:
// which event the flip bracket carries, both CNTL/CNTL2 field sets, and the LRZ buffer pitch.
static void test_chain_golden() {
    std::printf("[chain golden]\n");
    A825LrzBeginPlan plan = make_plan(true, true);
    IbWriter w = make_writer();
    CHECK(w.begin_segment() == EmitStatus::Ok);
    const uint32_t before = w.word_count(); // IbWriter's own segment preamble is not part of the chain
    A825LrzBeginTrace trace;
    const EmitStatus st = emit_a825_lrz_begin(w, plan, &trace);
    CHECK(st == EmitStatus::Ok);
    CHECK(w.word_count() - before == kGoldenLrzBeginFast_count);
    CHECK(a825_lrz_begin_dwords(plan) == kGoldenLrzBeginFast_count);

    const uint32_t *got = w.words().data() + before;
    const bool same =
        std::memcmp(got, kGoldenLrzBeginFast, kGoldenLrzBeginFast_count * 4) == 0;
    CHECK(same);
    if (!same) {
        for (uint32_t i = 0; i < kGoldenLrzBeginFast_count; i++) {
            if (got[i] != kGoldenLrzBeginFast[i]) {
                std::printf("  dword %u: got 0x%08x want 0x%08x\n", i, got[i],
                            kGoldenLrzBeginFast[i]);
            }
        }
    }

    // The two event writes in the stream are the flip (inside the CB_ENABLED bracket) and the
    // hardware fast-clear, in that order; a stream that swapped them would still have 37 dwords.
    uint32_t events = 0;
    for (uint32_t i = 0; i + 1 < kGoldenLrzBeginFast_count; i++) {
        if ((got[i] & 0xFF000000u) == 0x70000000u && ((got[i] >> 16) & 0x7Fu) == 0x46u) {
            ++events;
        }
    }
    CHECK(events == 2u);

    // --- the !fast_clear branch: same 37-dword tail with fc_enable = 0, then the slow clear
    // (2 x 28 dword r2d Z16) and the FC dirtying (41), against the same oracle.
    std::printf("[slow chain golden]\n");
    A825LrzBeginPlan slow = make_plan(/*fast_clear=*/false, /*gpu_dir=*/true);
    slow.layout = make_layout(true); // FC buffer present, so the dirtying branch is live
    IbWriter ws = make_writer();
    CHECK(ws.begin_segment() == EmitStatus::Ok);
    const uint32_t slow_before = ws.word_count();
    A825LrzBeginTrace slow_trace;
    CHECK(emit_a825_lrz_begin(ws, slow, &slow_trace) == EmitStatus::Ok);
    CHECK(ws.word_count() - slow_before == kGoldenLrzBeginSlow_count);
    CHECK(kGoldenLrzBeginSlow_count == 134u);
    const uint32_t *gs = ws.words().data() + slow_before;
    const bool slow_same =
        std::memcmp(gs, kGoldenLrzBeginSlow, kGoldenLrzBeginSlow_count * 4) == 0;
    CHECK(slow_same);
    if (!slow_same) {
        for (uint32_t i = 0; i < kGoldenLrzBeginSlow_count; i++) {
            if (gs[i] != kGoldenLrzBeginSlow[i]) {
                std::printf("  slow dword %u: got 0x%08x want 0x%08x\n", i, gs[i],
                            kGoldenLrzBeginSlow[i]);
            }
        }
    }
}

int main() {
    test_counts();
    test_traces();
    test_values();
    test_chain_golden();
    test_lint();
    test_refusals();
    std::printf("%s lrz_begin_a825: %d checks\n", g_failures == 0 ? "PASS" : "FAIL", g_checks);
    return g_failures == 0 ? 0 : 1;
}
