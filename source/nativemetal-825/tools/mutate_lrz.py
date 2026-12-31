#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.10: the A825 LRZ enable path (src/lrz_emit_a825.cpp + its header).

Each mutation breaks exactly one decision -- a field, a register order, a limb, a bit that lives in
CNTL2 instead of CNTL, an event id, or a bounds check -- and must make
tests/pm4_a825_lrz_test.cpp FAIL.

Usage: python3 tools/mutate_lrz.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/lrz_emit_a825.hpp")
SRC = Path("cpp/pm4-a825/src/lrz_emit_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_lrz_test.cpp")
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

SRC_MUTATIONS: list[tuple[str, str, str]] = [
    ("M01_cntl2_before_cntl",
     "    st = writer.reg32(cntl);\n    if (st != EmitStatus::Ok) return st;\n    return writer.reg32(cntl2);",
     "    st = writer.reg32(cntl2);\n    if (st != EmitStatus::Ok) return st;\n    return writer.reg32(cntl);"),
    ("M02_fc_and_wrong_dir_swapped",
     "GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = plan.disable_on_wrong_dir,\n                                             .fc_enable = plan.fc_enable);",
     "GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = plan.fc_enable,\n                                             .fc_enable = plan.disable_on_wrong_dir);"),
    ("M03_dir_forced_unknown",
     ".dir = static_cast<a6xx_lrz_dir_status>(plan.dir),",
     ".dir = static_cast<a6xx_lrz_dir_status>(0),"),
    ("M04_z_func_forced_zero",
     ".z_func = static_cast<adreno_compare_func>(plan.z_func));",
     ".z_func = adreno_compare_func(0u));"),
    ("M05_enable_forced_off",
     "GRAS_LRZ_CNTL(A8XX, .enable = plan.enable, .lrz_write = plan.lrz_write,",
     "GRAS_LRZ_CNTL(A8XX, .enable = false, .lrz_write = plan.lrz_write,"),
    ("M06_lrz_write_forced_off",
     "GRAS_LRZ_CNTL(A8XX, .enable = plan.enable, .lrz_write = plan.lrz_write,",
     "GRAS_LRZ_CNTL(A8XX, .enable = plan.enable, .lrz_write = false,"),
    ("M07_z_write_forced_off",
     ".z_write_enable = plan.z_write_enable,",
     ".z_write_enable = false,"),
    ("M08_dir_write_forced_off",
     ".dir_write = plan.dir_write,",
     ".dir_write = false,"),
    ("M09_view_layers_swapped",
     "const fd_reg_pair info = A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = plan.base_layer,\n                                                     .layer_count = plan.layer_count,",
     "const fd_reg_pair info = A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = plan.layer_count,\n                                                     .layer_count = plan.base_layer,"),
    ("M10_view_mip_dropped",
     ".base_mip_level = plan.base_mip_level);",
     ".base_mip_level = 0u);"),
    ("M11_view_layer_bound_open",
     "return plan.base_layer <= kA825LrzViewFieldMax && plan.layer_count <= kA825LrzViewFieldMax &&",
     "return plan.base_layer <= (kA825LrzViewFieldMax + 1u) && plan.layer_count <= kA825LrzViewFieldMax &&"),
    ("M12_view_mip_bound_open",
     "plan.base_mip_level <= kA825LrzViewMipMax;",
     "plan.base_mip_level <= 0x1Fu;"),
    ("M13_depth_format_unchecked",
     "    return plan.depth_format <= 7u;",
     "    return true;"),
    ("M14_fc_base_reuses_lrz_base",
     "const fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = plan.lrz_fc_iova)};",
     "const fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = plan.lrz_iova)};"),
    ("M15_pitch_and_array_pitch_swapped",
     "GRAS_LRZ_BUFFER_PITCH(A8XX, .pitch = plan.pitch, .array_pitch = plan.array_pitch);",
     "GRAS_LRZ_BUFFER_PITCH(A8XX, .pitch = plan.array_pitch, .array_pitch = plan.pitch);"),
    ("M16_base_high_limb_reuses_low",
     "pairs[1] = std::make_pair(base[0].reg + 1u, static_cast<uint32_t>(base[0].value >> 32));",
     "pairs[1] = std::make_pair(base[0].reg + 1u, static_cast<uint32_t>(base[0].value));"),
    ("M17_fc_high_limb_reuses_low",
     "pairs[4] = std::make_pair(fc[0].reg + 1u, static_cast<uint32_t>(fc[0].value >> 32));",
     "pairs[4] = std::make_pair(fc[0].reg + 1u, static_cast<uint32_t>(fc[0].value));"),
    ("M18_depth_and_cb_swapped",
     "pairs[5] = std::make_pair(depth.reg, static_cast<uint32_t>(depth.value));\n    pairs[6] = std::make_pair(cb.reg, static_cast<uint32_t>(cb.value));",
     "pairs[5] = std::make_pair(cb.reg, static_cast<uint32_t>(cb.value));\n    pairs[6] = std::make_pair(depth.reg, static_cast<uint32_t>(depth.value));"),
    ("M19_slice_pitch_dropped",
     "const fd_reg_pair slice =\n        GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = plan.slice_pitch);",
     "const fd_reg_pair slice = GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = 0u);"),
    ("M20_clear_and_flip_swapped",
     "    case A825LrzEvent::Clear:\n        return LRZ_CLEAR;",
     "    case A825LrzEvent::Clear:\n        return LRZ_FLIP_BUFFER;"),
    ("M21_flush_is_clear",
     "    case A825LrzEvent::CacheFlush:\n        return LRZ_CACHE_FLUSH;",
     "    case A825LrzEvent::CacheFlush:\n        return LRZ_CLEAR;"),
    # NOTE: EV_WRITE_USER_32B == 0 and EV_DST_RAM == 0 (adreno_pm4.xml.h:476/484), so "WRITE_SRC /
    # WRITE_DST dropped" are *equivalent* mutants no test can kill. Mutate bits that actually matter.
    ("M22_event_write_enabled_set",
     "CP_EVENT_WRITE7_0_EVENT(static_cast<vgt_event_type>(lrz_event_raw(event))) |\n            CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_USER_32B) |",
     "CP_EVENT_WRITE7_0_EVENT(static_cast<vgt_event_type>(lrz_event_raw(event))) |\n            CP_EVENT_WRITE7_0_WRITE_ENABLED |"),
    ("M23_event_field_forced_dummy",
     "CP_EVENT_WRITE7_0_EVENT(static_cast<vgt_event_type>(lrz_event_raw(event))) |",
     "CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) |"),
    ("M24_event_enum_unchecked",
     "    if (event != A825LrzEvent::Clear && event != A825LrzEvent::Flip &&\n        event != A825LrzEvent::CacheFlush) {\n        return EmitStatus::InvalidArgument;\n    }",
     "    /* mutated: any event enum accepted */"),
    ("M25_clear_without_flush",
     "    st = emit_event_seq(writer, A825LrzEvent::Clear);\n    if (st != EmitStatus::Ok) return st;\n    return emit_event_seq(writer, A825LrzEvent::CacheFlush);",
     "    return emit_event_seq(writer, A825LrzEvent::Clear);"),
    ("M26_disable_block_no_clear_flush",
     "    st = emit_a825_lrz_cntl(writer, cntl);\n    if (st != EmitStatus::Ok) return st;\n    return emit_a825_lrz_clear_then_flush(writer);",
     "    st = emit_a825_lrz_cntl(writer, cntl);\n    if (st != EmitStatus::Ok) return st;\n    return EmitStatus::Ok;"),
    ("M27_tiling_begin_cntl_before_view",
     "    st = emit_a825_lrz_view_info(writer, view);\n    if (st != EmitStatus::Ok) return st;\n    st = emit_a825_lrz_cntl(writer, cntl);",
     "    st = emit_a825_lrz_cntl(writer, cntl);\n    if (st != EmitStatus::Ok) return st;\n    st = emit_a825_lrz_view_info(writer, view);"),
    ("M28_tiling_begin_flush_instead_of_clear",
     "    return emit_a825_lrz_event(writer, A825LrzEvent::Clear);\n}",
     "    return emit_a825_lrz_event(writer, A825LrzEvent::CacheFlush);\n}"),
    ("M29_tiling_begin_depth_clear_hardcoded",
     "    st = emit_a825_lrz_depth_clear(writer, depth_clear_value);",
     "    st = emit_a825_lrz_depth_clear(writer, 1.0f);"),
    ("M30_dir_bound_open",
     "return static_cast<uint32_t>(plan.dir) <= 3u && plan.z_func <= 7u;",
     "return static_cast<uint32_t>(plan.dir) <= 7u && plan.z_func <= 7u;"),
]

# Bounds constants live in the header; widening them must also be caught.
HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M31_view_field_max_widened",
     "constexpr uint32_t kA825LrzViewFieldMax = 0x7FFu;   // 11 bits",
     "constexpr uint32_t kA825LrzViewFieldMax = 0xFFFu;   // mutated: 12 bits"),
]


def build(td: Path, src: Path, binary: Path) -> subprocess.CompletedProcess:
    # -I td comes first so <td>/pm4_a825/lrz_emit_a825.hpp shadows the real header.
    cmd = FLAGS + ["-I", str(td), str(src), *DEPS, str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        inc = tdp / "pm4_a825"
        inc.mkdir()
        src_copy = tdp / "lrz_emit_a825.cpp"
        hdr_copy = inc / "lrz_emit_a825.hpp"
        src_copy.write_text(original_src)
        hdr_copy.write_text(original_hdr)

        base = tdp / "base"
        b = build(tdp, src_copy, base)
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
