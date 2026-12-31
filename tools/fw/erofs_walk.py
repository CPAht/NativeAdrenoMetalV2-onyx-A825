#!/usr/bin/env python3
"""erofs_walk.py — 不做整盘解包，也能拿到 EROFS 的完整清单。

为什么需要它：`fsck.erofs --extract` 碰到**单个**坏压缩簇就整体退出（本机实测 odm_a / product_a
都在中途 exit=1），而 `dump.erofs --ls` 是按目录读的，坏目录可以单独跳过。所以这里逐目录 BFS，
把清单、大小、layout、compression ratio 都记下来，并把失败目录单独列出——既有完整证据，
又不会因为一个坏簇丢掉整棵树。

用法：
    python3 tools/fw/erofs_walk.py IMAGE [--json out.json] [--root /] [--max PATH_PREFIX]
"""

import json
import re
import subprocess
import sys

ROW = re.compile(r"^\s*(\d+)\s+(\d+)\s+(.+?)\s*$")


def ls(image, path, listing=True):
    """返回 ([(nid, type, name)], header_dict) ；失败时 entries 为 None。

    listing=True 用 --ls 列目录；普通文件必须不带 --ls（否则报 failed to list directory contents）。
    """
    cmd = ["dump.erofs", "--path=" + path] + (["--ls"] if listing else []) + [image]
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    out = r.stdout.decode("utf-8", "replace")
    if r.returncode != 0 or "failed" in r.stderr.decode("utf-8", "replace") or \
            "unsupported" in r.stderr.decode("utf-8", "replace"):
        return None, {"error": r.stderr.decode("utf-8", "replace").strip()}
    head = {}
    for line in out.splitlines():
        if line.startswith("Size:"):
            m = re.match(r"Size:\s*(\d+)\s+On-disk size:\s*(\d+)\s+(\S+)", line)
            if m:
                head["size"], head["ondisk"], head["type"] = int(m.group(1)), int(m.group(2)), m.group(3)
        elif line.startswith("NID:"):
            m = re.match(r"NID:\s*(\d+).*Layout:\s*(\d+).*Compression ratio:\s*([\d.]+)%", line)
            if m:
                head["nid"], head["layout"], head["ratio"] = int(m.group(1)), int(m.group(2)), float(m.group(3))
    rows = []
    started = False
    for line in out.splitlines():
        if "FILENAME" in line:
            started = True
            continue
        if not started:
            continue
        m = ROW.match(line)
        if m and m.group(3) not in (".", ".."):
            rows.append((int(m.group(1)), int(m.group(2)), m.group(3)))
    return rows, head


def walk(image, root="/"):
    queue = [root]
    seen = set()
    files, dirs, errors = [], [], []
    while queue:
        path = queue.pop(0)
        if path in seen:
            continue
        seen.add(path)
        rows, head = ls(image, path)
        if rows is None:
            errors.append(dict(path=path, error=head.get("error", "")))
            continue
        for nid, typ, name in rows:
            p = (path.rstrip("/") + "/" + name) if path != "/" else "/" + name
            rec = dict(path=p, nid=nid, type=typ)
            if typ == 2:                      # directory
                dirs.append(rec)
                queue.append(p)
            elif typ == 1:                    # regular file
                _, fh = ls(image, p, listing=False)
                rec.update(size=fh.get("size"), ondisk=fh.get("ondisk"),
                           layout=fh.get("layout"), ratio=fh.get("ratio"))
                if fh.get("error"):
                    rec["error"] = fh["error"]
                    errors.append(dict(path=p, error=fh["error"]))
                files.append(rec)
            else:
                files.append(rec)
    return files, dirs, errors


def main():
    argv = sys.argv[1:]
    if not argv:
        raise SystemExit(__doc__)
    image, js, root = argv[0], None, "/"
    i = 1
    while i < len(argv):
        if argv[i] == "--json":
            js, i = argv[i + 1], i + 2
        elif argv[i] == "--root":
            root, i = argv[i + 1], i + 2
        else:
            i += 1
    files, dirs, errors = walk(image, root)
    total = sum(f.get("size") or 0 for f in files)
    comp = [f for f in files if (f.get("layout") or 0) in (2, 3)]
    print(f"{image}: files={len(files)} dirs={len(dirs)} errors={len(errors)} "
          f"total={total} B ({total / 1048576:.1f} MiB) compressed_files={len(comp)}")
    for e in errors[:10]:
        print(f"  ERROR {e['path']}: {e['error'].splitlines()[0] if e['error'] else ''}")
    if js:
        json.dump(dict(image=image, files=files, dirs=dirs, errors=errors), open(js, "w"), indent=1)
        print(f"json -> {js}")


if __name__ == "__main__":
    main()
