#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.9c: the A825 synchronization packets
(src/sync_emit_a825.cpp) and the queue-level resolve in
(src/ib_patchpoint_a825.cpp::resolve_queue).

Every mutation breaks exactly one decision (a poll selector, a field, an
operand limb, an index, a validation, the qw high limb, the queue traversal
direction or the CB state carry) and must make
tests/pm4_a825_sync_test.cpp FAIL.

Usage: python3 tools/mutate_sync.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SYNC = Path("cpp/pm4-a825/src/sync_emit_a825.cpp")
PATCH = Path("cpp/pm4-a825/src/ib_patchpoint_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_sync_test.cpp")
DEPS = [
    "cpp/pm4-a825/src/ib_writer_a825.cpp",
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

# (name, old, new) on src/sync_emit_a825.cpp
SYNC_MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_operand_index_off_by_one",
     "operand->dword_index = at + 2u;",
     "operand->dword_index = at + 1u;"),
    ("M02_onchip_poll_uses_memory",
     "return CP_WAIT_REG_MEM_0_POLL(POLL_ON_CHIP);",
     "return CP_WAIT_REG_MEM_0_POLL(POLL_MEMORY);"),
    ("M03_memory_poll_uses_onchip",
     "    case A825WaitPoll::Memory:\n        return CP_WAIT_REG_MEM_0_POLL(POLL_MEMORY);",
     "    case A825WaitPoll::Memory:\n        return CP_WAIT_REG_MEM_0_POLL(POLL_ON_CHIP);"),
    ("M04_write_eq_dropped",
     "        CP_WAIT_REG_MEM_0_FUNCTION(WRITE_EQ) | poll_field(plan.poll),",
     "        poll_field(plan.poll),"),
    # NOTE: CP_WAIT_REG_MEM_3_REF / _4_MASK / _5_DELAY_LOOP_CYCLES are identity field macros
    # (shift 0, mask 0xffffffff -- see adreno_pm4.xml.h:2320-2342), so "use the raw value instead of
    # the macro" is an *equivalent* mutant no test can ever kill. The mutations below swap the source
    # values instead, which is the copy-paste bug the macros would actually hide.
    ("M05_ref_mask_swapped",
     "        CP_WAIT_REG_MEM_3_REF(plan.ref),\n        CP_WAIT_REG_MEM_4_MASK(plan.mask),",
     "        CP_WAIT_REG_MEM_3_REF(plan.mask),\n        CP_WAIT_REG_MEM_4_MASK(plan.ref),"),
    ("M06_ref_forced_one",
     "        CP_WAIT_REG_MEM_3_REF(plan.ref),",
     "        CP_WAIT_REG_MEM_3_REF(1u),"),
    ("M07_delay_forced_zero",
     "        CP_WAIT_REG_MEM_5_DELAY_LOOP_CYCLES(plan.delay_loop_cycles),",
     "        CP_WAIT_REG_MEM_5_DELAY_LOOP_CYCLES(0u),"),
    ("M08_operand_high_limb_reuses_low",
     "        static_cast<uint32_t>(addr >> 32),",
     "        static_cast<uint32_t>(addr),"),
    ("M09_null_iova_allowed",
     "    return va != 0u && (va & 3u) == 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;",
     "    return (va & 3u) == 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;"),
    ("M10_unaligned_iova_allowed",
     "    return va != 0u && (va & 3u) == 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;",
     "    return va != 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;"),
    ("M11_onchip_range_unchecked",
     "    return static_cast<uint32_t>(addr) < A825_ONCHIP_ADDR_COUNT;",
     "    return true;"),
    ("M12_reloc_onchip_allowed",
     "    if (plan.poll != A825WaitPoll::Memory) return EmitStatus::InvalidArgument;",
     "    /* mutated: on-chip operand may be relocated */"),
    ("M13_placeholder_not_substituted",
     "    emitted.mem_iova = placeholder_iova;",
     "    /* mutated: final address emitted, nothing to backfill */"),
    ("M14_reloc_not_registered",
     "    return log.add_va_patchpoint(operand.dword_index, plan.mem_iova, placeholder_iova);",
     "    (void)log;\n    return EmitStatus::Ok;"),
    ("M15_wait_ts_dst_dropped",
     "        CP_WAIT_TIMESTAMP_0_WAIT_DST(TS_WAIT_ONCHIP) |\n            CP_WAIT_TIMESTAMP_0_WAIT_VALUE_SRC(TS_WAIT_GE_TIMESTAMP_SUM),",
     "        CP_WAIT_TIMESTAMP_0_WAIT_VALUE_SRC(TS_WAIT_GE_TIMESTAMP_SUM),"),
    ("M16_wait_ts_src_dropped",
     "        CP_WAIT_TIMESTAMP_0_WAIT_DST(TS_WAIT_ONCHIP) |\n            CP_WAIT_TIMESTAMP_0_WAIT_VALUE_SRC(TS_WAIT_GE_TIMESTAMP_SUM),",
     "        CP_WAIT_TIMESTAMP_0_WAIT_DST(TS_WAIT_ONCHIP),"),
    ("M17_wait_ts_high_limb_polluted",
     "        0u,   // (tu_cs_emit_qw), so the high limb is always zero here",
     "        a,"),
    ("M18_write_ts_write_enabled_dropped",
     "            CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) | CP_EVENT_WRITE7_0_WRITE_ENABLED,",
     "            CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT),"),
    ("M19_write_ts_src_dropped",
     "            CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_TIMESTAMP_SUM) |",
     "            /* mutated: WRITE_SRC dropped */"),
    ("M20_modify_op_dropped",
     "        CP_MODIFY_TIMESTAMP_0_ADD(add) | CP_MODIFY_TIMESTAMP_0_OP(MODIFY_TIMESTAMP_ADD_LOCAL),",
     "        CP_MODIFY_TIMESTAMP_0_ADD(add),"),
    ("M21_modify_add_other_allowed",
     "    if (add != 1u) return EmitStatus::InvalidArgument;",
     "    /* mutated: any ADD value accepted */"),
    ("M22_modify_add_zero",
     "CP_MODIFY_TIMESTAMP_0_ADD(add)",
     "CP_MODIFY_TIMESTAMP_0_ADD(0u)"),
]

# (name, old, new) on src/ib_patchpoint_a825.cpp
QUEUE_MUTATIONS: list[tuple[str, str, str]] = [
    ("M23_queue_forward_iteration",
     "    for (uint32_t i = count; i-- > 0;) {",
     "    for (uint32_t i = 0; i < count; ++i) {"),
    ("M24_queue_does_not_carry_cb",
     "        enable_cb = sub.entry_enable_cb;",
     "        (void)sub.entry_enable_cb;"),
    ("M25_queue_ignores_simultaneous",
     "        if (item.simultaneous_use) {",
     "        if (false) {"),
    ("M26_simultaneous_keeps_cb",
     "        if (item.simultaneous_use) {\n            enable_cb = false;\n            local.simultaneous_skipped += 1u;",
     "        if (item.simultaneous_use) {\n            local.simultaneous_skipped += 1u;"),
    ("M27_entry_cb_not_reported",
     "    local.entry_enable_cb = enable_cb;",
     "    local.entry_enable_cb = false;"),
    ("M28_null_item_unchecked",
     "        if (item.writer == nullptr || item.log == nullptr) return EmitStatus::InvalidArgument;",
     "        /* mutated: null item dereferenced */"),
]


def build(sync_src: Path, patch_src: Path, binary: Path) -> subprocess.CompletedProcess:
    cmd = FLAGS + DEPS + [str(patch_src), str(sync_src), str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_sync = SYNC.read_text()
    original_patch = PATCH.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        sync_copy = tdp / "sync_emit_a825.cpp"
        patch_copy = tdp / "ib_patchpoint_a825.cpp"
        sync_copy.write_text(original_sync)
        patch_copy.write_text(original_patch)

        base = tdp / "base"
        b = build(sync_copy, patch_copy, base)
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
            res = build(sync_copy, patch_copy, binp)
            if res.returncode != 0:
                print(f"{name}: KILLED (build error)")
                return
            r = subprocess.run([str(binp)], capture_output=True, text=True)
            print(f"{name}: {'KILLED' if r.returncode != 0 else 'SURVIVED'}")
            if r.returncode == 0:
                survived.append(name)

        for name, old, new in SYNC_MUTATIONS:
            if old not in original_sync:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            sync_copy.write_text(original_sync.replace(old, new, 1))
            run_case(name)
        sync_copy.write_text(original_sync)

        for name, old, new in QUEUE_MUTATIONS:
            if old not in original_patch:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            patch_copy.write_text(original_patch.replace(old, new, 1))
            run_case(name)
        patch_copy.write_text(original_patch)

        total = len(SYNC_MUTATIONS) + len(QUEUE_MUTATIONS)
        print(f"# {total - len(survived)}/{total} mutations KILLED")
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
