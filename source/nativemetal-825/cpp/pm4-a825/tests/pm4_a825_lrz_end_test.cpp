// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.22 tests: the LRZ end / BR-side emitters and their order lint (A825 = 0x44030000).
//
// Every expected dword count is the sum Mesa's own branches produce (tu_lrz.cc:700-735 and
// :808-856), and every byte stream is compared against an independently re-derived golden
// (evidence/T2-lrz-end/lrz_end_oracle.cpp), so a wrong count and a wrong value cannot cancel.
#include <cstdio>
#include <cstring>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_end_a825.hpp"
#include "lrz_end_golden_a825.hpp"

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

// The same realistic layout T2.20/T2.21 used: 1280x2772, 1 sample, 2 slices.
static A825LrzBufferPlan make_buffer() {
    A825LrzBufferPlan b;
    b.lrz_iova = kLrzIova;
    b.pitch = 256u;          // lrz_pitch 128 (16-bit units) * 2 bytes
    b.array_pitch = 180224u; // lrz_layer_size
    b.lrz_fc_iova = kFcIova;
    b.depth_format = 3u;
    b.double_buffer_pitch = 180224u;
    b.slice_pitch = 90112u;
    return b;
}

static A825LrzViewInfoPlan make_view() {
    A825LrzViewInfoPlan v;
    v.base_layer = 0u;
    v.layer_count = 1u;
    v.base_mip_level = 0u;
    return v;
}

static A825LrzBeforeTilePlan before_tile_plan(bool has_image = true, bool reuse = false,
                                              bool dir = true) {
    A825LrzBeforeTilePlan p;
    p.has_lrz_image = has_image;
    p.buffer = make_buffer();
    p.view = make_view();
    p.reuse_previous_state = reuse;
    p.gpu_dir_tracking = dir;
    return p;
}

static A825LrzTilingEndPlan end_plan(bool fast_clear = true, bool dir = true,
                                     bool disable_next = true) {
    A825LrzTilingEndPlan p;
    p.buffer = make_buffer();
    p.view = make_view();
    p.fast_clear = fast_clear;
    p.gpu_dir_tracking = dir;
    p.disable_for_next_rp = disable_next;
    return p;
}

struct Artefact {
    IbWriter writer;
    EmitStatus status;
    A825LrzEndTrace trace;
    uint32_t emitted;
};

static Artefact run_before_tile(const A825LrzBeforeTilePlan &plan) {
    Artefact a{make_writer(), EmitStatus::Ok, {}, 0u};
    CHECK(a.writer.begin_segment() == EmitStatus::Ok);
    const uint32_t before = a.writer.word_count();
    a.status = emit_a825_lrz_before_tile(a.writer, plan, &a.trace);
    a.emitted = a.writer.word_count() - before;
    return a;
}

static Artefact run_tiling_end(const A825LrzTilingEndPlan &plan) {
    Artefact a{make_writer(), EmitStatus::Ok, {}, 0u};
    CHECK(a.writer.begin_segment() == EmitStatus::Ok);
    const uint32_t before = a.writer.word_count();
    a.status = emit_a825_lrz_tiling_end(a.writer, plan, &a.trace);
    a.emitted = a.writer.word_count() - before;
    return a;
}

static A825LrzEndReport lint(const A825LrzEndTrace &t, bool before_tile) {
    return a825_check_lrz_end_order(t.steps, t.count, before_tile);
}

// ---------------------------------------------------------------------------------------------
static void test_counts() {
    std::printf("[counts]\n");
    CHECK(a825_lrz_before_tile_dwords(before_tile_plan()) == 31u);      // 17 + 8 + 4 + 2
    CHECK(a825_lrz_before_tile_dwords(before_tile_plan(true, true, true)) == 23u); // no flip
    CHECK(a825_lrz_before_tile_dwords(before_tile_plan(true, false, false)) == 29u);
    CHECK(a825_lrz_before_tile_dwords(before_tile_plan(false, false, true)) == 17u); // null CRB only

    CHECK(a825_lrz_tiling_end_dwords(end_plan()) == 29u);                 // 17+2+4+6
    CHECK(a825_lrz_tiling_end_dwords(end_plan(true, true, false)) == 25u); // 17+2+4+2
    CHECK(a825_lrz_tiling_end_dwords(end_plan(true, false, true)) == 23u); // 17+4+2
    CHECK(a825_lrz_tiling_end_dwords(end_plan(false, true, true)) == 29u); // 17+2+4+6
    CHECK(a825_lrz_tiling_end_dwords(end_plan(false, false, true)) == 6u); // 4+2, no buffer regs
}

static void test_traces() {
    std::printf("[traces]\n");
    Artefact a = run_before_tile(before_tile_plan());
    CHECK(a.status == EmitStatus::Ok);
    CHECK(a.emitted == 31u);
    CHECK(a.trace.count == 4u);
    CHECK(a.trace.steps[0] == A825LrzEndStep::Buffer);
    CHECK(a.trace.steps[1] == A825LrzEndStep::Flip);
    CHECK(a.trace.steps[2] == A825LrzEndStep::PredClear);
    CHECK(a.trace.steps[3] == A825LrzEndStep::View);

    Artefact r = run_before_tile(before_tile_plan(true, true, true));
    CHECK(r.status == EmitStatus::Ok);
    CHECK(r.emitted == 23u);
    CHECK(r.trace.count == 3u); // no flip step when the state is reused
    CHECK(r.trace.steps[1] == A825LrzEndStep::PredClear);

    Artefact n = run_before_tile(before_tile_plan(false, false, true));
    CHECK(n.status == EmitStatus::Ok);
    CHECK(n.emitted == 17u);
    CHECK(n.trace.count == 1u); // Mesa clears nothing else for the null image

    Artefact e = run_tiling_end(end_plan());
    CHECK(e.status == EmitStatus::Ok);
    CHECK(e.emitted == 29u);
    CHECK(e.trace.count == 6u);
    CHECK(e.trace.steps[5] == A825LrzEndStep::Flush);
    CHECK(e.trace.steps[3] == A825LrzEndStep::InvalidView);
    CHECK(e.trace.steps[4] == A825LrzEndStep::Clear);

    Artefact bare = run_tiling_end(end_plan(false, false, true));
    CHECK(bare.status == EmitStatus::Ok);
    CHECK(bare.emitted == 6u);
    CHECK(bare.trace.count == 2u); // CNTL + flush only
    CHECK(bare.trace.steps[0] == A825LrzEndStep::Cntl);
}

static void test_goldens() {
    std::printf("[goldens]\n");
    {
        Artefact a = run_before_tile(before_tile_plan());
        const bool same = std::memcmp(a.writer.words().data() + 2, kGoldenLrzBeforeTile,
                                      kGoldenLrzBeforeTile_count * 4) == 0;
        CHECK(a.emitted == kGoldenLrzBeforeTile_count);
        CHECK(same);
        if (!same) {
            for (uint32_t i = 0; i < kGoldenLrzBeforeTile_count; i++) {
                if (a.writer.words()[i + 2] != kGoldenLrzBeforeTile[i]) {
                    std::printf("  before_tile dword %u: got 0x%08x want 0x%08x\n", i,
                                a.writer.words()[i + 2], kGoldenLrzBeforeTile[i]);
                }
            }
        }
    }
    {
        Artefact a = run_before_tile(before_tile_plan(true, true, true));
        CHECK(a.emitted == kGoldenLrzBeforeTileReuse_count);
        CHECK(std::memcmp(a.writer.words().data() + 2, kGoldenLrzBeforeTileReuse,
                          kGoldenLrzBeforeTileReuse_count * 4) == 0);
    }
    {
        Artefact a = run_before_tile(before_tile_plan(false, false, true));
        CHECK(a.emitted == kGoldenLrzBeforeTileNull_count);
        CHECK(std::memcmp(a.writer.words().data() + 2, kGoldenLrzBeforeTileNull,
                          kGoldenLrzBeforeTileNull_count * 4) == 0);
    }
    {
        Artefact a = run_tiling_end(end_plan());
        CHECK(a.emitted == kGoldenLrzTilingEnd_count);
        const bool same = std::memcmp(a.writer.words().data() + 2, kGoldenLrzTilingEnd,
                                      kGoldenLrzTilingEnd_count * 4) == 0;
        CHECK(same);
        if (!same) {
            for (uint32_t i = 0; i < kGoldenLrzTilingEnd_count; i++) {
                if (a.writer.words()[i + 2] != kGoldenLrzTilingEnd[i]) {
                    std::printf("  tiling_end dword %u: got 0x%08x want 0x%08x\n", i,
                                a.writer.words()[i + 2], kGoldenLrzTilingEnd[i]);
                }
            }
        }
    }
    {
        Artefact a = run_tiling_end(end_plan(false, false, true));
        CHECK(a.emitted == kGoldenLrzTilingEndBare_count);
        CHECK(std::memcmp(a.writer.words().data() + 2, kGoldenLrzTilingEndBare,
                          kGoldenLrzTilingEndBare_count * 4) == 0);
    }
    {
        // fast clear without dir tracking: no LRZ view, but CNTL2.fc_enable must still be set
        Artefact a = run_tiling_end(end_plan(true, false, false));
        CHECK(a.emitted == kGoldenLrzTilingEndFcOnly_count);
        CHECK(a.trace.count == 3u); // Buffer, Cntl, Flush -- no View without dir tracking
        CHECK(a.trace.steps[0] == A825LrzEndStep::Buffer);
        CHECK(std::memcmp(a.writer.words().data() + 2, kGoldenLrzTilingEndFcOnly,
                          kGoldenLrzTilingEndFcOnly_count * 4) == 0);
    }
    {
        Artefact a = run_tiling_end(end_plan(false, true, false)); // dir only: CNTL2.fc_enable = 0
        CHECK(a.emitted == kGoldenLrzTilingEndDirFlush_count);
        CHECK(std::memcmp(a.writer.words().data() + 2, kGoldenLrzTilingEndDirFlush,
                          kGoldenLrzTilingEndDirFlush_count * 4) == 0);
    }
}

static void test_lint() {
    std::printf("[lint]\n");
    // the real emissions must be clean
    {
        Artefact a = run_before_tile(before_tile_plan());
        CHECK(lint(a.trace, true).fatal == 0u);
        Artefact e = run_tiling_end(end_plan());
        CHECK(lint(e.trace, false).fatal == 0u);
    }
    // E1: no flush
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Cntl};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 2, false);
        CHECK(r.fatal == 1u);
        CHECK(r.first_finding == A825LrzEndFinding::MissingFlush);
    }
    // E2: flush not last
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Cntl,
                                    A825LrzEndStep::Flush, A825LrzEndStep::Clear};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 4, false);
        CHECK(r.first_finding == A825LrzEndFinding::FlushNotLast);
        CHECK(r.fatal >= 1u);
    }
    // E3: CNTL without buffer regs
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Cntl, A825LrzEndStep::Flush};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 2, false);
        CHECK(r.first_finding == A825LrzEndFinding::CntlWithoutBuffer);
    }
    // E4: clear without the invalid view
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Cntl,
                                    A825LrzEndStep::Clear, A825LrzEndStep::Flush};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 4, false);
        CHECK(r.first_finding == A825LrzEndFinding::ClearWithoutInvalidView);
    }
    // E5: invalid view without clear
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::InvalidView,
                                    A825LrzEndStep::Flush};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 3, false);
        CHECK(r.first_finding == A825LrzEndFinding::InvalidViewWithoutClear);
    }
    // E6: a flip whose FIRST_TILE is never cleared
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Flip,
                                    A825LrzEndStep::View};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 3, true);
        CHECK(r.first_finding == A825LrzEndFinding::FlipWithoutPredClear);
        CHECK(r.first_index == 1u);
    }
    // the real Mesa order (flip, then PredClear) must not trip E6
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Flip,
                                    A825LrzEndStep::PredClear, A825LrzEndStep::View};
        const A825LrzEndReport r = a825_check_lrz_end_order(s, 4, true);
        CHECK(r.fatal == 0u);
    }
    // E7: a flip inside the end chain
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Flip,
                                    A825LrzEndStep::PredClear, A825LrzEndStep::Cntl,
                                    A825LrzEndStep::Flush};
        A825LrzEndReport r = a825_check_lrz_end_order(s, 5, false);
        CHECK(r.first_finding == A825LrzEndFinding::FlipInEndChain);
    }
    // a legal before_tile trace (flip + pred clear + view, no flush) must stay clean:
    // before_tile never flushes, so E1 must not fire for it.
    {
        const A825LrzEndStep s[] = {A825LrzEndStep::Buffer, A825LrzEndStep::Flip,
                                    A825LrzEndStep::PredClear, A825LrzEndStep::View};
        const A825LrzEndReport r = a825_check_lrz_end_order(s, 4, true);
        std::printf("  before_tile-shaped trace (no flush) -> fatal %u\n", r.fatal);
        CHECK(r.fatal == 0u); // tu_lrz_before_tile never flushes; E1 is tiling_end only
    }
}

static void test_refusals() {
    std::printf("[refusals]\n");
    // no open segment
    {
        IbWriter w = make_writer();
        A825LrzEndTrace t;
        CHECK(emit_a825_lrz_before_tile(w, before_tile_plan(), &t) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_lrz_tiling_end(w, end_plan(), &t) == EmitStatus::NoOpenSegment);
    }
    // view out of field range
    {
        A825LrzBeforeTilePlan p = before_tile_plan();
        p.view.layer_count = 0x800u;
        Artefact a = run_before_tile(p);
        CHECK(a.status == EmitStatus::InvalidArgument);
        CHECK(a.emitted == 0u);
    }
    // base_mip_level does not fit its 4-bit field
    {
        A825LrzBeforeTilePlan p = before_tile_plan();
        p.view.base_mip_level = 0x10u;
        Artefact a = run_before_tile(p);
        CHECK(a.status == EmitStatus::InvalidArgument);
        CHECK(a.emitted == 0u);
        // ... and tiling_end validates it too, but only when it actually writes the view
        Artefact e = run_tiling_end(end_plan(true, true, true));
        CHECK(e.status == EmitStatus::Ok); // sanity: the good plan is accepted
        A825LrzTilingEndPlan bad = end_plan(true, true, true);
        bad.view.base_mip_level = 0x10u;
        Artefact e2 = run_tiling_end(bad);
        CHECK(e2.status == EmitStatus::InvalidArgument);
    }
    // depth_format does not fit
    {
        A825LrzBeforeTilePlan p = before_tile_plan();
        p.buffer.depth_format = 8u;
        Artefact a = run_before_tile(p);
        CHECK(a.status == EmitStatus::InvalidArgument);
    }
    // the null branch ignores the view: an out-of-range view is not even looked at
    {
        A825LrzBeforeTilePlan p = before_tile_plan(false, false, true);
        p.view.layer_count = 0x800u;
        Artefact a = run_before_tile(p);
        CHECK(a.status == EmitStatus::Ok);
        CHECK(a.emitted == 17u);
    }
    // capacity: one dword short
    {
        A825LrzTilingEndPlan p = end_plan();
        const uint32_t total = a825_lrz_tiling_end_dwords(p);
        IbLimits limits;
        limits.max_dwords_per_ib = total - 1u;
        IbWriter w(limits);
        w.set_chip(kChip);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        const uint32_t before = w.word_count();
        A825LrzEndTrace t;
        CHECK(emit_a825_lrz_tiling_end(w, p, &t) == EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == before);
        CHECK(t.count == 0u);
    }
}

int main() {
    test_counts();
    test_traces();
    test_goldens();
    test_lint();
    test_refusals();
    std::printf("%s lrz_end_a825: %d checks\n", g_failures == 0 ? "PASS" : "FAIL", g_checks);
    return g_failures == 0 ? 0 : 1;
}
