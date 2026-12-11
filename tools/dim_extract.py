#!/usr/bin/env python3
"""Extract files from an X68000 disk image (.DIM from DIFC.X, or raw .XDF/.HDF 2HD) holding a Human68k FAT12 volume.
Pure Python, no dependencies.

  python3 tools/dim_extract.py game.dim -o data/orig_x68k      # extract everything
  python3 tools/dim_extract.py game.dim --list                  # just list

Library use:  files = dim_extract.read_volume(path)  ->  {relative_path: bytes}
"""
import sys, os, struct, argparse

# DIM media type -> (bytes/sector, sectors/track, tracks)
DIM_TYPES = {0: (1024, 8, 154),   # 2HD
             1: (512, 9, 160),    # 2HS
             2: (512, 15, 160),   # 2HC
             3: (1024, 9, 154),   # 2HDE
             9: (512, 18, 160)}   # 2HQ
DIM_SIG = b'DIFC HEADER'


def load_image(path):
    """Return (raw disk bytes, bytes_per_sector_hint)."""
    d = open(path, 'rb').read()
    if len(d) >= 256 and d[0xAB:0xAB + len(DIM_SIG)] == DIM_SIG:
        t = d[0]
        if t not in DIM_TYPES:
            raise ValueError(f'unsupported DIM media type {t}')
        bps, spt, ntr = DIM_TYPES[t]
        tsz = bps * spt
        flags = d[1:1 + ntr]
        out = bytearray(tsz * ntr)           # absent tracks stay zero
        p = 256
        for tr in range(ntr):
            if flags[tr]:
                chunk = d[p:p + tsz]
                if len(chunk) < tsz:
                    raise ValueError(f'DIM truncated at track {tr}')
                out[tr * tsz:(tr + 1) * tsz] = chunk
                p += tsz
        return bytes(out), bps
    if len(d) == 1261568:                    # raw 2HD (.XDF/.HDF)
        return d, 1024
    raise ValueError('not a DIM (no "DIFC HEADER") and not a raw 2HD image')


def _name(e):
    base = (e[0:8] + e[0x0C:0x16]).rstrip(b'\x00 ')      # Human68k: 8 + 10 byte basename
    ext = e[8:11].rstrip(b' ')
    s = base + (b'.' + ext if ext else b'')
    return s.decode('cp932', 'replace')


def _safe(n):
    n = n.replace('/', '_').replace('\\', '_').replace('\x00', '')
    return '_' if n in ('', '.', '..') else n


def read_volume(path):
    img, bps_hint = load_image(path)
    b = img[:1024]
    # Human68k boot sector BPB is big-endian
    bps, spc, nfat, rsv, nroot, tot, media, spf = struct.unpack('>H', b[0x12:0x14])[0], b[0x14], b[0x15], \
        struct.unpack('>H', b[0x16:0x18])[0], struct.unpack('>H', b[0x18:0x1A])[0], \
        struct.unpack('>H', b[0x1A:0x1C])[0], b[0x1C], b[0x1D]
    if bps not in (256, 512, 1024, 2048) or spc == 0 or nfat == 0 or spf == 0 or nroot == 0:
        raise ValueError('boot sector has no valid Human68k BPB (not a Human68k FAT12 volume?)')
    fat_off = rsv * bps
    root_off = (rsv + nfat * spf) * bps
    root_secs = (nroot * 32 + bps - 1) // bps
    data_off = root_off + root_secs * bps
    csize = spc * bps
    fat = img[fat_off:fat_off + spf * bps]

    def fat_next(c):
        o = c * 3 // 2
        v = fat[o] | (fat[o + 1] << 8)
        return (v >> 4) if c & 1 else (v & 0xFFF)

    def chain(c):
        seen = set()
        while 2 <= c < 0xFF0 and c not in seen:
            seen.add(c)
            yield c
            c = fat_next(c)

    def read_file(c, size):
        buf = bytearray()
        for cl in chain(c):
            o = data_off + (cl - 2) * csize
            buf += img[o:o + csize]
        return bytes(buf[:size])

    def walk(dirbytes, prefix, out, depth=0):
        for i in range(0, len(dirbytes) - 31, 32):
            e = dirbytes[i:i + 32]
            if e[0] == 0x00: break           # end of directory
            if e[0] == 0xE5: continue        # deleted
            attr = e[0x0B]
            if attr & 0x08: continue         # volume label
            name = _name(e)
            if name in ('.', '..'): continue
            clus = struct.unpack('<H', e[0x1A:0x1C])[0]
            size = struct.unpack('<I', e[0x1C:0x20])[0]
            rel = prefix + _safe(name)
            if attr & 0x10:
                if depth < 8:
                    sub = read_file(clus, 1 << 24)
                    walk(sub, rel + '/', out, depth + 1)
            else:
                out[rel] = read_file(clus, size)

    files = {}
    walk(img[root_off:root_off + nroot * 32], '', files)
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('image'); ap.add_argument('-o', '--out', default='data/orig_x68k')
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    files = read_volume(a.image)
    for n, d in sorted(files.items()):
        print(f'{len(d):9d}  {n}')
    if a.list: return
    root = os.path.abspath(a.out)
    for n, d in files.items():
        p = os.path.abspath(os.path.join(root, n))
        if not p.startswith(root + os.sep): continue      # never write outside the output dir
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, 'wb').write(d)
    print(f'extracted {len(files)} files to {root}')

if __name__ == '__main__':
    main()
