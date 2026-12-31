#!/usr/bin/env python3
"""Dump the GPU-relevant truth out of a device DTB extracted from vendor_boot.

usage: dtb_gpu_truth.py <dtb>
Reports, per speed bin, the OPP ladder (freq / level / bus / ACD), then the GMU node, the KGSL
SMMU + QTB, and the reserved microcode region. These are the numbers the A8XX PM4 emitter and the
iOS-side KGSL port have to agree with; nothing here is inferred.
"""
import re, struct, sys
from fdt_probe import Fdt

def u32(v):
    return struct.unpack('>%dI' % (len(v) // 4), v)

data = open(sys.argv[1], 'rb').read()
nodes = list(Fdt(data).nodes())
print("### GPU OPP ladder (per speed bin)")
pat = re.compile(r'/soc/qcom,kgsl-3d0@3d00000/qcom,gpu-pwrlevel-bins/qcom,gpu-pwrlevels-(\d+)'
                 r'/qcom,gpu-pwrlevel@(\d+)$')
for path, props in nodes:
    m = pat.match(path)
    if not m:
        continue
    d = {p: u32(v)[0] for p, v in props if len(v) == 4}
    f = d.get('qcom,gpu-freq')
    print(f"bin{m.group(1)} lvl{m.group(2)}: {f // 1000000 if f else None:>4} MHz "
          f"level={d.get('qcom,level')} bus={d.get('qcom,bus-min')}..{d.get('qcom,bus-max')} "
          f"acd={hex(d.get('qcom,acd-level', 0))}")
print()
print("### GMU / SMMU / microcode region")
for path, props in nodes:
    if not any(k in path for k in ('gpu_microcode_region', 'zap-shader', 'qcom,gmu@',
                                   'kgsl-smmu@3da0000', 'gpu_qtb@')):
        continue
    if 'pwrlevel' in path:
        continue
    print(f"== {path}")
    for p, v in props:
        s = str(u32(v)) if v and len(v) % 4 == 0 else repr(v[:64])
        print(f"   {p} = {s[:200]}")
