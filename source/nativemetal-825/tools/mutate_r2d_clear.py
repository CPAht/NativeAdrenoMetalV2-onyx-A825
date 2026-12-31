#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.19: the A825 r2d buffer clear / tu6_clear_lrz
(src/r2d_clear_a825.cpp + its header).

Each mutation breaks exactly one decision -- a register field, a base register, an order, an
off-by-one in the LRZ rect, a pitch unit, a buffer index, a blit opcode, or a bounds constant --
and must make tests/pm4_a825_r2d_clear_test.cpp FAIL. A mutation that the golden comparison cannot
see is reported as SURVIVED instead of being counted as a kill.

Usage: python3 tools/mutate_r2d_clear.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/r2d_clear_a825.hpp")
SRC = Path("cpp/pm4-a825/src/r2d_clear_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_r2d_clear_test.cpp")
DEPS = ["cpp/pm4-a825/src/ib_writer_a825.cpp"]
MESA = Path("cpp/pm4-a740/third_party/mesa-registers/generated")

FLAGS = [
    "g++", "-std=c++20", "-O1", "-w",
    "-I", "cpp/pm4-a825/include",
    "-I", str(MESA),
]

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_pixel_op_blending",
     "    pc.pixel_op = PIXEL_OP_DISABLED;",
     "    pc.pixel_op = PIXEL_OP_BLENDING;"),
    ("M02_rb_solid_color_off",
     "    rb.solid_color = setup.solid_color;",
     "    rb.solid_color = false;"),
    ("M03_rb_ifmt_zero",
     "    rb.ifmt = static_cast<enum a6xx_2d_ifmt>(setup.ifmt);",
     "    rb.ifmt = static_cast<enum a6xx_2d_ifmt>(0);"),
    ("M04_gras_ifmt_zero",
     "    gr.ifmt = static_cast<enum a6xx_2d_ifmt>(setup.ifmt);",
     "    gr.ifmt = static_cast<enum a6xx_2d_ifmt>(0);"),
    ("M05_rb_rotate_90",
     "    rb.rotate = static_cast<enum a6xx_rotation>(setup.rotate);",
     "    rb.rotate = ROTATE_90;"),
    ("M06_tpl1_raw_copy_on",
     "    tp.raw_copy = false;",
     "    tp.raw_copy = true;"),
    ("M07_sp_srgb_forced",
     "    sp.srgb = setup.srgb;",
     "    sp.srgb = true;"),
    ("M08_sp_half_precision_forced",
     "    sp.half_precision = setup.half_precision;",
     "    sp.half_precision = true;"),
    ("M09_clear_color_wrong_base_reg",
     "    return writer.pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, values, 4u);",
     "    return writer.pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW1, values, 4u);"),
    ("M10_clear_color_three_dwords",
     "    return writer.pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, values, 4u);",
     "    return writer.pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, values, 3u);"),
    ("M11_dst_swap_wxyz",
     "    di.color_swap = static_cast<enum a3xx_color_swap>(dst.color_swap);",
     "    di.color_swap = WXYZ;"),
    ("M12_dst_srgb_forced",
     "    di.srgb = dst.srgb;",
     "    di.srgb = true;"),
    ("M13_dst_base_dropped",
     "    st = writer.reg64(pack_A6XX_RB_A2D_DEST_BUFFER_BASE(ba), dst.base);",
     "    st = writer.reg64(pack_A6XX_RB_A2D_DEST_BUFFER_BASE(ba), 0u);"),
    ("M14_pitch_halved",
     "    pi.rb_a2d_dest_buffer_pitch = dst.pitch_bytes;",
     "    pi.rb_a2d_dest_buffer_pitch = dst.pitch_bytes >> 1;"),
    ("M15_coords_tl_x_from_br",
     "    tl.x = rect.x0;",
     "    tl.x = rect.x1;"),
    ("M16_coords_br_y_from_tl",
     "    br.y = rect.y1;",
     "    br.y = rect.y0;"),
    ("M17_blit_op_fill",
     "    return emit_a825_r2d_blit(writer, BLIT_OP_SCALE);",
     "    return emit_a825_r2d_blit(writer, BLIT_OP_FILL);"),
    ("M18_clear_color_before_setup",
     "    st = emit_a825_r2d_setup(writer, clear.setup);\n"
     "    if (st != EmitStatus::Ok) return st;\n"
     "    st = emit_a825_r2d_clear_color(writer, clear.clear);",
     "    st = emit_a825_r2d_clear_color(writer, clear.clear);\n"
     "    if (st != EmitStatus::Ok) return st;\n"
     "    st = emit_a825_r2d_setup(writer, clear.setup);"),
    ("M19_lrz_pitch_no_times_two",
     "        bc.dst.pitch_bytes = clear.lrz_pitch * 2u;",
     "        bc.dst.pitch_bytes = clear.lrz_pitch;"),
    ("M20_lrz_base_ignores_buffer_index",
     "        bc.dst.base = clear.lrz_va + (uint64_t)i * clear.lrz_buffer_size;",
     "        bc.dst.base = clear.lrz_va;"),
    ("M21_lrz_width_off_by_one",
     "        bc.rect.x1 = clear.lrz_pitch - 1u;",
     "        bc.rect.x1 = clear.lrz_pitch;"),
    ("M22_lrz_height_off_by_one",
     "        bc.rect.y1 = clear.lrz_height - 1u;",
     "        bc.rect.y1 = clear.lrz_height;"),
    ("M23_lrz_buffers_forced_one",
     "    for (uint32_t i = 0; i < clear.buffers; i++) {",
     "    for (uint32_t i = 0; i < 1u; i++) {"),
    ("M24_lrz_clear_value_dropped",
     "        for (unsigned k = 0; k < 4; k++) bc.clear[k] = clear.clear[k];",
     "        bc.clear[0] = 0u;"),
]

HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M25_pitch_bound_widened",
     "constexpr uint32_t kA825R2dMaxPitch = 0x3FFFFFu; // (pitch >> 6) must fit 16 bits",
     "constexpr uint32_t kA825R2dMaxPitch = 0x7FFFFFu; // mutated"),
    ("M26_coord_bound_widened",
     "constexpr uint32_t kA825R2dMaxCoord = 0x3FFFu;   // 14-bit x/y in GRAS_A2D_DEST_TL/BR",
     "constexpr uint32_t kA825R2dMaxCoord = 0x7FFFu;   // mutated"),
]


def build(td: Path, src: Path, binary: Path) -> subprocess.CompletedProcess:
    # -I td comes first so the mutated copy of the header shadows the real one.
    cmd = FLAGS + ["-I", str(td), str(src), *DEPS, str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        inc = tdp / "pm4_a825"
        inc.mkdir()
        src_copy = tdp / "r2d_clear_a825.cpp"
        hdr_copy = inc / "r2d_clear_a825.hpp"
        src_copy.write_text(original_src)
        hdr_copy.write_text(original_hdr)
        # the golden header lives next to the test; copy it in so the mutated build finds it
        (tdp / "r2d_clear_golden_a825.hpp").write_text(
            (TEST.parent / "r2d_clear_golden_a825.hpp").read_text())

        base = tdp / "base"
        b = build(tdp, src_copy, base)
        if b.returncode != 0:
            print(b.stderr[-4000:])
            return 2
        run = subprocess.run([str(base)], capture_output=True, text=True)
        if run.returncode != 0:
            print(run.stdout[-2000:])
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
