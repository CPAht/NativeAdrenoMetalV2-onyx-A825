#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for the T2.9b patchpoint / control-point machinery
(src/ib_patchpoint_a825.cpp) and the one writer primitive it depends on
(src/ib_writer_a825.cpp::patch_u32).

Every mutation breaks exactly one decision (a recorded index, a patch/original
value, a resolve branch, the CB_ENABLED/BARRIER state transitions, a pop rule, a
VA limb, a CP_NOP header, a refusal) and must make
tests/pm4_a825_patchpoint_test.cpp FAIL.

Usage: python3 tools/mutate_patchpoint.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path("cpp/pm4-a825/src/ib_patchpoint_a825.cpp")
WRITER = Path("cpp/pm4-a825/src/ib_writer_a825.cpp")
HDR = Path("cpp/pm4-a825/include/pm4_a825/ib_patchpoint_a825.hpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_patchpoint_test.cpp")
BASE_DEPS = [
    "cpp/pm4-a825/src/ib_validate_a825.cpp",
    "cpp/pm4-a825/src/vsc_state_emit_a825.cpp",
    "cpp/pm4-a825/src/resource_list_emit_a825.cpp",
]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "schema/include",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

# (name, old, new) applied to src/ib_patchpoint_a825.cpp
MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_patchpoint_index_off_by_one",
     "    return log->add_value_patchpoint(before + 1u, thread_value(A825Thread::Br, false),",
     "    return log->add_value_patchpoint(before, thread_value(A825Thread::Br, false),"),
    ("M02_patch_value_keeps_cb_disable",
     "    return log->add_value_patchpoint(before + 1u, thread_value(A825Thread::Br, false),",
     "    return log->add_value_patchpoint(before + 1u, thread_value(A825Thread::Br, true),"),
    ("M03_original_value_drops_cb_disable",
     "                                     thread_value(A825Thread::Br, true));",
     "                                     thread_value(A825Thread::Br, false));"),
    ("M04_records_when_force_disable",
     "    const bool record = (log != nullptr) && !plan.force_disable_cb;",
     "    const bool record = (log != nullptr);"),
    ("M05_one_time_submit_branch_removed",
     "            if (!enable_cb && one_time_submit) {",
     "            if (false && one_time_submit) {"),
    ("M06_patch_and_original_swapped",
     "            const bool use_patch = enable_cb;",
     "            const bool use_patch = !enable_cb;"),
    ("M07_cb_enabled_does_not_raise_flag",
     "            enable_cb = true;\n            local.skipped += 1u;",
     "            local.skipped += 1u;"),
    ("M08_barrier_does_not_clear_flag",
     "            enable_cb = false;\n            local.skipped += 1u;",
     "            local.skipped += 1u;"),
    ("M09_barrier_info_pops_through_cb_enabled",
     "    while (!points_.empty() && points_.back().type != A825ControlPointType::CbEnabled) {",
     "    while (!points_.empty()) {"),
    ("M10_barrier_info_appends_nothing",
     "    A825ControlPoint p;\n    p.type = A825ControlPointType::Barrier;\n    points_.push_back(p);\n}",
     "}"),
    ("M11_va64_high_limb_reuses_low",
     "                const EmitStatus hi =\n                    writer.patch_u32(p.dword_index + 1u, static_cast<uint32_t>(v >> 32));",
     "                const EmitStatus hi =\n                    writer.patch_u32(p.dword_index + 1u, static_cast<uint32_t>(v));"),
    ("M12_va64_high_limb_unchecked",
     "                if (hi != EmitStatus::Ok) return hi;",
     "                (void)hi;"),
    ("M13_disable_header_declares_zero_payload",
     "    const uint32_t disable_patch = pm4_pkt7_hdr(static_cast<uint8_t>(CP_NOP),\n"
     "                                                static_cast<uint16_t>(dwords));",
     "    const uint32_t disable_patch = pm4_pkt7_hdr(static_cast<uint8_t>(CP_NOP), 0u);"),
    ("M14_enabled_by_default_ignored",
     "    if (!enabled_by_default) {",
     "    if (true) {"),
    ("M15_region_dwords_off_by_one",
     "    const uint32_t dwords = writer.dword_index() - region.header_index - 1u;",
     "    const uint32_t dwords = writer.dword_index() - region.header_index;"),
    ("M16_region_overrun_allowed",
     "    if (dwords > region.reserved_dwords) return EmitStatus::OutOfCapacity;",
     "    /* mutated: overrun allowed */"),
    ("M17_zero_reserve_allowed",
     "    if (reserved_dwords == 0u) return EmitStatus::InvalidArgument;",
     "    /* mutated: zero reserve allowed */"),
    ("M18_empty_region_allowed",
     "    if (dwords == 0u || dwords >= 0x7FFFu) return EmitStatus::InvalidArgument;",
     "    if (dwords >= 0x7FFFu) return EmitStatus::InvalidArgument;"),
    ("M19_barrier_counted_as_patchpoint",
     "        if (p.type == A825ControlPointType::Patchpoint) ++n;",
     "        ++n;"),
]

# (name, old, new) applied to a copy of src/ib_writer_a825.cpp
WRITER_MUTATIONS: list[tuple[str, str, str]] = [
    ("M20_patch_u32_bounds_unchecked",
     "    if (dword_index >= words_.size()) return EmitStatus::InvalidArgument;\n    words_[dword_index] = value;",
     "    if (dword_index >= words_.size()) return EmitStatus::Ok;\n    if (dword_index < words_.size()) words_[dword_index] = value;"),
]


def build(tdp: Path, patch_src: Path, writer_src: Path, extra_includes: list[Path],
          binary: Path) -> subprocess.CompletedProcess:
    cmd = FLAGS[:2] + [f"-I{p}" for p in extra_includes] + FLAGS[2:]
    cmd += [str(writer_src), *BASE_DEPS, str(patch_src), str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_writer = WRITER.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        # Mutations are applied to copies, never to the working tree.
        src_copy = tdp / "ib_patchpoint_a825.cpp"
        src_copy.write_text(original_src)
        writer_copy = tdp / "ib_writer_a825.cpp"
        writer_copy.write_text(original_writer)

        base_bin = tdp / "base"
        b = build(tdp, src_copy, writer_copy, [], base_bin)
        if b.returncode != 0:
            print(b.stderr[-4000:])
            return 2
        run = subprocess.run([str(base_bin)], capture_output=True, text=True)
        if run.returncode != 0:
            print(run.stdout[-2000:])
            return 2
        print("baseline:", run.stdout.strip())

        survived: list[str] = []

        def run_case(name: str, patch_src: Path, writer_src: Path,
                     extra_includes: list[Path]) -> None:
            binp = tdp / name
            res = build(tdp, patch_src, writer_src, extra_includes, binp)
            if res.returncode != 0:
                print(f"{name}: KILLED (build error)")
                return
            r = subprocess.run([str(binp)], capture_output=True, text=True)
            print(f"{name}: {'KILLED' if r.returncode != 0 else 'SURVIVED'}")
            if r.returncode == 0:
                survived.append(name)

        for name, old, new in MUTATIONS:
            if old not in original_src:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original_src.replace(old, new, 1))
            run_case(name, src_copy, writer_copy, [])
        src_copy.write_text(original_src)

        for name, old, new in WRITER_MUTATIONS:
            if old not in original_writer:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            writer_copy.write_text(original_writer.replace(old, new, 1))
            run_case(name, src_copy, writer_copy, [])
        writer_copy.write_text(original_writer)

        # Header mutations go through a copied include tree so the working tree stays untouched.
        hdr_old = "constexpr uint32_t A825_THREAD_BR_PATCHPOINT_DWORDS = 2u;"
        hdr_new = "constexpr uint32_t A825_THREAD_BR_PATCHPOINT_DWORDS = 1u;"
        inc = tdp / "inc/pm4_a825"
        inc.mkdir(parents=True)
        if hdr_old in original_hdr:
            (inc / HDR.name).write_text(original_hdr.replace(hdr_old, hdr_new, 1))
            run_case("M21_patchpoint_width_changed", src_copy, writer_copy, [tdp / "inc"])
        else:
            print("M21_patchpoint_width_changed: ANCHOR MISSING")
            survived.append("M21_patchpoint_width_changed")

        total = len(MUTATIONS) + len(WRITER_MUTATIONS) + 1
        print(f"# {total - len(survived)}/{total} mutations KILLED")
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
