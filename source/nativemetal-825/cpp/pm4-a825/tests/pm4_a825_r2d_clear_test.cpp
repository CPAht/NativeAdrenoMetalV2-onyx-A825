// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.19 tests: r2d buffer clear / tu6_clear_lrz (A825 = 0x44030000).
//
// Golden dwords come from evidence/T2-r2d-clear/r2d_oracle.cpp, an independent re-derivation of
// the same sequence straight from the Mesa pack structs (see r2d_clear_golden_a825.hpp header).
// tests/r2d_clear_golden_a825.hpp is the oracle's stdout: regenerate with
//   g++ -std=c++20 -I cpp/pm4-a825/include -I cpp/pm4-a740/third_party/mesa-registers/generated \
//       ../evidence/T2-r2d-clear/r2d_oracle.cpp -o /tmp/r2d_oracle && /tmp/r2d_oracle > tests/r2d_clear_golden_a825.hpp
#include <cstdio>
#include <cstring>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/r2d_clear_a825.hpp"
#include "r2d_clear_golden_a825.hpp"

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

static IbWriter make_writer() {
    IbWriter w;
    w.set_chip(kChip);
    return w;
}

// Compares the words emitted while `fn` runs against a golden array (segment preamble included
// when the golden was produced with one, which is why both sides emit from a fresh segment).
template <typename Fn>
static void expect_golden(const char *name, const uint32_t *golden, uint32_t golden_count, Fn fn) {
    IbWriter w = make_writer();
    const uint32_t before = w.word_count();
    CHECK(w.begin_segment() == EmitStatus::Ok);
    const uint32_t seg_start = w.word_count();
    CHECK(fn(w) == EmitStatus::Ok);
    const uint32_t emitted = w.word_count() - seg_start;
    std::printf("  %s: %u dword\n", name, emitted);
    CHECK(emitted == golden_count);
    if (emitted == golden_count) {
        CHECK(std::memcmp(w.words().data() + seg_start, golden, golden_count * 4) == 0);
        if (std::memcmp(w.words().data() + seg_start, golden, golden_count * 4) != 0) {
            for (uint32_t i = 0; i < golden_count; i++) {
                const uint32_t got = w.words()[seg_start + i];
                if (got != golden[i]) {
                    std::printf("    first diff @%u: got 0x%08x want 0x%08x\n", i, got, golden[i]);
                    break;
                }
            }
        }
    }
    (void)before;
}

static uint32_t reg_at(const std::vector<uint32_t> &words, uint32_t i) { return words[i]; }

int main() {
    // ---- 1. tu6_clear_lrz buffer 0, depth 1.0 -------------------------------------------
    A825LrzClear c0;
    c0.lrz_va = 0x100000000ull;
    c0.lrz_buffer_size = 0x200000ull;
    c0.buffers = 1;             // only buffer 0 this time
    c0.lrz_pitch = 1280u;       // 1280 * 2 = 2560 B byte pitch
    c0.lrz_height = 128u;
    c0.clear[0] = a825_z16_clear_dword(1.0f);
    CHECK(c0.clear[0] == 0x3f800000u);
    expect_golden("lrz buf0", kGoldenLrzClearBuf0, kGoldenLrzClearBuf0_count,
                  [&](IbWriter &w) { return emit_a825_lrz_clear(w, c0); });

    // ---- 2. two buffers (A7XX+ default) == 2 × 28 dwords, second at va + size -----------
    A825LrzClear c1 = c0;
    c1.buffers = 2;
    {
        IbWriter w = make_writer();
        CHECK(w.begin_segment() == EmitStatus::Ok);
        const uint32_t start = w.word_count();
        CHECK(emit_a825_lrz_clear(w, c1) == EmitStatus::Ok);
        CHECK(w.word_count() - start == 2u * kA825R2dBufferClearDwords);
        // second clear must equal the golden with only the BASE low/high dwords changed
        const std::vector<uint32_t> &words = w.words();
        const uint32_t second = start + kA825R2dBufferClearDwords;
        bool same_but_base = true;
        for (uint32_t i = 0; i < kGoldenLrzClearBuf0_count; i++) {
            if (i == 18u || i == 19u) continue; // DEST_BUFFER_BASE low/high
            if (words[start + i] != words[second + i]) same_but_base = false;
        }
        CHECK(same_but_base);
        // base advanced by lrz_buffer_size (0x200000)
        CHECK(reg_at(words, second + 18u) == 0x00200000u);
        CHECK(reg_at(words, second + 19u) == 0x1u);
    }

    // ---- 3. depth 0.0 -> DW0 == 0 -------------------------------------------------------
    A825LrzClear c2;
    c2.lrz_va = 0x200000000ull;
    c2.lrz_buffer_size = 0x200000ull;
    c2.buffers = 1;
    c2.lrz_pitch = 512u;
    c2.lrz_height = 64u;
    c2.clear[0] = a825_z16_clear_dword(0.0f);
    CHECK(c2.clear[0] == 0u);
    expect_golden("lrz depth0", kGoldenLrzClearDepth0, kGoldenLrzClearDepth0_count,
                  [&](IbWriter &w) { return emit_a825_lrz_clear(w, c2); });

    // ---- 4. tu6_dirty_lrz_fc: R32_UINT, one word, 0xffffffff ---------------------------
    A825R2dBufferClear fc;
    fc.setup.color_format = FMT6_32_UINT;
    fc.setup.ifmt = R2D_INT32;
    fc.setup.ifmt_type = OUTPUT_IFMT_2D_UINT;
    fc.setup.solid_color = true;
    fc.dst.color_format = FMT6_32_UINT;
    fc.dst.color_swap = WZYX;
    fc.dst.base = 0x300000010ull;
    fc.dst.pitch_bytes = 4u; // sizeof(LRZFC::fc1) -> >>6 == 0, exactly like Mesa
    fc.rect = {0u, 0u, 0u, 0u};
    fc.clear[0] = 0xffffffffu;
    expect_golden("dirty_lrz_fc", kGoldenDirtyLrzFc, kGoldenDirtyLrzFc_count,
                  [&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, fc); });

    // ---- 5. generic 8_8_8_8_UNORM clear ------------------------------------------------
    A825R2dBufferClear ui;
    ui.setup.color_format = FMT6_8_8_8_8_UNORM;
    ui.setup.ifmt = R2D_UNORM8;
    ui.setup.ifmt_type = OUTPUT_IFMT_2D_FLOAT;
    ui.dst.color_format = FMT6_8_8_8_8_UNORM;
    ui.dst.base = 0x400000000ull;
    ui.dst.pitch_bytes = 2048u;
    ui.rect = {0u, 0u, 511u, 255u};
    ui.clear[0] = 0x11223344u;
    ui.clear[1] = 0x55667788u;
    ui.clear[2] = 0x99aabbccu;
    ui.clear[3] = 0xddeeff00u;
    expect_golden("clear8888", kGoldenClear8888, kGoldenClear8888_count,
                  [&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, ui); });

    // ---- 6. RB and GRAS BLT_CNTL share one dword (gallium uses a single value) ----------
    {
        IbWriter w = make_writer();
        CHECK(w.begin_segment() == EmitStatus::Ok);
        const uint32_t st0 = w.word_count();
        CHECK(emit_a825_r2d_setup(w, A825R2dSetup{}) == EmitStatus::Ok);
        CHECK(w.word_count() - st0 == kA825R2dSetupDwords);
        // order: pixel(2) rb(2) gras(2) tpl1(2) output(2)
        CHECK(((w.words()[st0 + 2u] >> 8) & 0x3FFFFu) == 0x8c00u); // RB_A2D_BLT_CNTL
        CHECK(((w.words()[st0 + 4u] >> 8) & 0x3FFFFu) == 0x8500u); // GRAS_A2D_BLT_CNTL
        CHECK(w.words()[st0 + 3u] == w.words()[st0 + 5u]);
    }

    // ---- 7. refusal matrix: nothing is written on refusal ------------------------------
    auto refuse = [](auto &&fn, EmitStatus want) {
        IbWriter w = make_writer();
        CHECK(w.begin_segment() == EmitStatus::Ok);
        w.begin_pass(1u, true);
        const uint32_t before = w.word_count();
        CHECK(fn(w) == want);
        CHECK(w.word_count() == before);
        w.end_pass(1u);
    };

    {
        A825R2dBufferClear bad = ui;
        bad.dst.pitch_bytes = kA825R2dMaxPitch + 1u;
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = ui;
        bad.dst.base = 1ull << 49;
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = ui;
        bad.setup.mask = 0x10u;
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = ui;
        bad.setup.ifmt = 8u;
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = ui;
        bad.rect.x0 = 10u;
        bad.rect.x1 = 9u; // inverted
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = ui;
        bad.rect.x1 = kA825R2dMaxCoord + 1u;
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = ui;
        bad.dst.color_swap = 4u;
        refuse([&](IbWriter &w) { return emit_a825_r2d_buffer_clear(w, bad); }, EmitStatus::InvalidArgument);
    }

    {
        A825LrzClear bad = c1;
        bad.buffers = 0u;
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.buffers = 3u;
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.lrz_pitch = 0u;
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.lrz_height = 0u;
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.lrz_height = kA825R2dMaxCoord + 2u;
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.lrz_pitch = kA825R2dMaxPitch / 2u + 1u;
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.lrz_buffer_size = 0u; // 2 buffers need a stride
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.lrz_va = 0x2u; // 4-byte alignment
        refuse([&](IbWriter &w) { return emit_a825_lrz_clear(w, bad); }, EmitStatus::InvalidArgument);
        bad = c1;
        bad.buffers = 1u; // single buffer is allowed and must succeed
        IbWriter w = make_writer();
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_lrz_clear(w, bad) == EmitStatus::Ok);
    }

    // ---- 8. no open segment ------------------------------------------------------------
    {
        IbWriter w = make_writer();
        CHECK(emit_a825_r2d_setup(w, A825R2dSetup{}) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_r2d_clear_color(w, ui.clear) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_r2d_dst_buffer(w, ui.dst) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_r2d_coords(w, ui.rect) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_r2d_blit(w) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_r2d_buffer_clear(w, ui) == EmitStatus::NoOpenSegment);
        CHECK(emit_a825_lrz_clear(w, c1) == EmitStatus::NoOpenSegment);
    }

    // ---- 9. out of capacity: the 28-dword clear cannot fit a 27-dword segment inviolably --
    {
        IbLimits lim;
        lim.max_dwords_per_ib = 27u;
        lim.max_segments = 4u;
        lim.emit_preamble = false;
        IbWriter w(lim);
        w.set_chip(kChip);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        w.begin_pass(1u, true); // unsplittable -> ensure_budget cannot open a new segment
        const uint32_t before = w.word_count();
        CHECK(emit_a825_r2d_buffer_clear(w, ui) == EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == before);
        w.end_pass(1u);
    }

    // ---- 10. quantize helper ------------------------------------------------------------
    CHECK(a825_z16_clear_dword(1.0f) == 0x3f800000u);
    CHECK(a825_z16_clear_dword(0.5f) == fui(32768.0f / 65535.0f));
    CHECK(a825_z16_clear_dword(-1.0f) == 0u);
    CHECK(a825_z16_clear_dword(2.0f) == 0x3f800000u); // clamped to 1.0
    CHECK(a825_quantize_unorm16(1.0f) == 1.0f);

    std::printf(g_failures == 0 ? "PASS r2d_clear_a825: %d checks\n"
                                : "FAIL r2d_clear_a825: %d checks, %d failures\n",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
