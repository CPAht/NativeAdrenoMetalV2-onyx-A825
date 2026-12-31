#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for the T2.9 CP_RESOURCE_LIST emitter (src/resource_list_emit_a825.cpp).

Every mutation breaks exactly one decision (a limb, a flag bit, a refusal, the opcode, the
declared payload size, or the tu_lrz_cb_begin ordering) and must make
tests/pm4_a825_resource_list_test.cpp FAIL.

Usage: python3 tools/mutate_resource_list.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path("cpp/pm4-a825/src/resource_list_emit_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_resource_list_test.cpp")
DEPS = [
    "cpp/pm4-a825/src/ib_writer_a825.cpp",
    "cpp/pm4-a825/src/ib_validate_a825.cpp",
]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "schema/include",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_bv_count_literal",
     "        payload[0] = 1u; /* BV count: plain literal in Mesa (tu_lrz.cc:497) */",
     "        payload[0] = 2u; /* BV count */"),
    ("M02_bv_write_flag_dropped",
     "    if (res.write) v |= CP_BV_RESOURCE_0_WRITE;  // bit0",
     "    /* mutated: WRITE flag dropped */"),
    ("M03_bv_encoding_dropped",
     "    v |= CP_BV_RESOURCE_0_ENCODING(static_cast<cp_bv_resource_encoding>(res.encoding));",
     "    /* mutated: ENCODING dropped */"),
    ("M04_bv_limbs_swapped",
     "        payload[1] = static_cast<uint32_t>(v);\n"
     "        payload[2] = static_cast<uint32_t>(v >> 32);",
     "        payload[2] = static_cast<uint32_t>(v);\n"
     "        payload[1] = static_cast<uint32_t>(v >> 32);"),
    ("M05_br_count_field_zero",
     "        uint32_t br_word = CP_RESOURCE_LIST_BR_0_BR_COUNT(1u);",
     "        uint32_t br_word = CP_RESOURCE_LIST_BR_0_BR_COUNT(0u);"),
    ("M06_br_overflow_dropped",
     "        if (plan.br_overflow) br_word |= CP_RESOURCE_LIST_BR_0_OVERFLOW;",
     "        /* mutated: OVERFLOW dropped */"),
    ("M07_br_onchip_dropped",
     "            br_word |= CP_RESOURCE_LIST_BR_0_OVERFLOW_ONCHIP_ADDR(plan.br_overflow_onchip_addr);",
     "            (void)plan.br_overflow_onchip_addr; /* mutated: ONCHIP dropped */"),
    ("M08_br_limbs_swapped",
     "        payload[2] = static_cast<uint32_t>(plan.br->iova);\n"
     "        payload[3] = static_cast<uint32_t>(plan.br->iova >> 32);",
     "        payload[3] = static_cast<uint32_t>(plan.br->iova);\n"
     "        payload[2] = static_cast<uint32_t>(plan.br->iova >> 32);"),
    ("M09_shape_exclusivity_dropped",
     "    if (plan.bv_count + plan.br_count != 1u) return false;",
     "    if (plan.bv_count + plan.br_count < 1u) return false;"),
    ("M10_bv_odd_iova_allowed",
     "        if ((plan.bv->iova & 1u) != 0u) return EmitStatus::InvalidArgument;",
     "        /* mutated: odd BV iova allowed */"),
    ("M11_bv_address_limit_dropped",
     "        if (plan.bv->iova >= kBvAddressLimit) return EmitStatus::InvalidArgument;",
     "        /* mutated: BV iova may reach the encoding bits */"),
    ("M12_br_alignment_dropped",
     "    if (plan.br_count != 0u && (plan.br->iova & 3u) != 0u) return EmitStatus::InvalidArgument;",
     "    /* mutated: BR alignment unchecked */"),
    ("M13_onchip_without_overflow_allowed",
     "    if (plan.br_overflow_onchip && !plan.br_overflow) return false;",
     "    /* mutated: on-chip without OVERFLOW allowed */"),
    ("M14_onchip_addr_width_unchecked",
     "    if (plan.br_overflow_onchip && plan.br_overflow_onchip_addr > 7u) return false;",
     "    /* mutated: 3-bit on-chip field not bounded */"),
    ("M15_opcode_changed",
     "constexpr uint8_t kCpResourceList = 24u;",
     "constexpr uint8_t kCpResourceList = 25u;"),
    ("M17_cb_begin_lrz_encoding_direct",
     "        bv.encoding = A825BvEncoding::Lrz;",
     "        bv.encoding = A825BvEncoding::Direct;"),
    ("M18_cb_begin_reuse_flag_dropped",
     "        bv.write = true;",
     "        bv.write = false;"),
]


def build(src: Path, extra_includes: list[Path], binary: Path) -> subprocess.CompletedProcess:
    cmd = FLAGS[:2] + [f"-I{p}" for p in extra_includes] + FLAGS[2:]
    cmd += DEPS + [str(src), str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    header = Path("cpp/pm4-a825/include/pm4_a825/resource_list_emit_a825.hpp")
    original_src = SRC.read_text()
    original_hdr = header.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        # Mutations are applied to copies, never to the working tree.
        src_copy = tdp / "resource_list_emit_a825.cpp"
        src_copy.write_text(original_src)
        base = tdp / "base"
        b = build(src_copy, [], base)
        if b.returncode != 0:
            print(b.stderr[-4000:])
            return 2
        run = subprocess.run([str(base)], capture_output=True, text=True)
        if run.returncode != 0:
            print(run.stdout[-2000:])
            return 2
        print("baseline:", run.stdout.strip())

        survived: list[str] = []

        def run_case(name: str, argv: list[str]) -> None:
            binp = tdp / name
            res = build(src_copy, argv, binp)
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
            run_case(name, [])
        src_copy.write_text(original_src)

        hdr_old = "constexpr uint32_t A825_RESOURCE_LIST_PAYLOAD_DWORDS = 4u;"
        hdr_new = "constexpr uint32_t A825_RESOURCE_LIST_PAYLOAD_DWORDS = 3u;"
        if hdr_old in original_hdr:
            inc = tdp / "inc/pm4_a825"
            inc.mkdir(parents=True)
            (inc / header.name).write_text(original_hdr.replace(hdr_old, hdr_new, 1))
            run_case("M19_payload_size_changed", [tdp / "inc"])
        else:
            print("M19_payload_size_changed: ANCHOR MISSING")
            survived.append("M19_payload_size_changed")

        total = len(MUTATIONS) + 1
        print(f"# {total - len(survived)}/{total} mutations KILLED")
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
