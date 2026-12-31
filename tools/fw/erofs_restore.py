#!/usr/bin/env python3
"""erofs_restore.py — 用 `dump.erofs --cat` 逐文件还原目录树，绕过 fsck.erofs 的一处坏簇即整体退出。

`fsck.erofs --extract` 在本机实测会在**单个**坏压缩簇处直接 exit=1（odm_a / product_a 都中招），
而 `dump.erofs --cat` 是按文件读的。配合 `erofs_walk.py` 的 JSON 清单，就能把能读的文件全部落地，
并且逐个校验大小，把读不出来的单独列出来。

用法：
    python3 tools/fw/erofs_walk.py IMAGE --json list.json
    python3 tools/fw/erofs_restore.py IMAGE list.json OUTDIR [--skip-existing]
"""

import json
import os
import subprocess
import sys


def main():
    argv = sys.argv[1:]
    if len(argv) < 3:
        raise SystemExit(__doc__)
    image, listjson, outdir = argv[0], argv[1], argv[2]
    skip = "--skip-existing" in argv

    data = json.load(open(listjson))
    os.makedirs(outdir, exist_ok=True)
    ok = bad = 0
    badpaths = []
    for f in data["files"]:
        if f.get("type") != 1 or not f.get("size"):
            continue
        dst = os.path.join(outdir, f["path"].lstrip("/"))
        if skip and os.path.exists(dst) and os.path.getsize(dst) == f["size"]:
            ok += 1
            continue
        os.makedirs(os.path.dirname(dst) or outdir, exist_ok=True)
        r = subprocess.run(["dump.erofs", "--cat", "--path=" + f["path"], image],
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        if r.returncode == 0 and len(r.stdout) == f["size"]:
            with open(dst, "wb") as o:
                o.write(r.stdout)
            ok += 1
        else:
            bad += 1
            badpaths.append((f["path"], f["size"], len(r.stdout), r.returncode))
    print(f"restored {ok} files, failed {bad} into {outdir}")
    for p, want, got, rc in badpaths:
        print(f"  FAIL {p} want={want} got={got} rc={rc}")


if __name__ == "__main__":
    main()
