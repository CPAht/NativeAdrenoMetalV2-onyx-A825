#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.23: tu_lrz_before_sysmem_br (src/lrz_sysmem_br_a825.cpp + its header).

Three families, all required:
  * emission mutations -- caught by the four goldens (17/27/25/47 dwords), the trace steps or the
    refusal matrix;
  * layout mutations -- the offsets this module reads out of the fast-clear buffer must stay in sync
    with the fd_lrzfc_layout<A8XX> replica that the test re-derives; changing one without the other
    has to fail;
  * lint mutations -- caught only by the hand-built bad-trace cases, because no real emission
    produces a bad trace, so a lint that stopped reporting would otherwise stay invisible.

Usage: python3 tools/mutate_lrz_sysmem_br.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/lrz_sysmem_br_a825.hpp")
SRC = Path("cpp/pm4-a825/src/lrz_sysmem_br_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_lrz_sysmem_br_test.cpp")
DEPS = [
    "cpp/pm4-a825/src/ib_writer_a825.cpp",
    "cpp/pm4-a825/src/lrz_emit_a825.cpp",
    "cpp/pm4-a825/src/vsc_state_emit_a825.cpp",
]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

BASE_FLAGS = ["g++", "-std=c++20", "-O1", "-w"]
MESA_I = [str(MESA)]


def flags(td: Path) -> list[str]:
    # td first: the header mutants live in a shadow tree that must shadow the real include dir.
    return BASE_FLAGS + ["-I", str(td), "-I", "cpp/pm4-a825/include", "-I", str(MESA)]

LAYOUT = Path("cpp/pm4-a825/include/pm4_a825/lrz_layout_a825.hpp")

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    # --- which branch runs at all
    ("M01_reuse_branch_inverted",
     "    if (!plan.reuse_previous_state) {\n        // tu_lrz.cc:752-756",
     "    if (plan.reuse_previous_state) {\n        // tu_lrz.cc:752-756"),
    ("M02_reuse_branch_never",
     "    if (!plan.reuse_previous_state) {\n        // tu_lrz.cc:752-756",
     "    if (true) {\n        // tu_lrz.cc:752-756"),
    ("M03_flip_uses_clear_event",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::Flip);",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::Clear);"),
    ("M04_flip_uses_cache_flush",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::Flip);",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);"),
    ("M05_flip_when_reuse",
     "        st = emit_a825_lrz_event(writer, A825LrzEvent::Flip);\n        if (st != EmitStatus::Ok) return st;",
     "        st = EmitStatus::Ok;\n        if (st != EmitStatus::Ok) return st;"),
    # --- the workaround sequence
    ("M06_cache_clean_dropped",
     "    EmitStatus st = emit_a825_lrz_event(w, A825LrzEvent::CacheClean);",
     "    EmitStatus st = EmitStatus::Ok;"),
    ("M07_cache_clean_is_flip",
     "    EmitStatus st = emit_a825_lrz_event(w, A825LrzEvent::CacheClean);",
     "    EmitStatus st = emit_a825_lrz_event(w, A825LrzEvent::Flip);"),
    ("M08_wfi_dropped",
     "    return emit_pkt7_0(w, CP_WAIT_FOR_IDLE);",
     "    return EmitStatus::Ok;"),
    ("M09_wfi_is_wait_for_me",
     "    return emit_pkt7_0(w, CP_WAIT_FOR_IDLE);",
     "    return emit_pkt7_0(w, CP_WAIT_FOR_ME);"),
    ("M10_wait_for_me_dropped",
     "        st = emit_pkt7_0(writer, CP_WAIT_FOR_ME);",
     "        st = EmitStatus::Ok;"),
    ("M11_cond_exec_ref_wrong",
     "        2u,                                                    // REF",
     "        1u,                                                    // REF"),
    ("M12_cond_exec_if_dwords_short",
     "        kA825LrzBrMemToRegDwords + 1u,                         // if_dwords + 1",
     "        kA825LrzBrMemToRegDwords,                              // if_dwords + 1"),
    ("M13_cond_exec_payload_short",
     "    EmitStatus st = w.pkt7(CP_COND_EXEC, cond, 6u);",
     "    EmitStatus st = w.pkt7(CP_COND_EXEC, cond, 5u);"),
    ("M14_cond_exec_compares_value",
     "        static_cast<uint32_t>(br_cur_buffer_iova & 0xFFFFFFFFu),\n"
     "        static_cast<uint32_t>(br_cur_buffer_iova >> 32),\n"
     "        static_cast<uint32_t>(br_cur_buffer_iova & 0xFFFFFFFFu),",
     "        static_cast<uint32_t>(br_cur_buffer_iova & 0xFFFFFFFFu),\n"
     "        static_cast<uint32_t>(br_cur_buffer_iova >> 32),\n"
     "        static_cast<uint32_t>(value_iova & 0xFFFFFFFFu),"),
    ("M15_nop_skip_short",
     "    return w.pkt7(CP_NOP, zeros, 4u);",
     "    return w.pkt7(CP_NOP, zeros, 3u);"),
    ("M16_nop_is_wait_for_idle",
     "    return w.pkt7(CP_NOP, zeros, 4u);",
     "    return w.pkt7(CP_WAIT_FOR_IDLE, zeros, 4u);"),
    ("M17_cond_exec_reads_else_slot",
     "        const uint64_t if_iova = plan.lrz_fc_iova + plan.offsets.depth_clear_val[1];",
     "        const uint64_t if_iova = plan.lrz_fc_iova + plan.offsets.depth_clear_val[0];"),
    ("M18_cond_exec_compares_else_slot",
     "        st = seq_cond_exec_mem_to_reg(writer, br_iova, if_iova);",
     "        st = seq_cond_exec_mem_to_reg(writer, if_iova, if_iova);"),
    ("M19_else_read_uses_if_slot",
     "        st = seq_mem_to_reg(writer, plan.lrz_fc_iova + plan.offsets.depth_clear_val[0]);",
     "        st = seq_mem_to_reg(writer, plan.lrz_fc_iova + plan.offsets.depth_clear_val[1]);"),
    ("M20_else_read_dropped",
     "        st = seq_mem_to_reg(writer, plan.lrz_fc_iova + plan.offsets.depth_clear_val[0]);",
     "        st = EmitStatus::Ok;"),
    ("M21_br_iova_ignores_offset",
     "        const uint64_t br_iova = plan.lrz_fc_iova + plan.offsets.br_cur_buffer;",
     "        const uint64_t br_iova = plan.lrz_fc_iova + plan.offsets.bv_cur_buffer;"),
    # --- dword accounting
    ("M22_counts_ignore_depth_clear",
     "        if (plan.fast_clear) n += kA825LrzBrDepthClearDwords;",
     "        if (false) n += kA825LrzBrDepthClearDwords;"),
    ("M23_counts_ignore_cache_clean",
     "        n += kA825LrzBrCacheCleanDwords + kA825LrzBrWaitForIdleDwords +",
     "        n += kA825LrzBrWaitForIdleDwords +"),
    ("M24_counts_ignore_wait_for_me",
     "             kA825LrzBrWaitForMeDwords + kA825LrzBrCondExecDwords + kA825LrzBrMemToRegDwords +",
     "             kA825LrzBrCondExecDwords + kA825LrzBrMemToRegDwords +"),
    ("M25_counts_drop_nop",
     "             kA825LrzBrNopSkipDwords + kA825LrzBrMemToRegDwords;",
     "             kA825LrzBrMemToRegDwords;"),
    ("M26_counts_only_one_read",
     "             kA825LrzBrNopSkipDwords + kA825LrzBrMemToRegDwords;",
     "             kA825LrzBrNopSkipDwords + kA825LrzBrMemToRegDwords - kA825LrzBrMemToRegDwords;"),
    ("M27_counts_null_is_zero",
     "    if (!plan.has_lrz_image) return kA825LrzBufferDwords;",
     "    if (!plan.has_lrz_image) return 0u;"),
    ("M28_counts_ignore_flip",
     "        n += kA825LrzBrFlipDwords;",
     "        n += 0u;"),
    # --- refusals / validation
    ("M29_null_branch_dropped",
     "    if (!plan.has_lrz_image) {\n        // Mesa writes the null CRB and nothing else",
     "    if (false) {\n        // Mesa writes the null CRB and nothing else"),
    ("M30_va_alignment_dropped",
     "    return va != 0u && (va & 0x3ull) == 0u && (va >> 49) == 0u;",
     "    return va != 0u && (va >> 49) == 0u;"),
    ("M31_va_size_dropped",
     "    return va != 0u && (va & 0x3ull) == 0u && (va >> 49) == 0u;",
     "    return va != 0u && (va & 0x3ull) == 0u;"),
    ("M32_fc_zero_accepted",
     "        if (!valid_va(plan.lrz_fc_iova)) return EmitStatus::InvalidArgument;",
     "        if ((plan.lrz_fc_iova >> 49) != 0u) return EmitStatus::InvalidArgument;"),
    ("M33_no_budget_check",
     "    EmitStatus st = writer.ensure_budget(total);",
     "    EmitStatus st = EmitStatus::Ok;"),
    # Equivalent by construction: emit_a825_lrz_view_info() re-validates through view_fields_fit()
    # (src/lrz_emit_a825.cpp:18-21), so dropping the same guard here cannot change the result.
    # Proved by compiling the mutant by hand: 122/122 checks still PASS.
    ("M34_view_mip_unchecked_equivalent",
     "            plan.view.base_mip_level > kA825LrzViewMipMax) {",
     "            plan.view.base_mip_level > 0xFFu) {"),
    # --- severity: a finding that stops being fatal stops being a finding
    ("M34b_everything_is_fatal_off",
     "    return finding != A825LrzBrFinding::None;",
     "    return finding == A825LrzBrFinding::None;"),
    # --- lint
    ("M35_lint_ignores_missing_clean",
     "            if (!saw_clean) note(A825LrzBrFinding::MissingCacheClean, i);",
     "            if (false) note(A825LrzBrFinding::MissingCacheClean, i);"),
    ("M36_lint_ignores_read_before_sync",
     "            if (!saw_wait_me) note(A825LrzBrFinding::ReadBeforeSync, i);",
     "            if (false) note(A825LrzBrFinding::ReadBeforeSync, i);"),
    ("M37_lint_ignores_missing_cond",
     "            if (!saw_cond) note(A825LrzBrFinding::ReadWithoutCondExec, i);",
     "            if (false) note(A825LrzBrFinding::ReadWithoutCondExec, i);"),
    ("M38_lint_ignores_missing_nop",
     "            if (!saw_nop) note(A825LrzBrFinding::MissingNopSkip, i);",
     "            if (false) note(A825LrzBrFinding::MissingNopSkip, i);"),
    ("M39_lint_ignores_single_read",
     "    if (reads == 1u) note(A825LrzBrFinding::MissingSecondRead, count - 1u);",
     "    if (reads == 1u) { /* dropped */ }"),
    ("M40_lint_ignores_flip_tail",
     "    if (saw_flip && flip_at + 2u < count) note(A825LrzBrFinding::FlipNotTerminal, flip_at + 2u);",
     "    if (false) note(A825LrzBrFinding::FlipNotTerminal, flip_at + 2u);"),
    ("M41_lint_ignores_second_flip",
     "            if (saw_flip) note(A825LrzBrFinding::FlipNotTerminal, i); // never two flips in one BR",
     "            (void)0; // never two flips in one BR"),
    ("M42_lint_ignores_null_image",
     "    if (saw_null && count > 1u) note(A825LrzBrFinding::WorkaroundOnNullImage, 1u);",
     "    if (false) note(A825LrzBrFinding::WorkaroundOnNullImage, 1u);"),
    ("M43_lint_ignores_depth_after_flip",
     "    if (saw_flip && flip_at + 1u < count && steps[flip_at + 1u] != A825LrzBrStep::DepthClear) {",
     "    if (false && steps[flip_at + 1u] != A825LrzBrStep::DepthClear) {"),
]

# name -> why the mutant cannot change any observable behaviour (must be argued AND shown by hand).
EQUIVALENT: dict[str, str] = {
    "M34_view_mip_unchecked_equivalent":
        "emit_a825_lrz_view_info() re-checks the same field via view_fields_fit() "
        "(src/lrz_emit_a825.cpp:18-21), so the outer guard is redundant defence in depth; "
        "hand-compiled mutant still passes 122/122.",
}

HDR_MUTATIONS: list[tuple[str, str, str, Path]] = [
    # The offsets the emitter reads: the test re-derives them from the layout replica, so a constant
    # that drifts away from the layout has to fail, not silently agree with itself.
    ("H01_br_offsets_fc2_unused",
     "    4096u, 8192u, {8252u, 9280u}, 11272u};", "    4096u, 8192u, {8252u, 9280u}, 12296u};",
     HDR),
    ("H02_br_offsets_depth_clear_val0",
     "    4096u, 8192u, {8252u, 9280u}, 11272u};", "    4096u, 8192u, {9280u, 9280u}, 11272u};",
     HDR),
    ("H03_br_offsets_depth_clear_val1",
     "    4096u, 8192u, {8252u, 9280u}, 11272u};", "    4096u, 8192u, {8252u, 8252u}, 11272u};",
     HDR),
    ("H04_br_offsets_br_cur_buffer",
     "    4096u, 8192u, {8252u, 9280u}, 11272u};", "    4096u, 8192u, {8252u, 9280u}, 10248u};",
     HDR),
    ("H05_br_offsets_metadata",
     "    4096u, 8192u, {8252u, 9280u}, 11272u};", "    4096u, 8196u, {8252u, 9280u}, 11272u};",
     HDR),
    ("H06_layout_fc_block_size_old_value",
     "constexpr uint32_t kA825LrzFcLayoutBytes = 32584u;",
     "constexpr uint32_t kA825LrzFcLayoutBytes = 32576u;",
     LAYOUT),
    ("H07_layout_depth_clear_val0",
     "constexpr uint32_t kA825LrzFcOffsetDepthClearVal0 = 8252u;",
     "constexpr uint32_t kA825LrzFcOffsetDepthClearVal0 = 9280u;",
     LAYOUT),
    ("H08_layout_br_cur_buffer",
     "constexpr uint32_t kA825LrzFcOffsetBrCurBuffer = 11272u;",
     "constexpr uint32_t kA825LrzFcOffsetBrCurBuffer = 10248u;",
     LAYOUT),
    # The per-piece dword counts: the counts, the emission and the accounting all move together, so
    # only a literal pin in the test can catch a wrong number (i.e. a Mesa disagreement).
    ("H09_flip_dwords",
     "constexpr uint32_t kA825LrzBrFlipDwords = 2u;",
     "constexpr uint32_t kA825LrzBrFlipDwords = 3u;", HDR),
    ("H10_depth_clear_dwords",
     "constexpr uint32_t kA825LrzBrDepthClearDwords = 2u;",
     "constexpr uint32_t kA825LrzBrDepthClearDwords = 1u;", HDR),
    ("H11_cache_clean_dwords",
     "constexpr uint32_t kA825LrzBrCacheCleanDwords = 2u;",
     "constexpr uint32_t kA825LrzBrCacheCleanDwords = 1u;", HDR),
    ("H12_cond_exec_dwords",
     "constexpr uint32_t kA825LrzBrCondExecDwords = 7u;",
     "constexpr uint32_t kA825LrzBrCondExecDwords = 6u;", HDR),
    ("H13_mem_to_reg_dwords",
     "constexpr uint32_t kA825LrzBrMemToRegDwords = 4u;",
     "constexpr uint32_t kA825LrzBrMemToRegDwords = 3u;", HDR),
    ("H14_nop_skip_dwords",
     "constexpr uint32_t kA825LrzBrNopSkipDwords = 5u;",
     "constexpr uint32_t kA825LrzBrNopSkipDwords = 4u;", HDR),
]

def cc(obj: Path, src: Path, td: Path) -> None:
    subprocess.run(flags(td) + ["-c", str(src), "-o", str(obj)], check=True)


def link(binary: Path, objs: list[Path]) -> None:
    subprocess.run(["g++"] + [str(o) for o in objs] + ["-o", str(binary)], check=True)


def main() -> int:
    total = len(SRC_MUTATIONS) + len(HDR_MUTATIONS)
    killed = 0
    equivalent: list[str] = []
    failures: list[str] = []

    with tempfile.TemporaryDirectory() as tdname:
        td = Path(tdname)
        hdr_dir = td / "pm4_a825"
        hdr_dir.mkdir(parents=True)

        def write_mutated(src: Path, dst: Path, old: str, new: str) -> bool:
            text = src.read_text()
            if text.count(old) != 1:
                print(f"  ANCHOR MISSING in {src}: {old!r}")
                return False
            dst.write_text(text.replace(old, new))
            return True

        # Baseline: dependency TUs and the test compile once against the real header.
        dep_objs = []
        for d in DEPS:
            o = td / (Path(d).stem + ".o")
            cc(o, Path(d), td)
            dep_objs.append(o)
        base_src = td / "base_src.o"
        cc(base_src, SRC, td)
        test_obj = td / "test.o"
        subprocess.run(flags(td) + [f"-I{TEST.parent}", "-c", str(TEST), "-o",
                                str(test_obj)], check=True)
        link(td / "base", dep_objs + [base_src, test_obj])
        ok = subprocess.run([str(td / "base")], capture_output=True).returncode == 0
        if not ok:
            print("baseline FAILED -- fix the test before mutating")
            return 1

        def run_case(name: str, src: Path, old: str, new: str, mutated_src: Path,
                     hdr_mutated: bool) -> None:
            nonlocal killed
            if not write_mutated(src, mutated_src, old, new):
                failures.append(name + " (anchor missing)")
                return
            try:
                o = td / (name + ".o")
                cc(o, mutated_src, td)
                if hdr_mutated:
                    # the test also includes the header, so it has to be rebuilt against the mutant
                    t = td / (name + "_test.o")
                    subprocess.run(flags(td) + [f"-I{TEST.parent}", "-c", str(TEST), "-o",
                                                str(t)], check=True)
                    t_obj = t
                else:
                    t_obj = test_obj
                b = td / name
                link(b, dep_objs + [o, t_obj])
            except subprocess.CalledProcessError:
                print(f"  KILLED (compile) {name}")
                killed += 1
                return
            r = subprocess.run([str(b)], capture_output=True)
            if r.returncode != 0:
                print(f"  KILLED {name}")
                killed += 1
            else:
                if name in EQUIVALENT:
                    print(f"  EQUIVALENT (proved) {name}")
                    equivalent.append(name)
                else:
                    print(f"  SURVIVED {name}")
                    failures.append(name)

        print(f"== source mutations ({len(SRC_MUTATIONS)}) ==")
        for name, old, new in SRC_MUTATIONS:
            run_case(name, SRC, old, new, td / (name + "_src.cpp"), False)

        print(f"== header mutations ({len(HDR_MUTATIONS)}) ==")
        originals = {p: p.read_text() for p in {HDR, LAYOUT}}
        for name, old, new, hdr in HDR_MUTATIONS:
            body = originals[hdr]
            if body.count(old) != 1:
                print(f"  ANCHOR MISSING in {hdr}: {old!r}")
                failures.append(name + " (anchor missing)")
                continue
            # write the mutant into the -I-shadowing tree under the same relative name
            shadow = td / hdr.relative_to("cpp/pm4-a825/include")
            shadow.parent.mkdir(parents=True, exist_ok=True)
            shadow.write_text(body.replace(old, new))
            try:
                o = td / (name + ".o")
                cc(o, SRC, td)
                t = td / (name + "_test.o")
                subprocess.run(flags(td) + [f"-I{TEST.parent}", "-c", str(TEST), "-o",
                                        str(t)], check=True)
                b = td / name
                link(b, dep_objs + [o, t])
            except subprocess.CalledProcessError:
                print(f"  KILLED (compile) {name}")
                killed += 1
                shadow.unlink()
                continue
            r = subprocess.run([str(b)], capture_output=True)
            if r.returncode != 0:
                print(f"  KILLED {name}")
                killed += 1
            else:
                if name in EQUIVALENT:
                    print(f"  EQUIVALENT (proved) {name}")
                    equivalent.append(name)
                else:
                    print(f"  SURVIVED {name}")
                    failures.append(name)
            shadow.unlink()

    print(f"# {killed}/{total} mutations KILLED, {len(equivalent)} proved equivalent")
    for name in equivalent:
        print(f"# equivalent: {name} -- {EQUIVALENT[name]}")
    if failures:
        print("survivors/anchors: " + ", ".join(failures))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
