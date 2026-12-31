// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.13 golden + negative + capacity tests for the A825 texture-side descriptor load path and the PS
// sampler prefetch. Golden comes from evidence/T2-tex-load/tex-load-golden.txt (tex_load_oracle.cpp,
// which walks tu6_emit_load_state with Mesa's own macros).
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "pm4_a825/ib_validate_a825.hpp"
#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/tex_load_a825.hpp"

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

using namespace nm::pm4::a825;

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
    std::vector<IbPacket> packets(words.size() + 1u);
    const IbValidateResult r = ib_validate(words.data(), words.size(), packets.data(), packets.size());
    ++g_checks;
    if (r.status != IbValidateStatus::Ok) {
        ++g_failures;
        std::printf("FAIL %s: ib_validate %s at %zu\n", name, ib_validate_status_name(r.status),
                    r.bad_word);
    }
}

// --- layout helpers ---------------------------------------------------------------------------
struct Layout {
    A825DescBinding bindings[8]{};
    A825DescSetLayout sets[2]{};
    A825PipelineLayoutInfo info{};

    void add_set(uint32_t set, uint32_t count) {
        sets[set].bindings = bindings;
        sets[set].binding_count = count;
    }
    void set_num_sets(uint32_t n) { info.num_sets = n; }
    void set_active_sets(uint32_t m) { info.active_desc_sets = m; }
    void set_active_stages(uint32_t m) { info.active_stages = m; }
    A825PipelineLayoutInfo info_ready() {
        info.sets = sets;
        return info;
    }
};

A825DescBinding mk(A825DescType type, uint32_t array_size, uint32_t offset_bytes, uint32_t size_bytes,
                   uint32_t stages, uint32_t dyn_off = 0) {
    A825DescBinding b;
    b.type = type;
    b.array_size = array_size;
    b.offset_bytes = offset_bytes;
    b.size_bytes = size_bytes;
    b.shader_stages = stages;
    b.dynamic_offset_offset = dyn_off;
    return b;
}

struct Emitted {
    A825LoadStatePlan plan{};
    A825PlanStatus status = A825PlanStatus::Ok;
    std::vector<uint32_t> words;
};

Emitted run_plan(const A825PipelineLayoutInfo &layout) {
    Emitted e;
    e.status = plan_a825_load_state(layout, &e.plan);
    if (e.status != A825PlanStatus::Ok) return e;
    IbWriter w(no_preamble());
    if (w.begin_segment() != EmitStatus::Ok) return e;
    const EmitStatus st = emit_a825_load_state_plan(w, e.plan);
    if (st != EmitStatus::Ok) {
        std::printf("FAIL emit_a825_load_state_plan -> %d\n", static_cast<int>(st));
        ++g_failures;
        ++g_checks;
        return e;
    }
    e.words = w.words();
    return e;
}

// --- golden: the nine layout cases -------------------------------------------------------------
void test_layout_golden() {
    {
        // 1. UAV with graphics + compute: two packets, ST6_SHADER/SB6_UAV then ST6_UAV/SB6_CS_SHADER.
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 4, 0, 64, kA825StageAllGraphics | kA825StageCompute);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageAllGraphics | kA825StageCompute);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 2u);
        compare("uav_graphics_and_compute", e.words,
                "70b68003 01390000 00000000 00000000 70348003 0135c000 00000000 00000000");
        expect_valid("uav_graphics_and_compute", e.words);
    }
    {
        // 2. 256-byte stride -> mul 4, array 3 -> count 12 (0x0c) in NUM_UNIT.
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageImage, 3, 0x40, 256, kA825StageVertex | kA825StageFragment);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex | kA825StageFragment);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.steps[0].count == 12u);
        compare("uav_mul4_array3", e.words, "70b68003 03390000 00000010 00000000");
        expect_valid("uav_mul4_array3", e.words);
    }
    {
        // 3. Sampled image: ST6_CONSTANTS, one packet per stage, TEX block per stage.
        Layout l;
        l.bindings[0] = mk(A825DescType::SampledImage, 5, 0x100, 64, kA825StageVertex | kA825StageFragment);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex | kA825StageFragment);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 2u);
        CHECK(e.plan.steps[0].op == A825LoadStateOp::State6Geom);
        CHECK(e.plan.steps[1].op == A825LoadStateOp::State6Frag);
        CHECK(e.plan.steps[0].type == A825StateType::Constants);
        CHECK(e.plan.steps[0].block == A825StateBlock::VsTex);
        CHECK(e.plan.steps[1].block == A825StateBlock::FsTex);
        compare("sampled_image_per_stage", e.words,
                "70328003 01414000 00000040 00000000 70348003 01514000 00000040 00000000");
        expect_valid("sampled_image_per_stage", e.words);
    }
    {
        // 4. Sampler: same TEX block but ST6_SHADER (state type differs from case 3).
        Layout l;
        l.bindings[0] = mk(A825DescType::Sampler, 2, 0x80, 64, kA825StageFragment | kA825StageCompute);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageFragment | kA825StageCompute);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.steps[0].type == A825StateType::Shader);
        CHECK(e.plan.steps[1].block == A825StateBlock::CsTex);
        compare("sampler_per_stage", e.words,
                "70348003 00910000 00000020 00000000 70348003 00950000 00000020 00000000");
        expect_valid("sampler_per_stage", e.words);
    }
    {
        // 5. Combined image sampler: 2 packets per element (texture then sampler).
        Layout l;
        l.bindings[0] = mk(A825DescType::CombinedImageSampler, 2, 0x200, 128, kA825StageFragment);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageFragment);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 4u);
        CHECK(e.plan.steps[0].offset_dwords == 0x80u);
        CHECK(e.plan.steps[1].offset_dwords == 0x90u);
        CHECK(e.plan.steps[2].offset_dwords == 0xa0u);
        CHECK(e.plan.steps[3].offset_dwords == 0xb0u);
        compare("combined_image_sampler", e.words,
                "70348003 00514000 00000080 00000000 70348003 00510000 00000090 00000000 "
                "70348003 00514000 000000a0 00000000 70348003 00510000 000000b0 00000000");
        expect_valid("combined_image_sampler", e.words);
    }
    {
        // 6. UBO: ST6_UBO on the per-stage SHADER block, not the TEX block.
        Layout l;
        l.bindings[0] = mk(A825DescType::UniformBuffer, 1, 0x300, 64,
                           kA825StageVertex | kA825StageFragment | kA825StageCompute);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex | kA825StageFragment | kA825StageCompute);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 3u);
        CHECK(e.plan.steps[0].type == A825StateType::Ubo);
        CHECK(e.plan.steps[0].block == A825StateBlock::VsShader);
        CHECK(e.plan.steps[2].block == A825StateBlock::CsShader);
        compare("ubo_per_stage", e.words,
                "70328003 00618000 000000c0 00000000 70348003 00718000 000000c0 00000000 "
                "70348003 00758000 000000c0 00000000");
        expect_valid("ubo_per_stage", e.words);
    }
    {
        // 7. Dynamic SSBO: base becomes the reserved set, offset gains the per-draw dynamic offset.
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBufferDynamic, 2, 0x20, 64, kA825StageFragment, 0x20);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageFragment);
        l.info.reserved_set_idx = 6;
        l.info.has_reserved_set = true;
        uint32_t dyn[2] = {0x100u, 0u};
        l.info.dynamic_descriptor_offsets = dyn;
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.steps[0].base == 6u);
        CHECK(e.plan.steps[0].offset_dwords == (0x100u + 0x20u) / 4u);
        compare("dynamic_ssbo_reserved_set", e.words, "70b68003 00b90000 60000048 00000000");
        expect_valid("dynamic_ssbo_reserved_set", e.words);
    }
    {
        // 8. Skips: variable last binding, input attachment, inactive set.
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 2, 0, 64, kA825StageVertex);
        l.bindings[1] = mk(A825DescType::InputAttachment, 2, 0x100, 64, kA825StageFragment);
        l.bindings[2] = mk(A825DescType::SampledImage, 4, 0x200, 64, kA825StageFragment);
        l.add_set(0, 3);
        l.sets[0].has_variable_descriptors = true;
        A825DescBinding set1_binding = mk(A825DescType::Sampler, 1, 0, 64, kA825StageFragment);
        l.add_set(1, 1);
        (void)set1_binding; // set 1 is inactive: its bindings must never be touched
        l.set_num_sets(2);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex | kA825StageFragment);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 1u); // only the SSBO; the other three are skipped
        compare("skips_variable_input_inactive_set", e.words, "70b68003 00b90000 00000000 00000000");
        expect_valid("skips_variable_input_inactive_set", e.words);
    }
    {
        // 9. Sub-descriptor stride: mul 0. Mesa emits a NUM_UNIT=0 packet; this repo skips it and
        //    counts it, so the plan is empty and the deviation is visible rather than silent.
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 3, 0, 32, kA825StageVertex);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 0u);
        CHECK(e.plan.skipped_zero_count == 1u);
        CHECK(e.words.empty());
        compare("zero_mul_skipped", e.words, "");
    }
}

// --- the plan count vs Mesa's independent tu6_load_state_size budget --------------------------
void test_plan_vs_size_budget() {
    // Mesa budgets ONE packet per UAV binding (tu6_load_state_size) but the emitter can produce two
    // (graphics + compute). Cases whose UAV binding is graphics-only must agree exactly; the mixed
    // case is asserted as the documented discrepancy.
    {
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 4, 0, 64, kA825StageAllGraphics | kA825StageCompute);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageAllGraphics | kA825StageCompute);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.plan.step_count == 2u);          // emitter: graphics packet + compute packet
        CHECK(e.plan.step_count * 4u == 8u);     // budget would say 4
    }
    {
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageImage, 3, 0x40, 256, kA825StageVertex | kA825StageFragment);
        l.bindings[1] = mk(A825DescType::SampledImage, 5, 0x100, 64, kA825StageVertex | kA825StageFragment);
        l.bindings[2] = mk(A825DescType::Sampler, 2, 0x400, 64, kA825StageFragment);
        l.add_set(0, 3);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex | kA825StageFragment);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        // budget: 1 (uav, graphics only) + 2 (image x2 stages) + 1 (sampler x1 stage) = 4
        CHECK(e.plan.step_count == 4u);
        CHECK(a825_load_state_plan_dwords(e.plan) == 16u);
    }
}

// --- UAV stage partition + empty bindings ------------------------------------------------------
void test_uav_and_empty_bindings() {
    // tu6_emit_load_state splits one UAV binding into a graphics packet gated on
    // `stages & ~COMPUTE` and a compute packet gated on `stages & COMPUTE`. A compute-only binding
    // must therefore produce exactly one packet: gating the graphics side on `stages != 0` would
    // emit a second, wrong (ST6_SHADER/SB6_UAV) packet for it.
    {
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 2, 0, 64, kA825StageCompute);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageCompute);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 1u);
        CHECK(e.plan.steps[0].op == A825LoadStateOp::State6Frag);
        CHECK(e.plan.steps[0].type == A825StateType::Uav);
        CHECK(e.plan.steps[0].block == A825StateBlock::CsShader);
        CHECK(a825_load_state_plan_dwords(e.plan) == 4u);
        CHECK(e.words.size() == 4u);
    }
    // Graphics-only UAV keeps the graphics packet and no compute one (the mirror case).
    {
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 1, 0, 64, kA825StageFragment);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageFragment);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 1u);
        CHECK(e.plan.steps[0].op == A825LoadStateOp::State6);
        CHECK(e.plan.steps[0].type == A825StateType::Shader);
        CHECK(e.plan.steps[0].block == A825StateBlock::Uav);
    }
    // An empty binding is not a zero-UNIT packet: `array_size == 0` and a binding whose stages do
    // not intersect active_stages are skipped before the walk, so neither a step nor a
    // skipped_zero_count entry appears (only a real mul == 0 counts as the documented deviation).
    {
        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 0, 0, 64, kA825StageAllGraphics);
        l.bindings[1] = mk(A825DescType::SampledImage, 4, 0x40, 64, kA825StageFragment);
        l.bindings[2] = mk(A825DescType::Sampler, 1, 0x80, 64, 0);
        l.add_set(0, 3);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex);
        Emitted e = run_plan(l.info_ready());
        CHECK(e.status == A825PlanStatus::Ok);
        CHECK(e.plan.step_count == 0u);
        CHECK(e.plan.skipped_zero_count == 0u);
        CHECK(e.words.empty());
    }
}

// --- golden: PS sampler prefetch ---------------------------------------------------------------
void test_prefetch_golden() {
    A825PsPrefetchPlan p;
    p.count = 2;
    p.ij_write_disable = true;
    p.cmds[0].src = 0x7f;
    p.cmds[0].samp_id = 0x5;
    p.cmds[0].tex_id = 0x3;
    p.cmds[0].dst = 0x21;
    p.cmds[0].wrmask = 0x3;
    p.cmds[0].half = true;
    p.cmds[0].bindless = true;
    p.cmds[0].cmd = 1;
    p.cmds[1].src = 0x10;
    p.cmds[1].samp_id = 0x1;
    p.cmds[1].tex_id = 0x6;
    p.cmds[1].dst = 0x4;
    p.cmds[1].wrmask = 0xf;
    p.cmds[1].bindless = true;
    p.cmds[1].cmd = 1;
    p.samp_bindless_id[0] = 0x1234;
    p.tex_bindless_id[0] = 0x5678;
    p.samp_bindless_id[1] = 0x0002;
    p.tex_bindless_id[1] = 0x0003;

    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    uint32_t dwords = 0u;
    CHECK(emit_a825_ps_sampler_prefetch(w, p, &dwords) == EmitStatus::Ok);
    CHECK(dwords == 7u);
    CHECK(dwords == a825_ps_prefetch_total_dwords(p));
    compare("ps_prefetch_two", w.words(),
            "40a99e83 01ff7fca 069c2eff 06789890 48a9a302 56781234 00030002");
    expect_valid("ps_prefetch_two", w.words());

    CHECK(a825_ps_prefetch_cntl_value(p) == 0x01ff7fcau);
    CHECK(a825_ps_prefetch_cmd_value(p.cmds[0]) == 0x069c2effu);
    CHECK(a825_ps_prefetch_cmd_value(p.cmds[1]) == 0x06789890u);
    CHECK(a825_ps_prefetch_load_cmd_dwords(p) == 4u); // hdr + CNTL + 2 CMDs
    CHECK(a825_ps_prefetch_index_dwords(p) == 3u);    // hdr + 2 INDEX words
}

void test_prefetch_field_edges() {
    A825PsPrefetchPlan p;
    p.count = 1;
    p.end_of_quad = true;
    p.cmds[0].samp_id = 0x7; // max for the 3-bit A7XX-/A8XX field
    p.cmds[0].tex_id = 0x7;
    p.cmds[0].dst = 0x3f;
    p.cmds[0].wrmask = 0xf;
    p.cmds[0].bindless = false;
    p.cmds[0].cmd = 1;
    p.samp_bindless_id[0] = 0xffff;
    p.tex_bindless_id[0] = 0xffff;

    IbWriter w(no_preamble());
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::Ok);
    compare("ps_prefetch_field_edges", w.words(), "40a99e02 01ff7fd1 047fff80 48a9a301 ffffffff");
    expect_valid("ps_prefetch_field_edges", w.words());
}

// --- negatives ----------------------------------------------------------------------------------
void test_negatives() {
    {
        // A8XX CMD widths: a value that only fits the A6XX widths must be refused, not truncated.
        A825PsPrefetchPlan p;
        p.count = 1;
        p.cmds[0].samp_id = 0x8; // A6XX allows 4 bits, A7XX-/A8XX only 3
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::InvalidArgument);
        CHECK(w.words().empty());
        p.cmds[0].samp_id = 0x7;
        p.cmds[0].tex_id = 0x8;
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::InvalidArgument);
        p.cmds[0].tex_id = 0x7;
        p.cmds[0].dst = 0x40;
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::InvalidArgument);
        p.cmds[0].dst = 0x3f;
        p.cmds[0].src = 0x80;
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::InvalidArgument);
        p.cmds[0].src = 0x7f;
        p.count = 8; // > 3-bit COUNT
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::InvalidArgument);
        p.count = 0;
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::Ok); // nothing to fetch
        CHECK(a825_ps_prefetch_total_dwords(p) == 0u);
        CHECK(w.words().empty());
    }
    {
        // Prefetch without an open segment.
        A825PsPrefetchPlan p;
        p.count = 1;
        IbWriter w(no_preamble());
        CHECK(emit_a825_ps_sampler_prefetch(w, p) == EmitStatus::NoOpenSegment);
    }
    {
        // Layout refusals.
        A825LoadStatePlan plan;
        A825PipelineLayoutInfo info;
        info.num_sets = 9; // more sets than bindless slots
        CHECK(plan_a825_load_state(info, &plan) == A825PlanStatus::InvalidArgument);

        Layout l;
        l.bindings[0] = mk(A825DescType::StorageBuffer, 1, 2, 64, kA825StageVertex); // 2-byte offset
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageVertex);
        CHECK(plan_a825_load_state(l.info_ready(), &plan) == A825PlanStatus::InvalidArgument);

        l.bindings[0] = mk(A825DescType::StorageBufferDynamic, 1, 0, 64, kA825StageFragment);
        l.set_active_stages(kA825StageFragment | kA825StageVertex);
        CHECK(plan_a825_load_state(l.info_ready(), &plan) == A825PlanStatus::ReservedSetRequired);
        l.info.has_reserved_set = true;
        l.info.reserved_set_idx = 8; // >= bindless slots
        CHECK(plan_a825_load_state(l.info_ready(), &plan) == A825PlanStatus::ReservedSetRequired);
        l.info.reserved_set_idx = 6;
        uint32_t dyn[2] = {2u, 0u}; // 2-byte dynamic offset: not expressible in dwords
        l.info.dynamic_descriptor_offsets = dyn;
        CHECK(plan_a825_load_state(l.info_ready(), &plan) == A825PlanStatus::InvalidArgument);

        // A null bindings array with a non-zero count is a caller bug.
        Layout bad;
        bad.sets[0].bindings = nullptr;
        bad.sets[0].binding_count = 1;
        bad.info.sets = bad.sets;
        bad.info.num_sets = 1;
        bad.info.active_desc_sets = 1;
        bad.info.active_stages = kA825StageVertex;
        CHECK(plan_a825_load_state(bad.info, &plan) == A825PlanStatus::InvalidArgument);
    }
    {
        // Too many steps: 70 combined elements x 2 packets on the fragment stage = 140 > 128.
        Layout l;
        l.bindings[0] = mk(A825DescType::CombinedImageSampler, 70, 0, 128, kA825StageFragment);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(kA825StageFragment);
        A825LoadStatePlan plan;
        CHECK(plan_a825_load_state(l.info_ready(), &plan) == A825PlanStatus::TooManySteps);
        CHECK(plan.step_count == kA825MaxLoadStateSteps);
        CHECK(a825_plan_status_name(A825PlanStatus::TooManySteps)[0] == 'T');
    }
    {
        // emit refuses a plan whose step is inconsistent, and writes nothing.
        IbWriter w(no_preamble());
        CHECK(w.begin_segment() == EmitStatus::Ok);
        A825LoadStatePlan plan;
        plan.step_count = 1;
        plan.steps[0].count = 0;
        CHECK(emit_a825_load_state_plan(w, plan) == EmitStatus::InvalidArgument);
        plan.steps[0].count = 1;
        plan.steps[0].offset_dwords = 2;
        CHECK(emit_a825_load_state_plan(w, plan) == EmitStatus::InvalidArgument);
        plan.steps[0].offset_dwords = 0;
        plan.steps[0].base = 8;
        CHECK(emit_a825_load_state_plan(w, plan) == EmitStatus::InvalidArgument);
        CHECK(w.words().empty());
        plan.step_count = 0;
        CHECK(emit_a825_load_state_plan(w, plan) == EmitStatus::Ok);
        CHECK(w.words().empty());
    }
    {
        IbWriter w(no_preamble());
        A825LoadStatePlan plan;
        plan.step_count = 1;
        plan.steps[0].count = 1;
        CHECK(emit_a825_load_state_plan(w, plan) == EmitStatus::NoOpenSegment);
    }
}

// --- capacity -----------------------------------------------------------------------------------
void test_capacity() {
    Layout l;
    l.bindings[0] = mk(A825DescType::StorageBuffer, 1, 0, 64, kA825StageVertex);
    l.bindings[1] = mk(A825DescType::Sampler, 1, 0x40, 64, kA825StageVertex);
    l.bindings[2] = mk(A825DescType::Sampler, 1, 0x80, 64, kA825StageVertex);
    l.add_set(0, 3);
    l.set_num_sets(1);
    l.set_active_sets(1);
    l.set_active_stages(kA825StageVertex);
    Emitted e = run_plan(l.info_ready());
    CHECK(e.plan.step_count == 3u);

    IbLimits limits;
    limits.emit_preamble = false;
    limits.max_dwords_per_ib = 8u; // writer minimum: fits one 4-dword packet pair minus one
    IbWriter w(limits);
    CHECK(w.begin_segment() == EmitStatus::Ok);
    CHECK(w.begin_pass(1u, true) == EmitStatus::Ok);
    A825LoadStatePlan one;
    one.step_count = 1;
    one.steps[0].count = 1;
    CHECK(emit_a825_load_state_plan(w, one) == EmitStatus::Ok);
    CHECK(w.word_count() == 4u);
    one.step_count = 2;
    one.steps[1].count = 1;
    CHECK(emit_a825_load_state_plan(w, one) == EmitStatus::OutOfCapacity); // 4 + 8 > 8
    CHECK(w.word_count() == 4u); // refused plan wrote nothing

    // Prefetch capacity: two packets need 1+cnt+1+cnt words.
    A825PsPrefetchPlan p;
    p.count = 3;
    CHECK(a825_ps_prefetch_total_dwords(p) == 9u); // (1+3+1) + (1+3)
    IbWriter w2(limits);
    CHECK(w2.begin_segment() == EmitStatus::Ok);
    CHECK(emit_a825_ps_sampler_prefetch(w2, p) == EmitStatus::OutOfCapacity);
    CHECK(w2.words().empty());
}

// --- shape queries ------------------------------------------------------------------------------
void test_shape_queries() {
    CHECK(a825_stage_load_state_opcode(A825ShaderStage::VS) == A825LoadStateOp::State6Geom);
    CHECK(a825_stage_load_state_opcode(A825ShaderStage::HS) == A825LoadStateOp::State6Geom);
    CHECK(a825_stage_load_state_opcode(A825ShaderStage::DS) == A825LoadStateOp::State6Geom);
    CHECK(a825_stage_load_state_opcode(A825ShaderStage::GS) == A825LoadStateOp::State6Geom);
    CHECK(a825_stage_load_state_opcode(A825ShaderStage::PS) == A825LoadStateOp::State6Frag);
    CHECK(a825_stage_load_state_opcode(A825ShaderStage::CS) == A825LoadStateOp::State6Frag);

    CHECK(a825_stage_tex_block(A825ShaderStage::VS) == A825StateBlock::VsTex);
    CHECK(a825_stage_tex_block(A825ShaderStage::PS) == A825StateBlock::FsTex);
    CHECK(a825_stage_tex_block(A825ShaderStage::CS) == A825StateBlock::CsTex);
    CHECK(a825_stage_shader_block(A825ShaderStage::VS) == A825StateBlock::VsShader);
    CHECK(a825_stage_shader_block(A825ShaderStage::PS) == A825StateBlock::FsShader);
    CHECK(a825_stage_shader_block(A825ShaderStage::CS) == A825StateBlock::CsShader);

    static_assert(kA825TexConstDwords == 16u, "FDL6_TEX_CONST_DWORDS is 16");
    // Upstream #33 (8616728): SP_UPDATE_CNTL(.fs_state) drops a queued SB6_FS_TEX, so an FS load
    // plan is only valid after the pipeline bind. Named as a constant so the rule cannot be lost.
    static_assert(kA825FsTexLoadMustFollowPipeBind, "FS tex load must follow the pipeline bind");

    // Every planned step of every stage pair stays inside the bindless set bound.
    for (uint8_t st = 0; st < 6; ++st) {
        Layout l;
        l.bindings[0] = mk(A825DescType::SampledImage, 1, 0, 64, 1u << st);
        l.add_set(0, 1);
        l.set_num_sets(1);
        l.set_active_sets(1);
        l.set_active_stages(1u << st);
        A825LoadStatePlan plan;
        CHECK(plan_a825_load_state(l.info_ready(), &plan) == A825PlanStatus::Ok);
        CHECK(plan.step_count == 1u);
        CHECK(plan.steps[0].base < kA825BindlessMaxSets);
    }
}

} // namespace

int main() {
    test_layout_golden();
    test_plan_vs_size_budget();
    test_uav_and_empty_bindings();
    test_prefetch_golden();
    test_prefetch_field_edges();
    test_negatives();
    test_capacity();
    test_shape_queries();
    if (g_failures != 0) {
        std::printf("FAIL %d/%d checks\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_tex_load_test: %d checks\n", g_checks);
    return 0;
}
