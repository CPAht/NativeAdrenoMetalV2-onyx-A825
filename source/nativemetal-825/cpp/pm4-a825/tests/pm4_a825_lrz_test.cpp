// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.10 golden + negative + invariant + capacity tests for the A825 LRZ enable path.
// Golden values come from evidence/T2-lrz/lrz-golden.txt (lrz_oracle.cpp, Mesa real macros).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "pm4_a825/ib_validate_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_emit_a825.hpp"

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                                                              \
    do {                                                                                         \
        ++g_checks;                                                                              \
        if (!(cond)) {                                                                           \
            ++g_failures;                                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
        }                                                                                        \
    } while (false)

using nm::pm4::a825::A825LrzBufferPlan;
using nm::pm4::a825::A825LrzCntlPlan;
using nm::pm4::a825::A825LrzDir;
using nm::pm4::a825::A825LrzEvent;
using nm::pm4::a825::A825LrzViewInfoPlan;
using nm::pm4::a825::EmitStatus;
using nm::pm4::a825::IbLimits;
using nm::pm4::a825::IbWriter;

IbLimits no_preamble() {
    IbLimits l;
    l.emit_preamble = false;
    return l;
}

std::vector<uint32_t> parse_hex(const char *text) {
    std::vector<uint32_t> out;
    const char *p = text;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\n' || *p == '\t') ++p;
        if (*p == '\0') break;
        char buf[16];
        size_t n = 0;
        while (*p != '\0' && *p != ' ' && *p != '\n' && *p != '\t' && n + 1 < sizeof(buf)) {
            buf[n++] = *p++;
        }
        buf[n] = '\0';
        out.push_back(static_cast<uint32_t>(std::strtoul(buf, nullptr, 16)));
    }
    return out;
}

void compare(const char *name, const std::vector<uint32_t> &got, const char *golden) {
    const std::vector<uint32_t> want = parse_hex(golden);
    ++g_checks;
    if (got.size() != want.size()) {
        ++g_failures;
        std::printf("FAIL %s: dword count %zu != %zu\n", name, got.size(), want.size());
        return;
    }
    for (size_t i = 0; i < want.size(); ++i) {
        ++g_checks;
        if (got[i] != want[i]) {
            ++g_failures;
            std::printf("FAIL %s dword %zu: %08x != %08x\n", name, i, got[i], want[i]);
        }
    }
}

void expect_valid(const char *name, const std::vector<uint32_t> &words) {
    std::vector<nm::pm4::a825::IbPacket> packets(words.size() + 1u);
    const nm::pm4::a825::IbValidateResult r =
        nm::pm4::a825::ib_validate(words.data(), words.size(), packets.data(), packets.size());
    ++g_checks;
    if (r.status != nm::pm4::a825::IbValidateStatus::Ok) {
        ++g_failures;
        std::printf("FAIL %s: ib_validate %s at %zu\n", name,
                    nm::pm4::a825::ib_validate_status_name(r.status), r.bad_word);
    }
}

A825LrzBufferPlan real_buffer() {
    A825LrzBufferPlan p;
    p.lrz_iova = 0x0000000123456000ull;
    p.pitch = 0x200u;
    p.array_pitch = 0x4000u;
    p.lrz_fc_iova = 0x0000000100000000ull; // >32-bit on purpose: pins the FC high limb
    p.depth_format = 1u;
    p.double_buffer_pitch = 0x8000u;
    p.slice_pitch = 0x100u;
    return p;
}

// ---------------------------------------------------------------- golden (per packet family)
void test_packet_golden() {
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LrzCntlPlan p;
        p.enable = true;
        p.lrz_write = true;
        p.z_write_enable = true;
        p.dir_write = true;
        p.fc_enable = true;
        p.disable_on_wrong_dir = true;
        p.dir = A825LrzDir::Ge;
        p.z_func = 2u;
        CHECK(nm::pm4::a825::emit_a825_lrz_cntl(w, p) == EmitStatus::Ok);
        CHECK(w.word_count() == nm::pm4::a825::kA825LrzCntlDwords);
        compare("lrz_cntl_enable_dir_ge", w.words(), "48821201 00001193 40810b01 00000003");
        expect_valid("lrz_cntl_enable_dir_ge", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LrzViewInfoPlan p;
        p.base_layer = 0u;
        p.layer_count = 1u;
        p.base_mip_level = 0u;
        CHECK(nm::pm4::a825::emit_a825_lrz_view_info(w, p) == EmitStatus::Ok);
        CHECK(w.word_count() == nm::pm4::a825::kA825LrzViewInfoDwords);
        compare("lrz_view_info_valid", w.words(), "48810a01 00010000");
        expect_valid("lrz_view_info_valid", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_view_info_invalid(w) == EmitStatus::Ok);
        compare("lrz_view_info_invalid", w.words(), "48810a01 f7ff07ff");
        expect_valid("lrz_view_info_invalid", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_buffer(w, real_buffer()) == EmitStatus::Ok);
        CHECK(w.word_count() == nm::pm4::a825::kA825LrzBufferDwords);
        compare("lrz_buffer_desc_real", w.words(),
                "70dc0010 00008104 23456000 00008105 "
                "00000001 00008108 00010008 00008106 "
                "00000000 00008107 00000001 0000810f "
                "00000001 00008101 00008000 00008110 "
                "00000100");
        expect_valid("lrz_buffer_desc_real", w.words());
        // The packet is one CP_CONTEXT_REG_BUNCH carrying eight (reg,value) pairs.
        CHECK(w.words()[0] == 0x70dc0010u);
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_buffer(w, A825LrzBufferPlan{}) == EmitStatus::Ok);
        compare("lrz_buffer_desc_null", w.words(),
                "70dc0010 00008104 00000000 00008105 "
                "00000000 00008108 00000000 00008106 "
                "00000000 00008107 00000000 0000810f "
                "00000000 00008101 00000000 00008110 "
                "00000000");
        expect_valid("lrz_buffer_desc_null", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_event(w, A825LrzEvent::Flip) == EmitStatus::Ok);
        compare("lrz_event_flip", w.words(), "70460001 00000024");
        expect_valid("lrz_event_flip", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_clear_then_flush(w) == EmitStatus::Ok);
        CHECK(w.word_count() == nm::pm4::a825::kA825LrzClearFlushDwords);
        compare("lrz_clear_then_flush", w.words(), "70460001 00000025 70460001 00000026");
        expect_valid("lrz_clear_then_flush", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_disable_lrz_via_depth_view(w) == EmitStatus::Ok);
        CHECK(w.word_count() == nm::pm4::a825::kA825LrzDisableViaViewDwords);
        compare("disable_lrz_via_depth_view", w.words(),
                "48810a01 f7ff07ff 48821201 00000001 "
                "40810b01 00000001 70460001 00000025 "
                "70460001 00000026");
        expect_valid("disable_lrz_via_depth_view", w.words());
    }
}

// ------------------------------------------------------- tu_lrz_tiling_begin composite block
void test_tiling_begin_golden() {
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    A825LrzViewInfoPlan view;
    view.base_layer = 0u;
    view.layer_count = 1u;
    view.base_mip_level = 0u;
    A825LrzCntlPlan cntl;
    cntl.enable = true;
    cntl.fc_enable = true;
    cntl.disable_on_wrong_dir = true;
    CHECK(nm::pm4::a825::emit_a825_lrz_tiling_begin(w, view, cntl, real_buffer(), 0.5f) ==
          EmitStatus::Ok);
    CHECK(w.word_count() == nm::pm4::a825::kA825LrzTilingBeginDwords);
    compare("lrz_tiling_begin_fastclear", w.words(),
            "70dc0010 00008104 23456000 00008105 "
            "00000001 00008108 00010008 00008106 "
            "00000000 00008107 00000001 0000810f "
            "00000001 00008101 00008000 00008110 "
            "00000100 48810a01 00010000 48821201 "
            "00000001 40810b01 00000003 40810d01 "
            "3f000000 70460001 00000025");
    expect_valid("lrz_tiling_begin_fastclear", w.words());

    // Switching fast-clear off moves exactly one bit in CNTL2 and leaves everything else put.
    A825LrzCntlPlan no_fc = cntl;
    no_fc.fc_enable = false;
    IbWriter w2(no_preamble());
    CHECK(w2.begin_segment() == EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_lrz_tiling_begin(w2, view, no_fc, real_buffer(), 0.5f) ==
          EmitStatus::Ok);
    CHECK(w2.word_count() == w.word_count());
    ++g_checks;
    if (w2.words()[22] != 0x00000001u) {
        ++g_failures;
        std::printf("FAIL lrz_cntl2_without_fc: %08x\n", w2.words()[22]);
    }
}

// --------------------------------------------------------------------- negative + capacity
void test_negative_and_capacity() {
    // View fields are 11/11/4 bits; one past the top must be refused, not wrapped by the pack macro.
    const uint32_t bad_layers[3] = {0x800u, 0x800u, 0x0u};
    const uint32_t bad_counts[3] = {0x0u, 0x800u, 0x0u};
    const uint32_t bad_mips[3] = {0x0u, 0x0u, 0x10u};
    for (int i = 0; i < 3; ++i) {
        A825LrzViewInfoPlan p;
        p.base_layer = bad_layers[i];
        p.layer_count = bad_counts[i];
        p.base_mip_level = bad_mips[i];
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_view_info(w, p) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }
    A825LrzViewInfoPlan max_view;
    max_view.base_layer = 0x7FFu;
    max_view.layer_count = 0x7FFu;
    max_view.base_mip_level = 0xFu;
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_view_info(w, max_view) == EmitStatus::Ok);
    }

    // dir is 2 bits, z_func 3 bits, depth_format 3 bits.
    {
        A825LrzCntlPlan p;
        p.dir = static_cast<A825LrzDir>(4u);
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_cntl(w, p) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
        p.dir = A825LrzDir::Unknown;
        p.z_func = 8u;
        CHECK(nm::pm4::a825::emit_a825_lrz_cntl(w, p) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }
    {
        A825LrzBufferPlan p = real_buffer();
        p.depth_format = 8u;
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_buffer(w, p) == EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }

    // Every entry point refuses a closed segment and writes nothing.
    {
        IbWriter w(no_preamble());
        A825LrzCntlPlan cntl;
        A825LrzViewInfoPlan view;
        A825LrzBufferPlan buf;
        CHECK(nm::pm4::a825::emit_a825_lrz_cntl(w, cntl) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_view_info(w, view) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_view_info_invalid(w) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_buffer(w, buf) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_event(w, A825LrzEvent::Clear) ==
              EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_depth_clear(w, 1.0f) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_clear_then_flush(w) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_disable_lrz_via_depth_view(w) == EmitStatus::NoOpenSegment);
        CHECK(nm::pm4::a825::emit_a825_lrz_tiling_begin(w, view, cntl, buf, 1.0f) ==
              EmitStatus::NoOpenSegment);
        CHECK(w.word_count() == 0u);
    }

    // An invalid event enum is refused rather than emitted as a garbage LRZ event.
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_event(w, static_cast<A825LrzEvent>(9)) ==
              EmitStatus::InvalidArgument);
        CHECK(w.word_count() == 0u);
    }

    // Capacity: the 27 dword block cannot fit a 8 dword segment, and ensure_budget leaves the
    // writer empty; after starting a bigger segment it fits exactly.
    {
        IbLimits small;
        small.emit_preamble = false;
        small.max_dwords_per_ib = 8u;
        IbWriter w(small);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LrzViewInfoPlan view;
        A825LrzCntlPlan cntl;
        CHECK(nm::pm4::a825::emit_a825_lrz_tiling_begin(w, view, cntl, real_buffer(), 0.5f) ==
              EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == 0u);
        CHECK(w.ensure_budget(27u) == EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == 0u);

        IbLimits big;
        big.emit_preamble = false;
        big.max_dwords_per_ib = 32u;
        IbWriter w2(big);
        CHECK(w2.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_lrz_tiling_begin(w2, view, cntl, real_buffer(), 0.5f) ==
              EmitStatus::Ok);
        CHECK(w2.word_count() == 27u);
        expect_valid("lrz_tiling_begin_capacity", w2.words());
    }
}

} // namespace

int main() {
    test_packet_golden();
    test_tiling_begin_golden();
    test_negative_and_capacity();
    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_lrz_test: %d checks\n", g_checks);
    return 0;
}
