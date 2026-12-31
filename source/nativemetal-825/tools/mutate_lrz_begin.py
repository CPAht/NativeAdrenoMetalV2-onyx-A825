#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.20: the LRZ begin chain composer + order lint
(src/lrz_begin_a825.cpp + its header).

Two kinds of mutation here, both required:
  * emission/arithmetic mutations -- must be caught by the dword counts, the trace, the goldens
    (the 37-dword fast chain, the 134-dword slow chain, dirty_lrz_fc) or the refusal matrix;
  * lint mutations -- must be caught by the hand-built bad-trace cases, because a lint that stops
    reporting a finding is invisible to the composer's own (correct) traces.

Usage: python3 tools/mutate_lrz_begin.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/lrz_begin_a825.hpp")
SRC = Path("cpp/pm4-a825/src/lrz_begin_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_lrz_begin_test.cpp")
DEPS = [
    "cpp/pm4-a825/src/ib_writer_a825.cpp",
    "cpp/pm4-a825/src/lrz_layout_a825.cpp",
    "cpp/pm4-a825/src/lrz_emit_a825.cpp",
    "cpp/pm4-a825/src/r2d_clear_a825.cpp",
    "cpp/pm4-a825/src/resource_list_emit_a825.cpp",
    "cpp/pm4-a825/src/store_load_pred_emit_a825.cpp",
    "cpp/pm4-a825/src/vsc_state_emit_a825.cpp",
]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    # --- emission / arithmetic
    ("M01_flip_event_is_cache_flush",
     "    return emit_a825_lrz_event(writer, A825LrzEvent::Flip);",
     "    return emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);"),
    ("M02_cntl_fc_enable_dropped",
     "        cntl.fc_enable = plan.fast_clear;",
     "        cntl.fc_enable = false;"),
    ("M03_cntl_enable_dropped",
     "        cntl.enable = true;",
     "        cntl.enable = false;"),
    ("M04_buffer_pitch_not_doubled",
     "        buffer.pitch = plan.layout.pitch * 2u;",
     "        buffer.pitch = plan.layout.pitch;"),
    ("M05_reuse_branch_writes_invalid_view",
     "        st = emit_a825_lrz_view_info(writer, plan.view);",
     "        st = emit_a825_lrz_view_info_invalid(writer);"),
    ("M06_slow_clear_always",
     "    if (!plan.fast_clear) {\n        A825LrzClear lrz;",
     "    if (true) {\n        A825LrzClear lrz;"),
    ("M07_slow_clear_one_buffer",
     "        lrz.buffers = plan.layout.buffer_count;",
     "        lrz.buffers = 1u;"),
    ("M26_slow_clear_color_zeroed",
     "        lrz.clear[0] = a825_z16_clear_dword(plan.depth_clear_value);",
     "        lrz.clear[0] = a825_z16_clear_dword(0.0f);"),
    ("M27_slow_clear_buffer_stride_one",
     "        lrz.lrz_buffer_size = plan.layout.buffer_size;",
     "        lrz.lrz_buffer_size = 1u;"),
    ("M28_slow_clear_pitch_unscaled_in_chain",
     "        lrz.lrz_pitch = plan.layout.pitch;",
     "        lrz.lrz_pitch = plan.layout.pitch / 2u;"),
    ("M08_fc_dirty_gate_ignored",
     "        if (plan.layout.fc_size > 0u) {\n            st = emit_a825_dirty_lrz_fc",
     "        if (true) {\n            st = emit_a825_dirty_lrz_fc"),
    ("M09_dirty_fc_no_bidir_always",
     "    if (!has_bidir) return EmitStatus::Ok;",
     "    if (true) return EmitStatus::Ok;"),
    # --- arithmetic of the plan -> budget
    ("M10_budget_one_dword_short",
     "    n += kA825LrzBufferDwords;",
     "    n += kA825LrzBufferDwords - 1u;"),
    # --- refusals
    ("M11_allow_layer_count_zero",
     "    if (plan.view.layer_count == 0u || plan.view.layer_count > kA825LrzViewFieldMax ||",
     "    if (plan.view.layer_count > kA825LrzViewFieldMax ||"),
    ("M12_allow_buffer_count_three",
     "    if (plan.layout.buffer_count == 0u || plan.layout.buffer_count > kA825LrzBufferCount) {",
     "    if (plan.layout.buffer_count == 0u || plan.layout.buffer_count > 4u) {"),
    ("M13_allow_reuse_without_dir_tracking",
     "    if (plan.reuse_previous_state && !plan.gpu_dir_tracking) return EmitStatus::InvalidArgument;",
     "    if (false) return EmitStatus::InvalidArgument;"),
    ("M14_allow_null_lrz_iova",
     "    if (plan.lrz_iova == 0u || !is_aligned4(plan.lrz_iova)) return EmitStatus::InvalidArgument;",
     "    if (!is_aligned4(plan.lrz_iova)) return EmitStatus::InvalidArgument;"),
    # --- dirty_lrz_fc field decisions (golden-compared)
    ("M15_dirty_fc_ifmt_type_float",
     "    s.ifmt_type = OUTPUT_IFMT_2D_UINT;",
     "    s.ifmt_type = OUTPUT_IFMT_2D_FLOAT;"),
    ("M16_dirty_fc_color_format_z16",
     "    d.color_format = FMT6_32_UINT;",
     "    d.color_format = FMT6_16_UNORM;"),
    ("M17_dirty_fc_width_off_by_one",
     "    r.x1 = kA825LrzFcWidthDwords - 1u;",
     "    r.x1 = kA825LrzFcWidthDwords;"),
    ("M18_dirty_fc_pitch_halved",
     "    d.pitch_bytes = kA825LrzFcPitchBytes;",
     "    d.pitch_bytes = kA825LrzFcPitchBytes / 2u;"),
    # --- lint rules
    ("M19_lint_L1_missing_buffer_setup",
     "            if (!saw_buffer) note(A825LrzBeginFinding::MissingBufferSetup, i);",
     "            if (false) note(A825LrzBeginFinding::MissingBufferSetup, i);"),
    ("M20_lint_L2_fc_enable_conflict",
     "                if (fc_enable) note(A825LrzBeginFinding::SlowClearWithFcEnable, i);",
     "                if (false) note(A825LrzBeginFinding::SlowClearWithFcEnable, i);"),
    ("M21_lint_L3_clear_event_required",
     "                if (saw_cntl && !saw_clear_event) {",
     "                if (false && saw_cntl && !saw_clear_event) {"),
    ("M22_lint_L4_dirty_without_slow_clear",
     "            if (steps[i] == A825LrzBeginStep::DirtyFc && !saw_slow_clear) {",
     "            if (false) {"),
    ("M23_lint_L5_flip_before_enable",
     "                if (!saw_flip && saw_buffer) {",
     "                if (false) {"),
    ("M24_lint_L7_disable_needs_zero_view",
     "    if (saw_disable && !saw_zero_view) {",
     "    if (false) {"),
]

HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M25_trace_capacity_one_step",
     "    A825LrzBeginStep steps[16] = {};",
     "    A825LrzBeginStep steps[4] = {};"),
]


def build(td: Path, src: Path, binary: Path) -> subprocess.CompletedProcess:
    # -I td first so the mutated copy of the header shadows the real one
    cmd = FLAGS + ["-I", str(td), str(src), *DEPS, str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        inc = tdp / "pm4_a825"
        inc.mkdir()
        src_copy = tdp / "lrz_begin_a825.cpp"
        hdr_copy = inc / "lrz_begin_a825.hpp"
        src_copy.write_text(original_src)
        hdr_copy.write_text(original_hdr)

        base = tdp / "base"
        b = build(tdp, src_copy, base)
        if b.returncode != 0:
            print(b.stderr[-4000:])
            return 2
        run = subprocess.run([str(base)], capture_output=True, text=True)
        if run.returncode != 0:
            print(run.stdout[-3000:])
            return 2
        print("baseline:", run.stdout.strip().splitlines()[-1])

        survived: list[str] = []

        def run_case(name: str) -> None:
            binp = tdp / name
            res = build(tdp, src_copy, binp)
            if res.returncode != 0:
                print(f"{name}: BUILD ERROR")
                survived.append(name)
                return
            r = subprocess.run([str(binp)], capture_output=True, text=True)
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

        total = len(SRC_MUTATIONS) + len(HDR_MUTATIONS)
        print(f"# {total - len(survived)}/{total} mutations KILLED")
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
