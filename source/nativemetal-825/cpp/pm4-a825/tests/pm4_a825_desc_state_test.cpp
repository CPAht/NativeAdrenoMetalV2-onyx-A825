// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.12 golden + negative + capacity tests for the A825 descriptor -> PM4 state path.
// Golden values come from evidence/T2-desc-state/desc-state-golden.txt (desc_state_oracle.cpp, which
// encodes the same cases with Mesa's own A8XX register/PM4 headers).
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "pm4_a825/desc_state_a825.hpp"
#include "pm4_a825/ib_validate_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"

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

using nm::pm4::a825::A825BindlessBasePlan;
using nm::pm4::a825::A825BindlessSpace;
using nm::pm4::a825::A825LoadStateBindlessPlan;
using nm::pm4::a825::A825LoadStateOp;
using nm::pm4::a825::A825ShaderStage;
using nm::pm4::a825::A825StageConfigPlan;
using nm::pm4::a825::A825StateBlock;
using nm::pm4::a825::A825StateType;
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

A825BindlessBasePlan base_plan(A825BindlessSpace space, uint32_t set, uint64_t iova) {
    A825BindlessBasePlan p;
    p.space = space;
    p.set_index = set;
    p.table_iova = iova;
    return p;
}

// ---------------------------------------------------------------- golden
void test_bindless_base_golden() {
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        uint32_t dwords = 0u;
        CHECK(nm::pm4::a825::emit_a825_bindless_base(
                  w, base_plan(A825BindlessSpace::Gfx, 0u, 0x00000a000040ull), &dwords) == EmitStatus::Ok);
        CHECK(dwords == nm::pm4::a825::A825_BINDLESS_BASE_DWORDS);
        compare("bindless_base_gfx_set0", w.words(), "40ab0a02 0a000043 00000000");
        expect_valid("bindless_base_gfx_set0", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 7u,
                                                                 0x0000000123456780ull)) ==
              EmitStatus::Ok);
        compare("bindless_base_gfx_set7_high", w.words(), "40ab1802 23456783 00000001");
        expect_valid("bindless_base_gfx_set7_high", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_bindless_base(
                  w, base_plan(A825BindlessSpace::Cs, 3u, 0x000000ffffc0ull)) == EmitStatus::Ok);
        compare("bindless_base_cs_set3", w.words(), "48a9ee02 00ffffc3 00000000");
        expect_valid("bindless_base_cs_set3", w.words());
    }
}

void test_invalidate_and_update_cntl_golden() {
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_bindless_invalidate(w, A825BindlessSpace::Gfx) == EmitStatus::Ok);
        compare("bindless_invalidate_gfx", w.words(), "48ab0801 00000001");
        expect_valid("bindless_invalidate_gfx", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_bindless_invalidate(w, A825BindlessSpace::Cs) == EmitStatus::Ok);
        compare("bindless_invalidate_cs", w.words(), "48a9c001 00000001");
        expect_valid("bindless_invalidate_cs", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, 0u) == EmitStatus::Ok);
        compare("sp_update_cntl_a8xx_empty", w.words(), "48ab1f01 00000000");
        expect_valid("sp_update_cntl_a8xx_empty", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, nm::pm4::a825::A825_SP_STATE_ALL) ==
              EmitStatus::Ok);
        compare("sp_update_cntl_a8xx_all_states", w.words(), "48ab1f01 0000003f");
        expect_valid("sp_update_cntl_a8xx_all_states", w.words());
    }
}

void test_stage_config_golden() {
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    {
        A825StageConfigPlan p;
        p.stage = A825ShaderStage::VS;
        p.bindless_tex = true;
        p.bindless_samp = true;
        p.bindless_ubo = true;
        p.num_samp = 4u;
        p.num_uav = 2u;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::Ok);
    }
    {
        A825StageConfigPlan p;
        p.stage = A825ShaderStage::PS;
        p.bindless_tex = true;
        p.num_samp = 1u;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::Ok);
    }
    {
        A825StageConfigPlan p;
        p.stage = A825ShaderStage::CS;
        p.bindless_tex = true;
        p.bindless_samp = true;
        p.bindless_uav = true;
        p.bindless_ubo = true;
        p.num_samp = 0u;
        p.num_uav = 8u;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::Ok);
    }
    compare("stage_config_vs_ps_cs", w.words(), "48a82301 0088090b 48ab0401 00020301 48a9bb01 0200010f");
    expect_valid("stage_config_vs_ps_cs", w.words());
}

void test_load_state_golden() {
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LoadStateBindlessPlan p;
        p.op = A825LoadStateOp::State6;
        p.type = A825StateType::Shader;
        p.block = A825StateBlock::Uav;
        p.base_set = 2u;
        p.offset_dwords = 16u;
        p.count = 24u;
        uint32_t dwords = 0u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p, &dwords) == EmitStatus::Ok);
        CHECK(dwords == nm::pm4::a825::A825_LOAD_STATE_DWORDS);
        compare("load_state_uav_graphics", w.words(), "70b68003 06390000 20000010 00000000");
        expect_valid("load_state_uav_graphics", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LoadStateBindlessPlan p;
        p.op = A825LoadStateOp::State6Frag;
        p.type = A825StateType::Uav;
        p.block = A825StateBlock::CsShader;
        p.base_set = 3u;
        p.offset_dwords = 0u;
        p.count = 8u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::Ok);
        compare("load_state_uav_compute", w.words(), "70348003 0235c000 30000000 00000000");
        expect_valid("load_state_uav_compute", w.words());
    }
    {
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LoadStateBindlessPlan p;
        p.op = A825LoadStateOp::State6Geom;
        p.type = A825StateType::Constants;
        p.block = A825StateBlock::VsShader;
        p.base_set = 1u;
        p.offset_dwords = 4u;
        p.count = 5000u; // clamps to NUM_UNIT 1023
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::Ok);
        compare("load_state_num_unit_clamp", w.words(), "70328003 ffe14000 10000004 00000000");
        expect_valid("load_state_num_unit_clamp", w.words());
    }
}

// ---------------------------------------------------------------- shape queries
void test_shape_queries() {
    CHECK(nm::pm4::a825::a825_bindless_base_reg(A825BindlessSpace::Gfx, 0u) == 0xab0au);
    CHECK(nm::pm4::a825::a825_bindless_base_reg(A825BindlessSpace::Gfx, 7u) == 0xab18u);
    CHECK(nm::pm4::a825::a825_bindless_base_reg(A825BindlessSpace::Cs, 0u) == 0xa9e8u);
    CHECK(nm::pm4::a825::a825_bindless_base_reg(A825BindlessSpace::Cs, 7u) == 0xa9f6u);
    // Both base registers must stay 64-bit aligned for every set (writer.reg64 refuses odd regs).
    for (uint32_t s = 0; s < nm::pm4::a825::kA825BindlessMaxSets; ++s) {
        CHECK((nm::pm4::a825::a825_bindless_base_reg(A825BindlessSpace::Gfx, s) % 2u) == 0u);
        CHECK((nm::pm4::a825::a825_bindless_base_reg(A825BindlessSpace::Cs, s) % 2u) == 0u);
    }
    CHECK(nm::pm4::a825::a825_sp_update_cntl_reg() == 0xab1fu);

    // The descriptor carries DESC_SIZE(64B) in bits 1:0 and iova >> 2 above it.
    CHECK(nm::pm4::a825::a825_bindless_base_value(0x00000a000040ull) == 0x00000a000043ull);
    CHECK(nm::pm4::a825::a825_bindless_base_value(0x0000000123456780ull) == 0x0000000123456783ull);
    // Low bits of the iova are replaced by the size field, never preserved.
    CHECK((nm::pm4::a825::a825_bindless_base_value(0x1000ull) & 0x3u) ==
          nm::pm4::a825::kA825BindlessDescSize64B);

    CHECK(nm::pm4::a825::a825_sp_update_cntl_value(0xffffffffu) == 0x3fu);
    CHECK(nm::pm4::a825::a825_sp_update_cntl_value(0x0fu) == 0x0fu);
    CHECK(nm::pm4::a825::a825_sp_update_cntl_value(0x40u) == 0u); // bit 6 does not exist on A8XX

    CHECK(nm::pm4::a825::a825_stage_config_reg(A825ShaderStage::VS) == 0xa823u);
    CHECK(nm::pm4::a825::a825_stage_config_reg(A825ShaderStage::HS) == 0xa83bu);
    CHECK(nm::pm4::a825::a825_stage_config_reg(A825ShaderStage::DS) == 0xa863u);
    CHECK(nm::pm4::a825::a825_stage_config_reg(A825ShaderStage::GS) == 0xa894u);
    CHECK(nm::pm4::a825::a825_stage_config_reg(A825ShaderStage::PS) == 0xab04u);
    CHECK(nm::pm4::a825::a825_stage_config_reg(A825ShaderStage::CS) == 0xa9bbu);

    // NTEX and NSAMP both take num_samp: the Mesa transcription, asserted so it cannot silently
    // "get fixed" by a later refactor.
    A825StageConfigPlan p;
    p.stage = A825ShaderStage::VS;
    p.enabled = false;
    p.num_samp = 3u;
    p.num_uav = 1u;
    const uint32_t v = nm::pm4::a825::a825_stage_config_value(p);
    CHECK(((v >> 9) & 0x7fu) == 3u);
    CHECK(((v >> 17) & 0xfu) == 3u);
    CHECK(((v >> 22) & 0x7fu) == 1u);
    CHECK((v & 0x100u) == 0u); // disabled
    CHECK((v & 0xfu) == 0u);   // no bindless bits

    CHECK(nm::pm4::a825::a825_load_state_num_unit(0u) == 0u);
    CHECK(nm::pm4::a825::a825_load_state_num_unit(1023u) == 1023u);
    CHECK(nm::pm4::a825::a825_load_state_num_unit(1024u) == 1023u);
    CHECK(nm::pm4::a825::a825_load_state_num_unit(5000u) == 1023u);

    A825LoadStateBindlessPlan lp;
    lp.base_set = 5u;
    lp.offset_dwords = 12u;
    CHECK(nm::pm4::a825::a825_load_state_src(lp) == (12ull | (5ull << 28)));
    lp.base_set = 0u;
    lp.offset_dwords = 0x0ffffffcu;
    CHECK(nm::pm4::a825::a825_load_state_src(lp) == 0x0ffffffcull);
}

// ---------------------------------------------------------------- negatives
void test_negatives() {
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    const auto words_before = w.word_count();

    // set index is bounded by the register array length
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 8u, 0x1000ull)) ==
          EmitStatus::InvalidArgument);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Cs, 0xffffffffu, 0x1000ull)) ==
          EmitStatus::InvalidArgument);
    // a null table is a caller bug, not "disable"
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 0u, 0u)) ==
          EmitStatus::InvalidArgument);
    // 64-byte alignment: 0x80 is fine, 0x40+8 is not
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 0u, 0x80ull)) ==
          EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 0u, 0x48ull)) ==
          EmitStatus::InvalidArgument);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 0u, 0x3full)) ==
          EmitStatus::InvalidArgument);

    // A8XX SP_UPDATE_CNTL has no bindless fields: an A7XX-style mask is refused, not truncated
    CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, 1u << 9) == EmitStatus::InvalidArgument);
    CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, 0xffu) == EmitStatus::InvalidArgument);
    CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, 0x40u) == EmitStatus::InvalidArgument);
    CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, 0x3fu) == EmitStatus::Ok);

    // field widths: NTEX 7 bits, NSAMP 5, NUAV 7
    {
        A825StageConfigPlan p;
        p.stage = A825ShaderStage::VS;
        p.num_samp = 0x80u;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::InvalidArgument);
        p.num_samp = 0x7fu;
        p.num_uav = 0x80u;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::InvalidArgument);
        p.num_uav = 0x7fu;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::Ok);
    }

    // load-state: set bound, non-zero count, 4-dword aligned descriptor offset
    {
        A825LoadStateBindlessPlan p;
        p.base_set = 8u;
        p.count = 1u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::InvalidArgument);
        p.base_set = 0u;
        p.count = 0u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::InvalidArgument);
        p.count = 1u;
        p.offset_dwords = 3u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::InvalidArgument);
        p.offset_dwords = 4u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::Ok);
    }
    (void)words_before;
}

// ---------------------------------------------------------------- no open segment
void test_no_open_segment() {
    IbWriter w(no_preamble());
    A825BindlessBasePlan bp = base_plan(A825BindlessSpace::Gfx, 0u, 0x1000ull);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, bp) == EmitStatus::NoOpenSegment);
    CHECK(nm::pm4::a825::emit_a825_bindless_invalidate(w, A825BindlessSpace::Gfx) ==
          EmitStatus::NoOpenSegment);
    CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, 1u) == EmitStatus::NoOpenSegment);
    A825StageConfigPlan sp;
    CHECK(nm::pm4::a825::emit_a825_stage_config(w, sp) == EmitStatus::NoOpenSegment);
    A825LoadStateBindlessPlan lp;
    lp.count = 1u;
    CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, lp) == EmitStatus::NoOpenSegment);
    CHECK(w.words().empty());
}

// ---------------------------------------------------------------- capacity
void test_capacity() {
    // Space left for exactly one 2-dword base packet plus the 1-dword header, then a second base
    // packet must be refused rather than split.
    IbLimits limits;
    limits.emit_preamble = false;
    limits.max_dwords_per_ib = 8u; // writer minimum
    IbWriter w(limits);
    CHECK(w.begin_segment() == EmitStatus::Ok);
    // Unsplittable: without it ensure_budget would just open another segment.
    CHECK(w.begin_pass(1u, true) == EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 0u, 0x1000ull)) ==
          EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 1u, 0x2000ull)) ==
          EmitStatus::Ok);
    CHECK(w.word_count() == 6u);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 2u, 0x3000ull)) ==
          EmitStatus::OutOfCapacity);
    CHECK(w.word_count() == 6u); // refused write left the IB untouched
}

// ---------------------------------------------------------------- multi-packet sequence
void test_realistic_setup_sequence() {
    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    uint32_t total = 0u;
    // What a bindless draw does once per cmdbuf: bases, invalidate, update, configs, load state.
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Gfx, 0u, 0x100000ull)) ==
          EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_bindless_base(w, base_plan(A825BindlessSpace::Cs, 0u, 0x200000ull)) ==
          EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_bindless_invalidate(w, A825BindlessSpace::Gfx) == EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_bindless_invalidate(w, A825BindlessSpace::Cs) == EmitStatus::Ok);
    CHECK(nm::pm4::a825::emit_a825_sp_update_cntl(w, nm::pm4::a825::A825_SP_STATE_VS |
                                                       nm::pm4::a825::A825_SP_STATE_FS |
                                                       nm::pm4::a825::A825_SP_STATE_CS) == EmitStatus::Ok);
    {
        A825StageConfigPlan p;
        p.stage = A825ShaderStage::VS;
        p.bindless_tex = true;
        p.num_samp = 2u;
        CHECK(nm::pm4::a825::emit_a825_stage_config(w, p) == EmitStatus::Ok);
    }
    {
        A825LoadStateBindlessPlan p;
        p.base_set = 0u;
        p.offset_dwords = 8u;
        p.count = 4u;
        CHECK(nm::pm4::a825::emit_a825_load_state_bindless(w, p) == EmitStatus::Ok);
    }
    total = nm::pm4::a825::A825_BINDLESS_BASE_DWORDS * 2u +
            nm::pm4::a825::A825_BINDLESS_INVALIDATE_DWORDS * 2u +
            nm::pm4::a825::A825_SP_UPDATE_CNTL_DWORDS + nm::pm4::a825::A825_STAGE_CONFIG_DWORDS +
            nm::pm4::a825::A825_LOAD_STATE_DWORDS;
    CHECK(w.word_count() == total);
    expect_valid("realistic_setup_sequence", w.words());

    // SP_UPDATE_CNTL must carry exactly the three requested stage bits, nothing more.
    const std::vector<uint32_t> words = w.words();
    CHECK(words[10] == 0x48ab1f01u);
    CHECK(words[11] == 0x31u); // VS(1) | FS(16) | CS(32)
}

} // namespace

int main() {
    test_bindless_base_golden();
    test_invalidate_and_update_cntl_golden();
    test_stage_config_golden();
    test_load_state_golden();
    test_shape_queries();
    test_negatives();
    test_no_open_segment();
    test_capacity();
    test_realistic_setup_sequence();
    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_desc_state_test: %d checks\n", g_checks);
    return 0;
}
