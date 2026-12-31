#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Mutation test for T2.12: the A825 descriptor -> PM4 state path.

Each mutation breaks exactly one decision -- a base register bank, the 2-dword stride, the
descriptor size field, the 64-byte alignment check, the set bound, the A8XX SP_UPDATE_CNTL reserved
mask, a stage CONFIG bit or field, the NUM_UNIT clamp, the bindless set shift, the offset alignment
rule, the source space, the high limb of the 64-bit operand -- and must make
tests/pm4_a825_desc_state_test.cpp FAIL.

Usage: cd source/nativemetal-825 && python3 tools/mutate_desc_state.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HDR = Path("cpp/pm4-a825/include/pm4_a825/desc_state_a825.hpp")
SRC = Path("cpp/pm4-a825/src/desc_state_a825.cpp")
TEST = Path("cpp/pm4-a825/tests/pm4_a825_desc_state_test.cpp")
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
    ("M01_gfx_and_cs_base_swapped",
     "const uint32_t base = space == A825BindlessSpace::Gfx ? kSpGfxBindlessBase : kSpCsBindlessBase;",
     "const uint32_t base = space == A825BindlessSpace::Gfx ? kSpCsBindlessBase : kSpGfxBindlessBase;"),
    ("M02_set_stride_one_dword",
     "return static_cast<uint64_t>(base + 2u * set_index);",
     "return static_cast<uint64_t>(base + 1u * set_index);"),
    ("M03_gfx_base_reg_a6xx",
     "constexpr uint32_t kSpGfxBindlessBase = 0x0000ab0au; // A7XX- variant (a6xx.xml:4321)",
     "constexpr uint32_t kSpGfxBindlessBase = 0x0000ab10u; // mutated: A6XX HLSQ bank"),
    ("M05_value_drops_desc_size",
     "return (table_iova & ~UINT64_C(3)) | kA825BindlessDescSize64B;",
     "return (table_iova & ~UINT64_C(3));"),
    ("M06_set_bound_open",
     "if (plan.set_index >= kA825BindlessMaxSets) return EmitStatus::InvalidArgument;",
     "if (plan.set_index > kA825BindlessMaxSets) return EmitStatus::InvalidArgument;"),
    ("M07_null_table_allowed",
     "    if (plan.table_iova == 0u) return EmitStatus::InvalidArgument;",
     "    if (false) return EmitStatus::InvalidArgument;"),
    ("M08_alignment_check_loosened",
     "    if ((plan.table_iova & (kA825BindlessTableAlign - 1u)) != 0u) return EmitStatus::InvalidArgument;",
     "    if ((plan.table_iova & 3u) != 0u) return EmitStatus::InvalidArgument;"),
    ("M09_cs_invalidate_uses_gfx_reg",
     "    r.reg = space == A825BindlessSpace::Gfx ? kSpGfxBindlessInvalidate : kSpCsBindlessInvalidate;",
     "    r.reg = kSpGfxBindlessInvalidate;"),
    ("M10_invalidate_value_zero",
     "    r.value = 1u;\n    const EmitStatus st = writer.reg32(r);\n    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_BINDLESS_INVALIDATE_DWORDS;",
     "    r.value = 0u;\n    const EmitStatus st = writer.reg32(r);\n    if (st == EmitStatus::Ok && out_dwords != nullptr) *out_dwords = A825_BINDLESS_INVALIDATE_DWORDS;"),
    ("M11_update_cntl_reserved_mask_dropped",
     "    if ((state_bits & ~A825_SP_STATE_ALL) != 0u) return EmitStatus::InvalidArgument;",
     "    if (false) return EmitStatus::InvalidArgument;"),
    ("M12_update_cntl_value_unmasked",
     "uint32_t a825_sp_update_cntl_value(uint32_t state_bits) { return state_bits & A825_SP_STATE_ALL; }",
     "uint32_t a825_sp_update_cntl_value(uint32_t state_bits) { return state_bits; }"),
    ("M13_update_cntl_a6xx_reg",
     "constexpr uint32_t kSpUpdateCntl = 0x0000ab1fu;      // A8XX (a6xx.xml:4932)",
     "constexpr uint32_t kSpUpdateCntl = 0x0000bb08u;      // mutated: A6XX offset"),
    ("M14_ps_config_uses_cs_reg",
     "    case A825ShaderStage::PS: return REG_A6XX_SP_PS_CONFIG;",
     "    case A825ShaderStage::PS: return REG_A6XX_SP_CS_CONFIG;"),
    ("M15_ntex_feeds_num_uav",
     "    v |= A6XX_SP_VS_CONFIG_NTEX(plan.num_samp);",
     "    v |= A6XX_SP_VS_CONFIG_NTEX(plan.num_uav);"),
    ("M16_nsamp_dropped",
     "    v |= A6XX_SP_VS_CONFIG_NSAMP(plan.num_samp);",
     "    v |= 0u;"),
    ("M17_enabled_ignored",
     "    if (plan.enabled) v |= A6XX_SP_VS_CONFIG_ENABLED;",
     "    if (false) v |= A6XX_SP_VS_CONFIG_ENABLED;"),
    ("M18_nuav_dropped",
     "    v |= A6XX_SP_VS_CONFIG_NUAV(plan.num_uav);",
     "    v |= 0u;"),
    ("M19_bindless_ubo_dropped",
     "    if (plan.bindless_ubo) v |= A6XX_SP_VS_CONFIG_BINDLESS_UBO;",
     "    if (false) v |= A6XX_SP_VS_CONFIG_BINDLESS_UBO;"),
    ("M20_samp_bound_widened",
     "    if (plan.num_samp > 0x7Fu || plan.num_uav > 0x7Fu) return EmitStatus::InvalidArgument;",
     "    if (plan.num_samp > 0x1FFu || plan.num_uav > 0x7Fu) return EmitStatus::InvalidArgument;"),
    ("M21_num_unit_clamp_raised",
     "    return count < kNumUnitLimit ? count : kNumUnitLimit;",
     "    return count < 4096u ? count : 4096u;"),
    ("M22_base_set_shift_24",
     "constexpr uint32_t kBaseSetShift = 28u;    // `offset | (base << 28)` (tu_pipeline.cc:53)",
     "constexpr uint32_t kBaseSetShift = 24u;    // mutated"),
    ("M24_offset_alignment_dropped",
     "    if ((plan.offset_dwords & 3u) != 0u) return EmitStatus::InvalidArgument;",
     "    if (false) return EmitStatus::InvalidArgument;"),
    ("M25_zero_count_allowed",
     "    if (plan.count == 0u) return EmitStatus::InvalidArgument;",
     "    if (false) return EmitStatus::InvalidArgument;"),
    ("M26_opcode_ignored",
     "        writer.pkt7_raw(static_cast<uint8_t>(plan.op), body, A825_LOAD_STATE_DWORDS - 1u);",
     "        writer.pkt7_raw(static_cast<uint8_t>(A825LoadStateOp::State6), body,\n                        A825_LOAD_STATE_DWORDS - 1u);"),
    ("M27_source_space_direct",
     "CP_LOAD_STATE6_0_STATE_SRC(SS6_BINDLESS)",
     "CP_LOAD_STATE6_0_STATE_SRC(SS6_DIRECT)"),
    ("M28_dst_off_nonzero",
     "        CP_LOAD_STATE6_0_DST_OFF(0u) |",
     "        CP_LOAD_STATE6_0_DST_OFF(4u) |"),
]

# Two mutations are provably equivalent, so no test can ever kill them. They are kept here (and
# executed) so the claim is demonstrated rather than asserted:
#   E01  `(iova & ~3) | 3` vs `iova | 3` -- DESC_SIZE is exactly 3, so masking the low two bits is
#        an identity; every input maps to the same 64-bit descriptor either way. The mask is kept in
#        the source because it is what the ISA says, not because it is observable.
#   E02  the high limb of the CP_LOAD_STATE6 64-bit source operand -- `offset | (base << 28)` with
#        offset < 2^32 and base <= 7 tops out at 0x7fffffffc, so the limb is structurally zero.
EQUIVALENT: list[tuple[str, str, str]] = [
    ("E01_value_low_bits_unmasked",
     "return (table_iova & ~UINT64_C(3)) | kA825BindlessDescSize64B;",
     "return table_iova | kA825BindlessDescSize64B;"),
    ("E02_src_high_limb_zero",
     "        static_cast<uint32_t>((a825_load_state_src(plan) >> 32) & 0xFFFFFFFFu),",
     "        0u,"),
]

HDR_MUTATIONS: list[tuple[str, str, str]] = [
    ("M29_desc_size_16b",
     "constexpr uint32_t kA825BindlessDescSize64B = 3u;",
     "constexpr uint32_t kA825BindlessDescSize64B = 1u; // mutated: 16B"),
    ("M30_max_sets_a6xx",
     "constexpr uint32_t kA825BindlessMaxSets = 8u;",
     "constexpr uint32_t kA825BindlessMaxSets = 5u; // mutated: A6XX length"),
    ("M31_base_dwords_wrong",
     "constexpr uint32_t A825_BINDLESS_BASE_DWORDS = 3u;      // pkt4 hdr + 64-bit value",
     "constexpr uint32_t A825_BINDLESS_BASE_DWORDS = 2u;      // mutated"),
    ("M32_state_all_wide",
     "constexpr uint32_t A825_SP_STATE_ALL = 0x3fu;",
     "constexpr uint32_t A825_SP_STATE_ALL = 0x7fu; // mutated"),
]


def build(td: Path, src: Path, binary: Path) -> subprocess.CompletedProcess:
    # -I td comes first so <td>/pm4_a825/desc_state_a825.hpp shadows the real header.
    cmd = FLAGS + ["-I", str(td), str(src), *DEPS, str(TEST), "-o", str(binary)]
    return subprocess.run(cmd, capture_output=True, text=True)


def main() -> int:
    original_src = SRC.read_text()
    original_hdr = HDR.read_text()

    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        inc = tdp / "pm4_a825"
        inc.mkdir()
        src_copy = tdp / "desc_state_a825.cpp"
        hdr_copy = inc / "desc_state_a825.hpp"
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
            try:
                r = subprocess.run([str(binp)], capture_output=True, text=True, timeout=30)
            except subprocess.TimeoutExpired:
                # A mutation that removes progress (an infinite walk) is still a kill: the test can
                # never report PASS, so treat it as killed rather than hanging the whole run.
                print(f"{name}: KILLED (timeout)")
                return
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

        equivalent: list[str] = []
        for name, old, new in EQUIVALENT:
            if old not in original_src:
                print(f"{name}: ANCHOR MISSING")
                survived.append(name)
                continue
            src_copy.write_text(original_src.replace(old, new, 1))
            binp = tdp / name
            res = build(tdp, src_copy, binp)
            if res.returncode != 0:
                print(f"{name}: BUILD ERROR")
                survived.append(name)
                continue
            r = subprocess.run([str(binp)], capture_output=True, text=True, timeout=30)
            # Equivalent means: the mutant is still green AND emits byte-identical packets.
            same = r.returncode == 0 and r.stdout == run.stdout
            print(f"{name}: {'EQUIVALENT' if same else 'NOT EQUIVALENT (killed)'}")
            if not same:
                equivalent.append(name)
        src_copy.write_text(original_src)

        total = len(SRC_MUTATIONS) + len(HDR_MUTATIONS)
        print(f"# {total - len(survived)}/{total} killable mutations KILLED "
              f"(+{len(EQUIVALENT) - len(equivalent)} equivalent, proven by identical output)")
        return 0 if (not survived and not equivalent) else 1


if __name__ == "__main__":
    sys.exit(main())
