#!/usr/bin/env python3
"""Emit a sha256 manifest of GPU-relevant files pulled out of an already-extracted erofs tree.

usage: erofs_asset_manifest.py <extracted-root> [out.txt]
Expects the layout produced by `fsck.erofs --extract=DIR vendor_dlkm_a.img` (modules live under
lib/modules) plus any files dumped with `dump.erofs --cat --path=/firmware/<name>`.
Only names and hashes are published; the vendor blobs themselves stay out of the repo.
"""
import hashlib, os, sys

root = sys.argv[1]
out = open(sys.argv[2], 'w') if len(sys.argv) > 2 else sys.stdout
rows = []
for dirpath, _dirs, files in os.walk(root):
    for f in files:
        p = os.path.join(dirpath, f)
        if not os.path.isfile(p) or os.path.islink(p):
            continue
        rel = os.path.relpath(p, root)
        h = hashlib.sha256()
        with open(p, 'rb') as fh:
            for chunk in iter(lambda: fh.read(1 << 20), b''):
                h.update(chunk)
        rows.append((rel, os.path.getsize(p), h.hexdigest()))
for rel, size, digest in sorted(rows):
    out.write(f"{digest}  {size:>10d}  {rel}\n")
out.write(f"# {len(rows)} file(s) under {root}\n")
