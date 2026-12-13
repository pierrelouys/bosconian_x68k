# Bosconian X68k

A faithful engine for the 1988 X68000 version of Bosconian (Dempa Shimbunsha). It contains no game data: you supply your own disk image of the game and the engine reads everything from it.

**Which image: the Dempa `[a3]` DIM, 1,261,824 bytes, CRC-32 `ECE528AC`.** Full identification, checksums, contents and where it goes: [docs/disk-image.md](docs/disk-image.md).

| Target | Build | Run |
|---|---|---|
| Windows (SDL2) | `bash build.sh sdl` | `bosconian.exe` with `data/Bosconian.dim` |
| PSP | `bash build.sh psp` | `EBOOT.PBP` + `data/Bosconian.dim` in `ms0:/PSP/GAME/` |
| Browser (WebAssembly) | `bash build.sh web` | any static server; the page asks for the disk image once and keeps it in the browser |

`bash build.sh all` builds all three and stages run-ready folders (`bosconian_x68k_<target>_YYYYMMDD`). The browser build is published to GitHub Pages by `.github/workflows/pages.yml` (without any game data).

The engine is not an emulator: it re-implements the original's routines in C with the same variables, addresses and order of operations, and models the hardware (graphics, YM2151, ADPCM) in small pieces. Written without compiling in the authoring sessions; the owner builds and runs it, so expect fixes on a fresh build.

Keys: arrows or keypad = move, Space / Z / X / F1-F3 = fire, Esc or P = pause, Alt+Enter = full screen (PSP: D-pad / stick, Cross / Circle, START, SELECT = settings).

## Documentation

All in [docs/](docs/README.md): [disk image](docs/disk-image.md), [build and run](docs/build-and-run.md), [architecture](docs/architecture.md), [engine notes](docs/engine-notes.md), [sound](docs/sound.md), [original formats](docs/original-formats.md), [tools](docs/tools.md), [bug-hunting](docs/bug-hunting.md), [port coverage](docs/PORT_COVERAGE.md), [worklog](docs/WORKLOG.md).

Bosconian and its X68000 release belong to their owners and are not included.
