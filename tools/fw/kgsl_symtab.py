#!/usr/bin/env python3
"""kgsl_symtab.py — 用 ELF 结构（不是 strings）分析内核模块真正导出的符号。

为什么不能只 `strings`：`strings msm_kgsl.ko | grep gen8_` 数到的是「出现过的名字」，
里面混着 `__bpf_trace_*`、`__kcfi_typeid_*`、`__UNIQUE_ID_*` 这类 trace/kcfi 伪符号，
而且无法回答「哪些是真正 EXPORT_SYMBOL 出去的」。本工具读 ELF 结构：

  1. `.symtab` + `.strtab` —— 模块内部全部符号（STT_FUNC 带大小、STT_OBJECT、绑定）；
  2. `__ksymtab` / `__ksymtab_gpl` + `__ksymtab_strings` —— 真正对外导出的表。
     内核 6.6 单模块（.o，未链接）里这些字段是 **PREL32 重定位占位（初值 0）**，
     真值在 `.rela___ksymtab*` 里，必须自己按 `S + A - P` 应用一次重定位才读得出名字；
  3. `__kcfi_typeids`、`__bpf_trace_*` 等 —— 单独归类，不计入函数数。

用法：
    python3 tools/fw/kgsl_symtab.py msm_kgsl.ko [--prefix gen8_] [--json out.json]
"""

import json
import struct
import sys

STT_OBJECT, STT_FUNC, STT_SECTION, STT_FILE = 1, 2, 3, 4
STB_LOCAL, STB_GLOBAL, STB_WEAK = 0, 1, 2
R_AARCH64_ABS32, R_AARCH64_ABS64 = 258, 257
R_AARCH64_PREL32, R_AARCH64_PREL64 = 261, 260


class Elf:
    def __init__(self, path):
        self.data = open(path, "rb").read()
        d = self.data
        if d[:4] != b"\x7fELF":
            raise SystemExit("not an ELF")
        if d[4] != 2:
            raise SystemExit("only ELF64 supported (aarch64 .ko)")
        self.end = "<" if d[5] == 1 else ">"
        (self.e_shoff,) = struct.unpack_from(self.end + "Q", d, 0x28)
        (self.e_shentsize,) = struct.unpack_from(self.end + "H", d, 0x3A)
        (self.e_shnum,) = struct.unpack_from(self.end + "H", d, 0x3C)
        (self.e_shstrndx,) = struct.unpack_from(self.end + "H", d, 0x3E)
        self.secs = []
        for i in range(self.e_shnum):
            b = self.e_shoff + i * self.e_shentsize
            (name, typ, flags, addr, off, size, link, info, align,
             entsize) = struct.unpack_from(self.end + "IIQQQQIIQQ", d, b)
            self.secs.append(dict(i=i, name_off=name, type=typ, flags=flags, addr=addr,
                                  off=off, size=size, link=link, info=info,
                                  entsize=entsize, bytes=None))
        shstr = self.secs[self.e_shstrndx]
        for s in self.secs:
            s["name"] = self.cstr(shstr["off"] + s["name_off"])

    def cstr(self, off):
        if off < 0 or off >= len(self.data):
            return ""
        e = self.data.find(b"\0", off)
        return self.data[off:e].decode("utf-8", "replace")

    def sec(self, name):
        for s in self.secs:
            if s["name"] == name or s["name"] == "." + name:
                return s
        return None

    def mutable(self, s):
        if s["bytes"] is None:
            s["bytes"] = bytearray(self.data[s["off"]:s["off"] + s["size"]])
        return s["bytes"]

    # ---------- 符号表 ----------
    def symbols(self):
        s = self.sec("symtab")
        if not s:
            return [], 0
        strtab = self.secs[s["link"]]
        out = []
        for i in range(0, s["size"] - s["entsize"] + 1, s["entsize"]):
            name_off, info, other, shndx, value, size = struct.unpack_from(
                self.end + "IBBHQQ", self.data, s["off"] + i)
            typ, bind = info & 0xF, info >> 4
            # 索引必须与原始 symtab 一一对应（重定位用原始下标引用符号），
            # 所以 SECTION/FILE 也要占位，只在统计时过滤掉。
            out.append(dict(name=self.cstr(strtab["off"] + name_off), type=typ,
                            bind=bind, shndx=shndx, value=value, size=size))
        return out, s["size"] // s["entsize"]

    # ---------- 重定位 ----------
    def apply_relocs(self):
        """把 .rela* 应用到对应目标段（PREL32 占位 → 真实相对值）。返回应用条数。"""
        syms, _ = self.symbols()
        n = 0
        for r in self.secs:
            if r["type"] != 4:  # SHT_RELA
                continue
            tgt = self.secs[r["info"]]
            buf = self.mutable(tgt)
            for i in range(0, r["size"] - 23, 24):
                off, info, addend = struct.unpack_from(self.end + "QQq", self.data, r["off"] + i)
                symi, rtype = info >> 32, info & 0xFFFFFFFF
                if symi >= len(syms):
                    continue
                S = syms[symi]["value"]
                P = tgt["addr"] + off
                v = S + addend - P if rtype in (R_AARCH64_PREL32, R_AARCH64_PREL64) else S + addend
                if off + 8 > len(buf):
                    continue
                if rtype in (R_AARCH64_PREL32, R_AARCH64_ABS32):
                    struct.pack_into(self.end + "I", buf, off, v & 0xFFFFFFFF)
                elif rtype in (R_AARCH64_PREL64, R_AARCH64_ABS64):
                    struct.pack_into(self.end + "q", buf, off, v)
                n += 1
        return n

    # ---------- 导出表 ----------
    def ksymtab(self):
        """解析 __ksymtab / __ksymtab_gpl 的 PREL32 重定位，还原真正导出符号。

        未链接的 .ko 里这三元组初值全 0，真值在 `.rela___ksymtab*` 中：
            field = addr(name) + A - addr(field)
        因为段地址都是 0，名字在 `__ksymtab_strings` 内的偏移就是 `st_value + A`，
        所以直接读重定位（符号 + 加数），不用"应用后再反算"，避免跨段基准搞错。
        """
        syms, _ = self.symbols()
        strs = self.sec("__ksymtab_strings")
        out = []
        for nm in ("__ksymtab", "__ksymtab_gpl"):
            k = self.sec(nm)
            if not k:
                continue
            entries = {}
            for r in self.secs:
                if r["type"] != 4 or r["info"] != k["i"]:
                    continue
                for i in range(0, r["size"] - 23, 24):
                    off, info, addend = struct.unpack_from(self.end + "QQq",
                                                           self.data, r["off"] + i)
                    symi, rtype = info >> 32, info & 0xFFFFFFFF
                    if symi >= len(syms):
                        continue
                    e = entries.setdefault(off // 12, {})
                    field = off % 12
                    target = syms[symi]["value"] + addend
                    if field == 4 and strs:
                        e["name"] = self.cstr(strs["off"] + target)
                    elif field == 0:
                        e["value_sym"] = syms[symi]["value"] + addend
                    e.setdefault("rtype", rtype)
            for idx in sorted(entries):
                name = entries[idx].get("name", "")
                if not name or not all(32 <= ord(c) < 127 for c in name):
                    continue
                out.append(dict(section=nm, index=idx, name=name,
                                value=entries[idx].get("value_sym")))
        return out


def main():
    argv = sys.argv[1:]
    if not argv:
        raise SystemExit(__doc__)
    path, prefix, js = argv[0], "gen8_", None
    i = 1
    while i < len(argv):
        if argv[i] == "--prefix":
            prefix, i = argv[i + 1], i + 2
        elif argv[i] == "--json":
            js, i = argv[i + 1], i + 2
        else:
            i += 1

    e = Elf(path)
    syms, raw_entries = e.symbols()
    nrel = e.apply_relocs()
    ks = e.ksymtab()

    print(f"file: {path}  ({len(e.data)} B, ELF64{'-LE' if e.end=='<' else '-BE'})")
    print(f"sections: {len(e.secs)}  .symtab 条目: {raw_entries}  应用重定位: {nrel}")

    syms = [s for s in syms if s["type"] not in (STT_SECTION, STT_FILE)]
    funcs = [s for s in syms if s["type"] == STT_FUNC and s["size"] > 0]
    objs = [s for s in syms if s["type"] == STT_OBJECT]
    glob = [s for s in funcs if s["bind"] == STB_GLOBAL]
    print(f"STT_FUNC(带大小): {len(funcs)}  GLOBAL: {len(glob)}   LOCAL: {len(funcs)-len(glob)}")
    print(f"STT_OBJECT: {len(objs)}")

    pseudo = {}
    for s in syms:
        for p in ("__bpf_trace_", "__bpf_raw_tp", "__kcfi_typeid_", "__UNIQUE_ID_",
                  "__param_", "_note_", "__SCK__"):
            if s["name"].startswith(p):
                pseudo[p] = pseudo.get(p, 0) + 1
    print("伪符号（不计函数数）: " + (", ".join(f"{k}*={v}" for k, v in
                                             sorted(pseudo.items())) or "无"))

    pf = sorted([s for s in funcs if s["name"].startswith(prefix)],
                key=lambda s: -s["size"])
    print(f"\nSTT_FUNC 前缀 {prefix}: {len(pf)} 个")
    for s in pf[:45]:
        print(f"  {s['size']:6d} B  {'G' if s['bind'] == STB_GLOBAL else 'l'}  {s['name']}")

    print(f"\n真正 EXPORT_SYMBOL（__ksymtab*）: {len(ks)} 个")
    for k in ks:
        print(f"  [{k['section']}] {k['name']}")
    kg = [k["name"] for k in ks if k["name"].startswith(prefix)]
    print(f"  其中 {prefix} 前缀: {len(kg)}")

    if js:
        json.dump(dict(path=path, n_syms=raw_entries, funcs=len(funcs),
                       glob_funcs=len(glob), objects=len(objs),
                       pseudo=pseudo, prefix=prefix,
                       prefixed_funcs=[dict(name=s["name"], size=s["size"],
                                            bind=s["bind"]) for s in pf],
                       exports=[k["name"] for k in ks]), open(js, "w"), indent=1)
        print(f"\njson -> {js}")


if __name__ == "__main__":
    main()
