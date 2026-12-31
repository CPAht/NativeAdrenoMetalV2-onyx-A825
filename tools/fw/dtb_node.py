#!/usr/bin/env python3
"""Dump every property of DTB nodes whose path contains a substring.

usage: dtb_node.py <dtb> <substr> [maxbytes]
Formats u32 arrays as decimal lists so register values / OPP tables can be read directly.
"""
import struct, sys
from fdt_probe import Fdt

def show(name, v):
    if len(v) % 4 == 0 and v:
        w = struct.unpack('>%dI' % (len(v)//4), v)
        s = ','.join(str(x) for x in w)
        return f"<{s}>" if len(w) == 1 else f"[{len(w)}] {s}"
    txt = v.rstrip(b'\0')
    if txt and all(32 <= c < 127 or c == 0 for c in txt):
        return repr(txt.decode('latin1'))
    return v.hex()

data = open(sys.argv[1], 'rb').read()
sub = sys.argv[2]
cap = int(sys.argv[3]) if len(sys.argv) > 3 else 4000
shown = 0
for path, props in Fdt(data).nodes():
    if sub not in path:
        continue
    print(f"== {path}")
    for p, v in props:
        line = f"  {p} = {show(p, v)}"
        print(line[:cap] + (' …' if len(line) > cap else ''))
    shown += 1
print(f"# {shown} node(s) matched {sub!r}")
