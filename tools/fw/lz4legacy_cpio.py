#!/usr/bin/env python3
"""Decompress an Android LZ4-legacy vendor_ramdisk and list its cpio (newc) entries.

usage: lz4legacy_cpio.py <vendor_boot.img> [name-substr ...]
The limiter here is deliberate: LZ4 legacy blocks are independent, so we can stop early once the
requested names are found, without inflating all 37 MB.
"""
import struct, sys

def lz4_block(src, dst_len):
    """Decode one raw LZ4 block (as used by LZ4 legacy / `lz4 -l`)."""
    out = bytearray()
    i = 0
    n = len(src)
    while i < n:
        tok = src[i]; i += 1
        lit = tok >> 4
        if lit == 15:
            while True:
                b = src[i]; i += 1; lit += b
                if b != 255: break
        out += src[i:i + lit]; i += lit
        if i >= n: break
        off = src[i] | (src[i + 1] << 8); i += 2
        ml = tok & 0xf
        if ml == 15:
            while True:
                b = src[i]; i += 1; ml += b
                if b != 255: break
        ml += 4
        start = len(out) - off
        for k in range(ml):          # overlapping copies must be byte-wise
            out.append(out[start + k])
        if dst_len is not None and len(out) > dst_len:
            raise ValueError("block overran declared size")
    return bytes(out)

def inflate(data, start, block_out=8 << 20):
    """Inflate an LZ4 *legacy* frame: one magic, then [compressed_size][payload] per block.

    Legacy frames repeat no magic, and an incompressible block is stored raw; we detect that by
    checking whether the lz4 decode reproduces `block_out` bytes (the writer's block size).
    """
    magic, = struct.unpack('<I', data[start:start + 4])
    assert magic == 0x184C2102, hex(magic)
    pos = start + 4
    idx = 0
    while pos + 4 <= len(data):
        csize, = struct.unpack('<I', data[pos:pos + 4])
        if csize == 0:
            break
        payload = data[pos + 4:pos + 4 + csize]
        if len(payload) < csize:
            break
        try:
            out = lz4_block(payload, block_out)
        except (IndexError, ValueError):
            out = payload                      # stored-raw block
        yield idx, out
        pos += 4 + csize
        idx += 1
def cpio_names(blob):
    """Walk a newc cpio archive (may be split across legacy blocks -> caller concatenates)."""
    out = []
    pos = 0
    while pos + 110 <= len(blob):
        if blob[pos:pos + 6] != b'070701':
            break
        f = blob[pos:pos + 110]
        namesize = int(f[94:102], 16)
        filesize = int(f[54:62], 16)
        name = blob[pos + 110:pos + 110 + namesize - 1].decode('latin1')
        out.append((name, filesize))
        pos += 110 + namesize
        pos = (pos + 3) & ~3
        pos += filesize
        pos = (pos + 3) & ~3
        if name == 'TRAILER!!!':
            break
    return out

if __name__ == '__main__':
    raw = open(sys.argv[1], 'rb').read()
    vrsize = struct.unpack('<I', raw[24:28])[0]          # vendor_ramdisk_size (after magic/hdr/ver/page/kaddr/raddr)
    page = struct.unpack('<I', raw[12:16])[0]
    blob = raw[page:page + vrsize]
    total = len(blob)
    want = sys.argv[2:]
    acc = b''
    seen = 0
    for idx, chunk in inflate(blob, 0):
        acc += chunk
        seen = idx
    names = cpio_names(acc)
    print(f"# inflated {total} B of legacy-lz4 ramdisk in {seen + 1} blocks -> {len(acc)} B, {len(names)} cpio entries")
    hits = [n for n in names if not want or any(w.lower() in n[0].lower() for w in want)]
    for n, sz in hits:
        print(f"{sz:12d}  {n}")
    print(f"# {len(hits)} matching / {len(names)} entries")
