#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for the T2.7 GMEM store/load CP_COND_REG_EXEC predicate bodies.

Each mutation patches one decision of src/store_load_pred_emit_a825.cpp (or the dword-count
helper in its header), rebuilds the module together with tests/pm4_a825_store_load_pred_test.cpp
and expects the golden test to FAIL. A mutation that still passes is reported as SURVIVED, i.e.
the test does not actually pin that decision.

Usage: python3 tools/mutate_store_load_pred.py
Exit code 0 only when every mutation is KILLED.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path("cpp/pm4-a825/src/store_load_pred_emit_a825.cpp")
HDR = Path("cpp/pm4-a825/include/pm4_a825/store_load_pred_emit_a825.hpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_store_load_pred_test.cpp")
IB = Path("cpp/pm4-a825/src/ib_writer_a825.cpp")
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "schema/include",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

# (name, target file, old text, new text)
MUTATIONS: list[tuple[str, Path, str, str]] = [
    ("M01_pred_drop_skip_wait",
     SRC,
     "const uint32_t flags = A6XX_CP_REG_TEST_0_PRED_UPDATE | A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME;",
     "const uint32_t flags = A6XX_CP_REG_TEST_0_PRED_UPDATE;"),
    ("M02_pred_mask_val_swapped",
     SRC,
     "const uint32_t payload[3] = {flags, mask, val};",
     "const uint32_t payload[3] = {flags, val, mask};"),
    ("M03_pred_val_ignored",
     SRC,
     "const uint32_t payload[3] = {flags, mask, val};",
     "const uint32_t payload[3] = {flags, mask, 0u};"),
    ("M04_dwords_off_by_one",
     SRC,
     "const uint32_t payload[2] = {cond_flags, body_dwords};",
     "const uint32_t payload[2] = {cond_flags, body_dwords + 1u};"),
    ("M05_empty_body_not_dropped",
     SRC,
     "if (body_dwords == 0u) return EmitStatus::Ok;\n    if (body_dwords > kA825CondExecDwordsFieldMax)",
     "if (body_dwords > kA825CondExecDwordsFieldMax)"),
    ("M06_load_store_wrong_bit",
     SRC,
     "return emit_cond_exec_bit(writer, A825PredicateBit::LoadStore, body_dwords, body, ctx);",
     "return emit_cond_exec_bit(writer, A825PredicateBit::CbEnabled, body_dwords, body, ctx);"),
    ("M07_fast_store_wrong_bit",
     SRC,
     "return emit_cond_exec_bit(writer, A825PredicateBit::FastStore, body_dwords, body, ctx);",
     "return emit_cond_exec_bit(writer, A825PredicateBit::NoFastStore, body_dwords, body, ctx);"),
    ("M08_pred_flags_extra_skip_wait",
     HDR,
     "static_cast<uint32_t>(CP_COND_REG_EXEC_0_PRED_BIT(pred_bit & 0x1fu));",
     "static_cast<uint32_t>(CP_COND_REG_EXEC_0_PRED_BIT(pred_bit & 0x1fu)) | "
     "static_cast<uint32_t>(CP_COND_REG_EXEC_0_SKIP_WAIT_FOR_ME);"),
    ("M09_outer_bracket_dropped",
     SRC,
     "st = seq_cond_exec_pred(writer, outer, plan.cond_store ? core : 0u);",
     "st = seq_cond_exec_pred(writer, outer, 0u);"),
    ("M10_outer_dwords_drops_slow",
     SRC,
     "? a825_cond_exec_dwords(plan.fast_body_dwords) +\n"
     "                  a825_cond_exec_dwords(plan.slow_body_dwords)",
     "? a825_cond_exec_dwords(plan.fast_body_dwords)"),
    ("M11_fast_bracket_unconditional",
     SRC,
     "plan.fast_path_conditional ? plan.fast_body_dwords : 0u);",
     "plan.fast_body_dwords);"),
    ("M12_slow_path_always_emitted",
     SRC,
     "if (!plan.fast_path_conditional) return EmitStatus::Ok; // Mesa returns here",
     "/* mutated: no early return */"),
    ("M13_slow_bracket_dropped",
     SRC,
     "    // slow path: [NO_FAST_STORE{slow}]\n"
     "    st = seq_cond_exec_pred(writer,\n"
     "                            a825_cond_exec_pred_flags(\n"
     "                                static_cast<uint32_t>(A825PredicateBit::NoFastStore)),\n"
     "                            plan.slow_body_dwords);\n"
     "    if (st != EmitStatus::Ok) return st;\n",
     "    // slow path: bracket dropped by mutation\n"),
    ("M14_validation_fast_zero",
     SRC,
     "if (plan.fast_body_dwords == 0u) return false;               // Mesa returns early",
     "/* mutated: zero fast body accepted */"),
    ("M15_validation_avoid_ccu",
     SRC,
     "if (!plan.gmem_layout_avoid_ccu) return false;           // Mesa asserts AVOID_CCU",
     "/* mutated: avoid_ccu invariant dropped */"),
    ("M16_validation_slow_when_unconditional",
     SRC,
     "if (plan.slow_body_dwords != 0u) return false; // unreachable in Mesa",
     "/* mutated: slow body accepted without FDM */"),
    ("M17_body_count_check_dropped",
     SRC,
     "if (writer.word_count() - before != expect_dwords) return EmitStatus::IoError;",
     "/* mutated: body dword mismatch ignored */"),
    ("M18_budget_short_and_untouched",
     SRC,
     "EmitStatus st = writer.ensure_budget(total);\n"
     "    if (st != EmitStatus::Ok) return st;\n"
     "\n"
     "    /* Body of the outer LOAD_STORE bracket",
     "EmitStatus st = writer.ensure_budget(total - 1u);\n"
     "    if (st != EmitStatus::Ok) return st;\n"
     "\n"
     "    /* Body of the outer LOAD_STORE bracket"),
    ("M19_load_cond_omitted",
     SRC,
     "plan.cond_load ? plan.body_dwords : 0u);",
     "0u);"),
    ("M20_plan_dwords_no_outer",
     HDR,
     "return a825_cond_exec_dwords_if(p.cond_store, fast + slow);",
     "return fast + slow;"),
]


def build_and_run(src_text: str, hdr_text: str, td: Path) -> tuple[bool, str]:
    mod = td / "store_load_pred_emit_a825.cpp"
    mod.write_text(src_text)
    hdr = td / "pm4_a825" / "store_load_pred_emit_a825.hpp"
    hdr.parent.mkdir(exist_ok=True)
    hdr.write_text(hdr_text)
    exe = td / "t"
    cc = FLAGS + ["-I", str(td), str(IB), str(mod), str(TEST), "-o", str(exe)]
    cp = subprocess.run(cc, capture_output=True, text=True)
    if cp.returncode != 0:
        return True, "compile error:\n" + cp.stderr.splitlines()[0]
    rp = subprocess.run([str(exe)], capture_output=True, text=True)
    if rp.returncode == 0:
        return False, "still PASS"
    msg = (rp.stderr.strip().splitlines() or ["no stderr"])[0]
    return True, msg


def main() -> int:
    src_text = SRC.read_text()
    hdr_text = HDR.read_text()
    killed = 0
    print("# T2.7 mutation test: store_load_pred_emit_a825 vs "
          "tests/pm4_a825_store_load_pred_test.cpp")
    for name, target, old, new in MUTATIONS:
        base = src_text if target == SRC else hdr_text
        if base.count(old) != 1:
            print(f"{name}: ANCHOR-MISS count={base.count(old)}")
            return 2
        mutated_src = src_text if target != SRC else src_text.replace(old, new)
        mutated_hdr = hdr_text if target != HDR else hdr_text.replace(old, new)
        with tempfile.TemporaryDirectory() as td:
            ok, msg = build_and_run(mutated_src, mutated_hdr, Path(td))
        if ok:
            killed += 1
            print(f"{name}: KILLED {msg}")
        else:
            print(f"{name}: SURVIVED {msg}")
    total = len(MUTATIONS)
    print(f"# {killed}/{total} mutations KILLED")
    return 0 if killed == total else 1


if __name__ == "__main__":
    sys.exit(main())
