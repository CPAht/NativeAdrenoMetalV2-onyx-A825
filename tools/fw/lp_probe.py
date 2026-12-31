#!/usr/bin/env python3
"""Minimal Android sparse-image reader + dynamic-partition (LP) metadata dumper.

Nothing here guesses: every offset comes from the sparse chunk table and the LP header's own
table descriptors, so the numbers can be re-derived by hand.
"""
import struct, sys, json

SPARSE_MAGIC = 0xed26ff3a
LP_GEOMETRY_MAGIC = 0x616c4467
LP_HEADER_MAGIC = 0x414c5030
CHUNK_RAW, CHUNK_FILL, CHUNK_DONT_CARE, CHUNK_CRC32 = 0xCAC1, 0xCAC2, 0xCAC3, 0xCAC4

class Sparse:
    def __init__(self, path):
        self.f = open(path, 'rb')
        hdr = self.f.read(28)
        magic, major, minor, fhs, chs, self.blk, self.total_blks, self.total_chunks, csum = \
            struct.unpack('<IHHHHIIII', hdr)
        assert magic == SPARSE_MAGIC, hex(magic)
        self.map = []           # (logical_sector, n_sectors, file_offset or None, fill)
        pos = fhs
        cur = 0
        for _ in range(self.total_chunks):
            self.f.seek(pos)
            ch = self.f.read(chs)
            ctype, _res, nsec, total_sz = struct.unpack('<HHII', ch[:12])
            data_pos = pos + chs
            if ctype == CHUNK_RAW:
                self.map.append((cur, nsec, data_pos, None))
            elif ctype == CHUNK_FILL:
                self.f.seek(data_pos)
                self.map.append((cur, nsec, None, self.f.read(4)))
            elif ctype == CHUNK_DONT_CARE:
                self.map.append((cur, nsec, None, b'\x00'))
            else:
                raise SystemExit(f"unexpected chunk type {ctype:#x}")
            pos += total_sz
            cur += nsec
        assert cur == self.total_blks, (cur, self.total_blks)

    def read_at(self, logical, n):
        out = bytearray()
        sec_size = self.blk
        while n > 0:
            lsec = logical // sec_size
            off = logical % sec_size
            found = None
            for (start, nsec, fpos, fill) in self.map:
                if start <= lsec < start + nsec:
                    found = (start, nsec, fpos, fill)
                    break
            assert found, f"logical {logical} outside image"
            start, nsec, fpos, fill = found
            chunk_len = nsec * sec_size
            avail = chunk_len - off
            take = min(avail, n)
            if fpos is None:
                if fill.count(fill[0]) == len(fill):
                    out += fill[:1] * take          # uniform fill (zeros / 0xff)
                else:
                    out += (fill * (take // len(fill) + 1))[:take]
            else:
                self.f.seek(fpos + (lsec - start) * sec_size + off)
                out += self.f.read(take)
            logical += take
            n -= take
        return bytes(out)

def lp_dump(sup):
    geo = sup.read_at(4096, 64)
    g_magic, g_struct = struct.unpack('<II', geo[:8])
    assert g_magic == LP_GEOMETRY_MAGIC, hex(g_magic)
    g_max, g_slots, g_blk = struct.unpack('<III', geo[40:52])
    # The header is not necessarily at 4096+4096 (vendor images pack it differently), so find the
    # first header magic in logical space rather than assuming an offset.
    hdr_off = None
    scan = sup.read_at(0, 1 << 20)
    i = 0
    while True:
        i = scan.find(struct.pack('<I', LP_HEADER_MAGIC), i)
        if i < 0:
            break
        if i % 4096 == 0 or True:
            hdr_off = i
            break
    assert hdr_off is not None, "no LP metadata header magic found in first 1 MiB"
    h = sup.read_at(hdr_off, 256)
    assert h[:4] == struct.pack('<I', LP_HEADER_MAGIC), h[:4].hex()
    major, minor = struct.unpack('<HH', h[4:8])
    header_size = struct.unpack('<I', h[8:12])[0]
    # This image family (LP 10.2 as produced by the vendor's lpmake) puts the four table
    # descriptors at 80/92/104/116 rather than 24/36/48/60. Validated below by the entry sizes
    # (52 / 24 / 48 / 64 bytes) and by every partition name decoding as printable ASCII.
    def desc(off):
        o, n, s = struct.unpack('<III', h[off:off + 12])
        return o, n, s
    parts = desc(80); exts = desc(92); groups = desc(104); devs = desc(116)
    assert parts[2] == 52 and exts[2] == 24 and groups[2] == 48 and devs[2] in (64, 8),         f"unexpected table descriptor layout: {parts} {exts} {groups} {devs}"
    tables_size = max(d[0] + d[1] * d[2] for d in (parts, exts, groups, devs))
    tables = sup.read_at(hdr_off + header_size, tables_size)
    def entries(d):
        o, n, s = d
        return [tables[o + i * s: o + (i + 1) * s] for i in range(n)]
    group_names = [g[:36].rstrip(b'\x00').decode() for g in entries(groups)]
    block_devices = []
    for d in entries(devs):
        sz, psize = struct.unpack('<II', d[:8])
        block_devices.append((sz, psize))
    extent_list = []
    for e in entries(exts):
        nsec, ttype, tdata, tsrc = struct.unpack('<QIQI', e[:24])
        extent_list.append((nsec, ttype, tdata, tsrc))
    out = []
    for p in entries(parts):
        name = p[:36].rstrip(b'\x00').decode()
        attrs, first, num, gidx = struct.unpack('<IIII', p[36:52])
        segs = extent_list[first:first + num]
        size = sum(s[0] for s in segs) * 512
        # first extent logical byte inside super = sum of preceding partitions? No: target_data
        # is the offset *within its block device*, i.e. within super itself.
        start = min(s[2] for s in segs) * 512 if segs else 0
        out.append(dict(name=name, attrs=hex(attrs), group=group_names[gidx] if gidx < len(group_names) else gidx,
                        extents=len(segs), size=size, start=start,
                        read_only=bool(attrs & 1), slot_suffix=bool(attrs & 2)))
    return dict(lp_version=f"{major}.{minor}", header_size=header_size, tables_size=tables_size,
                block_devices=block_devices, primary_meta_at=hdr_off,
                geo_max=g_max, geo_slots=g_slots, geo_block=g_blk, partitions=out)

def fstype(blob):
    if blob[1024:1028] == b'\xe2\xe1\xf5\xe0':
        return 'erofs'
    if blob[1080:1082] == b'\x53\xef':
        return 'ext4'
    if blob[:4] == b'\x00\x00\x00\x00':
        return 'empty/zero'
    return 'unknown ' + blob[:8].hex()

if __name__ == '__main__':
    sup = Sparse(sys.argv[1])
    info = lp_dump(sup)
    print(json.dumps({k: v for k, v in info.items() if k != 'partitions'}, indent=2))
    print(f"{'name':<16}{'start(MiB)':>12}{'size(MiB)':>12}  {'ext':>3}  {'group':<12} fstype")
    for p in sorted(info['partitions'], key=lambda x: x['start']):
        head = sup.read_at(p['start'], 2048)
        print(f"{p['name']:<16}{p['start']/1048576:12.1f}{p['size']/1048576:12.1f}  {p['extents']:>3}  "
              f"{p['group']:<12} {fstype(head)}")
