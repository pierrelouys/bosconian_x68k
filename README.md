# Bosconian X68k

A faithful engine for the 1988 X68000 version of Bosconian (Dempa Shimbunsha) on Windows (SDL2), PSP and in the browser (WebAssembly). It contains no game data: you supply your own disk image.

![The browser version, paused in round 1](docs/web.png)

It is not an emulator and not a line-by-line port. It re-implements the original's routines in C with the same variables, addresses and order of operations, and replaces the hardware (CRTC, sprite/BG chips, YM2151, MSM6258, DMA) with small models. The code is written without being compiled in the authoring sessions; the owner builds and runs it, so expect fixes on a fresh build. Nothing has been compared against a real machine.

Bosconian and its X68000 release belong to their owners and are not included.

## The disk image

Use the **Dempa `[a3]` DIM: 1,261,824 bytes, CRC-32 `ECE528AC`** (SHA-1 `3706613f00755974f822aadcd71f0bab144dd606`). A raw 2HD image of the same disk (1,261,568 bytes, CRC-32 `7F0A8638`) also works. The file name does not matter; `[a3]` is only the project's label for this dump.

Every address in the source (`0x6F8E`, ...) is an offset into the `BOSC.X` of this image, and the engine reads that program as data and as its random source, so the image must match byte for byte. Another release or dump can load without an error and still play wrongly. The game is not freely distributable and no download is recorded: match by size and checksum. The browser page checks the CRC itself.

| Target | Where it goes |
|---|---|
| Windows | any `*.dim` in `data/` next to the exe (first one that opens wins), or pass a path as the argument |
| PSP | any `*.dim` in `data/` inside the EBOOT folder |
| Browser | pick or drop it on the page once (a `.zip` holding it works); kept in IndexedDB, "Forget stored image" removes it. A staged folder with a `.dim` in `data/` needs no picking |

The engine opens 17 files on the disk (`BOSC.X`, palettes, `*.GRD`, `CHR*.DAT`, `PCGDATA.DAT`, `RDATA.DAT`, `music.DAT`, `efect.DAT`, `ADPCM.DAT`, `pcmef.dat`). The sound driver was ported from the unpatched `orig/BOSMUS.R` (SHA-1 `50c2176fc7ee3b047f8b2f1a2856bd0cbde65cb0`). `python3 -I tools/dim_extract.py X.dim --list` lists the disk.

## Build and run

`bash build.sh [all|sdl|psp|web|clean]` builds and stages run-ready folders `bosconian_x68k_{win,psp,psplink,web}_YYYYMMDD` with the image inside (the first `data/*.dim` in the repo). `bosconian_web/` is the browser build without an image; that is what GitHub Pages publishes. Use `nproc` for make / cmake.

- **Windows**: MSYS2 MinGW-w64 with `mingw-w64-x86_64-SDL2`. `make` from WSL2 (project under `/mnt/c`) or a MINGW64 shell; other install path: `make MINGW=/mnt/d/msys64/mingw64 WINROOT=D:/msys64/mingw64`. Result `bosconian.exe` + `SDL2.dll`.
- **PSP**: pspdev toolchain. Copy the staged folder to `ms0:/PSP/GAME/`. START starts and pauses, SELECT opens the settings menu (scaling, speed, music and sfx volume). `bash tools/psplink.sh` builds and runs over PSPLINK/USB (`--build-only`, `--no-build`; details in `tools/psplink/README.md`).
- **Browser**: needs clang with `wasm-ld` and a WASI sysroot (Debian/Ubuntu: `clang lld wasi-libc libclang-rt-<N>-dev-wasm32`); `build.sh web` offers to install them. Serve the staged folder with `python3 -m http.server`. GitHub Pages: `pages.yml` publishes on every push to `main` (Settings > Pages > Source = "GitHub Actions"); `ci.yml` builds and syntax-checks the tools.

**Controls**: arrows or keypad, Space / Z / X / F1-F3 fire, Esc or P pause, Alt+Enter full screen. Hidden combo on the pause screen: F3+F4+F5 (PSP: L+R). Browser also has a touch pad and gamepad. Some keyboards cannot report certain three-key combinations (e.g. down+left+Space); use Z or X for fire.

**Files the game writes**: `hiscore.dat` (7 digits; browser: `localStorage`), `settings.ini` (written with defaults; keys `[debug] log`, `perf`, `[video] scale`, `fullscreen`, `vsync_lock`, `[audio] music`, `sfx`), and `debug.log` / `perf.log` when switched on. None of these exist in the original.

**Browser blank page or "Loading..." forever on GitHub Pages**: seen once. The CDN served an empty body for gzip only, so browsers got nothing while plain curl worked. Check with `curl -H "Accept-Encoding: gzip" -w "%{size_download}" URL` on the page, `bosconian.js` and `bosconian.wasm`; 0 means a bad cached copy. Actions > pages > Run workflow redeploys and fixes it.

## Source layout

| Path | What |
|---|---|
| `src/` | shared engine: `dim.c` disk reader, `title.c` title/menu scenes (state only, no drawing), `game.c` round flow, `player.c` `base.c` `enemy.c` gameplay, `world.c` map and the relocated program image, `score.c`, `music.c` sound driver, `audio.c` mixer and ADPCM, `opm.c` YM2151, `settings.c`, `perf.c` |
| `src/sdl/` `src/web/` `src/psp/` | platform front-ends. SDL and web share the software compositor `src/sdl/title_sw.c`; the web module exports `bos_start`, `bos_frame`, `bos_audio_mix`, ... for `web/bosconian.js` |
| `web/` `res/` | the page; icons |
| `tools/` | Python tools (below), `psplink.sh` |

A new shared `src/*.c` goes into `Makefile`, `Makefile.psp` and `WEB_SRC` in `build.sh`. On the PSP everything on screen is drawn by the GE (textures and sprites, no CPU framebuffer). Peculiarities worth knowing: the original reads its own relocated code as random data and so does `world.c`; the playfield is 192 px plus a 64 px panel, the picture is lines 24..231 of the 256x256 mode, at 55.46 Hz; ADPCM is low nibble first; the PSP runs the YM2151 on the VFPU, SDL and web use the integer model.

## Tools

Python 3, none needed to build. Run from the repo root with `python3 -I`.

- `dim_extract.py` lists or extracts a disk; `convert_assets.py` extracts to `data/orig_x68k/` and writes PNG/WAV/JSON previews to `assets/` (numpy, pillow).
- `music_dump.py` is an exact model of the sound driver. Compare with `bosconian.exe --trace 12 2000` using `diff --strip-trailing-cr`.
- `port_coverage.py` regenerates [docs/PORT_COVERAGE.md](docs/PORT_COVERAGE.md) from `@port <binary>:<addr> [full|partial]` comments in `src/` (capstone, `data/orig_x68k/`). It counts tags written by the porter; it does not run or compare anything, so 100% would not mean the game works. Rerun it after touching `src/`.
- `writeset.py` diffs the original's memory writes against the C sources (`disasm/writeset_report.txt`). `dis68k.py`, `x68k.py`, `hexdump.py`, `msm6258.py`, `render_title_ref.py`, `gen_opm_vfpu2.py` are helpers.

## Working on this project

- Do not compile or build anything in an authoring session except the Python tools; the owner builds. Mark such work `uncompiled`. When a build is allowed, use `nproc`.
- The original `BOSC.X` is the only source of truth. Port faithfully: same variables, addresses, order, constants. Do not add features or assets that are not in the original (hi-score file, `settings.ini` and the front-ends are the exceptions). Do not trust a linear 68000 disassembly: data words in front of code make it lose sync (one hid the ship's start position). Verify routines by write set, read set, branch conditions and operand widths, and tag `@port ... full` only after that.
- Every change gets one line in [docs/WORKLOG.md](docs/WORKLOG.md): `YYYY-MM-DD HH:MM bosconian_x68k_YYYYMMDD_HHMMSS - what; uncompiled.`
- Keep this README short; delete what is outdated.
- Output zip: project name without `-main`, then `_YYYYMMDD_HHMMSS.zip`, containing the folder with the project name.
