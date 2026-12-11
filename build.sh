#!/bin/bash
# bash build.sh [all|sdl|psp|clean]   (default: all)
# Builds, then stages the run-ready folders at the repo root (date = build day):
#   bosconian_x68k_win_YYYYMMDD      bosconian.exe, SDL2.dll, data/Bosconian.dim
#   bosconian_x68k_psp_YYYYMMDD      EBOOT.PBP, data/Bosconian.dim          (copy to ms0:/PSP/GAME/)
#   bosconian_x68k_psplink_YYYYMMDD  bosconian.prx, bosconian.elf (unstripped), data/Bosconian.dim   (host0:/ for tools/psplink.sh)
# The PSP objects are compiled once; EBOOT.PBP and the PRX are two links of the same objects.
cd "$(dirname "$0")" || exit 1
rc=0
J=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)
D=$(date +%Y%m%d)
stage() {   # stage <folder-suffix> <files...>
    local dir="bosconian_x68k_$1_$D"; shift
    rm -rf "$dir"; mkdir -p "$dir/data" || return 1
    cp -f "$@" "$dir/" && cp -f data/Bosconian.dim "$dir/data/" && echo "staged $dir"
}
case "${1:-all}" in
    sdl|psp|all) ;;
    clean) make clean; make -f Makefile.psp clean; rm -rf bosconian_x68k_win_* bosconian_x68k_psp_* bosconian_x68k_psplink_*; exit 0 ;;
    *) echo "usage: bash build.sh [all|sdl|psp|clean]"; exit 1 ;;
esac
if [ "${1:-all}" != psp ]; then
    if make -j"$J"; then stage win bosconian.exe SDL2.dll; else rc=1; fi
fi
if [ "${1:-all}" != sdl ]; then
    if make -f Makefile.psp -j"$J"; then
        stage psp EBOOT.PBP || rc=1
        stage psplink bosconian.prx bosconian_prx.elf || rc=1
        [ -f "bosconian_x68k_psplink_$D/bosconian_prx.elf" ] && mv "bosconian_x68k_psplink_$D/bosconian_prx.elf" "bosconian_x68k_psplink_$D/bosconian.elf"
    else rc=1; fi
fi
exit $rc
