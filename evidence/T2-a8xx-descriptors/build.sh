#!/bin/bash
# Rebuild the host golden oracles against Mesa 85fda3b (FD825) sources:
#   oracle          - A8XX texture/buffer/sampler descriptor dwords (fd6_view.cc)
#   sampler_oracle  - A8XX sampler dwords via tu_sampler.cc A8XX expressions
#   layout_oracle   - FD825 fdl6_layout_image results (fd6_layout.c)
#   format_probe    - Mesa util_format properties per NmPixelFormat
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="$HERE/../build-host"
OBJ="$HERE/obj"
mkdir -p "$OBJ"
python3 - "$BUILD" "$HERE" "$OBJ" <<'PY'
import json, sys, shlex, os, subprocess
build, here, obj = sys.argv[1], sys.argv[2], sys.argv[3]
cc = json.load(open(os.path.join(build, "compile_commands.json")))
def flags(key_suffix):
    for e in cc:
        if e["file"].endswith(key_suffix):
            cmd = e.get("command")
            args = shlex.split(cmd) if cmd else e["arguments"]
            keep = []
            i = 1
            while i < len(args):
                a = args[i]
                if a == "-MD":
                    i += 1; continue
                if a in ("-MQ", "-MF", "-o"):
                    i += 2; continue
                if a in ("-c", "-fvisibility=hidden"):
                    i += 1; continue
                if a.endswith(key_suffix):
                    i += 1; continue
                keep.append(a)
                i += 1
            return keep
    raise SystemExit("no compile entry for " + key_suffix)
cxx = ["c++"] + flags("fd6_view.cc")
c = ["cc"] + flags("fd6_layout.c")
mesa_fdl = os.path.join(here, "..", "mesa", "src", "freedreno", "fdl")
regs = os.path.join(build, "src", "freedreno", "registers", "adreno")
def run(cmd, cwd):
    print(" ".join(cmd[:2]), "...", os.path.basename(cmd[-1]))
    subprocess.run(cmd, cwd=cwd, check=True)
objs = []
for src, ext in (("fd6_view.cc","cc"),("fd6_format_table.c","c"),("fd6_layout.c","c"),("freedreno_layout.c","c")):
    out = os.path.join(obj, src.rsplit(".",1)[0] + ".o")
    run((cxx if ext=="cc" else c) + ["-c", os.path.join(mesa_fdl, src), "-o", out], build)
    objs.append(out)
libs = [
    os.path.join(build, "src/freedreno/common/libfreedreno_common.a"),
    os.path.join(build, "src/util/libmesa_util.a"),
    os.path.join(build, "src/c11/impl/libmesa_util_c11.a"), "-lz"]
# oracle (descriptors)
o = os.path.join(obj, "oracle.o")
run(cxx + ["-c", os.path.join(here, "oracle.cpp"), "-o", o], build)
run(["c++", "-o", os.path.join(here, "oracle"), o] + objs + libs, build)
# sampler_oracle
so = os.path.join(obj, "sampler_oracle.o")
run(cxx + [f"-I{regs}", "-c", os.path.join(here, "sampler_oracle.cpp"), "-o", so], build)
run(["c++", "-o", os.path.join(here, "sampler_oracle"), so], build)
# layout_oracle
lo = os.path.join(obj, "layout_oracle.o")
run(cxx + ["-c", os.path.join(here, "layout_oracle.cpp"), "-o", lo], build)
run(["c++", "-o", os.path.join(here, "layout_oracle"), lo] + objs + libs, build)
# format_probe
fo = os.path.join(obj, "format_probe.o")
run(cxx + ["-c", os.path.join(here, "format_probe.cpp"), "-o", fo], build)
run(["c++", "-o", os.path.join(here, "format_probe"), fo,
     os.path.join(build, "src/freedreno/common/libfreedreno_common.a"),
     os.path.join(build, "src/util/libmesa_util.a"),
     os.path.join(build, "src/c11/impl/libmesa_util_c11.a"), "-lz"], build)
# gmem_probe (FD825 fd_dev_info_raw + fd6_calc_gmem_cache_offsets)
if os.path.exists(os.path.join(here, "gmem_probe.cpp")):
    go = os.path.join(obj, "gmem_probe.o")
    run(cxx + ["-c", os.path.join(here, "gmem_probe.cpp"), "-o", go], build)
    run(["c++", "-o", os.path.join(here, "gmem_probe"), go,
         os.path.join(build, "src/freedreno/common/libfreedreno_common.a"),
         os.path.join(build, "src/util/libmesa_util.a"),
         os.path.join(build, "src/c11/impl/libmesa_util_c11.a"), "-lz"], build)
# gmem_oracle (Mesa tu_pass.cc / tu_util.cc GMEM tile-plan transcription, FD825 dev info linked)
if os.path.exists(os.path.join(here, "gmem_oracle.cpp")):
    po = os.path.join(obj, "gmem_oracle.o")
    run(cxx + [f"-I{regs}", "-c", os.path.join(here, "gmem_oracle.cpp"), "-o", po], build)
    run(["c++", "-o", os.path.join(here, "gmem_oracle"), po,
         os.path.join(build, "src/freedreno/common/libfreedreno_common.a"),
         os.path.join(build, "src/util/libmesa_util.a"),
         os.path.join(build, "src/c11/impl/libmesa_util_c11.a"), "-lz"], build)
print("built oracle, sampler_oracle, layout_oracle, format_probe, gmem_probe, gmem_oracle ->", here)
PY
