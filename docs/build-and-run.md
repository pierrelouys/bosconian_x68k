# Build and run

Everything starts from `bash build.sh`. You also need the disk image, see [disk-image.md](disk-image.md).

```sh
bash build.sh            # = all
bash build.sh all        # sdl + psp + web, one after the other; a failure of one does not stop the others (exit code is non-zero if any failed)
bash build.sh sdl        # Windows .exe
bash build.sh psp        # EBOOT.PBP and the PSPLINK PRX
bash build.sh web        # browser version
bash build.sh clean
```

Run-ready folders are staged at the repo root, dated with the build day, each with `data/Bosconian.dim` already inside (needs `data/Bosconian.dim` in the repo):

| Folder | Contents |
|---|---|
| `bosconian_x68k_win_YYYYMMDD` | `bosconian.exe`, `SDL2.dll` |
| `bosconian_x68k_psp_YYYYMMDD` | `EBOOT.PBP` (copy the folder to `ms0:/PSP/GAME/`) |
| `bosconian_x68k_psplink_YYYYMMDD` | `bosconian.prx`, unstripped `bosconian.elf` |
| `bosconian_x68k_web_YYYYMMDD` | `index.html`, `bosconian.js`, `bosconian.wasm` (serve it, see below) |

`bosconian_web/` is the browser build **without** the disk image; that is what GitHub Pages publishes.

The C code is written without being compiled in the sessions that produce it (see [WORKLOG.md](WORKLOG.md)); the owner builds and runs it. Expect to fix typos on a first build of any target.

## Windows (SDL2)

MSYS2 MinGW-w64 only. From WSL2: `make` (uses `/mnt/c/msys64/mingw64/bin/gcc.exe`; keep the project under `/mnt/c`). From an MSYS2 MINGW64 shell: `make`. Other install path: `make MINGW=/mnt/d/msys64/mingw64 WINROOT=D:/msys64/mingw64`. Needs `pacman -S mingw-w64-x86_64-SDL2`. Result: `bosconian.exe` + `SDL2.dll`; run from the folder that holds `data/` (optional argument: another `.dim` path).

The window shows the 256x208 picture (lines 24..231; the game blacks out the rest of its 256x256 mode) at 3x. Closing the window quits (no console; `--trace` attaches to the parent console, see [sound.md](sound.md)). Alt+Enter toggles full screen.

Keys (as the original reads them): arrows or keypad 7/8/9 up, 1/2/3 down, 7/4/1 left, 9/6/3 right; Space, Z, X, F1, F2, F3 fire (F1/F2 = XF1/XF2, F3 = HELP); Esc or P pause. Hidden combo on the pause screen: F3+F4+F5 held.

## PSP

`bash build.sh psp` with the pspdev toolchain (`psp-config` on PATH); `Makefile.psp` links `EBOOT.PBP` and the PRX from the same objects (compiled once). Copy the staged folder to `ms0:/PSP/GAME/`; paths are relative to the EBOOT folder.

- D-pad = directions, Cross/Circle = fire, analog stick also steers (dead zone 48), START = start the game on the title and menu screens, pause while the game runs, HOME quits.
- SELECT = settings menu (`src/psp/menu.c`; game frozen): up/down = row, left/right or Cross = change SCALING / SPEED (PSP 59.94 Hz or ORIGINAL 55.46 Hz) / MUSIC and SFX volume (0..100, default 50 = nominal, step 5). Circle, SELECT or RESUME close and save.
- Pause screen combo: L+R held.
- CPU 166 MHz, bus 83 MHz, set at start in `src/psp/main.c`; the `perf.log` `start` line shows the real clocks.

### PSPLINK

`bash tools/psplink.sh` builds the PSP target (`build.sh psp`), then pushes `bosconian_x68k_psplink_YYYYMMDD` over USB: on WSL2 it finds the PSP's usbipd busid (054c:01c9) and attaches it (`tools/psplink/attach-psp-wsl.ps1`, one UAC prompt the first time), checks the USB node (sudo for `usbhostfs_pc` only if needed; `tools/psplink/install-udev-rule.sh` removes that need), exports the folder as `host0:/`, runs `cd host0:/` + `ldstart host0:/bosconian.prx` and leaves an interactive `pspsh` open (Ctrl-D quits and stops `usbhostfs_pc`).

`--build-only` stops after staging; `--no-build` runs the newest staged folder. To restart inside `pspsh`: `reset`, then `cd host0:/` and `ldstart host0:/bosconian.prx`. Overrides: `PSPDEV`, `PSPLINK_PORT` (10000), `USBHOSTFS_SUDO=auto|0|1`. PSPLINK must be running on the PSP with USB connected. On a PSPLINK run (EBOOT path starts with `host`) debug and perf logging are forced on and every perf line is echoed to the terminal; `hiscore.dat` and `perf.log` are written into the psplink folder. More in `tools/psplink/README.md`.

## Browser (WebAssembly)

Plain C compiled by clang to a WASI "reactor" module (`src/web/main.c`) plus a page (`web/index.html`, `web/bosconian.js`). No Emscripten, no SDL, no CMake, no Node, no threads. It uses the same engine and the same software compositor (`src/sdl/title_sw.c`) as the Windows build.

**Toolchain**: `build.sh web` needs a clang that targets WebAssembly (with `wasm-ld`) and a WASI sysroot. It uses what is installed (`WASI_SDK`, `WASI_SYSROOT`, `/usr/share/wasi-sysroot`, Homebrew, Debian's `wasi-libc`) and otherwise offers to install the packages with apt, dnf, pacman or brew (their own prompt; only those packages). On Debian/Ubuntu that is `clang lld wasi-libc libclang-rt-<N>-dev-wasm32`. binaryen's `wasm-opt` is used for a smaller `.wasm` when it is on PATH and skipped otherwise. If wasi-libc has no `crt1-reactor.o` the build links a plain command instead (the page copes). The source list is `WEB_SRC` in `build.sh`; the script warns when a new `src/*.c` is missing from it.

**Hosting**: any static web server. Locally, `python3 -m http.server` inside `bosconian_x68k_web_YYYYMMDD/`; the page finds `data/Bosconian.dim` by itself. `bosconian_web/` has no image, so the page asks for it on the first visit (choose, or drop; a `.zip` holding it works) and keeps it in the browser's IndexedDB. Nothing is uploaded.

**GitHub Pages**: `.github/workflows/pages.yml` runs `bash build.sh web` on every push to `main` and publishes `bosconian_web/`. Set Settings > Pages > Source to "GitHub Actions" once. `.github/workflows/ci.yml` builds the same target on every push and pull request and syntax-checks `tools/*.py`.

**Differences from the SDL build**: keys as above plus a touch pad on touch devices (button in the top right), gamepad (d-pad / left stick, A/B/X/Y fire, Start pause), full screen button or Alt+Enter. The picture is scaled in whole device pixels while the window allows it. No `settings.ini`, `perf.log` or `debug.log` (defaults only); the hi-score is kept in `localStorage` (`bosconian.hiscore`). The browser clock's offset from UTC is passed to the engine, which replaces `localtime()` (wasi-libc has no time zones) so the title's time-of-day greetings (0xA1B6 / 0xA1DA) use local time. Audio starts at the Start click (browsers require a gesture) through a ScriptProcessor at 44.1 kHz, on the main thread.

Exports of the module (all in `src/web/main.c`): `bos_alloc`, `bos_start(ptr, len, east_min)`, `bos_frame(now_ms, input)`, `bos_fb`, `bos_audio_rate`, `bos_audio_buf`, `bos_audio_mix(frames)`, `bos_flush`. Imports: `js_hi_load`, `js_hi_save` and a minimal WASI (stdout/stderr go to the page's log).

## Files the game writes

| File | What | Notes |
|---|---|---|
| `hiscore.dat` | 7 bytes, one decimal digit each | not in the original (it keeps the hi-score in memory only, 20000 at every start). Read at start, written when it changed (at most every 256 frames, at a new game and at shutdown). Delete it to go back to 20000. Next to the executable (PSP: the EBOOT folder). Browser: `localStorage` |
| `settings.ini` | options that are not part of the original | read from the executable folder (SDL: working directory), written with defaults when missing. Not used in the browser |
| `debug.log`, `perf.log` | diagnostics | off by default |

`settings.ini` keys:

- `[debug] log=0` - 1 writes `debug.log` (`dlog()` lines: start, every round start with mode and difficulty, every change of the alert state 0x8C2C with its counters). Add diagnostics with `dlog(...)`, never printf or extra files.
- `[debug] perf=0` - 1 writes `perf.log`, one line per second, see [architecture.md](architecture.md).
- `[video] scale=1` - PSP: 0 = 1:1, 1 = fit height, 2 = stretch (the SELECT menu saves it).
- `[video] fullscreen=0` - SDL desktop full screen (Alt+Enter saves it).
- `[video] vsync_lock=1` - PSP: 1 = one game tick per LCD refresh (59.94 Hz), 0 = original 55.46 Hz.
- `[audio] music=50`, `sfx=50` - PSP volume sliders, 0..100, 50 = nominal. The split follows who plays the sound, not the chip: music = FM channels played by the music sequencer + the ADPCM drums; sfx = the effect tracks (they borrow FM channels 6/7, which follow the sfx slider while an effect owns them) + the ADPCM effects. Nominal levels: music FM x0.69, drums x0.85, effects FM x0.81, ADPCM x1.
