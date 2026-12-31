#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""T2.11 IB statistics baseline over every pinned golden stream in evidence/.

Two parsers read the same dword lists:

  * src/ib_stats_a825.cpp (C++, compiled here as tests/pm4_a825_ib_stats_probe.cpp)
  * this file (an independent Python transcription of the same Mesa predicates)

They must agree on every field of every case. Agreement is what makes the baseline numbers worth
recording: a baseline produced by one implementation that silently mis-decodes a packet would look
just as stable as a correct one.

Output: evidence/T2-ib-stats/ib-stats-baseline.txt (per-case rows + aggregate + cross-check line).
Usage: python3 tools/ib_stats_baseline.py
"""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]  # repo root (this file lives in source/nativemetal-825/tools)
CPP = REPO / "source/nativemetal-825"
MESA = CPP / "cpp/pm4-a740/third_party/mesa-registers/generated"
EVIDENCE = REPO / "evidence"
OUT_DIR = EVIDENCE / "T2-ib-stats"
OUT_FILE = OUT_DIR / "ib-stats-baseline.txt"

HEX_TOKEN = re.compile(r"^[0-9a-fA-F]+$")
WORDS_LINE = re.compile(r"words=(\d+)")

KIND_NAMES = ["type0", "type2", "type4", "type7"]


# --- Mesa predicate transcription (python side) --------------------------------

def parity_bit(value: int) -> int:
    value &= 0xFFFFFFFF
    folded = (value ^ (value >> 4) ^ (value >> 8) ^ (value >> 12) ^ (value >> 16)
              ^ (value >> 20) ^ (value >> 24) ^ (value >> 28)) & 0xF
    return (0x9669 >> folded) & 1


def is_type0(hdr: int) -> bool:
    return (hdr & 0xC0000000) == 0


def is_type2(hdr: int) -> bool:
    return hdr == 0x80000000


def is_type3(hdr: int) -> bool:
    return (hdr & 0xC0000000) == 0xC0000000 and (hdr & 0x80FE) == 0


def is_type4(hdr: int) -> bool:
    if (hdr & 0xF0000000) != 0x40000000:
        return False
    offset = (hdr >> 8) & 0x7FFFF
    size = hdr & 0x7F
    return ((hdr >> 27) & 1) == parity_bit(offset) and ((hdr >> 7) & 1) == parity_bit(size)


def is_type7(hdr: int) -> bool:
    if (hdr & 0xF0000000) != 0x70000000 or (hdr & 0x0F000000) != 0:
        return False
    opcode = (hdr >> 16) & 0x7F
    size = hdr & 0x3FFF
    return ((hdr >> 23) & 1) == parity_bit(opcode) and ((hdr >> 15) & 1) == parity_bit(size)


def stats(words: list[int]) -> dict | str:
    packet_count = [0, 0, 0, 0]
    dwords = [0, 0, 0, 0]
    max_packet = 0
    pads = 0
    ctx4 = 0
    crb = 0
    packets = 0
    i = 0
    total = len(words)
    while i < total:
        hdr = words[i]
        if is_type7(hdr):
            kind = 3
            size = 1 + (hdr & 0x3FFF)
            opcode = (hdr >> 16) & 0x7F
            if opcode == 16:
                pads += size
            if opcode == 92:
                crb += size - 1
        elif is_type4(hdr):
            kind = 2
            size = 1 + (hdr & 0x7F)
            offset = (hdr >> 8) & 0x7FFFF
            if 0x8000 <= offset <= 0xBFFF:
                ctx4 += size - 1
        elif is_type2(hdr):
            kind = 1
            size = 1
            pads += 1
        elif is_type0(hdr):
            kind = 0
            size = ((hdr >> 16) & 0x3FFF) + 1
            pads += size
        elif is_type3(hdr):
            return "unsupported-type"
        else:
            return "bad-header"
        if size > total - i:
            return "truncated"
        packets += 1
        packet_count[kind] += 1
        dwords[kind] += size
        max_packet = max(max_packet, size)
        i += size
    if sum(dwords) != total:
        return "sum-mismatch"
    return {
        "dwords": total,
        "packets": packets,
        "t0": packet_count[0],
        "t2": packet_count[1],
        "t4": f"{packet_count[2]}/{dwords[2]}",
        "t7": f"{packet_count[3]}/{dwords[3]}",
        "max": max_packet,
        "pads": pads,
        "segs": 0,
        "passes": 0,
        "ctx4": ctx4,
        "crb": crb,
    }


# --- golden extraction ---------------------------------------------------------

def extract_cases(path: Path) -> list[tuple[str, list[int], str]]:
    """First block that declares `words=N` per `case`, exactly N dwords.

    Goldens also carry non-stream blocks (pcfg/psize value dumps, decoded packet tables); starting
    at the declared count and stopping at it is what keeps those out of the baseline instead of
    silently feeding numbers to the parser.
    """
    cases: list[tuple[str, list[int], str]] = []
    name = None
    block_label = None
    want = 0
    words: list[int] = []

    def flush() -> None:
        if name is not None and words:
            cases.append((name, list(words), block_label or "?"))

    for raw in path.read_text(errors="replace").splitlines():
        line = raw.strip()
        if line.startswith("case "):
            flush()
            name = line[5:].strip()
            block_label = None
            want = 0
            words = []
            continue
        if name is None:
            continue
        if want == 0:
            match = WORDS_LINE.search(line)
            if match:
                want = int(match.group(1))
                block_label = line[: match.start()].strip() or "block"
            continue
        tokens = line.split()
        if tokens and all(HEX_TOKEN.match(t) and len(t) <= 8 for t in tokens):
            for t in tokens:
                if len(words) >= want:
                    break
                words.append(int(t, 16))
    flush()
    return cases


def collect() -> list[tuple[str, list[int], str, str]]:
    out: list[tuple[str, list[int], str, str]] = []
    for path in sorted(EVIDENCE.glob("**/*golden*.txt")):
        rel = path.relative_to(EVIDENCE).as_posix().replace("/", ":")
        for name, words, label in extract_cases(path):
            out.append((f"{rel}:{name}", words, label, path.relative_to(REPO).as_posix()))
    return out


def build_probe(td: Path) -> Path:
    binary = td / "pm4_a825_ib_stats_probe"
    cmd = [
        "g++", "-std=c++20", "-O1", "-w",
        "-I", str(CPP / "schema/include"),
        "-I", str(CPP / "cpp/pm4-a825/include"),
        "-I", str(MESA),
        str(CPP / "cpp/pm4-a825/src/ib_writer_a825.cpp"),
        str(CPP / "cpp/pm4-a825/src/ib_stats_a825.cpp"),
        str(CPP / "cpp/pm4-a825/tests/pm4_a825_ib_stats_probe.cpp"),
        "-o", str(binary),
    ]
    subprocess.run(cmd, cwd=REPO, check=True)
    return binary


def parse_probe_output(text: str) -> dict[str, dict | str]:
    results: dict[str, dict | str] = {}
    for line in text.splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "IBSTAT" and len(parts) >= 3:
            fields: dict[str, str] = {}
            for token in parts[2:]:
                key, _, value = token.partition("=")
                fields[key] = value
            results[parts[1]] = fields
        elif parts[0] == "IBERR" and len(parts) >= 3:
            results[parts[1]] = parts[2]
    return results


def main() -> int:
    check_only = "--check" in sys.argv[1:]
    cases = collect()
    if not cases:
        print("no golden cases found", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory() as td_name:
        probe = build_probe(Path(td_name))
        feed = []
        for index, (_name, words, _label, _path) in enumerate(cases):
            feed.append(f"CASE c{index}")
            feed.append(" ".join(f"{w:08x}" for w in words))
        proc = subprocess.run(
            [str(probe)], input="\n".join(feed) + "\n", text=True,
            capture_output=True, check=False,
        )

    cpp_results = parse_probe_output(proc.stdout)
    mismatches: list[str] = []
    oks = 0
    errs = 0
    rows = []
    for index, (name, words, label, path) in enumerate(cases):
        want = stats(words)
        got = cpp_results.get(f"c{index}", "missing")
        if isinstance(want, str) or isinstance(got, str):
            both_err = isinstance(want, str) and isinstance(got, str) and want == got
            if both_err:
                errs += 1
                rows.append((name, words, label, path, None, want))
                continue
            mismatches.append(f"{name}: python={want} cpp={got}")
            continue
        diff = {k: (want[k], got.get(k)) for k in want if str(want[k]) != str(got.get(k))}
        if diff:
            mismatches.append(f"{name}: {diff}")
        else:
            oks += 1
        rows.append((name, words, label, path, want, None))

    err_rows = [r for r in rows if r[4] is None]
    ok_rows = [r for r in rows if r[4] is not None]

    if check_only:
        print(f"cases={len(cases)} parsed={oks} refused={errs} mismatches={len(mismatches)} "
              f"dwords={sum(len(r[1]) for r in ok_rows)}")
        if mismatches:
            for text in mismatches[:10]:
                print(f"MISMATCH {text}", file=sys.stderr)
            return 1
        print("PASS ib_stats_baseline: both parsers agree on every case (no file written)")
        return 0

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    lines = [
        "# T2.11 IB statistics baseline — every pinned golden stream in evidence/",
        "# produced by: python3 source/nativemetal-825/tools/ib_stats_baseline.py",
        "# two parsers, same input: src/ib_stats_a825.cpp (C++) vs tools/ib_stats_baseline.py",
        f"# cases={len(cases)} parsed={oks} refused={errs} cross_check_mismatches={len(mismatches)}",
        "#",
        "# columns: dwords packets t0 t2 t4pkts/t4dwords t7pkts/t7dwords max pads ctx4 crb",
        "#",
    ]
    for name, words, label, path, stat, err in sorted(
        rows, key=lambda r: (-len(r[1]), r[0])
    ):
        if stat is not None:
            lines.append(
                f"{len(words):6d} {stat['packets']:4d} {stat['t0']:3d} {stat['t2']:3d} "
                f"{stat['t4']:>9s} {stat['t7']:>9s} {stat['max']:5d} {stat['pads']:5d} "
                f"{stat['ctx4']:5d} {stat['crb']:5d}  {name}  [{label}] {{{path}}}"
            )
    if err_rows:
        lines.append("#")
        lines.append("# refused (not a packet stream: a bare predicate body, a value block, or a")
        lines.append("# deliberately broken header used by a negative test):")
        for name, words, label, path, _stat, err in sorted(err_rows, key=lambda r: r[0]):
            lines.append(f"#   {err:16s} dwords={len(words):5d} {name} [{label}] {{{path}}}")

    total_dwords = sum(len(r[1]) for r in ok_rows)
    total_packets = sum(r[4]["packets"] for r in ok_rows)
    lines += [
        "#",
        f"# aggregate over parsed cases: dwords={total_dwords} packets={total_packets}",
        f"# cross-check: {oks}/{oks} parsed cases agree field-by-field between the two parsers"
        if not mismatches else f"# cross-check FAILED: {len(mismatches)} mismatches",
    ]
    for text in mismatches:
        lines.append(f"#   MISMATCH {text}")
    OUT_FILE.write_text("\n".join(lines) + "\n")

    print(f"cases={len(cases)} parsed={oks} refused={errs} mismatches={len(mismatches)}")
    print(f"wrote {OUT_FILE.relative_to(REPO)} ({OUT_FILE.stat().st_size} B, "
          f"{total_dwords} dwords over {total_packets} packets)")
    if mismatches:
        for text in mismatches[:10]:
            print(f"MISMATCH {text}", file=sys.stderr)
        return 1
    if errs > 0:
        print(f"note: {errs} cases are not packet streams and were listed, not parsed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
