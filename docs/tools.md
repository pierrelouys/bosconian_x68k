# Tools (`tools/`, Python 3)

None of these is needed to build or run the game. Run them from the repo root; use `python3 -I` so a stray module next to the script or in the current directory is not imported.

| Tool | Does | Needs |
|---|---|---|
| `dim_extract.py` | `python3 -I tools/dim_extract.py X.dim --list` lists the files; `-o DIR` extracts them. Handles `.dim` (DIFC) and raw 2HD images. The C reader `src/dim.c` mirrors it | nothing |
| `convert_assets.py` | `python3 -I tools/convert_assets.py data/Bosconian.dim` extracts to `data/orig_x68k/` and writes PNG / WAV / JSON study files to `assets/` | numpy, pillow |
| `render_title_ref.py` | numpy reference render of the start screen (`assets/title_reference.png`), used to check the C code's logic | numpy, pillow |
| `music_dump.py` | exact reference model of the sound driver; `music_dump.py SONG TICKS` (also `--effect N`, `--all`); compare with `bosconian.exe --trace`, see [sound.md](sound.md) | `data/orig_x68k/` |
| `msm6258.py` | ADPCM decoder (low nibble first) | nothing |
| `dis68k.py`, `x68k.py`, `hexdump.py` | 68000 disassembly helpers and X68000 constants | capstone (`dis68k.py`) |
| `port_coverage.py` | writes [PORT_COVERAGE.md](PORT_COVERAGE.md) (also `make coverage`) | capstone, `data/orig_x68k/` |
| `writeset.py` | write-set diff of `BOSC.X` against the C sources, writes `disasm/writeset_report.txt` | capstone |
| `gen_opm_vfpu2.py` | generates the interleaved VFPU FM kernel (`src/psp/opm_vfpu.c`) | nothing |
| `psplink.sh`, `psplink/` | PSPLINK launcher and USB helpers, see [build-and-run.md](build-and-run.md) | PSPDEV |

## Port coverage (`tools/port_coverage.py`)

Rewrites `docs/PORT_COVERAGE.md` every time (never edit it by hand). Rerun it after touching `src/`.

- Inventory of the originals (`BOSC.X`, `orig/BOSMUS.R`) by static analysis with capstone: routines (recursive descent from the entry point, JSR/BSR targets, relocated code pointers, a linear sweep for call targets, the BOSMUS.R command table, plus hand seeds such as the loader at 0xCF58), IOCS calls (TRAP #15, number from the preceding write to D0), DOS calls (line-F), hardware devices touched (`$C00000-$EFFFFF`), data files. Routine boundaries are heuristic because the binaries have no symbols; the report shows how much of the segment the descent reached and the largest unclassified regions.
- Engine side: comments in `src/` tagged `@port <binary>:<ref> [full|partial] [note]`. `<ref>` is a hex text offset (any address inside a routine works), `iocs:XX`, `dos:XX`, `hw:DEVICE`; data files use `@port asset:NAME.DAT`. `partial` counts as half. Examples: `@port BOSC.X:6DEA full`, `@port BOSC.X:iocs:C8 partial BG scroll, one page`. Tags that match nothing are listed in the report. A routine is tagged where the engine code that replaces it lives.
- Statuses: `full`, `partial`, `data` (the analysis mistook a variable or table for a routine) and `na` (X68000-only code such as ROM patching); `data` / `na` leave the routine count and are listed under "Excluded".
- Missing routines are ordered by how many already-covered routines call them.
- **The figures count tags written by whoever ported the code.** Nothing in the report compiles, runs or compares behaviour, so 100% would not mean the game works.

## Write-set diff (`tools/writeset.py`)

Layer 1 of the port check. Recursive descent from the `BOSC.X` entry (plus code pointers found in relocated longs inside data; no linear sweep); collects every absolute-address write (direct, or through An loaded by `lea` / `movea` abs in the same straight-line block); looks for each address in the C sources (comments stripped). Report sections: A = no C literal near the address (missing init / clear / table load, check first), B = only a nearby literal (record field / stride loop, confirm), C = C mentions it but never in a write call, D = unresolved indirect jumps, E = undecodable targets, F = routine list. It stops descent at DOS `_EXIT` (0xFF00 / 0xFF4C) and sees `put(&x.y, addr)` writes. Next layers (not done): a differential run against the original on a 68000 emulator, then per-scene frame comparison.
