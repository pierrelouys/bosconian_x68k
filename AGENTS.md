# AGENTS.md

Faithful engine for the 1988 Dempa X68000 Bosconian (SDL2/Windows, PSP, browser). Docs are in `docs/` (start at `docs/README.md`).

- Do **not** compile or build anything in an authoring session; the owner builds and runs it. Mark such work `uncompiled` in the WORKLOG line.
- The original (`BOSC.X` of the disk image in `docs/disk-image.md`) is the only source of truth. Port faithfully: same variables, addresses, order, constants. Do not add features or assets that are not in the original (the hi-score file, `settings.ini` and the platform front-ends are the stated exceptions).
- Do not trust the linear disassembly; the bug-hunting checklist is `docs/bug-hunting.md`.
- Every change gets one line in `docs/WORKLOG.md` (`YYYY-MM-DD HH:MM bosconian_x68k_YYYYMMDD_HHMMSS - what; uncompiled`). Keep docs in `docs/`, condensed; delete what is outdated.
- PSP: everything on screen is drawn by the GE, no CPU framebuffer (`docs/architecture.md`).
- A new shared `src/*.c` goes into `Makefile`, `Makefile.psp` and `WEB_SRC` in `build.sh`.
- Output zip name: project name (without `-main`) + `_YYYYMMDD_HHMMSS.zip`, containing the folder with the project name.
