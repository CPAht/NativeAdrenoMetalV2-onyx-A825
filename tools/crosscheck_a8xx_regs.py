#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Second-source cross-check for A8xx register/field constants.

Two independent publishers of the Adreno 8xx register map are compared field by field:

  A  the pinned Mesa generated headers already used by the emitter
     (cpp/pm4-a740/third_party/mesa-registers/generated/*.h, `A8XX_<REG>` + `A8XX_<REG>_<FIELD>__MASK`)
  B  Snapintosh's hand-maintained `AdrenoA8xxRegs.h`
     (reference/snapintosh-adreno-a8xx-regs/AdrenoA8xxRegs.h, `A8XX_REG_<REG>` + `A8XX_REG_<REG>__<FIELD>__MASK`)

Both are MIT. Mesa is generated from adreno_pm4/a6xx XML, B is written by hand from the
downstream kernel headers, so agreement on a field is real evidence and disagreement is a
finding worth chasing. A constant present on only one side is reported as `one-sided`, never
as agreement.

Usage:
  python3 tools/crosscheck_a8xx_regs.py [--snap PATH] [--mesa DIR] [--out PATH]
Exit code 0 when the check ran (mismatches are findings, not script failures).
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
DEFAULT_MESA = REPO / "source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated"
DEFAULT_SNAP = REPO / "reference/snapintosh-adreno-a8xx-regs/AdrenoA8xxRegs.h"

# Mesa writes `#define REG_A8XX_X            __FD_DEPRECATED 0x00008500` for registers it has
# renamed, and `#define A8XX_X 0x08500` for the current packing aliases; Snapintosh writes
# `#define A8XX_REG_X 0x08500u`. Normalise all three to `A8XX_<NAME>`.
DEFINE = re.compile(
    r"^#define\s+(?:(?:REG_)?(A8XX_[A-Za-z0-9_]+)|([A-Za-z0-9_]+))\s+"
    r"(?:__FD_DEPRECATED\s+)?(0x[0-9a-fA-F]+|\d+)u?\b")


def normalise(name: str) -> str:
    if name.startswith("REG_A8XX_"):
        return name[len("REG_"):]
    if name.startswith("A8XX_REG_"):
        return "A8XX_" + name[len("A8XX_REG_"):]
    return name


def parse(path: Path) -> dict[str, int]:
    out: dict[str, int] = {}
    for line in path.read_text(errors="replace").splitlines():
        m = DEFINE.match(line)
        if not m:
            continue
        name = normalise(m.group(1) or m.group(2))
        value = int(m.group(3), 0)
        out.setdefault(name, value)
    return out


ENUM_ENTRY = re.compile(r"^\s*(A8XX_[A-Za-z0-9_]+)\s*=\s*\d+\s*,")
SETTER = re.compile(
    r"^\s*static\s+(?:CONSTEXPR\s+)?inline\s+(?:uint32_t|int32_t|float)\s+"
    r"((?:REG_)?A8XX_[A-Za-z0-9_]+)\s*\(")


def parse_names(path: Path) -> set[str]:
    """Names Mesa defines as C++ enum members or inline field setters (not #define values)."""
    names: set[str] = set()
    for line in path.read_text(errors="replace").splitlines():
        m = ENUM_ENTRY.match(line) or SETTER.match(line)
        if m:
            names.add(normalise(m.group(1)))
    return names


def snap_to_mesa(name: str) -> str:
    """`A8XX_<REG>__<FIELD>__<KIND>` -> `A8XX_<REG>_<FIELD>__<KIND>` (Mesa naming)."""
    parts = name.split("__")
    if len(parts) != 3:
        return name
    reg, field, kind = parts
    return f"{reg}_{field}__{kind}"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mesa", type=Path, default=DEFAULT_MESA)
    ap.add_argument("--snap", type=Path, default=DEFAULT_SNAP)
    ap.add_argument("--out", type=Path, default=None)
    args = ap.parse_args()

    if not args.snap.is_file():
        print(f"missing snap header: {args.snap}", file=sys.stderr)
        return 2
    mesa: dict[str, int] = {}
    mesa_names: set[str] = set()
    for hdr in sorted(args.mesa.glob("*.h")):
        for name, value in parse(hdr).items():
            if name.startswith("A8XX_"):
                mesa.setdefault(name, value)
        mesa_names |= parse_names(hdr)
    known_mesa = set(mesa) | mesa_names
    snap = parse(args.snap)

    snap_regs = {k: v for k, v in snap.items() if re.fullmatch(r"A8XX_[A-Z0-9_]+", k)}
    snap_fields = {
        k: v for k, v in snap.items()
        if re.fullmatch(r"A8XX_[A-Z0-9_]+__[A-Z0-9_]+__(MASK|SHIFT|WIDTH)", k)
    }

    lines: list[str] = []
    lines.append("# A8xx second-source register cross-check")
    lines.append("")
    lines.append(f"mesa defines (A8XX_*): {len(mesa)}")
    lines.append(f"snap registers:        {len(snap_regs)}")
    lines.append(f"snap fields:           {len(snap_fields)}")
    lines.append("")

    reg_match = reg_mismatch = reg_one_sided = 0
    mismatches: list[str] = []
    for name, value in sorted(snap_regs.items()):
        mesa_name = snap_to_mesa(name)
        if mesa_name in mesa:
            if mesa[mesa_name] == value:
                reg_match += 1
            else:
                reg_mismatch += 1
                mismatches.append(
                    f"REG {name} snap=0x{value:05x} mesa({mesa_name})=0x{mesa[mesa_name]:05x}")
        else:
            reg_one_sided += 1

    fld_match = fld_mismatch = fld_one_sided = 0
    for name, value in sorted(snap_fields.items()):
        mesa_name = snap_to_mesa(name)
        if mesa_name in mesa:
            if mesa[mesa_name] == value:
                fld_match += 1
            else:
                fld_mismatch += 1
                base = name.rsplit("__", 1)[0]
                mismatches.append(
                    f"FIELD {base} snap=0x{value:x} mesa({mesa_name})=0x{mesa[mesa_name]:x}")

        else:
            fld_one_sided += 1

    lines.append("## result")
    lines.append(f"register offsets: {reg_match} agree, {reg_mismatch} disagree, "
                 f"{reg_one_sided} only in snap")
    lines.append(f"field mask/shift: {fld_match} agree, {fld_mismatch} disagree, "
                 f"{fld_one_sided} only in snap")
    lines.append("")
    if mismatches:
        lines.append(f"## disagreements ({len(mismatches)})")
        lines.extend(mismatches)
    else:
        lines.append("## disagreements (0)")
        lines.append("none: every constant present on both sides matches.")
    lines.append("")
    # Coverage of *our own* usage: every A8XX token the emitter references must be resolvable.
    used: dict[str, str] = {}
    src_root = REPO / "source/nativemetal-825/cpp/pm4-a825"
    for src in sorted(list((src_root / "include").rglob("*")) + list((src_root / "src").rglob("*"))):
        if src.suffix not in {".h", ".hpp", ".c", ".cpp"}:
            continue
        for m in re.finditer(r"\b(?:REG_)?(A8XX_[A-Z0-9_]+)\b", src.read_text(errors="replace")):
            used.setdefault(normalise("REG_" + m.group(1) if m.group(0).startswith("REG_")
                                      else m.group(1)), m.group(0))
    both = sorted(n for n in used if n in known_mesa and n in snap)
    mesa_only = sorted(n for n in used if n in known_mesa and n not in snap)
    snap_only = sorted(n for n in used if n not in known_mesa and n in snap)
    neither = sorted(n for n in used if n not in known_mesa and n not in snap)
    lines.append("")
    lines.append("## our usage coverage")
    lines.append(f"distinct A8XX tokens referenced by cpp/pm4-a825: {len(used)}")
    lines.append(f"confirmed by both sources:   {len(both)}")
    lines.append(f"Mesa only:                   {len(mesa_only)}")
    lines.append(f"Snapintosh only:             {len(snap_only)}")
    lines.append(f"unresolved by either source: {len(neither)}")
    if snap_only:
        lines.append("")
        lines.append("Snapintosh-only (Mesa pin lacks them; usable as a second source):")
        lines.extend(f"  {n}" for n in snap_only)
    if neither:
        lines.append("")
        lines.append("UNRESOLVED (must be local constants, verify by hand):")
        lines.extend(f"  {n} (written as {used[n]})" for n in neither)

    lines.append("")
    lines.append("## honesty boundary")
    lines.append("- Agreement is only meaningful for constants present on both sides; `only in snap`")
    lines.append("  entries are unverified, not confirmed.")
    lines.append("- B states in its own header that it is generated from Mesa's freedreno register")
    lines.append("  database, so agreement between A and B proves *no transcription drift*, not two")
    lines.append("  independent confirmations of the register map. Use it as a completeness/typo")
    lines.append("  check, never as silicon evidence.")
    lines.append("- Nothing here exercises a register on hardware; that is still T4's job.")

    text = "\n".join(lines) + "\n"
    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text)
    print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
