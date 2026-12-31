#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.22: the LRZ end / BR-side emitters + end-chain order lint
(src/lrz_end_a825.cpp + its header).

Two families, both required:
  * emission mutations -- caught by the dword counts, the trace steps, the six goldens or the
    refusal matrix;
  * lint mutations -- caught only by the hand-built bad-trace cases, because every real emission
    produces a *correct* trace, so a lint that stopped reporting would otherwise stay invisible.

Usage: python3 tools/mutate_lrz_end.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/lrz_end_a825.hpp")
SRC = Path("cpp/pm4-a825/src/lrz_end_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_lrz_end_test.cpp")
DEPS = [
    "cpp/pm4-a825/src/ib_writer_a825.cpp",
    "cpp/pm4-a825/src/lrz_emit_a825.cpp",
    "cpp/pm4-a825/src/vsc_state_emit_a825.cpp",
]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    # --- before_tile: the flip bracket
    ("M01_flip_event_is_cache_flush",
     "    return emit_a825_lrz_event(writer, A825LrzEvent::Flip);",
     "    return emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);"),
    ("M02_outer_bracket_length_short",
     "        5u, // inner bracket (3) + event (2)",
     "        4u, // inner bracket (3) + event (2)"),
    ("M03_inner_bracket_wrong_predicate",
     "        CP_COND_REG_EXEC_0_PRED_BIT(static_cast<uint32_t>(A825PredicateBit::FirstTile)),\n        2u,",
     "        CP_COND_REG_EXEC_0_PRED_BIT(static_cast<uint32_t>(A825PredicateBit::CbEnabled)),\n        2u,"),
    ("M04_flip_ignores_reuse",
     "        if (!plan.reuse_previous_state) {\n            st = seq_nested_flip(writer);",
     "        if (true) {\n            st = seq_nested_flip(writer);"),
    # --- before_tile: the FIRST_TILE clear
    ("M05_pred_clear_sets_instead_of_clears",
     "        st = emit_a825_set_pred_bit(writer, A825PredicateBit::FirstTile, false);",
     "        st = emit_a825_set_pred_bit(writer, A825PredicateBit::FirstTile, true);"),
    ("M06_pred_clear_wrong_bit",
     "        st = emit_a825_set_pred_bit(writer, A825PredicateBit::FirstTile, false);",
     "        st = emit_a825_set_pred_bit(writer, A825PredicateBit::FastStore, false);"),
    ("M07_before_tile_view_dropped",
     "        if (plan.gpu_dir_tracking) {\n            st = emit_a825_lrz_view_info(writer, plan.view);",
     "        if (false) {\n            st = emit_a825_lrz_view_info(writer, plan.view);"),
    ("M08_before_tile_dwords_ignore_reuse",
     "    if (!plan.reuse_previous_state) n += kA825LrzNestedFlipDwords;",
     "    if (true) n += kA825LrzNestedFlipDwords;"),
    # --- tiling_end: which registers get written
    ("M09_writes_state_ignores_fast_clear",
     "    const bool writes_state = plan.fast_clear || plan.gpu_dir_tracking;",
     "    const bool writes_state = plan.gpu_dir_tracking;"),
    ("M10_cntl_enable_always_on",
     "    cntl.enable = writes_state;",
     "    cntl.enable = true;"),
    ("M11_cntl_fc_enable_dropped",
     "    cntl.fc_enable = plan.fast_clear;",
     "    cntl.fc_enable = false;"),
    ("M12_cntl_disable_on_wrong_dir_dropped",
     "    cntl.disable_on_wrong_dir = plan.gpu_dir_tracking;",
     "    cntl.disable_on_wrong_dir = false;"),
    # --- tiling_end: the disable tail
    ("M13_disable_tail_always",
     "    if (plan.gpu_dir_tracking && plan.disable_for_next_rp) {\n        st = emit_a825_lrz_view_info_invalid(writer);",
     "    if (true) {\n        st = emit_a825_lrz_view_info_invalid(writer);"),
    ("M14_lrz_clear_event_dropped",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::Clear);",
     "        st = EmitStatus::Ok;"),
    ("M15_flush_event_is_clear",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::Clear);"),
    # --- budget arithmetic
    ("M16_dwords_disable_tail_miscount",
     "    if (plan.gpu_dir_tracking && plan.disable_for_next_rp) n += kA825LrzEndDisableTailDwords;",
     "    if (plan.gpu_dir_tracking && plan.disable_for_next_rp) n += kA825LrzEndFlushDwords;"),
    ("M17_dwords_buffer_miscount",
     "        n += kA825LrzBufferDwords;\n        if (plan.gpu_dir_tracking) n += kA825LrzViewInfoDwords;",
     "        n += kA825LrzBufferDwords - kA825LrzViewInfoDwords;\n        if (plan.gpu_dir_tracking) n += kA825LrzViewInfoDwords;"),
    # --- refusals
    ("M18_view_mip_not_validated",
     "           view.layer_count <= kA825LrzViewFieldMax && view.base_mip_level <= kA825LrzViewMipMax;",
     "           view.layer_count <= kA825LrzViewFieldMax;"),
    ("M19_before_tile_validates_null_branch",
     "    if (plan.has_lrz_image && !view_fits(plan.view)) return EmitStatus::InvalidArgument;",
     "    if (!view_fits(plan.view)) return EmitStatus::InvalidArgument;"),
    # --- lint rules (caught only by the bad-trace cases)
    ("M20_lint_E1_missing_flush",
     "    if (!is_before_tile && !saw_flush) note(A825LrzEndFinding::MissingFlush, count - 1u);",
     "    if (false) note(A825LrzEndFinding::MissingFlush, count - 1u);"),
    ("M21_lint_E2_flush_not_last",
     "            if (i + 1u != count) note(A825LrzEndFinding::FlushNotLast, i);",
     "            if (false) note(A825LrzEndFinding::FlushNotLast, i);"),
    ("M22_lint_E3_cntl_without_buffer",
     "            if (!saw_buffer) note(A825LrzEndFinding::CntlWithoutBuffer, i);",
     "            if (false) note(A825LrzEndFinding::CntlWithoutBuffer, i);"),
    ("M23_lint_E4_clear_without_invalid_view",
     "            if (!saw_invalid_view) note(A825LrzEndFinding::ClearWithoutInvalidView, i);",
     "            if (false) note(A825LrzEndFinding::ClearWithoutInvalidView, i);"),
    ("M24_lint_E5_invalid_view_without_clear",
     "    if (saw_invalid_view && !saw_clear) note(A825LrzEndFinding::InvalidViewWithoutClear, count - 1u);",
     "    if (false) note(A825LrzEndFinding::InvalidViewWithoutClear, count - 1u);"),
    ("M25_lint_E6_flip_never_cleared",
     "    if (flip_pending < kMaxTraceSteps) {",
     "    if (false) {"),
    ("M26_lint_E7_flip_in_end_chain",
     "            if (!is_before_tile) note(A825LrzEndFinding::FlipInEndChain, i);",
     "            if (false) note(A825LrzEndFinding::FlipInEndChain, i);"),
]

HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M27_trace_capacity_too_small",
     "    A825LrzEndStep steps[8] = {};",
     "    A825LrzEndStep steps[3] = {};"),
    ("M28_nested_flip_dwords_constant",
     "constexpr uint32_t kA825LrzNestedFlipDwords = 8u;",
     "constexpr uint32_t kA825LrzNestedFlipDwords = 7u;"),
]


def cc(obj: Path, src: Path, td: Path | None) -> subprocess.CompletedProcess:
    """Compile one translation unit; `td` (if given) is prepended to the include path so the
    mutated copy of lrz_end_a825.hpp shadows the real one."""
    cmd = list(FLAGS)
    if td is not None:
        cmd += ["-I", str(td)]
    cmd += ["-c", str(src), "-o", str(obj)]
    return subprocess.run(cmd, capture_output=True, text=True)


def link(binary: Path, objs: list[Path]) -> subprocess.CompletedProcess:
    return subprocess.run(["g++", *map(str, objs), "-o", str(binary)],
                          capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        inc = tdp / "pm4_a825"
        inc.mkdir()
        src_copy = tdp / "lrz_end_a825.cpp"
        hdr_copy = inc / "lrz_end_a825.hpp"
        src_copy.write_text(original_src)
        hdr_copy.write_text(original_hdr)

        # The dependency objects and the test object never change: precompile them once, so each
        # mutation only costs one recompiled translation unit plus a link (~2 s instead of ~7 s).
        dep_objs: list[Path] = []
        for i, dep in enumerate(DEPS):
            obj = tdp / f"dep{i}.o"
            res = cc(obj, Path(dep), None)
            if res.returncode != 0:
                print(res.stderr[-4000:])
                return 2
            dep_objs.append(obj)

        test_obj = tdp / "test.o"
        res = cc(test_obj, TEST, None)
        if res.returncode != 0:
            print(res.stderr[-4000:])
            return 2

        def build(binary: Path, test_obj_path: Path) -> subprocess.CompletedProcess:
            src_obj = tdp / "src.o"
            res = cc(src_obj, src_copy, tdp)
            if res.returncode != 0:
                return res
            return link(binary, [src_obj, *dep_objs, test_obj_path])

        base = tdp / "base"
        b = build(base, test_obj)
        if b.returncode != 0:
            print(b.stderr[-4000:])
            return 2
        run = subprocess.run([str(base)], capture_output=True, text=True, timeout=120)
        if run.returncode != 0:
            print(run.stdout[-3000:])
            return 2
        print("baseline:", run.stdout.strip().splitlines()[-1])

        survived: list[str] = []

        def run_case(name: str, use_test: Path) -> None:
            binp = tdp / name
            res = build(binp, use_test)
            if res.returncode != 0:
                print(f"{name}: BUILD ERROR")
                survived.append(name)
                return
            r = subprocess.run([str(binp)], capture_output=True, text=True, timeout=120)
            print(f"{name}: {'KILLED' if r.returncode != 0 else 'SURVIVED'}", flush=True)
            if r.returncode == 0:
                survived.append(name)

        for name, old, new in SRC_MUTATIONS:
            if old not in original_src:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original_src.replace(old, new, 1))
            run_case(name, test_obj)
        src_copy.write_text(original_src)

        for name, old, new in HDR_MUTATIONS:
            if old not in original_hdr:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            hdr_copy.write_text(original_hdr.replace(old, new, 1))
            # the test includes the header too, so it must see the mutated constants
            hdr_test = tdp / f"{name}_test.o"
            res = cc(hdr_test, TEST, tdp)
            if res.returncode != 0:
                print(f"{name}: TEST BUILD ERROR")
                survived.append(name)
                hdr_copy.write_text(original_hdr)
                continue
            run_case(name, hdr_test)
            hdr_copy.write_text(original_hdr)

        total = len(SRC_MUTATIONS) + len(HDR_MUTATIONS)
        print(f"# {total - len(survived)}/{total} mutations KILLED")
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
