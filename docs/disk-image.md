# The disk image (which DIM to use)

The engine contains no game data. It reads one file, **the disk image of the X68000 release of Bosconian**, and takes everything from inside it: the program `BOSC.X` (the engine reads it as data and as its random source, so the image must match byte for byte), the graphics, the music and the samples.

Every address in the source (`0x6F8E`, `0x7C32`, ...) and in the docs is an offset into the `BOSC.X` of the image below. A different release, a patched `BOSC.X` or a different dump of the same game can load without an error and still play wrongly (tables read at the wrong place, wrong sound), so check the image before blaming the engine.

## The image the engine was written against

| | |
|---|---|
| Game | Bosconian (Namco, 1981 arcade) - X68000 version by **Dempa Shimbunsha**, 1988, the official licensed release (Normal and Original modes) |
| Project label | **`Dempa [a3]`** (the tag the project has always used for this dump; it is a label, not part of the file contents) |
| Name used by the engine | `data/Bosconian.dim` (the engine looks at the contents, never the name; any name works when you pass the path or pick the file) |
| Container | `.dim` (DIFC): 256-byte header, `DIFC HEADER` at offset `0xAB`, media type `0` = 2HD (1024 bytes x 8 sectors x 154 tracks), all 154 tracks present, no comment text |
| Size | **1,261,824 bytes** |
| CRC-32 | **`ECE528AC`** |
| MD5 | `bd45ca7fe28d2ee7102a1c256dc0a948` |
| SHA-1 | `3706613f00755974f822aadcd71f0bab144dd606` |
| SHA-256 | `fe608c531ae14de2331853380b4de75c2b0567c4b146c34058038a34c10ae8d9` |

The same disk as a raw 2HD image (the DIM without its 256-byte header, what a `.xdf` / `.hdm` of it would hold) is also accepted:

| | |
|---|---|
| Size | 1,261,568 bytes |
| CRC-32 | `7F0A8638` |
| MD5 | `d44cfcbd19e7453b758af0da04bb0b44` |
| SHA-1 | `fac52aa3d9fff227b42d257648cece37c2a1ff89` |
| SHA-256 | `f88c1ac364721314e88f23c627ff094bd4f36ad054e0c73fafd4ad79b6bd8b4c` |

If your file has a different size or checksum it is a different dump or release, whatever its name says (a different `[aN]` / `[bN]` tag in the file name is the usual sign). The browser page computes the CRC-32 itself and says `Recognised: ...` or `Not the image the engine was written against`.

### Where to get it

Not in this repository and not on the published web page: the game is not freely distributable. You need your own copy of the image. The project does not record a download location, so match what you find by the size and checksums above, not by file name. Zip files are fine for the browser page (it unzips the first `.dim` inside); the desktop and PSP builds want the bare `.dim`.

### How to check a file

- Linux / macOS / WSL: `sha1sum Bosconian.dim` and `md5sum Bosconian.dim`; `python3 -c "import zlib,sys;print('%08X'%zlib.crc32(open(sys.argv[1],'rb').read()))" Bosconian.dim` for the CRC-32.
- Windows: `certutil -hashfile Bosconian.dim SHA1`.
- Contents: `python3 -I tools/dim_extract.py Bosconian.dim --list` must print the 24 entries below.

## What is on the disk (Human68k FAT12, root directory)

| File | Size | Needed at run time | Notes |
|---|---:|---|---|
| `BOSC.X` | 59,220 | yes | the game; SHA-1 `30b255ec3fca85ed607525aad060b50720e2a78b`. HU header 64 bytes, text `0xDDD4` bytes at file offset 64, relocation table `0x940` bytes |
| `BOSCOLG.DAT`, `BOSCOLS.DAT`, `PALETST.DAT` | 512 each | yes | palettes |
| `RDATA.DAT` | 2,050 | yes | direction vectors and arctangent table |
| `LOGO.GRD`, `XLOGO.GRD`, `DRIVE.GRD`, `PLANET.GRD` | 15,360 / 15,360 / 40,960 / 2,304 | yes | title logos, battleship, planet |
| `CHRGRP.DAT`, `PCGDATA.DAT`, `CHRSPR.DAT`, `CHRSUB.DAT` | 12,288 / 8,192 / 16,384 / 4,096 | yes | map tiles, BG tiles / font, sprites, ship and beam patterns |
| `music.DAT`, `efect.DAT` | 35,124 / 2,248 | yes | 26 songs, 15 effects (sequencer data) |
| `ADPCM.DAT`, `pcmef.dat` | 283,949 / 229,554 | yes | drum samples, ADPCM effects |
| `BOSMUS.R` | 4,914 | no | resident sound driver as shipped on the disk: a patched copy that adds two YM2151 busy-flag waits (SHA-1 `8cf48af4ecb243888317cfebbf8e2d3098267903`) |
| `orig/BOSMUS.R` | 4,898 | no | the unpatched driver; **this is the one `src/music.c` was ported from** (SHA-1 `50c2176fc7ee3b047f8b2f1a2856bd0cbde65cb0`). The tools (`tools/port_coverage.py`, `tools/music_dump.py`) read it from `data/orig_x68k/orig/` |
| `HUMAN.SYS`, `COMMAND.X`, `AUTOEXEC.BAT`, `BOSMUS.BFD` | 44,650 / 24,736 / 35 / 2,148 | no | OS and boot files |
| `KAIHATU.ED` | 4,240 | no | Shift-JIS developer note |

The 17 files marked "yes" are the ones the engine opens (`dim_read`). The formats are in [original-formats.md](original-formats.md).

## Where the image goes

| Target | Where |
|---|---|
| Windows (SDL2) | `data/Bosconian.dim` relative to the working directory, or pass the path as the first argument |
| PSP | `data/Bosconian.dim` inside the EBOOT folder (`ms0:/PSP/GAME/bosconian/`) |
| PSPLINK | already staged by `bash tools/psplink.sh` |
| Browser | pick or drop the file on the page once; it is kept in this browser's IndexedDB (button "Forget stored image" removes it). When the page is served from a staged folder (`bosconian_x68k_web_YYYYMMDD/`), it finds `data/Bosconian.dim` next to itself |

`bash build.sh` copies `data/Bosconian.dim` into every staged folder it makes (except `bosconian_web/`, the publishable page, which never contains it).

## For study only

`python3 -I tools/convert_assets.py data/Bosconian.dim` extracts the disk to `data/orig_x68k/` and writes previews to `assets/` (both git-ignored). The disassemblies in `disasm/` are capstone sweeps of `BOSC.X` and `orig/BOSMUS.R` from this image; see [bug-hunting.md](bug-hunting.md) for why the linear sweep must not be trusted.
