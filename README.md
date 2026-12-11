# bosconian-psp
Game engine faithful to Dempa's 1988 X68000 Bosconian (not an emulator, not a line-by-line port). Targets: SDL2 (PC, prototype) and PSP. Both currently do the same: title scene (attract loop with gameplay demo, level menu, music test mode), score keeping, sound (driver, YM2151, ADPCM), perf log.
Input is the user's own disk image `data/Bosconian.dim` (Dempa [a3]); the engine reads it directly, nothing is extracted at runtime.

## Layout
- `PORT_COVERAGE.md` generated progress report (see "Port coverage"); never edit by hand.
- `src/` shared code: `dim.c` (DIM + Human68k FAT12 reader), `title.c` (title scene state machine + logic, platform-independent, no drawing), `score.c` (score/hi-score and panel digits), `music.c` (sound driver), `audio.c` (timers, ADPCM, mixer), `opm.c` (YM2151), `soundtest.c`, `perf.c` (frame cost log).
- `src/sdl/` SDL2-only: `main.c`, `title_sw.c` (software compositor into an XRGB framebuffer). `src/psp/` PSP-only: `main.c`, `title_ge.c` (GE renderer), `menu.c` (settings menu), `opm_vfpu.c`.
- `build.sh` (`bash build.sh all|sdl|psp|clean`), `Makefile` (SDL2/MinGW), `Makefile.psp` (PSP).
- `tools/` Python: `dim_extract.py`, `convert_assets.py` (PNG/WAV/JSON for study), `render_title_ref.py` (numpy reference render of the start screen, used to check the C code's logic), `music_dump.py` (reference model of the sound driver), `msm6258.py` (ADPCM decoder), `dis68k.py`, `port_coverage.py` (progress report generator, needs capstone).
- `disasm/` capstone linear sweeps (data = junk), `assets/` generated previews (git-ignored), `WORKLOG.md`.

## Build / run (SDL2, MinGW-w64, Windows)
Windows .exe only (MSYS2 MinGW-w64). From WSL2: `make` (uses `/mnt/c/msys64/mingw64/bin/gcc.exe`, keep the project under /mnt/c). From an MSYS2 MINGW64 shell: `make`. Different install path: `make MINGW=/mnt/d/msys64/mingw64 WINROOT=D:/msys64/mingw64`. Needs `pacman -S mingw-w64-x86_64-SDL2` in MSYS2. The window shows the 256x208 picture (lines 24..231; the game itself blacks out the rest of its 256x256 mode) at 3x. Result: `bosconian.exe` + `SDL2.dll` in the project root; run it from there (reads `data/Bosconian.dim`, optional arg = other .dim path). Arrow keys = joystick directions, Z/X/Space = joystick buttons (the original's JOYGET), plus the original's keyboard (BITSNS groups of 0x773E): keypad 7/8/9 up, 1/2/3 down, 7/4/1 left, 9/6/3 right; Space, F1, F2, F3 fire (F1/F2 = XF1/XF2, F3 = HELP); Esc or P = pause; closing the window quits (the window build has no console; --trace attaches to the parent console), Alt+Enter toggles full screen. **The C code has never been compiled by the author** (no-compile rule), expect to fix typos on first build.
`assets/title_reference.png` shows what the window should look like.

## Build (PSP)
`bash build.sh psp` (or `make -f Makefile.psp`) with the pspdev toolchain (`psp-config` in PATH) -> `EBOOT.PBP`. `bash build.sh all` builds the SDL and PSP targets (a failure of one does not stop the other; exit code is non-zero if either failed). Copy `EBOOT.PBP` and `data/Bosconian.dim` to `ms0:/PSP/GAME/bosconian/` (paths are relative to the EBOOT folder). D-pad = joystick directions, Cross/Circle = joystick buttons, the analog stick also steers (dead zone 48), START = start the game on the title/menu screens, pause while the game runs, SELECT = settings menu (`src/psp/menu.c`; game frozen; up/down = row, left/right or Cross = change SCALING / SPEED (PSP 59.94 Hz or ORIGINAL 55.46 Hz) / MUSIC / SFX volume (0..100, default 50 = nominal, step 5); Circle, SELECT or RESUME close and save), HOME quits. The PSP runs at 166 MHz CPU / 83 MHz bus (set at start in `src/psp/main.c`; the perf.log `start` line shows the real clocks). The PSP code has never been compiled by the author either.
**Rule: on the PSP everything on screen is drawn by the GE. Never SDL, never a CPU/software framebuffer or per-frame CPU pixel writes (no `title_render`-style compositing).** The CPU only prepares data: textures/vertex lists at load time, CLUTs when a palette changes, and the GE command list each frame. New graphics (sprites, HUD, text, scrolling) follow the same path: textures in CLUT format + GE sprites, transparency by CLUT alpha 0 + alpha test. The software compositors are SDL-only (`src/sdl/`) and are not in `Makefile.psp`.
Current start screen on the PSP (`src/psp/title_ge.c`): flat sprite for the graphic plane, logo as a T8 texture with the graphic CLUT, BG tiles as one T4 texture (16x16 tiles) drawn as sprites, one batch per sub-palette (CLUT start offset), BG1 then BG0; scroll is baked into the vertex lists. Palette animation rebuilds the CLUT only. The scene is drawn at 2x off-screen and scaled to the LCD (see "PSP scaling and scrolling"). Draw/display buffers in VRAM, swap after vblank. Default CPU clock (222 MHz, not changed).

## Performance log (`perf.log`, both ports; only with `perf=1` in settings.ini)
`src/perf.c`; written next to the executable (PSP: the EBOOT folder), one line per second:
`[   3.002] [BOS-PERF] t=3s fps=59.9 | ms/frame: total=16.68 other=0.25 input=0.08 update=0.00 render=0.00 flush=0.00 draw=0.40 ge=2.80 vsync=13.00 log=0.15` (illustrative values)
Method: a single clock; `perf_frame()` at the top of the frame and `perf_mark(P_x)` after each stage charge the time since the previous mark to that component, so every microsecond of the window belongs to exactly one component and the components sum to the total by construction (the 0.01 ms rounding is done so the printed values also sum exactly to the printed total). `other` = loop overhead and anything between the last mark and the next frame; `log` = the cost of writing the previous line (shows up in the following window). The first line of the file is a `start` line with the CPU/bus clock.
Components now: input (pad read), update (vblank-rate tick), render (CPU composition), flush (cache writeback / texture upload), draw (building and submitting the GE list), ge (waiting for the GE to finish), vsync (vblank wait + buffer swap). New component = one `X(name)` in `PERF_LIST` (`src/perf.h`) and a `perf_mark(P_name)` where it ends. Nothing else to change.

## Sound
The original calls its resident driver `orig/BOSMUS.R` through `TRAP #0` with a command in D0.W. The engine ports the driver (`src/music.c`, offsets in comments) and replaces the hardware under it (`src/audio.c`, `src/opm.c`). `music.DAT`, `efect.DAT`, `ADPCM.DAT`, `pcmef.dat` are read from the .dim at start.

| D0.W | Action |
|---|---|
| `0000` / `00xx` | reset driver / read and clear the song-end flag (returns 0xFF if it was set) |
| `01nn` | song nn (1..26), `0100` = stop |
| `02nn` | effect nn (1..15) on FM channels 6 and 7, `0200` = stop music |
| `03nn` | ADPCM effect nn from `pcmef.dat` (0..17), 15625 Hz, lower number = higher priority |

- Tracks: 8 FM + 1 ADPCM drum track (music), 2 effect tracks that borrow channels 6/7 and give them back. Per tick and track: sequencer (0x578), pitch bend + two modulators (0x4E0), key-on / pitch output (0x430).
- Timing: music runs on YM2151 timer B (tempo byte -> CLKB, one tick = 1024 x (256 - CLKB) clocks at 4 MHz), effects on timer A (64 x (1024 - CLKA) clocks). Effects tick first when both are due. `audio.c` counts both in output samples, so tempo does not depend on the frame rate.
- ADPCM: MSM6258, **low nibble first**; driver rate code 0..4 = 3906, 5208, 7812, 10416, 15625 Hz (the drum track uses its volume value as the rate code). Pan 1 = left, 2 = right, 3 = both. One voice: an effect blocks drum hits until it ends. All samples are decoded once at load.
- YM2151 model: 44.1 kHz stereo, integer at run time, not cycle exact. The FM/ADPCM balance (ADPCM at half scale) was chosen, not measured.
- Threads: the game thread queues calls with `audio_trap0`; the audio thread (SDL callback / PSP thread at priority 0x12, SDL 1024 / PSP 256 frames) runs them, the driver and the synth. `audio_thread=` in `perf.log` is its cost in ms per video frame, beside the frame total, not part of it.
- Title screen: silent until a button is pressed, which plays song 12 (`TRAP #0 010C`), as in the original.

**Sound test**: the temporary test keys are gone; use the original's MUSIC TEST MODE (last entry of the title menu, see "Title scene"). `src/soundtest.c` is still built but no longer called.

**Checking the C driver against the model** (songs only), after the first build:
```
./bosconian.exe --trace 12 2000 > c.txt
python3 tools/music_dump.py 12 2000 > py.txt
diff --strip-trailing-cr c.txt py.txt
```
Both log notes, register writes and drum events per timer tick, so the first differing line is where to look. `music_dump.py` needs `data/orig_x68k/` (see Tools); it also takes `--effect N` and `--all`.

`python3 tools/port_coverage.py`
`python3 tools/port_coverage.py` (or `make coverage`) rewrites `PORT_COVERAGE.md`: how much of the original is covered by the engine, and what is still missing. Rerun it after touching `src/`; the result is overwritten every time.
- Inventory of the originals (`BOSC.X`, `orig/BOSMUS.R`) by static analysis with capstone: routines (recursive descent from the entry point, JSR/BSR targets, relocated code pointers, a linear sweep for call targets, the BOSMUS.R command table, plus hand seeds such as the loader at 0xCF58), IOCS calls (TRAP #15, number from the preceding write to D0), DOS calls (line-F), hardware devices touched ($C00000-$EFFFFF), data files. Routine boundaries are heuristic because the binaries have no symbols; the report shows how much of the segment the descent reached and lists the largest unclassified regions.
- Engine side: comments in `src/` tagged `@port <binary>:<ref> [full|partial] [note]`. `<ref>` is a hex text offset (any address inside a routine works), `iocs:XX`, `dos:XX`, `hw:DEVICE`; data files use `@port asset:NAME.DAT`. `partial` counts as half. Examples: `@port BOSC.X:6DEA full`, `@port BOSC.X:iocs:C8 partial BG scroll, one page`. Tags that match nothing are listed in the report.
- A routine is tagged where the engine code that replaces it lives, so the report links each covered routine to a `file:line`.
- Tag statuses: `full`, `partial` (half), `data` (the analysis mistook a variable/table for a routine) and `na` (X68000-only code such as ROM patching); `data`/`na` leave the routine count and are listed under "Excluded".
- Dead code: 0x85A2 (stamps the 4x4 picture at 0x8592 into the map from the table 0xC52A) is never called in the original, so it is not ported.
- Port a routine -> add the tag -> run the script. Missing routines are ordered by how many already-covered routines call them, so the top of the list is what to port next.

## Tools
`python3 -I tools/convert_assets.py data/Bosconian.dim` extracts to `data/orig_x68k/` and builds `assets/` (`-I` keeps `tools/dis68k.py` and friends off the import path). `python3 -I tools/dim_extract.py X.dim --list` lists files. Needs numpy, pillow (capstone for dis68k).

## Round setup (src/game.c)
Difficulty step (0x95B4): ORIGINAL mode = min(50, 4 + 8*((r)/6) + 3*(r%6)) with r = round; LEVEL modes = ((level&0x30)*1.5 + 3*(level&15))/2. Twelve variables derive from it by clamped linear formulas (spawn/shot timers, speeds); their meaning is still to be traced, they are named by address. Called when a level is chosen, together with the world map.

## World map (src/world.c)
128x192 bytes of CHRGRP tile numbers (0 = space), cleared by 0x6ED8 and filled by 0x6EEE: 48x32 blocks of 4x4 tiles, two words of the code image at 0x7000.. (rotating accumulator) pick a 2x2 piece from the table at 0x6E98 (8 pieces, tiles 0x10..0x1F) and a density test (limit 0x400 + 32*level, max 0x800). The original reads its own relocated code as random data; the engine does the same: world_init applies the BOSC.X relocation table to a copy of the text at the load address WORLD_LOAD_BASE (src/world.c, default 0x00010100; the program image is also the game's memory, so the game variables that sit in 0x7000..0x8800 and the base records (0x74B4, 0x7392..0x74A2) are part of the random source and are written there in the original's order by game.c; the original's depends on what Human68k has resident, so this is the one free parameter). Displayed by the playfield renderer (see "Playfield").

## Title scene (src/title.c, from BOSC.X)
Boot trace: 0x0000 -> main 0x96AA -> init 0xCF16 (video, clears) -> title entry 0xA2E2 (counter 0xA09E = 0, scoring locked 0x7C2E = 1) -> 0xA0A0 once per frame + 0xA500 button wait.
- Counter states (0xA0A0): 1 and 0x348 set scroll (GVRAM X 0x2C, BG1 X 0xD4); 2 panel + scores + credits + logo; 3..: slide-in (BG1 X--, GVRAM X++ to 0x100); 0x12C and 0x474 swap to the dark XLOGO half (0xA4D0); 0x349 panel + "PUSH BUTTON TO START"; 0x690 = gameplay demo (0xA1A2: round 2 through the full round start 0x9862 including BLAST OFF!, counter held meanwhile, then the 02:xx and date greetings 0xA1B6/0xA1DA, table 0x9F82, system clock); 0x691..0xCA7 = one game tick per frame (0xA204) with scoring locked 0x7C2E = 1, which also makes 0x7910 steer randomly every 16 frames with fire held; a lost ship / cleared round ends it early, a button goes straight to the level menu; 0xCA8 score table (plane cleared, BG1 X 0x100, song 0x110), then BG1 X counts up to 0x200 = 0 (table slides in); 0x13EC wraps to 0.
- Button (A300): song 0x10C, panel, scores, menu records 0x9EF8, cursor tile 0x101 at (3, 52+i), erase tile 0x13F. Up/down wrap over 5 entries. Entries 0..2 = LEVEL 1/2/3 (round 1/17/33: song 0x10D, score reset, 3 ships, round intro texts from the table at 0xA51E, song 0x104, 0x180 frames), 3 = ORIGINAL (song 0x10D, 0x111, 0x168 frames), 4 = MUSIC TEST MODE (0xACEC: 14 entries, text at 0xAB5F, TRAP #0 words at 0xACCC, last entry exits, stops music, restarts the title loop). After the intro the game start is only logged (`[BOS] game start requested`): gameplay is not ported.
- Round intro (0xA5E2..0xA6FC, 384 frames): ship sprite (pattern 0x7D = CHRSUB angle 0, palette 15, x = 48 + 40*level) flies down at <= 2 px/frame and back (a5de/a5da fixed-point), DRIVE.GRD is revealed two rows per frame while the plane scrolls up two rows per frame = battleship slides down, bottom first. Sprites = 0x620 list (x,y +16 offset), patterns 0..63 BG tiles, 64..191 CHRSPR. Sprite priority word $446 (1 normally, 3 for the radar dots of 0x7716): back to front is graphic planes, sprites 1, BG1, sprites 2, BG0, sprites 3; within a level the lower sprite number is in front.
- Pause (0x4BE): Esc or P (SDL) / START (PSP) toggles "PAUSE!", logic and palette animation freeze, sound continues. While paused, the hidden key combo (0x4D2, BITSNS group 0xA == 0x1C; F3+F4+F5 on SDL, L+R on PSP, held) draws the message records 0x464 (BG rows 3..5) and sends TRAP #0 0x0108 every frame; unpausing redraws only the PAUSE! line, so the message stays in the BG map, as in the original.
- Not ported: PLANET.GRD / later intro art if any.
- Score (src/score.c): 7 digits, units of 10, panel prints a fixed 0; hi-score starts from 0x7C32 (20000). Digit tile = 0x610 + d, leading zeros blank.
- Input: up/down/fire edges (A500); SDL arrows + Z/X/Space + keypad/F1-F3 (original keys), PSP d-pad + Cross/Circle.
- Stars (graphic page 1) show behind every screen wherever page 0 is colour 0 (logo holes, dark logo, score table, round intro, ORIGINAL wait); `$36` advances +1 per attract slide/score-table frame (0xA12C) and -1 per intro frame (0xA6D8).
- Renderers: plane is a mode (normal = colour 8 + LOGO, dark = colour 0 + XLOGO, empty), screen x of the logo = 256 - gx. BG1 X scroll is baked into the PSP vertex lists, rebuilt only when `bg1x` or `bg_gen` changes.

## Start screen: how it is composed (from BOSC.X)
- Video: CRTMOD 0x10A/0x10B (256x256, 256-colour graphic plane, GVRAM 512x512, 1 word per pixel, colour in the odd byte), BG/sprites on. Playfield is 192 px wide on the left, 64 px info panel on the right (HI-SCORE, 1UP, ROUND...).
- Layers back to front: GVRAM, BG1, BG0 (priority reg 0x12E4). BG0 and BG1 both display BG page 1 ($EBE000, 64x64 map); BG0 scroll (0,0), BG1 scroll (x,256) (IOCS BGSCRLST at 0xC6A2). Tile entry = palette<<8 | tile; tile pixel 0 transparent.
- Title scene (attract state machine at 0xA0A0, counter at 0xA09E): scroll regs are shadows at $30/$32 (GVRAM), $38 (BG1 X) copied in the vblank handler 0x4F2. Start: GVRAM x-scroll 0x2C, BG1 x-scroll 0xD4; each frame GVRAM scroll++ up to 0x100 and BG scroll-- to 0 (slide-in). The static prototype shows the end state.
- 0xA298 paints the graphic plane (colour 8 over 512x256, LOGO.GRD at (256,64); XLOGO.GRD at (256,320) in the lower half), text records: panel 0xD201 (via 0xD1BE), credits 0x9D52, "PUSH BUTTON TO START" 0x9DAE (attract state 0x349), level menu 0x9EF8.
- BG/sprite palette entries whose raw word is 0x0000 are transparent (like colour 0); the font's "background" colour 1 in palette 1 is exactly 0x0000, so text lets the logo plane show through, while panel palettes use 0x0001 (opaque black). Fixed in `title.c`.
- Palette animation implemented per the vblank handler (`title_update`, ~55.5 Hz): PALETST frame -> graphic palette 0xF0-0xFF, then graphic colour 1 and BG palette 0 colour 1 = colour 0xF2.
- Open: the radar area of the panel (tile 0x3C, palette 5) renders lavender; unverified. CONDITION/score digits are static (code at 0x7C74 not reproduced).

## Asset formats - Bosconian X68000 (Dempa Shimbunsha, 1988, official licensed release; Normal + Original modes) - asset formats
Status legend: CONFIRMED = verified by decoding or by the loader code in BOSC.X; PROVISIONAL = best guess; TODO = not analysed.
All multi-byte values are big-endian. Load addresses below are text-segment offsets in BOSC.X (HU header: 64 bytes, text 0xDDD4, reloc 0x940).

| File | Size | Format | Status |
|---|---|---|---|
| BOSCOLG.DAT | 512 | 256 words GGGGGRRRRRBBBBBI, copied to graphic palette $E82000 | CONFIRMED |
| BOSCOLS.DAT | 512 | same layout, copied to sprite/BG palette $E82200 (16 sub-palettes of 16) | CONFIRMED |
| PALETST.DAT | 512 | 16 frames x 16 colours; the vblank handler (text 0x540) copies one frame to **graphic palette entries 0xF0-0xFF ($E821E0)** (corrected: not sprite pal 15; the same handler then copies GP colour 0xF2 into GP colour 1 and sprite/BG palette 0 colour 1), advancing every 4 frames (counter +8, mask 0x1E0) | CONFIRMED |
| LOGO.GRD / XLOGO.GRD | 15360 | 192x80, 8bpp indices, blitted to GVRAM (256,64) / (256,320). XLOGO is the dark-background variant | CONFIRMED |
| DRIVE.GRD | 40960 | **4bpp**, 80 B/row = 160 px, 512 rows: one tall battleship, scrolled row by row in the intro (code 0xBCF4..0xBE28). Each nibble n>0 is written to GVRAM as 0x80+n, so it uses graphic palette entries 0x80-0x8F (greys) | CONFIRMED |
| PLANET.GRD | 2304 | 48x48 8bpp, drawn to GVRAM via movep at $C16041 | CONFIRMED |
| CHRGRP.DAT | 12288 | 192 tiles, 8bpp 8x8, 64 B each, row-major; drawn to GVRAM by routine at 0x6E44 from a 128-wide tile map at 0xDE8. Stations and asteroids | CONFIRMED |
| PCGDATA.DAT | 8192 | 256 BG tiles 8x8 4bpp (32 B, high nibble = left pixel). ASCII font at tile 0x20+. Copied to PCG $EB8000 | CONFIRMED |
| CHRSPR.DAT | 16384 | 128 sprites 16x16 4bpp, 128 B each, blocks TL,BL,TR,BR. Copied to PCG $EBA000 (patterns 64..191) | CONFIRMED |
| CHRSUB.DAT | 4096 | 32 patterns: 8 player-ship angles (0x000-0x3FF) then beam patterns; copied on demand to $EBBE80 (code at 0x5E6) | CONFIRMED |
| RDATA.DAT | 2050 | loaded at 0xE3D2: 256 (x,y) s16 direction vectors, radius 512, angle 0 = up (used by 0x8648), then 513 words at 0xE7D2, the arctangent table of the aiming routine 0x85E0 | CONFIRMED |
| text strings | - | BG page 1 ($EBE000) written by routine 0x6DEA: records `x y palette` then ASCII (tile = ch-0x20, <0x60), 0 ends, 1 = next record. Screen texts at 0xAF20.. | CONFIRMED |
| ADPCM.DAT, pcmef.dat | 283949 / 229554 | Header "Sampling data for Music driver Version 2.00\r\n\x1a", 96 slots x 8 B at 0x2E: u32 offset, u8 0, u8 name_len, u16 data_len. At offset: ASCII name (e.g. `b:crash1.2`) then raw MSM6258 ADPCM, **low nibble first** (checked on all samples: the other order leaves a large DC offset). Last entry of each file is truncated by 92 B | CONFIRMED |
| ADPCM sample rate | | Not stored with the sample: the driver sets it per playback (see "Sound"). The name suffixes (`.1`..`.7`, `e12`..`e19`) are not used by the driver. The study WAVs in `assets/audio` are all written at 15625 Hz | CONFIRMED |
| music.DAT, efect.DAT | 35124 / 2248 | Container of back-to-back blocks (26 songs / 15 effects, consuming the files exactly). Block = u16 size, u16 0x000C, u16 voice-table offset, u16 8, 0, 0, then 9 u16 track offsets at +0x0C (8 FM + 1 ADPCM, matches the driver's 9-track loop), track bytecode (< 0x80 rest, 0x80-0xDF note + duration, 0xE0-0xFF commands, see `command()` in `src/music.c`), FM voice table (id byte + 38 bytes, YM2151 params). Split into assets/audio/songs and effects | CONFIRMED by the driver code |
| BOSMUS.R | 4914 | Resident music driver: TRAP #0 handler, drives YM2151 and MSM6258/DMA directly. The root copy is a patch of `orig/BOSMUS.R` that adds YM2151 busy-flag waits (2 places); the port follows `orig/` | CONFIRMED, ported |
| KAIHATU.ED | 4240 | Shift-JIS developer note text | n/a |
| HUMAN.SYS, COMMAND.X, BOSMUS.BFD, AUTOEXEC.BAT | | OS / boot, not game assets | ignore |

## Load map (BOSC.X loader at text 0xCF4A..0xD170)
BOSCOLG 0xDDD2, BOSCOLS 0xDFD2, PALETST 0xE1D2, RDATA 0xE3D2, LOGO 0xEBD4, XLOGO 0x127D4, DRIVE 0x163D4, PLANET 0x203D4, CHRGRP 0x20CD4, PCGDATA 0x24CD4, CHRSPR 0x26CD4, CHRSUB 0x2ACD4.

## Open questions
1. Per-sprite palette assignment (all 16 renders are in assets/gfx/sprites).
2. How Normal vs Original mode differ in assets/code.
3. Which game events call which song/effect (BOSC.X `TRAP #0` sites beyond the title screen).
4. Sound: not compiled or run by the author, so the driver, the synth, the FM/ADPCM balance and the PSP CPU cost are all unverified.


## Game flow (src/game.c, started)

`game_begin` / `game_frame` follow BOSC.X 0x96AA..0x9858. Round start (0x9862 = `round_world` clear/bases/scatter + `round_screen` panel, counters, 0xA8E0, 0x0A22, 0x6F8E, difficulty), `BLAST OFF!` for 0x29 frames, extra ship when the 1UP digit 0x7C48 hits 5/0 (0x96E6), ship lost (respawn without a new map), round clear (next round, 16-round intro, ORIGINAL ends at round 99), game over, the TIME_5 continue screen (a button restarts the same round with a cleared score, otherwise back to the title). The title loop reaches it when the round intro (0xA5E2/0xA64E) or the ORIGINAL wait ends; `title.c` supplies the front-end services through `GameHooks`.
The star field (0xD176, 600 stars from the relocated image at start-up) is `world_stars()`; the sprite clear (0xD156) is the `sprites_clear` hook.
Not ported yet and marked in the code: the frame tick 0x9AC8 (`game_tick`), Until the tick exists (`GAME_TICK_READY` 0) the game ends after the round start and the title loop resumes.

### Player, scroll and shots (src/player.c)

0x7910 (ship control, ship sprite, ship-vs-map, death animation 0x80 frames, shot spawn/move), 0x7602 (scroll with the direction vector 0x75FA/0x75FC and speed 0x7600, parallax 0x75E4/0x75E8, graphic scroll registers 0x30..0x36, blinking radar marker), 0x7046 (refresh bookkeeping 0x7042/0x7044 only; the tile blits belong to the renderers), the map hit tests (0x717C/0x715A/0x71BC/0x7288/0x7298/0x72D0/0x7BAA/0x78DE, asteroid pieces removed and scored from the tables at 0x726C/0x727A) and the RNG 0x90CC (the joystick port byte is the pad state). Input 0x773E is the pad (up/down/left/right, fire 0x60). `game_tick` (0x9AC8) calls them; the end-of-round tests (0x9B32..0x9BE8) are in.

### Bases, enemy shots, popups (src/base.c)

0x80BE walks the 8 base records at 0x7392 (stride 0x22): pulse timers 0x7E66/0x7E68 -> 0x3A (how hard the core must be hit), radar dot (0x7716), world-to-screen wrap, ship ramming the base (0x75E0), core sprite, six cannons per base (hit test 0x7BAA, flash, fire timer 0x7E78, aim angle via 0x85E0 and the direction-slot table at 0x7EBA/0x7F1A, recharge when off screen), core destruction (0x83A4: 0xB4 bonus timer, popup + points, base picture removed from the map, four debris explosions) and the destroyed-base counter 0x7E6E. Also ported: enemy shots 0x0B26, score popups 0x8028 / 0x8070, aim angle 0x85E0.

### Enemies (src/enemy.c)

Director 0x8C50: round counter text 0x8C18, alert state 0x8C2C (0 normal, 1 condition yellow, 2 red wait, 3 attack wave, 4 formation attack), spawn timers 0x8C26/0x8C28 (0x8DDC) and spawn position/aim (0x8E34, table 0x869C); it ends in the fighter update 0x891E (16 fighters at 0x8768: 8 types, heading turn toward / away from the ship, speed table 0x871C, kill scores 0x865C, area-exit rules, type 7 turning into type 8). Formation attack 0x9230 (start) / 0x9338 (flagship + 4 escorts, radar dot, hit tests, bonus). Enemy shots 0x0ACC (spawn) / 0x0A84 (hit), explosions 0x0D22/0x0CFA/0x0D0E (spawn), 0x0BA6/0x0C12 (draw: 1 and 4 sprites), hit tests 0x0CAA/0x0CB0/0xA8A0, vector table 0x8648, blink text 0x8FAA/0x9020. The tick (`game_tick`) calls the director while the ship lives.

Drifting objects 0xAA2A (spawn 0xAA76 / 0xA8FE just outside a screen edge, only rounds with 0xA796 set; move 0xA92E: heading swap on touch, bounce off solid tiles, absorb shots).

**New hi-score screen (0x7DE2):** at game over with the 0x7C30 flag set, after the jingle (0x107 / ORIGINAL 0x112): text records 0x7D7E, the hi-score in 2x2 big digits (tile quads at 0x7D2E) on BG rows 16-17 from column 4 (one tile right per leading zero), 1500 frames (ORIGINAL 360) or a button, BG scroll word 0x36 advancing one line per frame; then 0x97CC (music stop, continue screen). There is no name entry in the original.

**End of a set (0xBC70):** after rounds 16/32/48 (LEVEL modes; 0x95B4 = round >> 4): graphic scroll $30=0/$32=0x100, BG1 X $38=0x100 (the results text page slides in while $38 wraps to 0), panel/scores/lives/round, text records from the pointer table 0xAD8A[set], continues 0xAD86 and ships lost 0xAD88 as 3-digit big numbers (0xBE34) at BG rows 45/50 col 9, song 0x106; 0x709 frames: the stars scroll down ($36-1), and during frames 0x528..0 (at most 0x301 of them) three ships (pattern 0x7D, palette 15) climb from y=0x29D at x 0x30/0x58/0x80 while DRIVE.GRD is streamed one row per frame into graphic page 0 just below the window ($32+1), so the battleship rises through the screen, then the rows are cleared again. After set 3: song 0x100, 0x65 frames, PLANET.GRD (48x48 8bpp) at page (32, 88), song 0x10A, then the ending texts: records from the pointer list 0xAF20, each slid in by 256 px of BG1 X and held for the frame count from 0xAF38 (0 = last, not slid); then game over. Page 0 is not materialised: `game_eos()` / `EosView` (rows/cleared rows/planet) is drawn by both renderers (`PLANE_EOS`).

**Sprite pattern reload (vblank 0x5E6 / 0x614):** every frame pattern 0x7D = CHRSUB.DAT + $3C*128 (ship angle) and 0x7E/0x7F = CHRSUB.DAT + 0x400 + $3A*256 (base pulse); `TitleState.pat_gen` tells the renderers (PSP re-swizzles only those three patterns).

**Not ported (stand-ins that do nothing, in game.c):** the keyboard-only parts of the tick (debug key 0x9BBC, shift flag 0xA794). 
### Playfield (PLANE_GAME, both renderers)
Original: the map lives in a 64x64-tile ring on graphic page 0, blitted by 0x6E44 (CHRGRP tile, 8x8 8bpp) and refreshed at the scroll edge by 0x7046 -> 0x710C (a row of 32 tiles) / 0x7130 (a column of 32); the first screen is drawn by the 0x7020 loop; page 1 holds the star field ($34/$36 scroll). Engine: no ring; the map (`world_map()`) is read directly: screen pixel (x,y) shows world pixel (0x75EC - 0x58 + x, 0x75F0 - 0x78 + y), wrapping at 1024 x 1536 (the same relation as scroll regs $30/$32 = pos - 0x58 / - 0x78). Colour 0 of the map is transparent, the star page shows through (assumed page priority). PSP: stars = GU_POINTS (list built at load), map = one T8 texture of CHRGRP + one sprite batch per frame, all GE. Not modelled: the ring's stale tiles at the very edge of the refresh window (top 2 tile rows); the panel BG covers the right 64 px as in the original.


## Checked / debugged list
- Vblank handler 0x4BE..0x612 (scroll registers, palette animation $3E/PALETST -> GP 0xF0.., colour 1 copy, sprite list copy with hide-fill to 128, CHRSUB pattern reload, sprite add 0x620, pause + key combo 0x4D2): compared instruction by instruction with the disassembly; the key-combo message/song was missing and is now ported.

## Hi-score file
The original never saves the hi-score (memory only, 20000 at every start). Both ports add `hiscore.dat` (7 bytes, one decimal digit each) next to the executable (PSP: the EBOOT folder): read at start in `score_init`, written when the hi-score changed (at most every 256 frames, at a new game and at shutdown). Delete the file to go back to 20000.

## Build outputs and PSPLINK
`bash build.sh all` (also `sdl`, `psp`; make runs with `-j$(nproc)`) stages run-ready folders at the repo root, dated with the build day, each with `data/Bosconian.dim` already inside:
- `bosconian_x68k_win_YYYYMMDD`: `bosconian.exe`, `SDL2.dll`.
- `bosconian_x68k_psp_YYYYMMDD`: `EBOOT.PBP` (copy the folder to `ms0:/PSP/GAME/`).
- `bosconian_x68k_psplink_YYYYMMDD`: `bosconian.prx` + unstripped `bosconian.elf`.
The PSP objects are compiled once (`Makefile.psp`); `EBOOT.PBP` and the PRX are two links of the same objects (the PRX link uses the SDK `prxspecs`/`linkfile.prx`).
`bash tools/psplink.sh` runs `build.sh all`, then pushes the psplink folder over USB: on WSL2 it finds the PSP's usbipd busid (054c:01c9) and attaches it (`tools/psplink/attach-psp-wsl.ps1`, one UAC prompt the first time), checks the USB node and uses sudo for `usbhostfs_pc` only if needed (`tools/psplink/install-udev-rule.sh` removes that need), exports the folder as `host0:/`, runs `cd host0:/` + `ldstart host0:/bosconian.prx`, and leaves an interactive `pspsh` open (Ctrl-D quits and stops usbhostfs_pc). `--build-only` stops after staging; `--no-build` runs the newest staged folder without building. To restart the game inside the open `pspsh`: `reset`, then `cd host0:/` and `ldstart host0:/bosconian.prx`. Overrides: `PSPDEV`, `PSPLINK_PORT` (10000), `USBHOSTFS_SUDO=auto|0|1`. PSPLINK must be running on the PSP with USB connected. `hiscore.dat` and `perf.log` are written into the psplink folder.

## Write-set diff (tools/writeset.py, layer 1 of the port check)
`python3 tools/writeset.py` (needs `pip install capstone`) -> `disasm/writeset_report.txt`. Recursive descent from the BOSC.X entry (plus code pointers found in relocated longs inside data; no linear sweep), collects every absolute-address write (direct, or via An loaded by lea/movea abs in the same straight-line block), then looks for each address in the C sources (comments stripped). Report sections: A = no C literal near the address (missing init/clear/table load, check first), B = only a nearby literal (record field/stride loop, confirm), C = C mentions it but never in a write call, D = unresolved indirect jumps, E = undecodable targets, F = routine list. Static only, nothing is compiled. Next layers: differential run against the original on a 68000 emulator (needs port memory dumps), then per-scene frame comparison.

## Settings and debug log (settings.ini, `src/settings.c`)
`settings.ini` is read at start from the executable folder (SDL: working directory, PSP: the EBOOT folder) and written with the defaults when missing. Everything that is not part of the original game is configured here:
- `[debug] log=0` - 1 writes `debug.log` (`dlog()` lines: start, every round start with mode and difficulty, every change of the alert state 0x8C2C with its counters). Add new diagnostics with `dlog(...)`, never with printf or extra files.
- `[debug] perf=0` - 1 writes `perf.log` (see Performance log).
- `[video] scale=1` - PSP scaling mode (0 = 1:1, 1 = fit height, 2 = stretch); the SELECT menu saves it.
- `[video] fullscreen=0` - SDL desktop full screen; Alt+Enter saves it.
- `[video] vsync_lock=1` - PSP: 1 = one game tick per LCD refresh (59.94005995 Hz, PSP_DOCS peripheral/Display-Overview: LCD output mode), 0 = original 55.46 Hz.
- `[audio] music=50`, `sfx=50` - PSP volume sliders (0..100, 50 = nominal). the split follows who plays the sound, not the chip: music = FM channels played by the music sequencer + the ADPCM drums (ADPCM.DAT); sfx = the effect tracks (they borrow FM channels 6/7, so those channels follow the sfx slider while an effect owns them) + the ADPCM effects (pcmef.dat). Nominal levels: music FM x0.69 (was x0.81) and drums x0.85, effects unchanged (FM x0.81, ADPCM x1).
- PSPLINK run (EBOOT path starts with `host`): debug and perf logging are forced on and every perf line is also printed to the psplink terminal.
Both logs are off by default.

## YM2151 on the PSP (src/opm.c, src/psp/opm_vfpu.c)

SAS (sceSasCore, runs on the Media Engine) only plays PCM / ADPCM / ATRAC3 voices and a noise source with ADSR, pitch and volume; it has no FM operators, so it cannot play the YM2151. perf.log (audio_thread split) showed the whole audio cost is in the FM core (2 ms/frame idle, 8 ms with music; mixing, the music/effects ticks and chunk overhead are < 0.3 ms), so the PSP build runs the chip model on the VFPU (`-DOPM_VFPU` in Makefile.psp), as floats (VFPU sin instead of the log-sine / exp tables, operator gain 2^(-att/64), modulation 16 x output in quarter-wave units, the 8 connections as weights). Rendering is in runs of 16 samples: once per run the envelopes, LFO, volumes (table) and vibrato (table) are updated and the audible channels are packed into groups of 4; `src/psp/opm_vfpu.c` then renders a group with all of its state in the 32 quad registers (no loads in the loop). Silence costs only the envelope generator. Channel 7 noise is patched in afterwards. The envelope generator, LFO and register handling stay in the shared C. The SDL port keeps the integer model, so the two ports are not bit-identical in the FM part. The audio thread is created with PSP_THREAD_ATTR_VFPU so its VFPU registers are saved. Other cost cuts (both ports): silent released operators skipped in the envelope tick, envelope rates cached, noise generator idle while noise is off.

## PSP scaling and scrolling
- Scale: 208 visible lines -> 272 is 1.31x. Nearest from 1x gives source pixels 1 or 2 LCD pixels at random-looking positions (wobble while scrolling, 1 px stars changing size); bilinear from 1x blends across a whole source pixel (blur).
- Method: the GE draws the scene itself at 2x (512x416, all coordinates doubled, nearest textures), then shrinks that once with bilinear. Edges soften by at most half a source pixel and every pixel keeps the same visual weight. 1:1 mode samples the same buffer with nearest and gives the original pixels. The output quad is drawn in 32-texel strips (texture cache). The off-screen buffer is cleared with its own 512x416 quad: `sceGuClear` only covers 480x272.
- Limit: 1.31 is not an integer, so edges cannot be both perfectly hard and evenly sized; this picks even size with a thin soft edge.
- Scroll hitch: 55.46 Hz game on a ~59.94 Hz LCD repeats about 4.5 frames a second, in every scale mode. `vsync_lock=1` (default) ticks once per refresh: smooth, but the game runs 8% fast (music tempo unaffected). `vsync_lock=0` keeps original speed with the hitch.
- VRAM: 2 x 8888 frame buffers + 512x416x4 off-screen = 1.88 MB of 2 MB; the unused depth buffer was removed.

