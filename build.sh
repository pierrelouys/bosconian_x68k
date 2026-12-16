#!/bin/bash
# bash build.sh [all|sdl|psp|web|clean]   (default: all)
#
#   all    every target below, one after the other (a failure of one does not stop the others; exit code is non-zero if any failed)
#   sdl    Windows .exe (SDL2, MSYS2 MinGW-w64, see Makefile)       -> bosconian_x68k_win_YYYYMMDD
#   psp    native PSP (pspdev toolchain, see Makefile.psp)           -> bosconian_x68k_psp_YYYYMMDD, bosconian_x68k_psplink_YYYYMMDD
#   web    browser (WebAssembly, any static web server)              -> bosconian_web/  (what GitHub Pages publishes) and bosconian_x68k_web_YYYYMMDD
#   clean  remove build output
#
# Staged run-ready folders at the repo root (date = build day), each with the disk image (the first data/*.dim, any name) already inside (see README.md):
#   bosconian_x68k_win_YYYYMMDD      bosconian.exe, SDL2.dll, data/<image>.dim
#   bosconian_x68k_psp_YYYYMMDD      EBOOT.PBP, data/<image>.dim          (copy to ms0:/PSP/GAME/)
#   bosconian_x68k_psplink_YYYYMMDD  bosconian.prx, bosconian.elf (unstripped), data/<image>.dim   (host0:/ for tools/psplink.sh)
#   bosconian_x68k_web_YYYYMMDD      index.html, bosconian.js, bosconian.wasm, data/<image>.dim   (python3 -m http.server in it: the page finds the image by itself)
# bosconian_web/ is the same page WITHOUT the disk image: that is what gets published; every visitor supplies their own image.
# The PSP objects are compiled once; EBOOT.PBP and the PRX are two links of the same objects.
#
# web needs only a clang that targets WebAssembly (with wasm-ld) and a WASI sysroot (wasi-libc). No CMake, no Emscripten, no SDL, no Node,
# no wasi-sdk download. Those two are used from the system when present; missing ones are installed with the system package manager
# (apt, dnf, pacman, brew), only those packages, and nothing is put in the project folder. binaryen's wasm-opt is used when it is on PATH
# (smaller .wasm) and skipped when it is not.
cd "$(dirname "$0")" || exit 1
ROOT="$(pwd)"
rc=0
J=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)
D=$(date +%Y%m%d)
DIM_SRC="$(ls data/*.[dD][iI][mM] 2>/dev/null | head -n 1)"     # the disk image, whatever it is called
WHAT="${1:-all}"
stage() {   # stage <folder-suffix> <files...>
    local dir="bosconian_x68k_$1_$D"; shift
    rm -rf "$dir"; mkdir -p "$dir/data" || return 1
    cp -f "$@" "$dir/" && { [ -z "$DIM_SRC" ] || cp -f "$DIM_SRC" "$dir/data/"; } && echo "staged $dir"
}

# ---------------------------------------------------------------------------------------------------------------- web
# Source list of the browser build = the SDL build's list (Makefile SRC) with src/web/main.c in place of src/sdl/main.c.
WEB_SRC="src/dim.c src/title.c src/score.c src/world.c src/game.c src/player.c src/base.c src/enemy.c src/perf.c src/settings.c src/opm.c src/music.c src/audio.c src/soundtest.c src/sdl/title_sw.c src/web/main.c"

web_probe() {      # web_probe CLANG SYSROOT: can this pair compile and link a WASI program? sets WASI_TARGET (and WASI_LD when wasm-ld is only found versioned)
    local t tmp ok=1 ld="" m
    [ -d "$2" ] || return 1
    tmp="$(mktemp -d)" || return 1
    printf 'int main(void){return 0;}\n' > "$tmp/t.c"
    m="$("$1" -dumpversion 2>/dev/null | cut -d. -f1)"
    command -v wasm-ld >/dev/null 2>&1 || ld="$(command -v "wasm-ld-$m" 2>/dev/null)"      # Debian / Ubuntu: lld installs wasm-ld-<N>
    for t in wasm32-wasip1 wasm32-wasi; do
        if "$1" --target=$t --sysroot="$2" ${ld:+--ld-path="$ld"} -o "$tmp/t.wasm" "$tmp/t.c" >"$tmp/log" 2>&1; then
            WASI_TARGET=$t; WASI_LD="$ld"; ok=0; break
        fi
    done
    rm -rf "$tmp"
    return $ok
}

web_native_path() { cygpath -m "$1" 2>/dev/null || echo "$1"; }

web_find_compiler() {   # sets WASI_CC WASI_SYSROOT WASI_TARGET from the system; returns 1 when nothing usable is installed
    local sdk sr cc brewp
    brewp="$(brew --prefix 2>/dev/null)"
    for sdk in "$WASI_SDK" "$WASI_SDK_PATH" /opt/wasi-sdk; do      # complete SDK folders: their own clang
        [ -n "$sdk" ] && [ -d "$sdk/share/wasi-sysroot" ] || continue
        for cc in "$sdk/bin/clang" "$sdk/bin/clang.exe"; do
            if [ -x "$cc" ] && web_probe "$cc" "$sdk/share/wasi-sysroot"; then
                WASI_CC="$cc"; WASI_SYSROOT="$sdk/share/wasi-sysroot"; return 0; fi
        done
    done
    for sr in "$WASI_SYSROOT" /usr/share/wasi-sysroot /usr/local/share/wasi-sysroot "$brewp/share/wasi-sysroot" /usr ; do   # /usr: Debian / Ubuntu wasi-libc (/usr/include/wasm32-wasi, /usr/lib/wasm32-wasi)
        [ -n "$sr" ] && [ -d "$sr" ] || continue                                                                          # system clang + wasi-libc package
        for cc in "$WASI_CC" clang "$brewp/opt/llvm/bin/clang"; do
            [ -n "$cc" ] && command -v "$cc" >/dev/null 2>&1 || [ -x "$cc" ] || continue
            if web_probe "$cc" "$sr"; then WASI_CC="$(command -v "$cc" || echo "$cc")"; WASI_SYSROOT="$sr"; return 0; fi
        done
    done
    return 1
}

web_pkg_install() {   # web_pkg_install "what" PKG...  runs the package manager itself, interactive: its own output and its own prompt, nothing else
    local sudo=""
    shift
    [ "$(id -u 2>/dev/null)" = 0 ] || { command -v sudo >/dev/null 2>&1 && sudo=sudo; }
    if   command -v apt-get >/dev/null 2>&1; then $sudo apt-get install --no-install-recommends "$@"
    elif command -v dnf     >/dev/null 2>&1; then $sudo dnf install --setopt=install_weak_deps=False "$@"
    elif command -v pacman  >/dev/null 2>&1; then
        case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) pacman -S --needed "$@" ;; *) $sudo pacman -S --needed "$@" ;; esac
    elif command -v brew    >/dev/null 2>&1; then brew install "$@"
    else echo "no supported package manager (apt, dnf, pacman, brew): $*" >&2; return 1; fi
}

web_pkgs() {      # package names of a WebAssembly C compiler + WASI libc for this system's package manager
    local pm=""
    for pm in apt-get dnf pacman brew; do command -v $pm >/dev/null 2>&1 && break; pm=""; done
    case "$pm" in
    apt-get) echo "clang lld wasi-libc" ;;
    dnf)     echo "clang lld wasi-libc compiler-rt" ;;
    pacman)  case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) echo "" ;; *) echo "clang lld wasi-libc wasi-compiler-rt" ;; esac ;;
    brew)    echo "llvm lld wasi-libc wasi-runtimes" ;;
    esac
}

web_explain_failure() {    # shows the compiler's own error for the first sysroot found
    local sr cc tmp
    for sr in "$WASI_SYSROOT" /usr/share/wasi-sysroot /usr/local/share/wasi-sysroot /usr; do [ -d "$sr" ] && break; sr=""; done
    cc="$(command -v "${WASI_CC:-clang}" 2>/dev/null)"
    echo "web: no working WebAssembly compiler after the install. What clang says:" >&2
    if [ -z "$sr" ]; then echo "  no WASI sysroot found (looked in /usr/share/wasi-sysroot, /usr/local/share/wasi-sysroot)" >&2; return; fi
    if [ -z "$cc" ]; then echo "  clang not found" >&2; return; fi
    tmp="$(mktemp -d)"; printf 'int main(void){return 0;}\n' > "$tmp/t.c"
    "$cc" --target=wasm32-wasi --sysroot="$sr" -o "$tmp/t.wasm" "$tmp/t.c" 2>&1 | sed 's/^/  /' >&2
    rm -rf "$tmp"
}

web_deps() {       # finds or installs the compiler; sets WASI_CC WASI_SYSROOT WASI_TARGET WASI_LD
    local p m
    if ! web_find_compiler; then
        p="$(web_pkgs)"
        [ -n "$p" ] || { echo "web: no package for a WebAssembly C compiler on this system; install clang, lld and a wasi sysroot yourself (or set WASI_SDK)." >&2; return 1; }
        web_pkg_install "a WebAssembly C compiler and WASI library" $p || return 1
        hash -r
        if ! web_find_compiler && command -v apt-get >/dev/null 2>&1 && command -v clang >/dev/null 2>&1; then
            # Debian / Ubuntu: the wasm32 runtime must match clang's major version (the unversioned libclang-rt-dev-wasm32 can be an older one)
            m="$(clang -dumpversion | cut -d. -f1)"
            web_pkg_install "the wasm32 compiler runtime for clang $m" "libclang-rt-$m-dev-wasm32" || return 1
            hash -r
        fi
        web_find_compiler || { web_explain_failure; return 1; }
    fi
    WASI_CC="$(web_native_path "$WASI_CC")"; WASI_SYSROOT="$(web_native_path "$WASI_SYSROOT")"
    echo "web: compiler $WASI_CC ($WASI_TARGET), sysroot $WASI_SYSROOT"
}

web_check_sources() {   # a new src/*.c that is not in WEB_SRC would be a link error in the browser only: say so up front
    local f
    for f in src/*.c; do
        case " $WEB_SRC " in *" $f "*) ;; *) echo "web: $f is not in WEB_SRC (build.sh) - add it, or it will be missing from the browser build" >&2 ;; esac
    done
}

web_link() {   # web_link OUT [extra flags...]: one clang command line, all sources
    local out="$1"; shift
    "$WASI_CC" --target="$WASI_TARGET" --sysroot="$WASI_SYSROOT" ${WASI_LD:+--ld-path="$WASI_LD"} -O2 -Wall -Isrc -DBOS_WEB=1 -D_WASI_EMULATED_PROCESS_CLOCKS \
        -Wl,-z,stack-size=1048576 -Wl,--initial-memory=33554432 -Wl,--max-memory=268435456 -Wl,--strip-all \
        "$@" -o "$out" $WEB_SRC -lwasi-emulated-process-clocks
}

build_web() {
    echo "== Web (WebAssembly) =="
    web_check_sources
    web_deps || return 1
    local B="$ROOT/build/web" O="$ROOT/bosconian_web" stamp log
    stamp="$(date +%Y%m%d-%H%M)"
    mkdir -p "$B" "$O" || return 1
    log="$B/link.log"
    # WASI "reactor" (no main loop, the page calls the exports). A wasi-libc without crt1-reactor.o gets a plain command instead: main() returns at
    # once and web/bosconian.js ignores the exit; the exports keep working.
    if web_link "$B/bosconian.wasm" -mexec-model=reactor -Wl,--no-entry >"$log" 2>&1; then
        :
    elif grep -qi "reactor" "$log"; then
        echo "web: this wasi-libc has no reactor start file; linking as a command instead"
        web_link "$B/bosconian.wasm" >"$log" 2>&1 || { cat "$log" >&2; return 1; }
    else
        cat "$log" >&2; return 1
    fi
    cat "$log"      # warnings
    if command -v wasm-opt >/dev/null 2>&1; then
        wasm-opt "$B/bosconian.wasm" -all -O2 -o "$O/bosconian.wasm" || cp -f "$B/bosconian.wasm" "$O/bosconian.wasm" || return 1
    else
        cp -f "$B/bosconian.wasm" "$O/bosconian.wasm" || return 1
    fi
    cp -f web/favicon.ico web/favicon-32.png web/apple-touch-icon.png web/logo.png "$O/" || return 1
    sed "s/__BUILD__/$stamp/g" web/index.html > "$O/index.html" && sed "s/__BUILD__/$stamp/g" web/bosconian.js > "$O/bosconian.js" || return 1
    echo "Web: $O (any static web server, e.g. GitHub Pages; the page asks for the disk image once)"
    if [ -n "$DIM_SRC" ]; then
        local dir="bosconian_x68k_web_$D"
        rm -rf "$dir"; mkdir -p "$dir/data" && cp -f "$O/index.html" "$O/bosconian.js" "$O/bosconian.wasm" "$O/favicon.ico" "$O/favicon-32.png" "$O/apple-touch-icon.png" "$O/logo.png" "$dir/" && cp -f "$DIM_SRC" "$dir/data/" && echo "staged $dir"
    fi
}

# ---------------------------------------------------------------------------------------------------------------- main
case "$WHAT" in
    sdl|psp|web|all) ;;
    clean) make clean; make -f Makefile.psp clean; rm -rf bosconian_x68k_win_* bosconian_x68k_psp_* bosconian_x68k_psplink_* bosconian_x68k_web_* bosconian_web build; exit 0 ;;
    *) echo "usage: bash build.sh [all|sdl|psp|web|clean]"; exit 1 ;;
esac
if [ "$WHAT" = sdl ] || [ "$WHAT" = all ]; then
    if make -j"$J"; then stage win bosconian.exe SDL2.dll; else rc=1; fi
fi
if [ "$WHAT" = psp ] || [ "$WHAT" = all ]; then
    if make -f Makefile.psp -j"$J"; then
        stage psp EBOOT.PBP || rc=1
        stage psplink bosconian.prx bosconian_prx.elf || rc=1
        [ -f "bosconian_x68k_psplink_$D/bosconian_prx.elf" ] && mv "bosconian_x68k_psplink_$D/bosconian_prx.elf" "bosconian_x68k_psplink_$D/bosconian.elf"
    else rc=1; fi
fi
if [ "$WHAT" = web ] || [ "$WHAT" = all ]; then
    build_web || rc=1
fi
exit $rc
