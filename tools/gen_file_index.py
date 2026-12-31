#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Regenerate docs/FILE-INDEX.md from the working tree.

The preamble (purpose + source-mapping table) is preserved verbatim from the existing file; only
the per-directory listings and the final total are rebuilt, so `git diff docs/FILE-INDEX.md` shows
exactly which files were added or removed.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
INDEX = REPO / "docs" / "FILE-INDEX.md"


def tracked_files() -> list[str]:
    out = subprocess.run(["git", "-c", "core.quotePath=false", "ls-files", "-z"], cwd=REPO,
                        capture_output=True, text=True, check=True)
    files = [line for line in out.stdout.split("\0") if line]
    # Files created but not yet staged still belong in the index.
    status = subprocess.run(["git", "-c", "core.quotePath=false", "status", "--porcelain",
                             "-uall", "-z"], cwd=REPO, capture_output=True, text=True, check=True)
    for entry in status.stdout.split("\0"):
        line = "?? " + entry[3:] if entry.startswith("?? ") else ""
        if line.startswith("?? "):
            path = line[3:]
            if path.endswith("/"):
                for sub in (REPO / path).rglob("*"):
                    if sub.is_file():
                        rel = sub.relative_to(REPO).as_posix()
                        if rel not in files:
                            files.append(rel)
            elif path not in files:
                files.append(path)
    return sorted(set(files))


def main() -> int:
    existing = INDEX.read_text().splitlines()
    cut = next(i for i, line in enumerate(existing) if line.startswith("## `"))
    preamble = existing[:cut]
    while preamble and preamble[-1] == "":
        preamble.pop()

    files = [f for f in tracked_files() if not f.startswith(".git/")]
    groups: dict[str, list[str]] = {}
    for f in files:
        parent = str(Path(f).parent.as_posix())
        groups.setdefault("." if parent == "." else parent, []).append(f)

    lines = list(preamble) + [""]
    for directory in sorted(groups, key=lambda d: (d != ".", d)):
        entries = sorted(groups[directory], key=lambda p: Path(p).name)
        lines.append(f"## `{directory}` ({len(entries)} 个文件)")
        lines.append("")
        for entry in entries:
            size = (REPO / entry).stat().st_size
            lines.append(f"- `{Path(entry).name}` — {size:,} B")
        lines.append("")
    lines.append("---")
    lines.append("")
    lines.append(f"**合计：{len(files)} 个文件**（不含 `.git`）。")
    INDEX.write_text("\n".join(lines) + "\n")
    print(f"FILE-INDEX.md: {len(files)} files, {(REPO / 'docs/FILE-INDEX.md').stat().st_size:,} B")
    return 0


if __name__ == "__main__":
    sys.exit(main())
