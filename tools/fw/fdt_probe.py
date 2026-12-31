#!/usr/bin/env python3
"""DTBO (0xd7b7ab1e) + FDT parser used to pull hardware truth out of vendor images.

Prints, for every overlay entry, the nodes whose name or properties match a keyword set
(gpu / gmu / kgsl / adreno / panel / mdss / gmem / ubwc / bus / clock). Values are shown as
u32 lists (big-endian, as stored) plus their decimal form, so the numbers can be checked by hand.
"""
import struct, sys

DTBO_MAGIC = 0xd7b7ab1e
FDT_MAGIC = 0xd00dfeed
FDT_BYTES = b'\xd0\x0d\xfe\xed'

def dtbo_entries(path):
    f = open(path, 'rb')
    h = f.read(32)
    magic, total, hsize, entry_size, count, off, page, ver = struct.unpack('>8I', h)
    assert magic == DTBO_MAGIC, hex(magic)
    out = []
    for i in range(count):
        f.seek(off + i * entry_size)
        e = f.read(32)
        size, offset, dt_id, rev, custom = struct.unpack('>5I', e[:20])
        out.append(dict(index=i, size=size, offset=offset, id=dt_id, rev=rev, name_len=None))
    return out, page, ver, total

class Fdt:
    def __init__(self, blob):
        magic, self.total, self.off_struct, self.off_strings, self.off_rsv, ver, lastcomp, \
            self.boot_cpuid, self.size_strings, self.size_struct = struct.unpack('>10I', blob[:40])
        assert magic == FDT_MAGIC, hex(magic)
        self.blob = blob
        self.strings = blob[self.off_strings:self.off_strings + self.size_strings]
        self.struct = blob[self.off_struct:self.off_struct + self.size_struct]

    def nodes(self):
        """Yield (path, [(prop, value_bytes), ...]) in depth-first order."""
        pos = 0
        stack = []
        props = []
        while pos < len(self.struct):
            tok, = struct.unpack('>I', self.struct[pos:pos + 4]); pos += 4
            if tok == 1:      # FDT_BEGIN_NODE
                end = self.struct.index(b'\0', pos)
                name = self.struct[pos:end].decode('latin1')
                pos = end + 1
                pos = (pos + 3) & ~3
                stack.append(name)
                props = []
            elif tok == 2:    # FDT_END_NODE
                path = '/' + '/'.join(n for n in stack if n)
                yield path, props
                stack.pop()
                props = []
            elif tok == 3:    # FDT_PROP
                ln, nameoff = struct.unpack('>II', self.struct[pos:pos + 8]); pos += 8
                val = self.struct[pos:pos + ln]
                pos = (pos + ln + 3) & ~3
                end = self.strings.index(b'\0', nameoff)
                props.append((self.strings[nameoff:end].decode('latin1'), val))
            elif tok == 4:    # FDT_NOP
                pass
            elif tok == 9:    # FDT_END
                break
            else:
                raise SystemExit(f"bad token {tok:#x} at {pos}")

def fmt(v):
    if len(v) % 4 == 0 and len(v) > 0:
        words = struct.unpack('>%dI' % (len(v) // 4), v)
        dec = ','.join(str(w) for w in words)
        if len(v) <= 4:
            return f"<{dec}>"
        return f"[{len(words)} words] {dec}"
    try:
        s = v.rstrip(b'\0').decode()
        if s.isprintable() and s:
            return repr(s)
    except UnicodeDecodeError:
        pass
    return v.hex()

KEYS = sys.argv[2].split(',') if len(sys.argv) > 2 else \
    ['gpu', 'gmu', 'kgsl', 'adreno', 'panel', 'mdss', 'gmem', 'ubwc', 'bus', 'clock', 'opp', 'freq']

def want(text):
    t = text.lower()
    return any(k in t for k in KEYS)

def containers(data):
    """A vendor dtbo.img may hold several concatenated dtbo tables (slot A / slot B / variants)."""
    pos = 0
    out = []
    while pos + 32 <= len(data):
        magic, total = struct.unpack('>2I', data[pos:pos + 8])
        if magic != DTBO_MAGIC or total == 0 or pos + total > len(data):
            break
        out.append((pos, total))
        pos += (total + 4095) & ~4095
    return out

if __name__ == '__main__':
    data = open(sys.argv[1], 'rb').read()
    plain = data[:4] == FDT_BYTES
    if plain:
        # a bare .dtb / vendor_boot dtb area: one or more concatenated FDT blobs, no dtbo header
        entries = []
        pos = 0
        while pos + 8 <= len(data) and data[pos:pos + 4] == FDT_BYTES:
            tot = struct.unpack('>I', data[pos + 4:pos + 8])[0]
            entries.append(dict(index=len(entries), size=tot, offset=pos))
            pos += (tot + 4095) & ~4095
        print(f"# {sys.argv[1]}: {len(entries)} bare FDT blob(s) in {len(data)} B")
    found = [] if plain else containers(data)
    if not plain:
        print(f"# {sys.argv[1]}: {len(found)} dtbo container(s) in {len(data)} B")
        entries, page, ver, total = dtbo_entries(sys.argv[1])
        print(f"# container 0: {len(entries)} entries, total {total} B, page {page}, version {ver}")
    for e in entries:
        blob = data[e['offset']:e['offset'] + e['size']]
        if blob[:4] != FDT_BYTES:
            print(f"## entry {e['index']} size {e['size']}: not an FDT ({blob[:8].hex()})")
            continue
        fdt = Fdt(blob)
        hits = []
        for path, props in fdt.nodes():
            if want(path) or any(want(p) for p, _ in props):
                hits.append((path, props))
        print(f"## entry {e['index']} size {e['size']}: {len(hits)} matching nodes")
        for path, props in hits:
            print(f"  {path or '/'}")
            for p, v in props:
                print(f"    {p} = {fmt(v)}")
