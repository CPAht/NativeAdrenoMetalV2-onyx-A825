#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for the A825 LRZ layout (src/lrz_layout_a825.cpp).

The layout is pure arithmetic, so every incorrect constant or every dropped multiplication still
"works" - it just allocates the wrong number of bytes and the clear blit covers the wrong extent.
That is exactly the class of bug a golden test is supposed to catch, and this script proves the
goldens actually catch it.

Usage: python3 tools/mutate_lrz_layout.py
Exit code 0 only when every mutation is KILLED.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path("cpp/pm4-a825/src/lrz_layout_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_lrz_layout_test.cpp")

FLAGS = ["g++", "-std=c++20", "-O1", "-w", "-fsanitize=address,undefined",
         "-I", "cpp/pm4-a825/include"]

# Not killable by goldens, and provably equivalent on a wide grid: dropping the second *2 of the
# 8x super-sampling only shrinks the 1-bit-per-block count, and that count's *only* effect on the
# result is whether it exceeds kA825LrzFcSizeLimit; every grid point either stays on the same side
# of the limit or is overwritten by the padding-derived value. The sweep that shows this lives in
# evidence/T2-lrz-layout/fc-count-equivalence.txt (sl 1..4 x s 1/2/4/8 x w,h 64..8192 step 64 x
# layers 1..8, zero divergences).
EQUIVALENT_MUTATIONS: list[tuple[str, str, str]] = [
    ("M12_fc_supersample_8x",
     "case 8: *height = *height * 2u; *width = *width * 2u; *height = *height * 2u; break;",
     "case 8: *height = *height * 2u; *width = *width * 2u; break;"),
]

MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_block_row_index",
     "uint32_t slice_idx = num_slices >= 1u ? num_slices - 1u : 0u;",
     "uint32_t slice_idx = num_slices;"),
    ("M02_sample_index_off_by_one",
     "uint32_t sample_idx = ffs_minus_one(samples);",
     "uint32_t sample_idx = ffs_minus_one(samples) + 1u;"),
    # The constants live in the header; substitute a wrong literal at the use sites in the .cpp.
    ("M03_per_slice_block_width", "kA825LrzPerSliceBlockWidthInTiles", "16u"),
    ("M04_per_slice_block_height", "kA825LrzPerSliceBlockHeightInTiles", "8u"),
    ("M05_pitch_align",
     "align_to(blocks_w * kA825LrzPerSliceBlockWidthInTiles, 64u)",
     "align_to(blocks_w * kA825LrzPerSliceBlockWidthInTiles, 32u)"),
    ("M06_slice_pitch_stride", "InTiles * layout.pitch * 2u;", "InTiles * layout.pitch * 4u;"),
    ("M07_layer_size_slices_dropped",
     "const uint64_t layer_size = slice_pitch * params.num_slices;",
     "const uint64_t layer_size = slice_pitch;"),
    ("M08_buffer_count_one", "layout.buffer_count = kA825LrzBufferCount;",
     "layout.buffer_count = 1u;"),
    ("M09_clear_height_limit", "kA825LrzMaxClearHeight", "32768u"),
    ("M10_fc_size_limit", "kA825LrzFcSizeLimit", "4096u"),
    ("M11_fc_layout_bytes", "kA825LrzFcLayoutBytes", "20480u"),
    ("M13_fc_slice_align", "slice_pitch * 2u / 256u), 256u) / 8u;",
     "slice_pitch * 2u / 256u), 128u) / 8u;"),
    ("M14_fc_layer_pad", "params.num_slices),\n                                                 64u);",
     "params.num_slices),\n                                                 32u);"),
    ("M15_dir_tracking_ignored",
     "if (params.enable_lrz_fast_clear || params.has_lrz_dir_tracking) {",
     "if (params.enable_lrz_fast_clear) {"),
    ("M16_fast_clear_disable_ignored",
     "if (!params.enable_lrz_fast_clear) {\n        fc_size = 0;\n    }",
     "/* mutated: disabling fast clear leaves fc_size nonzero */"),
    ("M17_too_tall_not_bailed", "if (layout.clear_height > kA825LrzMaxClearHeight) {",
     "if (false) {"),
    ("M18_layers_dropped_from_buffer_size",
     "const uint64_t buffer_size = layer_size * params.array_layers;",
     "const uint64_t buffer_size = layer_size;"),
    ("M19_extra_width_ignored",
     "const uint32_t extent_w = params.width0 + params.extra_width;",
     "const uint32_t extent_w = params.width0;"),
    ("M20_extra_height_ignored",
     "const uint32_t extent_h = params.height0 + params.extra_height;",
     "const uint32_t extent_h = params.height0;"),
    ("M21_extent_overflow_unchecked",
     "if (extent_w < params.width0 || extent_h < params.height0) {",
     "if (false) {"),
]


def build(source: Path, binary: Path) -> subprocess.CompletedProcess:
    return subprocess.run(FLAGS + [str(source), str(TEST), "-o", str(binary)],
                          capture_output=True, text=True)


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

        original = SRC.read_text()
        src_copy = Path(td) / SRC.name
        src_copy.write_text(original)
        survived: list[str] = []
        for name, old, new in MUTATIONS:
            if old not in original:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original.replace(old, new))
            binary = Path(td) / name
            res = build(src_copy, binary)
            if res.returncode != 0:
                print(f"{name}: KILLED (build error)")
                continue
            run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
            if run.returncode != 0:
                print(f"{name}: KILLED")
            else:
                print(f"{name}: SURVIVED")
                survived.append(name)
        src_copy.write_text(original)

        for name, old, new in EQUIVALENT_MUTATIONS:
            if old not in original:
                print(f"{name}: ANCHOR MISSING (equivalent list)")
                survived.append(name)
                continue
            src_copy.write_text(original.replace(old, new))
            binary = Path(td) / name
            res = build(src_copy, binary)
            if res.returncode != 0:
                print(f"{name}: KILLED (build error)")
                continue
            run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
            print(f"{name}: {'KILLED' if run.returncode != 0 else 'SURVIVED (expected: equivalent)'}")

        total = len(MUTATIONS)
        print(f"# {total - len(survived)}/{total} killable mutations KILLED" +
              (f", {len(EQUIVALENT_MUTATIONS)} proven equivalent" if EQUIVALENT_MUTATIONS else ""))
        return 0 if not survived else 1


if __name__ == "__main__":
    sys.exit(main())
