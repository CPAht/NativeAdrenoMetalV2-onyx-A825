// SPDX-License-Identifier: BSD-2-Clause-Patent
// S5: pm4-a825 IB writer + sysmem A2D clear emitter tests (ASan/UBSan clean).
#include "pm4_a825/emitter_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace nm::pm4::a825;

namespace {

struct Decoded {
    bool is7;
    uint32_t reg_or_op;
    uint32_t count;
    size_t body; // index of first body dword in words()
};

std::vector<Decoded> decode_all(const std::vector<uint32_t> &w) {
    std::vector<Decoded> out;
    size_t i = 0;
    while (i < w.size()) {
        const uint32_t h = w[i];
        if ((h & 0xF0000000u) == 0x40000000u) {
            assert(pkt_is_type4(h));
            out.push_back({false, type4_pkt_offset(h), type4_pkt_size(h), i + 1});
            i += 1u + type4_pkt_size(h);
        } else if ((h & 0xF0000000u) == 0x70000000u) {
            assert(pkt_is_type7(h));
            out.push_back({true, cp_type7_opcode(h), type7_pkt_size(h), i + 1});
            i += 1u + type7_pkt_size(h);
        } else {
            assert(!"unknown PM4 packet type");
        }
    }
    assert(i == w.size());
    return out;
}

bool has_reg(const std::vector<Decoded> &pkts, const std::vector<uint32_t> &w, uint32_t reg) {
    for (const auto &p : pkts) {
        if (!p.is7 && p.reg_or_op == reg) return true;
        (void)w;
    }
    return false;
}

const Decoded &find_reg(const std::vector<Decoded> &pkts, uint32_t reg) {
    for (const auto &p : pkts) {
        if (!p.is7 && p.reg_or_op == reg) return p;
    }
    assert(!"expected register packet missing");
    return pkts[0];
}

const Decoded &find_type7(const std::vector<Decoded> &pkts, uint32_t opcode, uint32_t occurrence = 0) {
    uint32_t seen = 0;
    for (const auto &p : pkts) {
        if (p.is7 && p.reg_or_op == opcode) {
            if (seen == occurrence) return p;
            ++seen;
        }
    }
    assert(!"expected type7 packet missing");
    return pkts[0];
}

SysmemClearDesc base_desc() {
    SysmemClearDesc d{};
    d.va = 0x1fe820000ULL; // 64-byte aligned (as in the diag45b log)
    d.width = 1280;
    d.height = 2772;
    d.stride_bytes = 5120;
    d.format = A825ClearFormat::Rgba8Unorm;
    d.r = 1.0f;
    d.g = 0.5f;
    d.b = 0.0f;
    d.a = 1.0f;
    d.srgb = false;
    return d;
}

void test_register_truth() {
    // A8XX bank (0x8500+) via the VARIANT templates.
    assert(GRAS_A2D_BLT_CNTL(A8XX, .rotate = ROTATE_0).reg == 0x8500u);
    assert(GRAS_A2D_SRC_XMIN(A8XX, .gras_a2d_src_xmin = 0).reg == 0x8501u);
    assert(GRAS_A2D_SRC_XMAX(A8XX, .gras_a2d_src_xmax = 0).reg == 0x8502u);
    assert(GRAS_A2D_SRC_YMIN(A8XX, .gras_a2d_src_ymin = 0).reg == 0x8503u);
    assert(GRAS_A2D_SRC_YMAX(A8XX, .gras_a2d_src_ymax = 0).reg == 0x8504u);
    assert(GRAS_A2D_DEST_TL(A8XX, .x = 0, .y = 0).reg == 0x8505u);
    assert(GRAS_A2D_DEST_BR(A8XX, .x = 0, .y = 0).reg == 0x8506u);
    assert(GRAS_A2D_SCISSOR_TL(A8XX, .x = 0, .y = 0).reg == 0x8507u);
    assert(GRAS_A2D_SCISSOR_BR(A8XX, .x = 0, .y = 0).reg == 0x8508u);
    // A8XX TPL1 variant (no start_offset_texels) and A7XX+ SP output info.
    assert(TPL1_A2D_BLT_CNTL(A8XX, .type = A6XX_TEX_2D).reg == 0xb2d2u);
    assert(SP_A2D_OUTPUT_INFO(A7XX, .mask = 0).reg == 0xa9bfu);
    // Shared RB_A2D bank.
    assert(A6XX_RB_A2D_PIXEL_CNTL(.pixel_op = PIXEL_OP_DISABLED).reg == 0x8c01u);
    assert(A6XX_RB_A2D_BLT_CNTL(.rotate = ROTATE_0).reg == 0x8c00u);
    assert(A6XX_RB_A2D_DEST_BUFFER_INFO(.color_format = FMT6_8_8_8_8_UNORM).reg == 0x8c17u);
    assert(REG_A6XX_RB_A2D_DEST_BUFFER_BASE == 0x8c18u);
    assert(A6XX_RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch = 5120).reg == 0x8c1au);
    assert(A6XX_RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch = 5120).value == (5120u >> 6));
    assert(REG_A6XX_RB_A2D_DEST_FLAG_BUFFER_BASE == 0x8c20u);
    assert(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0 == 0x8c2cu);
    // The A6XX/A7XX GRAS bank is a different register address than the A8XX bank.
    assert(GRAS_A2D_BLT_CNTL(A7XX, .rotate = ROTATE_0).reg == 0x8400u);
}

void test_chip_gate_and_status_names() {
    IbWriter w;
    assert(w.chip_id() == NM_A825_CHIP_ID);
    assert(w.set_chip(NM_A825_CHIP_ID) == EmitStatus::Ok);
    assert(w.set_chip(0x43050a01u) == EmitStatus::WrongChip); // A740
    assert(w.set_chip(0x43051401u) == EmitStatus::WrongChip); // A750
    assert(w.set_chip(0x44050001u) == EmitStatus::WrongChip); // A830-style leak
    assert(w.chip_id() == NM_A825_CHIP_ID);
    std::printf("  ok: chip gate rejects 0x43050a01/0x43051401/0x44050001, keeps 0x44030000\n");
}

void test_validate() {
    SysmemClearDesc d = base_desc();
    assert(validate_sysmem_clear(d) == EmitStatus::Ok);
    // width/height bounds
    d = base_desc();
    d.width = 0;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.height = 0;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.width = NM_A825_TILE_MAX_W + 1u;
    d.stride_bytes = (d.width * 4u + 63u) & ~63u;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.height = NM_A825_TILE_MAX_H + 1u;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    // VA alignment / zero
    d = base_desc();
    d.va = 0;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.va = 0x1fe820020ULL;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    // pitch alignment / minimum / 16-bit field overflow
    d = base_desc();
    d.stride_bytes = 5124;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.stride_bytes = 2560; // < width * 4 = 5120
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.stride_bytes = 0;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    d = base_desc();
    d.width = 4;
    d.height = 4;
    d.stride_bytes = (0x10000ULL << 6); // pitch>>6 == 0x10000, > 16-bit field
    // truncate would make it 4MiB exactly
    d.stride_bytes = 0x10000u << 6;
    assert(validate_sysmem_clear(d) == EmitStatus::InvalidArgument);
    // 64-byte (16 pixel) wide minimum path is plenty: 64B pitch is fine for width 16.
    d = base_desc();
    d.width = 16;
    d.height = 1;
    d.stride_bytes = 64;
    assert(validate_sysmem_clear(d) == EmitStatus::Ok);
    std::printf("  ok: validate_sysmem_clear rejects zero/misaligned/oversize/undersize pitch\n");
}

void test_color_packing() {
    SysmemClearDesc d = base_desc();
    uint32_t dw[4];
    pack_clear_color_rgba8(d, dw);
    assert(dw[0] == 255u && dw[1] == 128u && dw[2] == 0u && dw[3] == 255u);

    d = base_desc();
    d.r = d.g = d.b = 0.5f;
    d.a = 1.0f;
    d.srgb = true;
    pack_clear_color_rgba8(d, dw);
    // linear 0.5 -> sRGB 0.73536 -> 188
    assert(dw[0] == 188u && dw[1] == 188u && dw[2] == 188u && dw[3] == 255u);

    d = base_desc();
    d.r = std::numeric_limits<float>::quiet_NaN();
    d.g = 2.0f;
    d.b = -1.0f;
    d.a = 0.5f;
    pack_clear_color_rgba8(d, dw);
    assert(dw[0] == 0u && dw[1] == 255u && dw[2] == 0u && dw[3] == 128u);
    std::printf("  ok: RGBA8 R2D_UNORM8 colour packing (linear, sRGB, NaN/clamp)\n");
}

void test_emit_clear_sequence() {
    IbWriter w;
    assert(w.begin_segment(kSegFlagContainsClear) == EmitStatus::Ok);
    const size_t pre = w.word_count();
    assert(pre == 2u); // CP_SET_MARKER(RM6_DIRECT_RENDER) preamble
    const SysmemClearDesc d = base_desc();
    assert(emit_sysmem_a2d_clear(w, d) == EmitStatus::Ok);
    assert(w.word_count() == pre + kA825A2DClearDwords);
    assert(w.current_segment_dwords() == pre + kA825A2DClearDwords);
    assert(w.end_segment() == EmitStatus::Ok);

    const auto &words = w.words();
    const auto pkts = decode_all(words);
    // preamble: type7 CP_SET_MARKER(RM6_DIRECT_RENDER)
    assert(pkts[0].is7 && pkts[0].reg_or_op == static_cast<uint32_t>(CP_SET_MARKER) && pkts[0].count == 1u);
    assert(words[pkts[0].body] == A6XX_CP_SET_MARKER_0_MODE(RM6_DIRECT_RENDER));
    // clear sequence begins with CP_SET_MARKER(RM6_BLIT2DSCALE)
    assert(pkts[1].is7 && pkts[1].reg_or_op == static_cast<uint32_t>(CP_SET_MARKER));
    assert(words[pkts[1].body] == A6XX_CP_SET_MARKER_0_MODE(RM6_BLIT2DSCALE));
    // expected packet count: preamble + 12 register packets + CP_BLIT = 14
    assert(pkts.size() == 14u);

    // Every A2D register appears in its A8XX/Gen8 bank, never the A7XX 0x8400 bank.
    assert(has_reg(pkts, words, 0x8c01u)); // RB_A2D_PIXEL_CNTL
    assert(has_reg(pkts, words, 0x8c00u)); // RB_A2D_BLT_CNTL
    assert(has_reg(pkts, words, 0x8500u)); // GRAS_A2D_BLT_CNTL (A8XX)
    assert(has_reg(pkts, words, 0xb2d2u)); // TPL1_A2D_BLT_CNTL (A8XX)
    assert(has_reg(pkts, words, 0xa9bfu)); // SP_A2D_OUTPUT_INFO (A7XX+)
    assert(has_reg(pkts, words, 0x8c2cu)); // RB_A2D_CLEAR_COLOR_DW0
    assert(has_reg(pkts, words, 0x8c17u)); // RB_A2D_DEST_BUFFER_INFO
    assert(has_reg(pkts, words, 0x8c20u)); // RB_A2D_DEST_FLAG_BUFFER_BASE
    assert(has_reg(pkts, words, 0x8505u)); // GRAS_A2D_DEST_TL (A8XX)
    assert(has_reg(pkts, words, 0x8501u)); // GRAS_A2D_SRC_XMIN (A8XX)
    assert(has_reg(pkts, words, 0x8507u)); // GRAS_A2D_SCISSOR_TL (A8XX)
    for (uint32_t forbidden = 0x8400u; forbidden <= 0x840bu; ++forbidden) {
        assert(!has_reg(pkts, words, forbidden));
    }

    // Field-level checks.
    const auto &r_pix = find_reg(pkts, 0x8c01u);
    assert(r_pix.count == 1u);
    assert(words[r_pix.body] == A6XX_RB_A2D_PIXEL_CNTL(.pixel_op = PIXEL_OP_DISABLED).value);

    const auto &r_clear = find_reg(pkts, 0x8c2cu);
    assert(r_clear.count == 4u);
    assert(words[r_clear.body + 0] == 255u && words[r_clear.body + 1] == 128u &&
           words[r_clear.body + 2] == 0u && words[r_clear.body + 3] == 255u);

    const auto &r_dst = find_reg(pkts, 0x8c17u);
    assert(r_dst.count == 4u);
    assert(words[r_dst.body + 1] == 0xfe820000u); // VA lo
    assert(words[r_dst.body + 2] == 0x1u);        // VA hi
    assert(words[r_dst.body + 3] == (5120u >> 6)); // pitch>>6

    const auto &r_flag = find_reg(pkts, 0x8c20u);
    assert(r_flag.count == 3u);
    assert(words[r_flag.body] == 0u && words[r_flag.body + 1] == 0u && words[r_flag.body + 2] == 0u);

    const auto &r_dest = find_reg(pkts, 0x8505u);
    assert(r_dest.count == 2u);
    assert((words[r_dest.body] & 0xFFFFu) == 0u && (words[r_dest.body] >> 16) == 0u);
    assert((words[r_dest.body + 1] & 0xFFFFu) == 1279u && (words[r_dest.body + 1] >> 16) == 2771u);

    const auto &r_src = find_reg(pkts, 0x8501u);
    assert(r_src.count == 4u);
    assert((words[r_src.body + 0] >> 8) == 0u);            // xmin
    assert((words[r_src.body + 1] >> 8) == 1279u);         // xmax
    assert((words[r_src.body + 2] >> 8) == 0u);            // ymin
    assert((words[r_src.body + 3] >> 8) == 2771u);         // ymax

    const auto &r_sc = find_reg(pkts, 0x8507u);
    assert(r_sc.count == 2u);
    assert((words[r_sc.body + 1] & 0xFFFFu) == 1279u && (words[r_sc.body + 1] >> 16) == 2771u);

    const auto &blit = find_type7(pkts, static_cast<uint32_t>(CP_BLIT));
    assert(blit.count == 1u);
    assert(words[blit.body] == static_cast<uint32_t>(CP_BLIT_0(.op = BLIT_OP_SCALE).value));

    // Segment metadata.
    assert(w.segment_count() == 1u);
    assert(w.segments()[0].word_offset == 0u && w.segments()[0].word_count == w.word_count());
    std::printf("  ok: A2D clear sequence emits 39 dwords, A8XX 0x85xx bank only, CP_BLIT op=SCALE\n");
}

void test_emit_errors() {
    IbWriter w;
    SysmemClearDesc d = base_desc();
    // No open segment.
    assert(emit_sysmem_a2d_clear(w, d) == EmitStatus::NoOpenSegment);
    // Bad descriptor never writes words.
    assert(w.begin_segment() == EmitStatus::Ok);
    const size_t pre = w.word_count();
    SysmemClearDesc bad = base_desc();
    bad.stride_bytes = 5124;
    assert(emit_sysmem_a2d_clear(w, bad) == EmitStatus::InvalidArgument);
    assert(w.word_count() == pre);
    std::printf("  ok: emit errors leave the IB untouched\n");
}

void test_budget_split_and_pass_rules() {
    // Room for exactly one clear per 48-dword IB; a second clear must open a new
    // segment cleanly (with a fresh RM6_DIRECT_RENDER preamble).
    IbLimits lim{};
    lim.max_dwords_per_ib = 48;
    lim.max_segments = 4;
    IbWriter w(lim);
    assert(w.begin_segment(kSegFlagContainsClear) == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w, base_desc()) == EmitStatus::Ok);
    assert(w.word_count() == 41u); // 2 preamble + 39
    assert(emit_sysmem_a2d_clear(w, base_desc()) == EmitStatus::Ok);
    assert(w.word_count() == 41u + 41u);
    assert(w.segment_count() == 2u);
    assert(w.segments()[1].word_offset == 41u && w.segments()[1].word_count == 41u);
    const auto &words = w.words();
    assert(words[43] == pm4_pkt7_hdr(static_cast<uint8_t>(CP_SET_MARKER), 1u));
    assert(words[42] == A6XX_CP_SET_MARKER_0_MODE(RM6_DIRECT_RENDER));
    assert(words[43] == pm4_pkt7_hdr(static_cast<uint8_t>(CP_SET_MARKER), 1u));
    assert(words[44] == A6XX_CP_SET_MARKER_0_MODE(RM6_BLIT2DSCALE));

    // max_segments=1: second clear cannot split -> TooManySegments, no partial emit.
    IbLimits one{};
    one.max_dwords_per_ib = 48;
    one.max_segments = 1;
    IbWriter w1(one);
    assert(w1.begin_segment() == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w1, base_desc()) == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w1, base_desc()) == EmitStatus::TooManySegments);
    assert(w1.word_count() == 41u);

    // Unsplit pass refuses the split.
    IbWriter w2(lim);
    assert(w2.begin_segment() == EmitStatus::Ok);
    assert(w2.begin_pass(7u, true) == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w2, base_desc()) == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w2, base_desc()) == EmitStatus::UnsplitPass);
    assert(w2.word_count() == 41u);
    assert(w2.end_pass(7u) == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w2, base_desc()) == EmitStatus::Ok);
    assert(w2.segment_count() == 2u);
    std::printf("  ok: budget split re-emits preamble; max_segments / unsplittable pass refuse cleanly\n");
}

void test_rd_export() {
    IbWriter w;
    assert(w.begin_segment(kSegFlagContainsClear) == EmitStatus::Ok);
    assert(emit_sysmem_a2d_clear(w, base_desc()) == EmitStatus::Ok);
    assert(w.end_segment() == EmitStatus::Ok);
    assert(w.write_rd(0x100000000ULL - 0xFFFULL, "/tmp/pm4_a825_emitter_test.rd") == EmitStatus::InvalidArgument);
    const std::string path = "/tmp/pm4_a825_emitter_test.rd";
    assert(w.write_rd(0x100000000ULL, path.c_str()) == EmitStatus::Ok);
    std::ifstream in(path, std::ios::binary);
    assert(in.good());
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    assert(bytes.size() > 16u);
    uint32_t type = 0, size = 0;
    std::memcpy(&type, bytes.data(), 4);
    std::memcpy(&size, bytes.data() + 4, 4);
    assert(type == 14u && size == 8u); // RD_CHIP_ID
    uint64_t chip = 0;
    std::memcpy(&chip, bytes.data() + 8, 8);
    assert(chip == NM_A825_CHIP_ID);
    const char *tag = "NativeMetal-pm4-a825";
    assert(std::search(bytes.begin(), bytes.end(), tag, tag + std::strlen(tag) + 1) != bytes.end());
    std::remove(path.c_str());
    std::printf("  ok: .rd export carries RD_CHIP_ID=0x44030000 and pm4-a825 tag\n");
}

void test_writer_basics() {
    IbWriter w;
    assert(w.begin_segment() == EmitStatus::Ok);
    assert(w.begin_segment() == EmitStatus::InvalidArgument); // already open
    assert(w.begin_pass(0u, false) == EmitStatus::InvalidArgument);
    assert(w.begin_pass(1u, false) == EmitStatus::Ok);
    assert(w.begin_pass(2u, false) == EmitStatus::InvalidArgument);
    assert(w.end_pass(2u) == EmitStatus::InvalidArgument);
    assert(w.end_pass(1u) == EmitStatus::Ok);
    assert(w.nop(3u) == EmitStatus::Ok);
    assert(w.nop(0u) == EmitStatus::InvalidArgument);
    assert(w.pkt7(CP_NOP, nullptr, 1u) == EmitStatus::InvalidArgument);
    const uint32_t v = 0x1234u;
    assert(w.pkt4(0u, &v, 1u) == EmitStatus::InvalidArgument);
    assert(w.pkt4(0x10000u, &v, 1u) == EmitStatus::InvalidArgument);
    assert(w.pkt4(0x8c00u, &v, 0u) == EmitStatus::InvalidArgument);
    assert(w.pkt4(0x8c00u, nullptr, 1u) == EmitStatus::InvalidArgument);
    // context_reg_bunch: only context bank 0x8000..0xBFFF with bit 10 clear.
    const std::pair<uint32_t, uint32_t> good[2] = {{0x8000u, 1u}, {0x8b00u, 2u}};
    assert(w.context_reg_bunch(good, 2u) == EmitStatus::Ok);
    const std::pair<uint32_t, uint32_t> bad1[1] = {{0x7fffu, 1u}};
    assert(w.context_reg_bunch(bad1, 1u) == EmitStatus::InvalidArgument);
    const std::pair<uint32_t, uint32_t> bad2[1] = {{0x8400u, 1u}}; // bit 10 set
    assert(w.context_reg_bunch(bad2, 1u) == EmitStatus::InvalidArgument);
    const std::pair<uint32_t, uint32_t> bad3[1] = {{0xc000u, 1u}};
    assert(w.context_reg_bunch(bad3, 1u) == EmitStatus::InvalidArgument);
    const fd_reg_pair base_pair{.reg = REG_A6XX_RB_A2D_DEST_BUFFER_BASE};
    assert(w.reg64(base_pair, 0x1fe820000ULL) == EmitStatus::Ok);
    assert(w.end_segment() == EmitStatus::Ok);
    assert(w.end_segment() == EmitStatus::NoOpenSegment);
    assert(decode_all(w.words()).size() == 4u); // preamble + nop + bunch + reg64
    std::printf("  ok: IbWriter primitives + context_reg_bunch bank guard\n");
}

} // namespace

int main() {
    std::printf("pm4-a825 S5 emitter test (Adreno 825 / onyx / 0x44030000)\n");
    test_register_truth();
    std::printf("  ok: A8XX GRAS 0x85xx / TPL1 0xb2d2 / SP 0xa9bf / RB 0x8cxx register truth\n");
    test_chip_gate_and_status_names();
    test_validate();
    test_color_packing();
    test_emit_clear_sequence();
    test_emit_errors();
    test_budget_split_and_pass_rules();
    test_rd_export();
    test_writer_basics();
    std::printf("PASS: pm4-a825 IB writer + sysmem A2D clear emitter (ASan/UBSan clean)\n");
    return 0;
}