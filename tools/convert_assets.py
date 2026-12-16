#!/usr/bin/env python3
"""Convert the X68000 Bosconian (Dempa 1988) assets to PNG / WAV / JSON.
Usage: python3 -I tools/convert_assets.py [SOURCE]     (run from the project root)
  SOURCE = your own disk image (.dim / .xdf) -> extracted to data/orig_x68k first,
           or a directory of already-extracted files (default: data/orig_x68k).
Formats: see the loaders in src/title.c and src/audio.c."""
import sys, os, json, wave
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np
from PIL import Image
import x68k, msm6258, dim_extract

ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, 'data', 'orig_x68k')
OUT = os.path.join(ROOT, 'assets')
if len(sys.argv) > 1:
    if os.path.isdir(sys.argv[1]):
        SRC = os.path.abspath(sys.argv[1])
    else:                                   # disk image: extract everything to data/orig_x68k
        os.makedirs(SRC, exist_ok=True)
        for n, d in dim_extract.read_volume(sys.argv[1]).items():
            q = os.path.abspath(os.path.join(SRC, n))
            if q.startswith(SRC + os.sep):
                os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(d)
        print('extracted disk image to', SRC)
def sp(n):                                  # case-insensitive lookup (Human68k names keep whatever case was written)
    have = {f.lower(): f for f in os.listdir(SRC)}
    return os.path.join(SRC, have.get(n.lower(), n))
def rd(n): return open(sp(n), 'rb').read()
def mk(*p):
    d = os.path.join(OUT, *p); os.makedirs(d, exist_ok=True); return d
def save(arr_idx, pal, path, scale=1):
    im = Image.fromarray(pal[arr_idx])
    if scale > 1: im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    im.save(path)

G, Graw = x68k.load_palette(sp('BOSCOLG.DAT'))   # graphic-plane palette ($E82000)
S, Sraw = x68k.load_palette(sp('BOSCOLS.DAT'))   # sprite/BG palette   ($E82200)
A, Araw = x68k.load_palette(sp('PALETST.DAT'))   # 16 anim frames x 16 colours -> sprite pal 15

# ---- palettes
pd = mk('palettes')
for n, p, raw in (('BOSCOLG', G, Graw), ('BOSCOLS', S, Sraw), ('PALETST', A, Araw)):
    json.dump({'rgb': p.tolist(), 'grb_i_raw': [int(x) for x in raw]}, open(f'{pd}/{n}.json', 'w'))
    Image.fromarray(p.reshape(16, 16, 3)).resize((256, 256), Image.NEAREST).save(f'{pd}/{n}.png')

# ---- 8bpp graphic-plane images (GVRAM, 256-colour mode)
gd = mk('gfx')
for fn, w, name in (('LOGO.GRD', 192, 'logo'), ('XLOGO.GRD', 192, 'logo_x'),
                    ('PLANET.GRD', 48, 'planet')):
    d = np.frombuffer(rd(fn), np.uint8)
    save(d.reshape(-1, w), G, f'{gd}/{name}.png')
    Image.fromarray(d.reshape(-1, w)).save(f'{gd}/{name}_indexed_raw.png')   # raw index values

# ---- DRIVE.GRD: 4bpp, 80 bytes/row = 160 px, 512 rows; shown with graphic palette entries 0x80+n (0 = transparent)
d = np.frombuffer(rd('DRIVE.GRD'), np.uint8).reshape(-1, 80)
px = np.empty((d.shape[0], 160), np.uint8); px[:, 0::2] = d >> 4; px[:, 1::2] = d & 15
save(np.where(px > 0, px + 128, 0), G, f'{gd}/drive.png')
Image.fromarray(px).save(f'{gd}/drive_indexed_raw.png')

# ---- CHRGRP: 8bpp 8x8 tiles (space stations, asteroids) drawn into GVRAM by the game
t = x68k.tiles8(rd('CHRGRP.DAT'))
save(x68k.sheet(t, 24), G, f'{gd}/chrgrp_tiles.png', 3)

# ---- 4bpp PCG data
spr = x68k.sprites16(rd('CHRSPR.DAT'))      # 128 sprites, loaded at PCG pattern 64
sub = x68k.sprites16(rd('CHRSUB.DAT'))      # 32 ship/beam patterns, copied on demand to PCG 125..127
font = x68k.tiles4(rd('PCGDATA.DAT'))       # 256 8x8 BG tiles (ASCII font at 0x20+)
sd = mk('gfx', 'sprites')
for pn in range(16):
    pal = S[pn * 16:pn * 16 + 16].copy()
    pal[0] = (255, 0, 255)                    # colour 0 is transparent -> magenta in previews
    save(x68k.sheet(spr, 16), pal, f'{sd}/chrspr_pal{pn:02d}.png', 3)
    save(x68k.sheet(sub, 16), pal, f'{sd}/chrsub_pal{pn:02d}.png', 3)
    save(x68k.sheet(font, 32), pal, f'{sd}/pcgdata_pal{pn:02d}.png', 3)

# ---- RDATA: (x,y) s16 pairs
r = np.frombuffer(rd('RDATA.DAT'), '>i2')
json.dump({'header_word': int(r[0]), 'pairs': r[1:].reshape(-1, 2).tolist()}, open(f'{mk("data")}/rdata.json', 'w'))

# ---- ADPCM banks -> WAV (15625 Hz mono; MSM6258, low nibble first)
def bank(fn, sub):
    d = rd(fn); ad = mk('audio', sub); man = []
    for i in range(96):
        o = 0x2e + 8 * i
        off = int.from_bytes(d[o:o + 4], 'big'); hl = d[o + 5]; ln = int.from_bytes(d[o + 6:o + 8], 'big')
        if off == 0 and ln == 0: continue
        name = d[off:off + hl].decode('ascii', 'replace')
        pcm = d[off + hl:off + hl + ln]          # last entry is truncated in the file; clamp
        s = msm6258.decode(pcm, high_nibble_first=False)
        safe = ''.join(c if c.isalnum() or c in '._-' else '_' for c in name.replace('b:', ''))
        fnw = f'{i:02d}_{safe}.wav'
        with wave.open(f'{ad}/{fnw}', 'wb') as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(15625); w.writeframes(s.tobytes())
        man.append({'slot': i, 'name': name, 'rate_suffix': name.rsplit('.', 1)[-1], 'offset': off,
                    'declared_len': ln, 'actual_len': len(pcm), 'wav': fnw})
    json.dump(man, open(f'{ad}/manifest.json', 'w'), indent=1)
    return len(man)
print('adpcm bank:', bank('ADPCM.DAT', 'adpcm'), 'samples; pcmef bank:', bank('pcmef.dat', 'pcmef'), 'samples')

# ---- music/effect containers: back-to-back blocks, u16 size prefix. Block header (u16): size, 0x000C (track table),
# voice-table offset, 8, 0, 0; then 9 u16 track offsets @+0x0C (8 FM + 1 ADPCM), bytecode, FM voice table.
import struct
for fn, sub in (('music.DAT', 'songs'), ('efect.DAT', 'effects')):
    d = rd(fn); sdir = mk('audio', sub); p = 0; n = 0; man = []
    while p + 16 <= len(d):
        w = struct.unpack('>8H', d[p:p + 16])
        if w[0] == 0 or w[1] != 0x0c: break
        blk = d[p:p + w[0]]
        open(f'{sdir}/{sub[:-1]}_{n:02d}.bin', 'wb').write(blk)
        man.append({'index': n, 'file_offset': p, 'size': w[0], 'voice_table_offset': w[2],
                    'track_offsets': list(struct.unpack('>9H', blk[0x0c:0x1e]))})
        p += w[0]; n += 1
    json.dump(man, open(f'{sdir}/manifest.json', 'w'), indent=1)
    print(sub, n, 'blocks, consumed', p, 'of', len(d))

# ---- preview contact sheet
def P(f): return Image.open(f'{gd}/{f}.png').convert('RGB')
W = Image.new('RGB', (1100, 900), (30, 30, 30))
W.paste(P('logo'), (10, 10)); W.paste(P('logo_x'), (220, 10)); W.paste(P('planet'), (440, 10)); W.paste(P('drive'), (800, 10))
W.paste(Image.open(f'{gd}/chrgrp_tiles.png').convert('RGB').resize((576, 192)), (10, 110))
W.paste(Image.open(f'{sd}/chrspr_pal01.png').convert('RGB'), (10, 320))
W.paste(Image.open(f'{sd}/pcgdata_pal00.png').convert('RGB').resize((768, 192)), (10, 705))
W.save(f'{OUT}/preview_sheet.png')
print('done')
