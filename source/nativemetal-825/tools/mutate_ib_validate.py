#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for the T2.8 structural PM4 validator (src/ib_validate_a825.cpp).

Each mutation weakens exactly one decision of the validator (a bound, a parity bit, the
rebuild-and-compare, the truncation/capacity checks) and must make
tests/pm4_a825_ib_validate_test.cpp FAIL. A surviving mutation means the test does not actually
pin that decision.

Usage: python3 tools/mutate_ib_validate.py
Exit code 0 only when every mutation is KILLED.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path("cpp/pm4-a825/src/ib_validate_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_ib_validate_test.cpp")
IB = Path("cpp/pm4-a825/src/ib_writer_a825.cpp")
PRED = Path("cpp/pm4-a825/src/store_load_pred_emit_a825.cpp")
VSC = Path("cpp/pm4-a825/src/vsc_state_emit_a825.cpp")
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "schema/include",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_type4_count_bound",
     "if (reg > 0x3ffffu || count == 0u || count > 127u) return 0u;",
     "if (reg > 0x3ffffu || count == 0u || count > 128u) return 0u;"),
    ("M02_type4_reg_bound",
     "if (reg > 0x3ffffu || count == 0u || count > 127u) return 0u;",
     "if (reg > 0x7ffffu || count == 0u || count > 127u) return 0u;"),
    ("M03_type4_wrap_check_dropped",
     "if (count - 1u > 0x3ffffu - reg) return 0u; /* the register sequence must not wrap */",
     "/* mutated: register sequence wrap allowed */"),
    ("M04_type4_count_parity_dropped",
     "return 0x40000000u | count | (odd_bit(count) << 7) | (reg << 8) | (odd_bit(reg) << 27);",
     "return 0x40000000u | count | (reg << 8) | (odd_bit(reg) << 27);"),
    ("M05_type4_reg_parity_dropped",
     "return 0x40000000u | count | (odd_bit(count) << 7) | (reg << 8) | (odd_bit(reg) << 27);",
     "return 0x40000000u | count | (odd_bit(count) << 7) | (reg << 8);"),
    ("M06_type7_count_bound",
     "if (opcode > 127u || count > 0x3fffu) return 0u;",
     "if (opcode > 127u || count > 0x7fffu) return 0u;"),
    ("M07_type7_opcode_bound",
     "if (opcode > 127u || count > 0x3fffu) return 0u;",
     "if (opcode > 255u || count > 0x3fffu) return 0u;"),
    ("M08_type7_count_parity_dropped",
     "return 0x70000000u | count | (odd_bit(count) << 15) | (opcode << 16) | (odd_bit(opcode) << 23);",
     "return 0x70000000u | count | (opcode << 16) | (odd_bit(opcode) << 23);"),
    ("M09_type7_opcode_parity_dropped",
     "return 0x70000000u | count | (odd_bit(count) << 15) | (opcode << 16) | (odd_bit(opcode) << 23);",
     "return 0x70000000u | count | (odd_bit(count) << 15) | (opcode << 16);"),
    ("M10_type7_rebuild_compare_dropped",
     "        if (ib_type7_header(packet->identifier, packet->payload_words) != word) {\n"
     "            return IbValidateStatus::InvalidHeader;\n"
     "        }",
     "        /* mutated: rebuild-and-compare dropped for type 7 */"),
    ("M11_type4_rebuild_compare_dropped",
     "        if (ib_type4_header(packet->identifier, packet->payload_words) != word) {\n"
     "            return IbValidateStatus::InvalidHeader;\n"
     "        }",
     "        /* mutated: rebuild-and-compare dropped for type 4 */"),
    ("M12_unknown_type_accepted",
     "    } else {\n        return IbValidateStatus::InvalidHeader;\n    }",
     "    } else {\n        return IbValidateStatus::Ok;\n    }"),
    ("M13_truncation_bound",
     "if (packet.payload_words > word_count - at - 1u) return fail(IbValidateStatus::Truncated, at);",
     "if (packet.payload_words > word_count - at) return fail(IbValidateStatus::Truncated, at);"),
    ("M14_capacity_bound",
     "if (packets > capacity) return fail(IbValidateStatus::Capacity, 0);",
     "if (packets >= capacity) return fail(IbValidateStatus::Capacity, 0);"),
    ("M15_null_words_accepted",
     "if (word_count != 0u && words == nullptr) return fail(IbValidateStatus::InvalidArgument, 0);",
     "/* mutated: null stream accepted */"),
    ("M16_bad_word_index_lost",
     "if (st != IbValidateStatus::Ok) return fail(st, at);",
     "if (st != IbValidateStatus::Ok) return fail(st, 0u);"),
]


def build(source: Path, binary: Path) -> subprocess.CompletedProcess:
    cmd = FLAGS + [str(IB), str(source), str(PRED), str(VSC), str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    with tempfile.TemporaryDirectory() as td:
        baseline = Path(td) / "baseline"
        built = build(SRC, baseline)
        if built.returncode != 0:
            print("baseline build failed:\n" + built.stderr[-4000:])
            return 2
        ran = subprocess.run([str(baseline)], capture_output=True, text=True)
        if ran.returncode != 0:
            print("baseline test failed:\n" + ran.stdout[-2000:])
            return 2
        print("baseline:", ran.stdout.strip())

        # Mutations are applied to a copy inside the temp dir, never to the working tree: an
        # in-place edit that outlives the function (e.g. the process being killed) would leave the
        # repository holding a mutated validator, and git cannot tell because the file is tracked.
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
            res = build(src_copy, binary)
            if res.returncode != 0:
                print(f"{name}: KILLED (build error)")
                continue
            run = subprocess.run([str(binary)], capture_output=True, text=True)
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
