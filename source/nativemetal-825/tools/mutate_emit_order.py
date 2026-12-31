#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for the fragment load-order lint (src/emit_order_a825.cpp).

The lint has exactly four decisions: which events count as binds, which preceding bind is
"nearest", whether a later graphics bind kills the load, and whether a re-emitted load repairs
it. Each mutation weakens one of them and must make tests/pm4_a825_emit_order_test.cpp FAIL.
A survivor means the test does not actually pin that decision.

Usage: python3 tools/mutate_emit_order.py
Exit code 0 only when every mutation is KILLED.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path("cpp/pm4-a825/src/emit_order_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_emit_order_test.cpp")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w", "-fsanitize=address,undefined",
    "-I", "cpp/pm4-a825/include",
]

MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_compute_bind_not_a_bind",
     "return e == A825EmitEvent::BindGraphics || e == A825EmitEvent::BindCompute;",
     "return e == A825EmitEvent::BindGraphics;"),
    ("M02_any_event_is_a_bind",
     "return e == A825EmitEvent::BindGraphics || e == A825EmitEvent::BindCompute;",
     "return true;"),
    ("M03_no_preceding_bind_allowed",
     "if (!has_prev_bind) {",
     "if (has_prev_bind) {"),
    ("M04_compute_bind_after_check_inverted",
     "} else if (prev_bind != A825EmitEvent::BindGraphics) {",
     "} else if (prev_bind == A825EmitEvent::BindGraphics) {"),
    ("M05_later_bind_search_empty",
     "for (std::size_t j = i + 1; j < count; ++j) {\n                if (events[j] == A825EmitEvent::BindGraphics) {",
     "for (std::size_t j = i + 1; j < i; ++j) {\n                if (events[j] == A825EmitEvent::BindGraphics) {"),
    ("M06_later_bind_ignored",
     "if (next_bind != count) {",
     "if (next_bind == count) {"),
    ("M07_reestablish_search_range",
     "for (std::size_t j = i + 1; j < next_bind; ++j) {",
     "for (std::size_t j = i + 1; j < i; ++j) {"),
    ("M08_superseded_and_dropped_swapped",
     "finding = re_established ? A825OrderFinding::FsLoadSupersededByBind\n"
     "                                         : A825OrderFinding::FsLoadDroppedByBind;",
     "finding = re_established ? A825OrderFinding::FsLoadDroppedByBind\n"
     "                                         : A825OrderFinding::FsLoadSupersededByBind;"),
    ("M09_dropped_not_fatal",
     "    case A825OrderFinding::FsLoadDroppedByBind:\n        return true;",
     "    case A825OrderFinding::FsLoadDroppedByBind:\n        return false;"),
    ("M10_warning_counted_as_fatal",
     "        if (a825_order_finding_is_fatal(finding)) {\n"
     "            report.fatal++;\n"
     "        } else {\n"
     "            report.warnings++;\n"
     "        }",
     "        report.fatal++;\n        report.warnings++;"),
    ("M11_first_finding_overwritten",
     "if (report.first_finding == A825OrderFinding::None) {",
     "if (true) {"),
    ("M12_null_guard_dropped",
     "if (events == nullptr || count == 0) {",
     "if (count == 0) {"),
    ("M13_wrong_stage_linted",
     "if (events[i] != A825EmitEvent::LoadStateFragment) {",
     "if (events[i] != A825EmitEvent::LoadStateVertex) {"),
    ("M14_fs_load_counter_doubled",
     "report.fs_loads++;",
     "report.fs_loads += 2;"),
    ("M15_prev_bind_skips_index_zero",
     "for (std::size_t j = i; j-- > 0;) {",
     "for (std::size_t j = i; j-- > 1;) {"),
]


def build_source(source: Path, binary: Path) -> subprocess.CompletedProcess:
    return subprocess.run(FLAGS + [str(source), str(TEST), "-o", str(binary)],
                          capture_output=True, text=True)


def main() -> int:
    with tempfile.TemporaryDirectory() as td:
        baseline = Path(td) / "baseline"
        built = build_source(SRC, baseline)
        if built.returncode != 0:
            print("baseline build failed:\n" + built.stderr[-4000:])
            return 2
        ran = subprocess.run([str(baseline)], capture_output=True, text=True)
        if ran.returncode != 0:
            print("baseline test failed:\n" + ran.stdout[-2000:])
            return 2
        print("baseline:", ran.stdout.strip())

        # Mutations are applied to a copy inside the temp dir, never to the working tree.
        original = SRC.read_text()
        src_copy = Path(td) / SRC.name
        src_copy.write_text(original)
        survived: list[str] = []
        for name, old, new in MUTATIONS:
            if old not in original:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original.replace(old, new, 1))
            binary = Path(td) / name
            res = build_source(src_copy, binary)
            if res.returncode != 0:
                print(f"{name}: KILLED (build error)")
                continue
            run = subprocess.run([str(binary)], capture_output=True, text=True,
                                 timeout=60)
            if run.returncode != 0:
                print(f"{name}: KILLED")
            else:
                print(f"{name}: SURVIVED")
                survived.append(name)
        src_copy.write_text(original)

        total = len(MUTATIONS)
        print(f"# {total - len(survived)}/{total} mutations KILLED")
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
