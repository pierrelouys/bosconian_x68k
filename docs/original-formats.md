# Asset formats of the original (X68000 Bosconian, Dempa 1988)

Which image these were checked against: [disk-image.md](disk-image.md). Status: CONFIRMED = verified by decoding or by the loader code in `BOSC.X`; PROVISIONAL = best guess. All multi-byte values are big-endian. Load addresses are text-segment offsets in `BOSC.X` (HU header 64 bytes, text `0xDDD4`, relocation table `0x940`). Sound files: [sound.md](sound.md).

| File | Size | Format | Status |
|---|---|---|---|
| `BOSCOLG.DAT` | 512 | 256 words `GGGGGRRRRRBBBBBI`, copied to the graphic palette `$E82000` | CONFIRMED |
| `BOSCOLS.DAT` | 512 | same layout, copied to the sprite/BG palette `$E82200` (16 sub-palettes of 16) | CONFIRMED |
| `PALETST.DAT` | 512 | 16 frames x 16 colours; the vblank handler (text 0x540) copies one frame to **graphic palette entries 0xF0-0xFF** (`$E821E0`), then copies graphic colour 0xF2 into graphic colour 1 and sprite/BG palette 0 colour 1; advances every 4 frames (counter +8, mask 0x1E0) | CONFIRMED |
| `LOGO.GRD`, `XLOGO.GRD` | 15,360 | 192x80, 8bpp indices, blitted to GVRAM (256,64) / (256,320). XLOGO is the dark-background variant | CONFIRMED |
| `DRIVE.GRD` | 40,960 | **4bpp**, 80 bytes/row = 160 px, 512 rows: one tall battleship, scrolled row by row in the intro (code 0xBCF4..0xBE28). Each nibble n>0 is written to GVRAM as 0x80+n (graphic palette entries 0x80-0x8F, greys) | CONFIRMED |
| `PLANET.GRD` | 2,304 | 48x48 8bpp, drawn to GVRAM via movep at `$C16041` | CONFIRMED |
| `CHRGRP.DAT` | 12,288 | 192 tiles, 8bpp 8x8, 64 bytes each, row-major; drawn to GVRAM by the routine at 0x6E44 from a 128-wide tile map at 0xDE8. Stations and asteroids | CONFIRMED |
| `PCGDATA.DAT` | 8,192 | 256 BG tiles 8x8 4bpp (32 bytes, high nibble = left pixel). ASCII font at tile 0x20+. Copied to PCG `$EB8000` | CONFIRMED |
| `CHRSPR.DAT` | 16,384 | 128 sprites 16x16 4bpp, 128 bytes each, blocks TL, BL, TR, BR. Copied to PCG `$EBA000` (patterns 64..191) | CONFIRMED |
| `CHRSUB.DAT` | 4,096 | 32 patterns: 8 player-ship angles (0x000-0x3FF) then beam patterns; copied on demand to `$EBBE80` (code at 0x5E6) | CONFIRMED |
| `RDATA.DAT` | 2,050 | loaded at 0xE3D2: 256 (x,y) s16 direction vectors, radius 512, angle 0 = up (used by 0x8648), then 513 words at 0xE7D2, the arctangent table of the aiming routine 0x85E0 | CONFIRMED |
| text strings | - | BG page 1 (`$EBE000`) written by routine 0x6DEA: records `x y palette` then ASCII (tile = ch - 0x20, < 0x60), 0 ends, 1 = next record. Screen texts at 0xAF20.. | CONFIRMED |
| `KAIHATU.ED` | 4,240 | Shift-JIS developer note | n/a |

## Load map (`BOSC.X` loader at text 0xCF4A..0xD170)

BOSCOLG 0xDDD2, BOSCOLS 0xDFD2, PALETST 0xE1D2, RDATA 0xE3D2, LOGO 0xEBD4, XLOGO 0x127D4, DRIVE 0x163D4, PLANET 0x203D4, CHRGRP 0x20CD4, PCGDATA 0x24CD4, CHRSPR 0x26CD4, CHRSUB 0x2ACD4.

## Open questions

1. Per-sprite palette assignment (all 16 renders are in `assets/gfx/sprites`).
2. Normal vs Original mode: the difficulty formulas are ported ([engine-notes.md](engine-notes.md)); differences elsewhere in assets/code are not catalogued.
3. Sound: see [sound.md](sound.md), Open.
