#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.13: the A825 texture-side descriptor load path + PS sampler prefetch.

Each mutation breaks exactly one decision -- a stage opcode, a state type, a state block, a skip rule,
the UAV mul divisor, a combined-image offset, the dynamic base swap, a field width, a bit, a bound --
and must make tests/pm4_a825_tex_load_test.cpp FAIL.

Mutations that are *provably* equivalent are listed separately in EQUIVALENT and executed as positive
evidence: the mutant must still pass AND produce byte-identical output. They are never counted as
killed. This classification is the convention T2.12 established; every mutate_*.py should follow it.

Usage: cd source/nativemetal-825 && python3 tools/mutate_tex_load.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/tex_load_a825.hpp")
SRC = Path("cpp/pm4-a825/src/tex_load_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_tex_load_test.cpp")
DEPS = [
    "cpp/pm4-a825/src/ib_writer_a825.cpp",
    "cpp/pm4-a825/src/ib_validate_a825.cpp",
    "cpp/pm4-a825/src/desc_state_a825.cpp",
]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "schema/include",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    # --- stage -> opcode / block mapping
    ("M01_ps_opcode_geom",
     "    if (stage == A825ShaderStage::PS || stage == A825ShaderStage::CS) return A825LoadStateOp::State6Frag;",
     "    if (stage == A825ShaderStage::CS) return A825LoadStateOp::State6Frag;"),
    ("M02_vs_opcode_frag",
     "    if (stage == A825ShaderStage::PS || stage == A825ShaderStage::CS) return A825LoadStateOp::State6Frag;\n    return A825LoadStateOp::State6Geom;",
     "    if (stage == A825ShaderStage::PS || stage == A825ShaderStage::CS ||\n        stage == A825ShaderStage::VS)\n        return A825LoadStateOp::State6Frag;\n    return A825LoadStateOp::State6Geom;"),
    ("M03_tex_block_is_shader_block",
     "    return block_plus(A825StateBlock::VsTex, static_cast<uint32_t>(stage));",
     "    return block_plus(A825StateBlock::VsShader, static_cast<uint32_t>(stage));"),
    # --- state types
    ("M04_sampler_uses_constants",
     "                    step.type = b.type == A825DescType::Sampler ? A825StateType::Shader",
     "                    step.type = b.type == A825DescType::Sampler ? A825StateType::Constants"),
    ("M05_image_uses_shader",
     "                    step.type = b.type == A825DescType::Sampler ? A825StateType::Shader\n                                                                : A825StateType::Constants;",
     "                    step.type = A825StateType::Shader;"),
    # --- UAV path
    ("M06_uav_graphics_uses_compute_block",
     "                step.op = A825LoadStateOp::State6;\n                step.type = A825StateType::Shader;\n                step.block = A825StateBlock::Uav;",
     "                step.op = A825LoadStateOp::State6Frag;\n                step.type = A825StateType::Uav;\n                step.block = A825StateBlock::CsShader;"),
    ("M07_uav_graphics_gate_ignores_compute_exclusion",
     "                if ((stages & ~kA825StageCompute) != 0u) {",
     "                if (stages != 0u) {"),
    ("M08_uav_compute_gate_open",
     "                if ((stages & kA825StageCompute) != 0u) {",
     "                if (stages != 0u) {"),
    ("M09_uav_mul_divisor_16",
     "                const uint32_t mul = b.size_bytes / (kA825TexConstDwords * 4u);",
     "                const uint32_t mul = b.size_bytes / kA825TexConstDwords;"),
    # --- combined image sampler
    ("M10_combined_tex_and_sampler_swapped",
     "                        step.type = A825StateType::Constants;\n                        step.offset_dwords = offset + 2u * e * kA825TexConstDwords;",
     "                        step.type = A825StateType::Shader;\n                        step.offset_dwords = offset + 2u * e * kA825TexConstDwords;"),
    ("M11_combined_element_stride_one",
     "                        step.offset_dwords = offset + 2u * e * kA825TexConstDwords;",
     "                        step.offset_dwords = offset + e * kA825TexConstDwords;"),
    ("M12_combined_count_two",
     "                        step.count = 1u;",
     "                        step.count = 2u;"),
    # --- dynamic bindings
    ("M13_dynamic_base_not_swapped",
     "                base = layout.reserved_set_idx;",
     "                base = s;"),
    ("M14_dynamic_offset_drops_binding_offset",
     "                const uint32_t dyn = layout.dynamic_descriptor_offsets[s] + b.dynamic_offset_offset;",
     "                const uint32_t dyn = layout.dynamic_descriptor_offsets[s];"),
    ("M15_dynamic_offset_alignment_check_dropped",
     "                if ((dyn & 3u) != 0u) return A825PlanStatus::InvalidArgument;",
     "                if (false) return A825PlanStatus::InvalidArgument;"),
    # --- skip rules
    ("M16_variable_last_binding_not_skipped",
     "            if (j + 1u == set.binding_count && set.has_variable_descriptors) continue;",
     "            if (false) continue;"),
    ("M17_inactive_set_not_skipped",
     "        if ((layout.active_desc_sets & (1u << s)) == 0u) continue;",
     "        if (false) continue;"),
    ("M18_zero_array_size_not_skipped",
     "            if (b.array_size == 0u) continue;",
     "            if (false) continue;"),
    ("M20_input_attachment_not_skipped",
     "    return t == A825DescType::InputAttachment || t == A825DescType::InlineUniformBlock ||\n           t == A825DescType::Mutable;",
     "    return t == A825DescType::Mutable;"),
    # --- bounds
    ("M21_reserved_set_bound_open",
     "                if (layout.reserved_set_idx >= kA825BindlessMaxSets) {",
     "                if (layout.reserved_set_idx > kA825BindlessMaxSets) {"),
    ("M22_binding_offset_alignment_dropped",
     "            if ((b.offset_bytes & 3u) != 0u) return A825PlanStatus::InvalidArgument;",
     "            if (false) return A825PlanStatus::InvalidArgument;"),
    ("M23_step_overflow_check_open",
     "    if (out->step_count >= kA825MaxLoadStateSteps) return A825PlanStatus::TooManySteps;",
     "    if (out->step_count > kA825MaxLoadStateSteps) return A825PlanStatus::TooManySteps;"),
    ("M24_zero_count_emitted_instead_of_skipped",
     "    if (step.count == 0u) {\n        ++out->skipped_zero_count;\n        return A825PlanStatus::Ok;\n    }",
     "    if (false) {\n        ++out->skipped_zero_count;\n        return A825PlanStatus::Ok;\n    }"),
    ("M25_plan_emit_budget_check_dropped",
     "    if (writer.current_segment_dwords() + need > writer.limits().max_dwords_per_ib) {\n        return EmitStatus::OutOfCapacity;\n    }\n    for (uint32_t i = 0; i < plan.step_count; ++i) {\n        const A825LoadStateStep &s = plan.steps[i];\n        if (s.count == 0u || (s.offset_dwords & 3u) != 0u) return EmitStatus::InvalidArgument;",
     "    if (false) {\n        return EmitStatus::OutOfCapacity;\n    }\n    for (uint32_t i = 0; i < plan.step_count; ++i) {\n        const A825LoadStateStep &s = plan.steps[i];\n        if (s.count == 0u || (s.offset_dwords & 3u) != 0u) return EmitStatus::InvalidArgument;"),
    # --- PS sampler prefetch
    ("M26_prefetch_cmd_uses_a6xx_layout",
     "    uint32_t v = A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_SRC(cmd.src) |\n                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_SAMP_ID(cmd.samp_id) |\n                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_TEX_ID(cmd.tex_id) |\n                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_DST(cmd.dst) |\n                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_WRMASK(cmd.wrmask) |\n                 A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_CMD(static_cast<enum a6xx_tex_prefetch_cmd>(cmd.cmd));",
     "    uint32_t v = A6XX_SP_PS_INITIAL_TEX_LOAD_CMD_SRC(cmd.src) |\n                 A6XX_SP_PS_INITIAL_TEX_LOAD_CMD_SAMP_ID(cmd.samp_id) |\n                 A6XX_SP_PS_INITIAL_TEX_LOAD_CMD_TEX_ID(cmd.tex_id) |\n                 A6XX_SP_PS_INITIAL_TEX_LOAD_CMD_DST(cmd.dst) |\n                 A6XX_SP_PS_INITIAL_TEX_LOAD_CMD_WRMASK(cmd.wrmask) |\n                 A6XX_SP_PS_INITIAL_TEX_LOAD_CMD_CMD(static_cast<enum a6xx_tex_prefetch_cmd>(cmd.cmd));"),
    ("M27_prefetch_bindless_bit_dropped",
     "    if (cmd.bindless) v |= A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_BINDLESS;",
     "    if (false) v |= A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_BINDLESS;"),
    ("M28_prefetch_half_bit_dropped",
     "    if (cmd.half) v |= A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_HALF;",
     "    if (false) v |= A7XX_SP_PS_INITIAL_TEX_LOAD_CMD_HALF;"),
    ("M29_prefetch_cntl_coord_slot_dropped",
     "                 A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_CONSTSLOTID(0x1ffu) |\n                 A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_CONSTSLOTID4COORD(0x1ffu);",
     "                 A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_CONSTSLOTID(0x1ffu);"),
    ("M30_prefetch_ij_write_disable_inverted",
     "    if (plan.ij_write_disable) v |= A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_IJ_WRITE_DISABLE;",
     "    if (!plan.ij_write_disable) v |= A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_IJ_WRITE_DISABLE;"),
    ("M31_prefetch_endofquad_dropped",
     "    if (plan.end_of_quad) v |= A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_ENDOFQUAD;",
     "    if (false) v |= A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_ENDOFQUAD;"),
    ("M32_prefetch_index_ids_swapped",
     "        index[i] = A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_SAMP_ID(plan.samp_bindless_id[i]) |\n                   A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_TEX_ID(plan.tex_bindless_id[i]);",
     "        index[i] = A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_SAMP_ID(plan.tex_bindless_id[i]) |\n                   A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_TEX_ID(plan.samp_bindless_id[i]);"),
    ("M33_prefetch_count_bound_open",
     "    if (plan.count > kA825PsPrefetchMax) return EmitStatus::InvalidArgument;",
     "    if (plan.count > kA825PsPrefetchMax + 1u) return EmitStatus::InvalidArgument;"),
    ("M34_prefetch_samp_id_bound_widened",
     "        if (c.src > 0x7fu || c.samp_id > 0x7u || c.tex_id > 0x7u || c.dst > 0x3fu ||",
     "        if (c.src > 0x7fu || c.samp_id > 0xfu || c.tex_id > 0x7u || c.dst > 0x3fu ||"),
    ("M35_prefetch_index_reg_one_off",
     "constexpr uint32_t kPsInitialTexIndex0 = kA825PsInitialTexIndexCmdReg0;",
     "constexpr uint32_t kPsInitialTexIndex0 = kA825PsInitialTexIndexCmdReg0 + 1u;"),
    ("M36_prefetch_cntl_count_ignored",
     "    uint32_t v = A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_COUNT(plan.count) |",
     "    uint32_t v = A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL_COUNT(0u) |"),
]

EQUIVALENT: list[tuple[str, str, str]] = [
    # Dropping the `stages == 0` skip changes nothing observable: with stages == 0 both the
    # `stages & ~COMPUTE` and the `stages & COMPUTE` gates are false, every per-stage iterator emits
    # nothing, and no skipped_zero_count entry is made, so the mutant's output is byte-identical.
    ("E01_zero_stages_skip_removed",
     "            if (stages == 0u) continue;",
     "            if (false) continue;"),
]

HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M37_tex_const_dwords_32",
     "constexpr uint32_t kA825TexConstDwords = 16u;",
     "constexpr uint32_t kA825TexConstDwords = 32u;"),
    ("M38_prefetch_max_eight",
     "constexpr uint32_t kA825PsPrefetchMax = 7u; // CNTL COUNT is 3 bits (a6xx.xml:12625)",
     "constexpr uint32_t kA825PsPrefetchMax = 8u; // mutated"),
    ("M39_max_steps_256",
     "constexpr uint32_t kA825MaxLoadStateSteps = 128u;",
     "constexpr uint32_t kA825MaxLoadStateSteps = 256u;"),
]


def build(td: Path, src: Path, binary: Path, dep_objs: list[str]) -> subprocess.CompletedProcess:
    """The mutated translation units are tex_load_a825.cpp and the test only; the other sources are
    compiled once and reused, so a mutation costs one ~10 s compile instead of five."""
    cmd = FLAGS + [
        "-c", str(src), "-o", str(td / "mut_src.o"),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        return r
    cmd = FLAGS + ["-c", str(TEST), "-o", str(td / "mut_test.o")]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        return r
    cmd = ["g++", "-fsanitize=address,undefined", str(td / "mut_src.o"), str(td / "mut_test.o"),
           *dep_objs, "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        inc = tdp / "pm4_a825"
        inc.mkdir()
        src_copy = tdp / "tex_load_a825.cpp"
        hdr_copy = inc / "tex_load_a825.hpp"
        src_copy.write_text(original_src)
        hdr_copy.write_text(original_hdr)

        dep_objs: list[str] = []
        for i, dep in enumerate(DEPS):
            obj = str(tdp / f"dep{i}.o")
            r = subprocess.run(FLAGS + ["-I", str(tdp), "-c", dep, "-o", obj],
                               capture_output=True, text=True)
            if r.returncode != 0:
                print(r.stderr[-4000:])
                return 2
            dep_objs.append(obj)

        base = tdp / "base"
        b = build(tdp, src_copy, base, dep_objs)
        if b.returncode != 0:
            print(b.stderr[-4000:])
            return 2
        run = subprocess.run([str(base)], capture_output=True, text=True)
        if run.returncode != 0:
            print(run.stdout[-2000:])
            return 2
        print("baseline:", run.stdout.strip())

        survived: list[str] = []

        def run_case(name: str) -> None:
            binp = tdp / name
            res = build(tdp, src_copy, binp, dep_objs)
            if res.returncode != 0:
                print(f"{name}: BUILD ERROR")
                survived.append(name)
                return
            try:
                r = subprocess.run([str(binp)], capture_output=True, text=True, timeout=30)
            except subprocess.TimeoutExpired:
                print(f"{name}: KILLED (timeout)")
                return
            print(f"{name}: {'KILLED' if r.returncode != 0 else 'SURVIVED'}")
            if r.returncode == 0:
                survived.append(name)

        for name, old, new in SRC_MUTATIONS:
            if old not in original_src:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original_src.replace(old, new, 1))
            run_case(name)
        src_copy.write_text(original_src)

        for name, old, new in HDR_MUTATIONS:
            if old not in original_hdr:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            hdr_copy.write_text(original_hdr.replace(old, new, 1))
            run_case(name)
        hdr_copy.write_text(original_hdr)

        # Equivalent mutants: must stay green AND byte-identical. Never counted as killed.
        equivalent: list[str] = []
        for name, old, new in EQUIVALENT:
            if old not in original_src:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original_src.replace(old, new, 1))
            binp = tdp / name
            res = build(tdp, src_copy, binp, dep_objs)
            if res.returncode != 0:
                print(f"{name}: BUILD ERROR")
                survived.append(name)
                continue
            r = subprocess.run([str(binp)], capture_output=True, text=True, timeout=30)
            same = r.returncode == 0 and r.stdout == run.stdout
            print(f"{name}: {'EQUIVALENT' if same else 'NOT EQUIVALENT (killed)'}")
            if not same:
                equivalent.append(name)
        src_copy.write_text(original_src)

        total = len(SRC_MUTATIONS) + len(HDR_MUTATIONS)
        print(f"# {total - len(survived)}/{total} killable mutations KILLED "
              f"(+{len(EQUIVALENT) - len(equivalent)} equivalent, proven by identical output)")
        return 0 if (not survived and not equivalent) else 1


if __name__ == "__main__":
    sys.exit(main())
