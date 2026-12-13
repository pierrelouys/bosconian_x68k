# Architecture

A game engine faithful to the 1988 Dempa X68000 Bosconian: not an emulator and not a line-by-line port. It reads the user's disk image ([disk-image.md](disk-image.md)) directly and re-implements the original's routines in C with the same variables, addresses and order of operations; the hardware (CRTC, sprite/BG chips, YM2151, MSM6258, DMA) is replaced by small models. Platform code is kept apart from the shared code.

## Layout

| Path | What |
|---|---|
| `src/` | shared code. `dim.c` DIM + Human68k FAT12 reader (`dim_open`, `dim_open_mem`, `dim_read`); `title.c` title scene state machine and logic (no drawing); `game.c` round flow; `player.c`, `base.c`, `enemy.c` gameplay; `world.c` map, stars, relocated program image; `score.c` score, hi-score file; `music.c` sound driver; `audio.c` timers, ADPCM, mixer; `opm.c` YM2151; `soundtest.c` (built, no longer called); `settings.c` `settings.ini` and `dlog()`; `perf.c` frame cost log |
| `src/sdl/` | Windows/SDL2: `main.c`, `title_sw.c` (software compositor into an XRGB framebuffer) |
| `src/web/` | browser: `main.c` (exports for the page; uses `title_sw.c` from `src/sdl/`) |
| `src/psp/` | PSP: `main.c`, `title_ge.c` (GE renderer), `menu.c` (settings menu), `opm_vfpu.c` (FM core on the VFPU) |
| `web/` | the page: `index.html`, `bosconian.js`, favicon / logo images |
| `res/` | icons: `ICON0.PNG` (PSP, 144x80), `bosconian.ico` + `bosconian.rc` (Windows, embedded in the exe by windres) |
| `tools/` | Python: `dim_extract.py`, `convert_assets.py` (PNG/WAV/JSON for study), `render_title_ref.py` (numpy reference render of the start screen), `music_dump.py` (reference model of the sound driver), `msm6258.py`, `dis68k.py`, `hexdump.py`, `x68k.py`, `writeset.py`, `port_coverage.py`, `gen_opm_vfpu2.py`; `psplink.sh` + `psplink/` |
| `docs/` | these documents |
| `disasm/`, `assets/`, `data/orig_x68k/` | generated study material, git-ignored |
| `Makefile`, `Makefile.psp`, `build.sh` | builds, see [build-and-run.md](build-and-run.md) |

Build size rule of thumb: a new shared `src/*.c` goes into `Makefile` (`SRC`), `Makefile.psp` (`OBJS`) and `WEB_SRC` in `build.sh`.

## Renderers

`title.c` only produces state (`TitleState`, `src/title.h`): palettes as raw X68000 words `GGGGGRRRRRBBBBBI`, BG map, sprite list, plane mode, scroll registers. Each platform draws it.

**Rule: on the PSP everything on screen is drawn by the GE. Never SDL, never a CPU/software framebuffer or per-frame CPU pixel writes.** The CPU only prepares data: textures and vertex lists at load time, CLUTs when a palette changes, and the GE command list each frame. New graphics (sprites, HUD, text, scrolling) take the same path: CLUT-format textures + GE sprites, transparency by CLUT alpha 0 + alpha test. The software compositor is SDL/web-only and is not in `Makefile.psp`.

Layer order, back to front (priority register 0x12E4): graphic planes, sprites with priority 1, BG1, sprites 2, BG0, sprites 3; within a level the lower sprite number is in front. Sprite priority word `$446`: 1 normally, 3 for the radar dots of 0x7716.

PSP start screen (`src/psp/title_ge.c`): flat sprite for the graphic plane, logo as a T8 texture with the graphic CLUT, BG tiles as one T4 texture (16x16 tiles) drawn as sprites, one batch per sub-palette (CLUT start offset), BG1 then BG0; scroll is baked into the vertex lists (rebuilt only when `bg1x` or `bg_gen` changes; the empty-tile test is a table, only the ~34 visible map columns are walked). Palette animation rebuilds the CLUT only. In-game: stars = `GU_POINTS` (list built at load), map = one T8 texture of CHRGRP + one sprite batch per frame. Pattern reload of 0x7D..0x7F re-swizzles only those three patterns (`TitleState.pat_gen`).

### PSP scaling and scrolling

- 208 visible lines -> 272 is 1.31x. Nearest from 1x gives source pixels of 1 or 2 LCD pixels at random-looking positions (wobble while scrolling); bilinear from 1x blurs across a whole source pixel.
- Method: the GE draws the scene itself at 2x (512x416, coordinates doubled, nearest textures), then shrinks that once with bilinear. Edges soften by at most half a source pixel and every pixel keeps the same visual weight. 1:1 mode samples the same buffer with nearest. The output quad is drawn in 32-texel strips (texture cache). The off-screen buffer is cleared with its own 512x416 quad (`sceGuClear` only covers 480x272). `sceGuScissor` takes (x, y, w, h) in this SDK; the GE state is reset at frame start and end because intrafont leaves MODULATE/blend/colour state behind.
- 1.31 is not an integer, so edges cannot be both perfectly hard and evenly sized; this picks even size with a thin soft edge.
- Scroll hitch: a 55.46 Hz game on a ~59.94 Hz LCD repeats about 4.5 frames a second. `vsync_lock=1` (default) ticks once per refresh: smooth, but the game runs 8% fast (music tempo unaffected). `vsync_lock=0` keeps the original speed with the hitch.
- VRAM: 2 x 8888 frame buffers + 512x416x4 off-screen = 1.88 MB of 2 MB; no depth buffer.

## Video facts of the original that the renderers rely on

- CRTMOD 0x10A/0x10B: 256x256, 256-colour graphic plane, GVRAM 512x512 with 1 word per pixel (colour in the odd byte), BG/sprites on. The playfield is 192 px wide on the left, the 64 px info panel on the right. The panel records at 0xD201 fill BG rows 0..2 and 29..31 with solid black: the picture is lines 24..231.
- Layers: GVRAM, BG1, BG0. BG0 and BG1 both display BG page 1 (`$EBE000`, 64x64 map); BG0 scroll (0,0), BG1 scroll (x, 256) (IOCS BGSCRLST at 0xC6A2). Tile entry = `palette<<8 | tile`; tile pixel 0 is transparent.
- BG/sprite palette entries whose raw word is `0x0000` are transparent (like colour 0): the font's "background" colour 1 in palette 1 is exactly 0, so text lets the logo plane show through, while the panel palettes use `0x0001` (opaque black).
- Palette animation (`title_update`, ~55.5 Hz): PALETST frame -> graphic palette 0xF0-0xFF, then graphic colour 1 and BG palette 0 colour 1 = colour 0xF2.
- Scroll registers are shadows (`$30/$32` graphic, `$34/$36` star page, `$38` BG1 X) copied in the vblank handler 0x4F2.
- Graphic page 1 (stars) lies behind page 0 in every mode and shows wherever page 0 is colour 0.
- Frame rate: 55.46 Hz (15 kHz 256x256).
- Open: the radar area of the panel (tile 0x3C, palette 5) renders lavender; unverified.

## Performance log

`src/perf.c`, only with `perf=1` in `settings.ini` (SDL and PSP): one line per second in `perf.log` next to the executable:

`[   3.002] [BOS-PERF] t=3s fps=59.9 | ms/frame: total=16.68 other=0.25 input=0.08 update=0.00 render=0.00 flush=0.00 draw=0.40 ge=2.80 vsync=13.00 log=0.15` (illustrative values)

One clock: `perf_frame()` at the top of the frame and `perf_mark(P_x)` after each stage charge the time since the previous mark to that component, so the components sum to the total by construction (printed values are rounded so they also sum exactly). `other` = loop overhead; `log` = the cost of writing the previous line. Components: input (pad read), update (vblank-rate tick), render (CPU composition), flush (cache writeback / texture upload), draw (building and submitting the GE list), ge (waiting for the GE), vsync (vblank wait + buffer swap). A new component is one `X(name)` in `PERF_LIST` (`src/perf.h`) and a `perf_mark(P_name)`. `audio_thread=` is the audio thread's cost in ms per video frame, beside the total, split into opm / mix / fx_tick / music_tick / trap and chunks per frame. The first line is a `start` line with the CPU/bus clock.

## YM2151 on the PSP (`src/opm.c`, `src/psp/opm_vfpu.c`)

SAS (sceSasCore, on the Media Engine) only plays PCM / ADPCM / ATRAC3 voices and a noise source; it has no FM operators, so it cannot play the YM2151. The perf log showed the whole audio cost is the FM core, so the PSP build runs the chip model on the VFPU (`-DOPM_VFPU` in `Makefile.psp`) as floats: VFPU sin instead of the log-sine / exp tables, operator gain 2^(-att/64), modulation 16 x output in quarter-wave units, the 8 connections as weights. Rendering is in runs of 16 samples: once per run the envelopes, LFO, volumes and vibrato are updated and the audible channels are packed into groups of 4; two groups are run interleaved instruction by instruction (`opm_vfpu_run2`, generated by `tools/gen_opm_vfpu2.py`) to hide VFPU latency. Silence costs only the envelope generator. Channel 7 noise is patched in afterwards. The envelope generator, LFO and register handling stay in shared C. The audio thread has `PSP_THREAD_ATTR_VFPU`. The SDL and web builds keep the integer model, so the FM part is not bit-identical across ports. Other cost cuts (all builds): silent released operators skipped in the envelope tick, envelope rates cached, noise generator idle while noise is off.
