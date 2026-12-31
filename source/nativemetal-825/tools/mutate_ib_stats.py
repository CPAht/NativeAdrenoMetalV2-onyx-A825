#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.11: the A825 IB statistics walker (src/ib_stats_a825.cpp + its header).

Each mutation breaks one decision -- a type predicate, a parity bit position or constant, a length
limb, an attribution rule, a refusal bound, an aggregate -- and must make
tests/pm4_a825_ib_stats_test.cpp FAIL.

Usage: python3 tools/mutate_ib_stats.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/ib_stats_a825.hpp")
SRC = Path("cpp/pm4-a825/src/ib_stats_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_ib_stats_test.cpp")
DEPS = ["cpp/pm4-a825/src/ib_writer_a825.cpp"]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "schema/include",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_parity_fold_shift5",
     "const uint32_t folded = 0xfu & (val ^ (val >> 4) ^ (val >> 8) ^ (val >> 12) ^ (val >> 16) ^",
     "const uint32_t folded = 0xfu & (val ^ (val >> 5) ^ (val >> 8) ^ (val >> 12) ^ (val >> 16) ^"),
    ("M02_parity_constant",
     "    return (0x9669u >> folded) & 1u;",
     "    return (0x9668u >> folded) & 1u;"),
    ("M03_type0_mask",
     "bool a825_pkt_is_type0(uint32_t hdr) { return (hdr & 0xC0000000u) == 0u; }",
     "bool a825_pkt_is_type0(uint32_t hdr) { return (hdr & 0xE0000000u) == 0u; }"),
    ("M04_type2_as_range",
     "bool a825_pkt_is_type2(uint32_t hdr) { return hdr == 0x80000000u; }",
     "bool a825_pkt_is_type2(uint32_t hdr) { return (hdr & 0xFF000000u) == 0x80000000u; }"),
    ("M05_type3_payload_mask",
     "return ((hdr & 0xC0000000u) == 0xC0000000u) && ((hdr & 0x80FEu) == 0u);",
     "return ((hdr & 0xC0000000u) == 0xC0000000u) && ((hdr & 0x80FFu) == 0u);"),
    ("M06_type4_offset_mask",
     "uint32_t a825_type4_offset(uint32_t hdr) { return (hdr >> 8) & 0x7FFFFu; }",
     "uint32_t a825_type4_offset(uint32_t hdr) { return (hdr >> 8) & 0x3FFFFu; }"),
    ("M07_type4_size_mask",
     "uint32_t a825_type4_size(uint32_t hdr) { return hdr & 0x7Fu; }",
     "uint32_t a825_type4_size(uint32_t hdr) { return hdr & 0x3Fu; }"),
    ("M08_type7_opcode_mask",
     "uint32_t a825_type7_opcode(uint32_t hdr) { return (hdr >> 16) & 0x7Fu; }",
     "uint32_t a825_type7_opcode(uint32_t hdr) { return (hdr >> 16) & 0xFFu; }"),
    ("M09_type7_size_mask",
     "uint32_t a825_type7_size(uint32_t hdr) { return hdr & 0x3FFFu; }",
     "uint32_t a825_type7_size(uint32_t hdr) { return hdr & 0x1FFFu; }"),
    ("M10_type4_offset_parity_bit",
     "           (((hdr >> 27) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type4_offset(hdr))) &&",
     "           (((hdr >> 26) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type4_offset(hdr))) &&"),
    ("M11_type7_opcode_parity_bit",
     "           (((hdr >> 23) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type7_opcode(hdr))) &&",
     "           (((hdr >> 22) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type7_opcode(hdr))) &&"),
    ("M12_type7_size_parity_bit",
     "           (((hdr >> 15) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type7_size(hdr)));",
     "           (((hdr >> 14) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type7_size(hdr)));"),
    ("M13_type4_offset_parity_tautology",
     "           (((hdr >> 27) & 0x1u) == a825_pm4_calc_odd_parity_bit(a825_type4_offset(hdr))) &&",
     "           (((hdr >> 27) & 0x1u) == ((hdr >> 27) & 0x1u)) &&"),
    ("M14_type7_reserved_nibble_dropped",
     "    return ((hdr & 0xF0000000u) == 0x70000000u) && ((hdr & 0x0F000000u) == 0u) &&",
     "    return ((hdr & 0xF0000000u) == 0x70000000u) &&"),
    ("M15_type0_total_no_plus_one",
     "uint32_t a825_type0_total_dwords(uint32_t hdr) { return ((hdr >> 16) & 0x3FFFu) + 1u; }",
     "uint32_t a825_type0_total_dwords(uint32_t hdr) { return ((hdr >> 16) & 0x3FFFu); }"),
    # M16/M17 used to target the type-3 length/opcode decoders; those are gone, because the walker
    # refuses type-3 before decoding either field. They now target the sum cross-check and the
    # context-bank lower bound instead.
    ("M16_sum_check_kinds_truncated",
     "    for (uint32_t k = 0; k < kA825PktKindCount; ++k) sum += stats.dwords[k];",
     "    for (uint32_t k = 0; k < kA825PktKindCount - 1u; ++k) sum += stats.dwords[k];"),
    ("M17_context_range_lower",
     "            if (identifier >= 0x8000u && identifier <= 0xBFFFu) s.type4_context_value_dwords += values;",
     "            if (identifier >= 0x0001u && identifier <= 0xBFFFu) s.type4_context_value_dwords += values;"),
    # M18/M19 remove the "+ 1" of the header dword. For a zero-payload packet that yields a
    # zero-length step, so the walker spins: the runner treats that timeout as a kill.
    ("M18_type4_total_no_plus_one",
     "            total = static_cast<std::size_t>(a825_type4_size(hdr)) + 1u;",
     "            total = static_cast<std::size_t>(a825_type4_size(hdr));"),
    ("M19_type7_total_no_plus_one",
     "            total = static_cast<std::size_t>(a825_type7_size(hdr)) + 1u;",
     "            total = static_cast<std::size_t>(a825_type7_size(hdr));"),
    ("M20_nop_not_padding",
     "            if (identifier == 16u) s.padding_dwords += total; /* CP_NOP */",
     "            if (identifier == 17u) s.padding_dwords += total; /* CP_NOP */"),
    ("M21_crb_opcode_off_by_one",
     "            if (identifier == 92u) s.crb_payload_dwords += total - 1u; /* CP_CONTEXT_REG_BUNCH */",
     "            if (identifier == 91u) s.crb_payload_dwords += total - 1u; /* CP_CONTEXT_REG_BUNCH */"),
    ("M22_context_range_upper",
     "            if (identifier >= 0x8000u && identifier <= 0xBFFFu) s.type4_context_value_dwords += values;",
     "            if (identifier >= 0x8000u && identifier <= 0xFFFFu) s.type4_context_value_dwords += values;"),
    ("M23_truncation_off_by_one",
     "        if (total > word_count - i) {",
     "        if (total > word_count - 1u) {"),
    ("M24_max_packet_last_wins",
     "        s.max_packet_dwords = std::max(s.max_packet_dwords, total);",
     "        s.max_packet_dwords = total;"),
    ("M25_sum_check_weakened",
     "    if (sum != stats.total_dwords) {",
     "    if (sum < stats.total_dwords) {"),
    ("M26_outside_pass_is_pass_sum",
     "    s.outside_pass_dwords = s.total_dwords - pass_sum;",
     "    s.outside_pass_dwords = pass_sum;"),
    ("M27_pass_order_check_inverted",
     "        if (begin < previous_end || end > s.total_dwords) {",
     "        if (begin > previous_end || end > s.total_dwords) {"),
    ("M28_line_ctx4_slot_uses_crb",
     "                  stats.segment_count, stats.pass_count, stats.type4_context_value_dwords,\n                  stats.crb_payload_dwords);",
     "                  stats.segment_count, stats.pass_count, stats.crb_payload_dwords,\n                  stats.type4_context_value_dwords);"),
    ("M29_detail_crb_pairs_halved_twice",
     "                  stats.crb_payload_dwords, stats.crb_payload_dwords / 2u);",
     "                  stats.crb_payload_dwords, stats.crb_payload_dwords / 4u);"),
    ("M30_opcode_name_wrong",
     "    /* 0x46 */ \"CP_EVENT_WRITE7\", /* also CP_EVENT_WRITE */",
     "    /* 0x46 */ \"CP_WAIT_FOR_IDLE\","),
    ("M31_detail_sort_ascending",
     "            return stats.type7_opcode_dwords[a] > stats.type7_opcode_dwords[b];",
     "            return stats.type7_opcode_dwords[a] < stats.type7_opcode_dwords[b];"),
]

HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M32_max_stat_passes_one",
     "constexpr uint32_t kA825MaxStatPasses = 32u;",
     "constexpr uint32_t kA825MaxStatPasses = 1u;"),
    ("M33_max_stat_segments_one",
     "constexpr uint32_t kA825MaxStatSegments = 32u;",
     "constexpr uint32_t kA825MaxStatSegments = 1u;"),
]


def compile_and_run(src_text: str, hdr_text: str | None, td: Path) -> tuple[bool, str]:
    src = td / "ib_stats_a825.cpp"
    src.write_text(src_text)
    flags = list(FLAGS)
    if hdr_text is not None:
        shadow = td / "shadow"
        (shadow / "pm4_a825").mkdir(parents=True, exist_ok=True)
        (shadow / "pm4_a825" / "ib_stats_a825.hpp").write_text(hdr_text)
        flags = ["g++", "-std=c++20", "-O1", "-w", "-I", str(shadow), "-I", "schema/include",
                 "-I", "cpp/pm4-a825/include", "-I", str(MESA)]
    binary = td / "mutant"
    build = subprocess.run(flags + [str(src)] + DEPS + [str(TEST), "-o", str(binary)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        return False, "compile-error"
    # A mutant that decodes a zero-length packet makes the walker spin instead of fail, which is a
    # behaviour change all the same: treat a timeout as KILLED, not as a hang to wait out.
    try:
        run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    except subprocess.TimeoutExpired:
        return False, "timeout"
    return run.returncode == 0, (build.stdout + build.stderr + run.stdout + run.stderr)


def main() -> int:
    base_src = SRC.read_text()
    base_hdr = HDR.read_text()
    survivors: list[str] = []
    killed = 0
    total = len(SRC_MUTATIONS) + len(HDR_MUTATIONS)
    with tempfile.TemporaryDirectory() as td_name:
        td = Path(td_name)
        ok, detail = compile_and_run(base_src, None, td)
        if not ok:
            print("baseline does not pass; refusing to mutate", file=sys.stderr)
            print(detail[-2000:], file=sys.stderr)
            return 2
        for name, old, new in SRC_MUTATIONS:
            if base_src.count(old) != 1:
                print(f"{name}: pattern not unique/found ({base_src.count(old)})", file=sys.stderr)
                return 2
            ok, detail = compile_and_run(base_src.replace(old, new, 1), None, td)
            status = "SURVIVED" if ok else "KILLED"
            if ok:
                survivors.append(name)
            else:
                killed += 1
            print(f"{status} {name}")
        for name, old, new in HDR_MUTATIONS:
            if base_hdr.count(old) != 1:
                print(f"{name}: pattern not unique/found ({base_hdr.count(old)})", file=sys.stderr)
                return 2
            ok, detail = compile_and_run(base_src, base_hdr.replace(old, new, 1), td)
            status = "SURVIVED" if ok else "KILLED"
            if ok:
                survivors.append(name)
            else:
                killed += 1
            print(f"{status} {name}")

    print(f"\n{killed}/{total} KILLED")
    if survivors:
        print("survivors: " + ", ".join(survivors))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
