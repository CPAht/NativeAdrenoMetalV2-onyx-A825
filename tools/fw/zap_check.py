#!/usr/bin/env python3
"""zap_check.py — 把 adreno8_zap.c 的解析规则原样搬到 Python，离线判定一个 zap.mbn 能不能被驱动接受。

驱动侧（`bsd/dev/adreno8/adreno8_zap.c:adreno8_zap_parse()`）的硬规则，逐条照抄：
  * size >= 52；magic "\\177ELF\\1\\1\\1"；u16@40 == 52（e_ehsize）；u16@42 == 32（e_phentsize）；
    u32@20 == 1（e_version）
  * phoff = u32@28 >= 52；2 <= phnum = u16@44 <= 32；phoff + phnum*32 在文件内
  * 第一个程序头：type != 1、p_offset == 0；header_size = p_filesz >= phoff+phnum*32 且 <= size
  * 从第 2 个程序头起：flags&0x07000000 == 0x02000000 的是 hash 段（只能一个、filesz 非 0）
    type == 1 且 memsz > 0 的是可加载段（必须带 0x08000000、filesz <= memsz、地址不溢出、互不重叠）
  * 收尾：有 hash、段数 > 0、minimum 4K 对齐、header_size <= 4096、hash_size <= 4096-header_size、
    memory_size = align(最高地址) - minimum 且 <= ADRENO8_ZAP_SIZE(0x2000)

用法：
    python3 tools/fw/zap_check.py gen80000_zap.mbn [more.mbn ...]
"""

import struct
import sys

ZAP_BASE = 0x9B09A000
ZAP_SIZE = 0x2000
METADATA_MAX = 4096
SEGMENTS = 8


def check(data):
    n = len(data)
    out = {"size": n, "ok": False, "reasons": [], "segments": []}
    if n < 52:
        out["reasons"].append("file < 52 B")
        return out
    if data[:7] != b"\x7fELF\x01\x01\x01":
        out["reasons"].append("magic is not ELF32-LE (\\177ELF\\1\\1\\1)")
        return out
    ehsize, phentsize, phnum, version = (struct.unpack_from("<H", data, 40)[0],
                                         struct.unpack_from("<H", data, 42)[0],
                                         struct.unpack_from("<H", data, 44)[0],
                                         struct.unpack_from("<I", data, 20)[0])
    phoff = struct.unpack_from("<I", data, 28)[0]
    if ehsize != 52 or phentsize != 32 or version != 1:
        out["reasons"].append(f"header triple mismatch: ehsize={ehsize} phentsize={phentsize} version={version}")
    if phoff < 52 or not (2 <= phnum <= 32) or phoff + phnum * 32 > n:
        out["reasons"].append(f"bad program header table: phoff={phoff} phnum={phnum}")
        return out

    def ph(i):
        b = phoff + i * 32
        t, off, va, pa, fs, ms, fl, al = struct.unpack_from("<IIIIIIII", data, b)
        return dict(type=t, offset=off, address=va, filesz=fs, memsz=ms, flags=fl)

    z = ph(0)
    header_size = z["filesz"]
    if z["type"] == 1 or z["offset"] != 0:
        out["reasons"].append(f"first program header must be metadata (type={z['type']} offset={z['offset']})")
    if header_size < phoff + phnum * 32 or header_size > n:
        out["reasons"].append(f"header_size {header_size} out of [{phoff + phnum * 32}, {n}]")

    hash_off = hash_size = None
    minimum, maximum, count = None, 0, 0
    for i in range(1, phnum):
        p = ph(i)
        if (p["flags"] & 0x07000000) == 0x02000000:
            if hash_off is not None or p["filesz"] == 0 or p["offset"] + p["filesz"] > n:
                out["reasons"].append("bad hash segment")
                continue
            hash_off, hash_size = p["offset"], p["filesz"]
            continue
        if p["type"] != 1 or p["memsz"] == 0:
            continue
        if not (p["flags"] & 0x08000000) or count == SEGMENTS or p["filesz"] > p["memsz"] or \
                p["offset"] + p["filesz"] > n or p["address"] + p["memsz"] > 0xFFFFFFFF - 4095:
            out["reasons"].append(f"bad loadable segment at ph {i}")
            continue
        out["segments"].append(p)
        count += 1
        minimum = p["address"] if minimum is None else min(minimum, p["address"])
        maximum = max(maximum, p["address"] + p["memsz"])

    if hash_off is None:
        out["reasons"].append("no hash segment (flags 0x02xxxxxx)")
    if count == 0:
        out["reasons"].append("no loadable segment")
    if minimum is not None and minimum & 4095:
        out["reasons"].append(f"minimum address {minimum:#x} not 4K aligned")
    if header_size > METADATA_MAX:
        out["reasons"].append(f"header_size {header_size} > {METADATA_MAX}")
    if hash_size is not None and hash_size > METADATA_MAX - header_size:
        out["reasons"].append(f"hash_size {hash_size} > {METADATA_MAX}-{header_size}")
    if minimum is not None:
        memory_size = ((maximum + 4095) & ~4095) - minimum
        out["memory_size"] = memory_size
        if memory_size == 0 or memory_size > ZAP_SIZE:
            out["reasons"].append(f"memory_size {memory_size} outside 1..{ZAP_SIZE}")
    out["header_size"] = header_size
    out["hash_offset"], out["hash_size"] = hash_off, hash_size
    out["minimum"] = minimum
    out["count"] = count
    out["ok"] = not out["reasons"]
    return out


def main():
    argv = sys.argv[1:]
    if not argv:
        raise SystemExit(__doc__)
    for path in argv:
        data = open(path, "rb").read()
        r = check(data)
        print(f"\n{path}  ({r['size']} B)  ->  {'ACCEPT' if r['ok'] else 'REJECT'}")
        if r.get("segments"):
            print(f"  metadata {r['header_size']} B, hash {r['hash_size']} B @ {r.get('hash_offset')}, "
                  f"{r['count']} loadable segment(s), minimum {r['minimum']:#x}, memory_size {r['memory_size']}")
            for s in r["segments"]:
                print(f"    load: file {s['offset']}+{s['filesz']} -> {s['address']:#x}+{s['memsz']} "
                      f"flags {s['flags']:#010x}")
        for why in r["reasons"]:
            print(f"  why-rejected: {why}")


if __name__ == "__main__":
    main()
