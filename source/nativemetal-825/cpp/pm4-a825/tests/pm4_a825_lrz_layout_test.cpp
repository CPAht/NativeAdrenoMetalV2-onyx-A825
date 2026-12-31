// SPDX-License-Identifier: BSD-2-Clause-Patent
// LRZ layout tests.
//
// The expected numbers are produced by a Python re-implementation of the same Mesa routines
// (`fdl6_lrz_layout_init<A8XX>` + `fdl6_lrz_get_fc_size<A8XX>`, see
// evidence/T2-lrz-layout/lrz_layout_oracle.py), so agreement here pins *transcription* — that the
// C++ follows the source line by line. It is NOT silicon evidence, and both sides share one
// reading of the source, so a misread would be shared too. Kept separate from the C++ on purpose:
// a golden copied out of the code under test proves nothing.
//
// Cases chosen because they separate the rules: block table by num_slices, MSAA super-sampling
// (2x/4x/8x scale differently), multi-layer multiplication, the FC "does not fit -> 0" clamp, and
// the 16384-row clear-in-one-go bail-out.

#include "pm4_a825/lrz_layout_a825.hpp"

#include <cstdio>
#include <cstring>

using namespace nm::pm4::a825;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++g_checks;                                                                                \
        if (!(cond)) {                                                                             \
            ++g_failures;                                                                          \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                            \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        ++g_checks;                                                                                \
        if ((a) != (b)) {                                                                          \
            ++g_failures;                                                                          \
            std::printf("FAIL %s:%d: %s (%llu) != %s (%llu)\n", __FILE__, __LINE__, #a,             \
                        (unsigned long long)(a), #b, (unsigned long long)(b));                      \
        }                                                                                          \
    } while (0)

struct Case {
    const char *name;
    uint32_t w, h, layers, samples, slices;
    uint32_t pitch, height, slice_pitch, layer_size, buffer_size, fc_size, clear_height;
    uint64_t fc_offset, total;
};

static const Case kCases[] = {
    /* name            w     h   L  s  sl  pitch height sp     ls      bs      fc  clear  fc_off total */
    {"1080x2400 s1 L1", 1080, 2400, 1, 1, 2, 128, 608, 77824, 155648, 155648, 192, 608, 311296, 343872},
    {"1920x1080 s1 L1", 1920, 1080, 1, 1, 2, 128, 288, 36864, 73728, 73728, 128, 288, 147456, 180032},
    {"2560x1440 s1 L6", 2560, 1440, 6, 1, 2, 192, 384, 73728, 147456, 884736, 1152, 2304, 1769472, 1802048},
    {"1080x2400 s4 L1", 1080, 2400, 1, 4, 2, 192, 1216, 233472, 466944, 466944, 512, 1216, 933888, 966464},
    {"1080x2400 s2 L1", 1080, 2400, 1, 2, 2, 128, 1216, 155648, 311296, 311296, 320, 1216, 622592, 655168},
    {"1080x2400 s8 L1", 1080, 2400, 1, 8, 2, 192, 2400, 460800, 921600, 921600, 960, 2400, 1843200, 1875776},
    {"1x1 s1 L1", 1, 1, 1, 1, 2, 64, 32, 2048, 4096, 4096, 64, 32, 8192, 40768},
    {"512x512 s1 L1 sl1", 512, 512, 1, 1, 1, 64, 64, 8192, 8192, 8192, 64, 64, 16384, 48960},
    /* 4096x4096 s8: 8x scale is w*2 h*4, so the 1-bit/block count overflows 2048 and FC is off. */
    {"4096x4096 s8 L1 (fc=0)", 4096, 4096, 1, 8, 2, 512, 4096, 2097152, 4194304, 4194304, 0, 4096, 8388608, 8421184},
    /* 1024x4608 sl3: fc_slice_pitch>256 alignment only shows up when slice padding is not absorbed
     * by the 64-byte layer pad - slices=3 pushes 96*3=288 to 320 while 80*3=240 stays 256. */
    {"1024x4608 s1 L1 sl3", 1024, 4608, 1, 1, 3, 64, 1728, 73728, 221184, 221184, 320, 1728, 442368, 474944},
    /* 8192x8192 s1 L2: the tight 1-bit/block FC count does not fit 2048, so fast clear is off. */
    {"8192x8192 s1 L2 (fc=0)", 8192, 8192, 2, 1, 2, 512, 2048, 1048576, 2097152, 4194304, 0, 4096, 8388608, 8421184},
    /* 4096x16384: exactly the 16384-row limit, still allowed, and here the padded FC hits 2048. */
    {"4096x16384 (edge)", 4096, 16384, 1, 1, 2, 256, 4096, 1048576, 2097152, 2097152, 2048, 4096, 4194304, 4226880},
};

static void test_cases() {
    for (const Case &c : kCases) {
        A825LrzLayoutParams p{};
        p.width0 = c.w;
        p.height0 = c.h;
        p.array_layers = c.layers;
        p.samples = c.samples;
        p.num_slices = c.slices;
        A825LrzLayout out{};
        const A825LrzLayoutStatus st = a825_lrz_layout(p, &out);
        if (st != A825LrzLayoutStatus::Ok) {
            std::printf("FAIL %s: status %s\n", c.name, a825_lrz_layout_status_name(st));
            ++g_failures;
            ++g_checks;
            continue;
        }
        CHECK_EQ(out.pitch, c.pitch);
        CHECK_EQ(out.height, c.height);
        CHECK_EQ(out.slice_pitch, c.slice_pitch);
        CHECK_EQ(out.layer_size, c.layer_size);
        CHECK_EQ(out.buffer_size, c.buffer_size);
        CHECK_EQ(out.fc_size, c.fc_size);
        CHECK_EQ(out.clear_height, c.clear_height);
        CHECK_EQ(out.buffer_count, 2u);
        CHECK_EQ(out.fc_offset, c.fc_offset);
        CHECK_EQ(out.total_size, c.total);
        /* Internal invariant: slice_pitch = (height / num_slices) * pitch * 2 (tu_lrz.cc:142
         * writes GRAS_LRZ_BUFFER_BASE with pitch * sizeof(uint16_t)). */
        CHECK_EQ(out.slice_pitch, (out.height / c.slices) * out.pitch * 2u);
    }
}

static void test_block_table() {
    /* A825/SM8735 has 2 slices: row 1 of the table. */
    A825LrzBlock b = a825_lrz_block(2, 1);
    CHECK_EQ(b.width, 128u);
    CHECK_EQ(b.height, 128u);
    b = a825_lrz_block(2, 2);
    CHECK_EQ(b.width, 128u);
    CHECK_EQ(b.height, 64u);
    b = a825_lrz_block(2, 4);
    CHECK_EQ(b.width, 64u);
    CHECK_EQ(b.height, 64u);
    b = a825_lrz_block(2, 8);
    CHECK_EQ(b.width, 64u);
    CHECK_EQ(b.height, 32u);
    /* Row 0 (single slice device) and row 3 (four slices) must not be the same as row 1. */
    b = a825_lrz_block(1, 1);
    CHECK_EQ(b.width, 64u);
    CHECK_EQ(b.height, 128u);
    b = a825_lrz_block(4, 1);
    CHECK_EQ(b.width, 128u);
    CHECK_EQ(b.height, 256u);
    /* Out-of-range slice counts clamp to the last row rather than reading past the table. */
    b = a825_lrz_block(9, 1);
    CHECK_EQ(b.width, 128u);
    CHECK_EQ(b.height, 256u);
}

/* w0/h0 are the *plane* extent; extra_* carry the tail of a bigger surface (tu_image passes the
 * real extent, but the FDL entry point takes both), and both must feed the block count. */
static void test_extents() {
    A825LrzLayoutParams p{};
    p.width0 = 1000;
    p.height0 = 1000;
    p.extra_width = 64;
    p.extra_height = 32;
    A825LrzLayout out{};
    CHECK(a825_lrz_layout(p, &out) == A825LrzLayoutStatus::Ok);
    /* extent 1064x1032 -> 9x9 blocks of 128x128 */
    CHECK_EQ(out.pitch, 128u);
    CHECK_EQ(out.height, 288u);
    CHECK_EQ(out.slice_pitch, 36864u);
    CHECK_EQ(out.layer_size, 73728u);
    CHECK_EQ(out.buffer_size, 73728u);
    CHECK_EQ(out.fc_size, 128u);
    CHECK_EQ(out.clear_height, 288u);
    CHECK_EQ(out.fc_offset, 147456ull);
    CHECK_EQ(out.total_size, 180032ull);

    /* Extent large enough to cross a block boundary must change the pitch / block count. */
    p.extra_width = 0;
    p.extra_height = 0;
    CHECK(a825_lrz_layout(p, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.pitch, 64u); /* ceil(1000/128)=8 blocks -> 8*8=64 bytes, already 64-aligned */
    A825LrzLayoutParams q = p;
    q.width0 = 1024; /* exactly 8 blocks, still 64 */
    CHECK(a825_lrz_layout(q, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.pitch, 64u);
    q.width0 = 1025; /* now 9 blocks -> 128 */
    CHECK(a825_lrz_layout(q, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.pitch, 128u);
}

static void test_too_tall() {
    /* 8192x8192 s1 L9: height 2048 per layer, clear height 18432 > 16384 -> LRZ off entirely. */
    A825LrzLayoutParams p{};
    p.width0 = 8192;
    p.height0 = 8192;
    p.array_layers = 9;
    A825LrzLayout out{};
    const A825LrzLayoutStatus st = a825_lrz_layout(p, &out);
    CHECK(st == A825LrzLayoutStatus::TooTallToClear);
    CHECK_EQ(out.total_size, 0u);
    CHECK_EQ(out.height, 0u);

    /* One layer less is exactly the limit and must be accepted. */
    p.array_layers = 8;
    CHECK(a825_lrz_layout(p, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.clear_height, 16384u);
}

static void test_fc_off_and_dir_tracking() {
    A825LrzLayoutParams p{};
    p.width0 = 1080;
    p.height0 = 2400;
    A825LrzLayout out{};

    /* fast clear disabled: no FC bytes, but the FC *block* is still reserved when dir tracking on. */
    p.enable_lrz_fast_clear = false;
    p.has_lrz_dir_tracking = true;
    CHECK(a825_lrz_layout(p, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.fc_size, 0u);
    CHECK_EQ(out.total_size, 155648ull * 2u + kA825LrzFcLayoutBytes);
    CHECK_EQ(out.fc_offset, 155648ull * 2u);

    /* neither: no FC block at all, fc_offset stays 0. */
    p.has_lrz_dir_tracking = false;
    CHECK(a825_lrz_layout(p, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.total_size, 155648ull * 2u);
    CHECK_EQ(out.fc_offset, 0u);

    /* base_offset moves the FC block, not the size. */
    p.base_offset = 0x100000ull;
    p.enable_lrz_fast_clear = true;
    CHECK(a825_lrz_layout(p, &out) == A825LrzLayoutStatus::Ok);
    CHECK_EQ(out.fc_offset, 0x100000ull + 155648ull * 2u);
    CHECK_EQ(out.total_size, 155648ull * 2u + kA825LrzFcLayoutBytes);
}

static void test_invalid_arguments() {
    A825LrzLayout out{};
    A825LrzLayoutParams p{};
    p.width0 = 1080;
    p.height0 = 2400;

    /* null output */
    CHECK(a825_lrz_layout(p, nullptr) == A825LrzLayoutStatus::InvalidArgument);

    A825LrzLayoutParams bad = p;
    bad.width0 = 0;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.height0 = 0;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.array_layers = 0;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.samples = 3;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.samples = 16;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.num_slices = 0;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.num_slices = 5;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.extra_width = 0xffffffffu;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);
    bad = p;
    bad.extra_height = 0xffffffffu;
    CHECK(a825_lrz_layout(bad, &out) == A825LrzLayoutStatus::InvalidArgument);

    /* A refused call must not have written anything. */
    CHECK_EQ(out.total_size, 0u);
}

static void test_status_names() {
    CHECK(std::strcmp(a825_lrz_layout_status_name(A825LrzLayoutStatus::Ok), "ok") == 0);
    CHECK(std::strcmp(a825_lrz_layout_status_name(A825LrzLayoutStatus::InvalidArgument),
                      "invalid_argument") == 0);
    CHECK(std::strcmp(a825_lrz_layout_status_name(A825LrzLayoutStatus::TooTallToClear),
                      "too_tall_to_clear") == 0);
}

int main() {
    test_cases();
    test_block_table();
    test_extents();
    test_too_tall();
    test_fc_off_and_dir_tracking();
    test_invalid_arguments();
    test_status_names();

    if (g_failures != 0) {
        std::printf("FAIL pm4_a825_lrz_layout_test: %d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_lrz_layout_test: %d checks\n", g_checks);
    return 0;
}
