#!/usr/bin/env bash
# bash tools/psplink.sh [--build-only | --no-build]
# --no-build: skip the build and run the newest bosconian_x68k_psplink_* folder already staged.
# Runs `build.sh all`, then pushes bosconian_x68k_psplink_YYYYMMDD to PSPLINK over USB:
#   - WSL2: attaches the PSP (054c:01c9) through usbipd-win (helper: tools/psplink/attach-psp-wsl.ps1, one UAC prompt the first time)
#   - USB node access is checked; usbhostfs_pc runs without sudo if the node is accessible, else with sudo
#     (one-time alternative: tools/psplink/install-udev-rule.sh)
#   - the folder is exported as host0:/ (cwd of the game, so data/Bosconian.dim, hiscore.dat and perf.log live there), the PRX is started,
#     and an interactive pspsh stays open (type `reset` to restart PSPLINK, Ctrl-D or Ctrl-C to quit and stop usbhostfs_pc)
# Overrides: PSPDEV=/path  PSPLINK_PORT=10000  USBHOSTFS_SUDO=auto|0|1
set -euo pipefail
TOOLS="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
ROOT="$(cd -- "$TOOLS/.." && pwd -P)"
SCRIPT_DIR="$TOOLS/psplink"                 # used by wsl-usb.sh to find attach-psp-wsl.ps1
PORT="${PSPLINK_PORT:-10000}"
say()  { printf '\033[1;34m[psplink]\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[warn]\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[error]\033[0m %s\n' "$*" >&2; exit 1; }
# shellcheck source=tools/psplink/wsl-usb.sh
source "$SCRIPT_DIR/wsl-usb.sh"
[[ "$PORT" =~ ^[0-9]{1,5}$ ]] || die "Invalid PSPLINK_PORT: $PORT"

if [[ -z "${PSPDEV:-}" ]]; then
  for c in "${HOME:-}/pspdev" "/usr/local/pspdev" "/opt/pspdev"; do [[ -x "$c/bin/psp-gcc" ]] && { PSPDEV="$c"; break; }; done
fi
if [[ -z "${PSPDEV:-}" ]]; then t="$(command -v psp-gcc || true)"; [[ -n "$t" ]] && PSPDEV="$(cd -- "$(dirname -- "$t")/.." && pwd -P)"; fi
[[ -n "${PSPDEV:-}" && -d "$PSPDEV" ]] || die "PSPDEV not found (set PSPDEV or install under ~/pspdev, /usr/local/pspdev, /opt/pspdev)."
export PSPDEV PATH="$PSPDEV/bin:$PATH"

if [[ "${1:-}" == "--no-build" ]]; then
  OUT=""; for d in "$ROOT"/bosconian_x68k_psplink_*; do [[ -d "$d" ]] && OUT="$d"; done    # date-named: the last one is the newest
  [[ -n "$OUT" ]] || die "nothing staged yet: run once without --no-build"
else
  say "build all"
  D="$(date +%Y%m%d)"; OUT="$ROOT/bosconian_x68k_psplink_$D"
  if ! bash "$ROOT/build.sh" all; then warn "build.sh reported a failed target"; fi     # the Windows build may fail on a plain Linux box; the PSP outputs are what matters here
fi
[[ -s "$OUT/bosconian.prx" ]] || die "PSPLINK build is missing: $OUT/bosconian.prx"
[[ -s "$OUT/data/Bosconian.dim" ]] || die "disk image missing in $OUT/data"
[[ "${1:-}" == "--build-only" ]] && { say "staged $OUT"; exit 0; }

USBHOSTFS="$(command -v usbhostfs_pc || true)"; PSPSH="$(command -v pspsh || true)"
[[ -n "$USBHOSTFS" ]] || die "usbhostfs_pc not found in $PSPDEV/bin."
[[ -n "$PSPSH" ]] || die "pspsh not found in $PSPDEV/bin."
command -v timeout >/dev/null || die "timeout not found."

# USB: on WSL2 attach through usbipd (finds the busid itself), then require the device in Linux
if is_wsl; then ensure_wsl_psp_attached; fi

psp_usb_device_node() {
  local sysfs="/sys/bus/usb/devices" root="/dev/bus/usb" dev v p b n node
  [[ -d "$sysfs" ]] || return 1
  for dev in "$sysfs"/*; do
    [[ -r "$dev/idVendor" && -r "$dev/idProduct" ]] || continue
    v="$(tr 'A-Z' 'a-z' < "$dev/idVendor" | tr -d '[:space:]')"; p="$(tr 'A-Z' 'a-z' < "$dev/idProduct" | tr -d '[:space:]')"
    [[ "$v:$p" == "054c:01c9" ]] || continue
    b="$(cat "$dev/busnum" 2>/dev/null || true)"; n="$(cat "$dev/devnum" 2>/dev/null || true)"
    [[ "$b" =~ ^[0-9]+$ && "$n" =~ ^[0-9]+$ ]] || continue
    node="$(printf '%s/%03d/%03d' "$root" "$((10#$b))" "$((10#$n))")"
    [[ -e "$node" ]] && { printf '%s\n' "$node"; return 0; }
  done
  return 1
}
NODE="$(psp_usb_device_node || true)"
[[ -n "$NODE" ]] || die "PSP USB interface 054c:01c9 not visible. Start PSPLINK on the PSP, connect the cable (WSL: check 'usbipd list')."

SUDO=()
if [[ "${EUID:-$(id -u)}" -ne 0 ]]; then
  case "${USBHOSTFS_SUDO:-auto}" in
    auto) if [[ -r "$NODE" && -w "$NODE" ]]; then say "$NODE accessible, no sudo"; else say "$NODE not accessible, using sudo"; command -v sudo >/dev/null || die "sudo missing; run tools/psplink/install-udev-rule.sh as root"; sudo -v; SUDO=(sudo); fi ;;
    1|yes|true) command -v sudo >/dev/null || die "sudo missing"; sudo -v; SUDO=(sudo) ;;
    0|no|false) ;;
    *) die "USBHOSTFS_SUDO must be auto, 0 or 1" ;;
  esac
fi

LOG="$OUT/usbhostfs.log"
say "usbhostfs_pc on port $PORT, host0:/ = $OUT"
( cd "$OUT" && exec "${SUDO[@]}" "$USBHOSTFS" -v -b "$PORT" ) >"$LOG" 2>&1 &
HPID=$!
cleanup() { kill "$HPID" 2>/dev/null || true; wait "$HPID" 2>/dev/null || true; }
trap cleanup EXIT INT TERM

say "waiting for PSPLINK"
ok=0
for _ in $(seq 1 60); do
  kill -0 "$HPID" 2>/dev/null || { cat "$LOG" >&2; die "usbhostfs_pc exited early"; }
  if timeout 3 "$PSPSH" -p "$PORT" -e "modlist" >/dev/null 2>&1; then ok=1; break; fi
  sleep 1
done
[[ "$ok" == 1 ]] || { cat "$LOG" >&2; die "PSPLINK did not answer on port $PORT."; }

say "cd host0:/ ; ldstart host0:/bosconian.prx"
"$PSPSH" -p "$PORT" -e "cd host0:/" || true
OUTTXT="$("$PSPSH" -p "$PORT" -e "ldstart host0:/bosconian.prx" 2>&1 || true)"
printf '%s\n' "$OUTTXT"
if grep -qiE '(^|[^[:alpha:]])(error|fail(ed|ure)?)([^[:alpha:]]|$)' <<<"$OUTTXT"; then die "PSPLINK reported a load failure (see above)."; fi
say "running. pspsh open (Ctrl-D quits and stops usbhostfs_pc); unstripped ELF: $OUT/bosconian.elf"
"$PSPSH" -p "$PORT" || true
