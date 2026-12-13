#!/usr/bin/env python3
"""Port coverage report: how much of the original X68000 program the engine in src/ already covers.

    python3 tools/port_coverage.py               (run from the project root; needs capstone)

Writes docs/PORT_COVERAGE.md. That file is generated - never edit it by hand, rerun this script.

How it works
  1. Static inventory of the originals (data/orig_x68k/BOSC.X and orig/BOSMUS.R): routines found by recursive
     descent (entry point, JSR/BSR targets, relocated code pointers, known jump tables), IOCS calls (TRAP #15,
     number taken from the preceding MOVEQ/MOVE to D0), DOS calls (line-F $FFxx), hardware devices touched
     (absolute addresses in $C00000-$EFFFFF), computed jumps, and the data files the game loads.
  2. The engine sources under src/ declare what they cover with @port tags in comments:
         @port BOSC.X:6DEA full            routine at text offset 0x6DEA (or any address inside one)
         @port BOSC.X:04F2 partial         partially covered
         @port BOSC.X:iocs:C8              IOCS call 0xC8 is provided by the engine
         @port BOSC.X:dos:3D               DOS call 0x3D (file open) is provided
         @port BOSC.X:hw:CRTC              hardware device is emulated at the level the game needs
         @port asset:PCGDATA.DAT           data file is decoded by the engine
         @port BOSMUS.R:0082 full          music driver routine
     Status is "full" (default) or "partial" (counts as half). Text after the status is a free note.
     Two more statuses take an address out of the routine count and list it under "Excluded":
         @port BOSC.X:7C4A data           the analysis took data (a variable/table reached by a relocated pointer) for a routine
         @port BOSC.X:C8F4 na             real code that only makes sense on the X68000 (ROM patching, etc.): not applicable
  3. The tags are matched against the inventory and the report is written.
Routine boundaries are heuristic (no symbols in the original); the report says how much of the code area the
descent reached and lists the unclassified gaps so they can be looked at by hand.
"""
import os, re, struct, sys, datetime, collections

try:
    import capstone
except ImportError:
    sys.exit("needs capstone:  pip install capstone")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D = os.path.join(ROOT, "data", "orig_x68k")
OUT = os.path.join(ROOT, "docs", "PORT_COVERAGE.md")

# ---- X68000 knowledge (names are for readability only; unknown numbers are shown as hex) ----------------------
HW = [  # (start, end, name)
    (0xC00000, 0xE00000, "GVRAM"), (0xE00000, 0xE80000, "TVRAM"), (0xE80000, 0xE82000, "CRTC"),
    (0xE82000, 0xE84000, "PALETTE"), (0xE84000, 0xE86000, "DMAC"), (0xE86000, 0xE88000, "AREASET"),
    (0xE88000, 0xE8A000, "MFP"), (0xE8A000, 0xE8C000, "RTC"), (0xE8E000, 0xE90000, "SYSPORT"),
    (0xE90000, 0xE92000, "OPM"), (0xE92000, 0xE94000, "ADPCM"), (0xE94000, 0xE96000, "FDC"),
    (0xE96000, 0xE98000, "SASI"), (0xE98000, 0xE9A000, "SCC"), (0xE9A000, 0xE9C000, "PPI"),
    (0xE9C000, 0xE9E000, "IOC"), (0xEB0000, 0xEB8000, "SPRITE_REGS"), (0xEB8000, 0xEC0000, "PCG_BG"),
]
IOCS = {0x00: "B_KEYINP", 0x01: "B_KEYSNS", 0x02: "B_SFTSNS", 0x04: "BITSNS", 0x0E: "TGUSEMD(?)", 0x10: "CRTMOD",
        0x68: "OPMSET", 0x69: "OPMSNS", 0x6A: "OPMINTST", 0x6B: "TIMERDST", 0x6C: "VDISPST", 0x6D: "CRTCRAS",
        0x6E: "HSYNCST", 0x6F: "PRNINTST", 0xC0: "SP_INIT", 0xC1: "SP_ON", 0xC2: "SP_OFF", 0xC3: "SP_CGCLR",
        0xC4: "SP_DEFCG", 0xC5: "SP_GTPCG", 0xC6: "SP_REGST", 0xC7: "SP_REGGT", 0xC8: "BGSCRLST", 0xC9: "BGSCRLGT",
        0xCA: "BGCTRLST", 0xCB: "BGCTRLGT", 0xCC: "BGTEXTCL", 0xCD: "BGTEXTST", 0xCE: "BGTEXTGT", 0xCF: "SPALET"}
DOS = {0x00: "EXIT", 0x09: "PRINT", 0x20: "SUPER", 0x25: "INTVCS", 0x35: "INTVCG", 0x3C: "CREATE", 0x3D: "OPEN",
       0x3E: "CLOSE", 0x3F: "READ", 0x40: "WRITE", 0x42: "SEEK", 0x48: "MALLOC", 0x49: "MFREE", 0x4A: "SETBLOCK",
       0x4B: "EXEC", 0x4C: "EXIT2", 0x4E: "FILES", 0x4F: "NFILES", 0x07: "INKEY", 0x08: "GETC", 0x0B: "KEYSNS",
       0x0C: "KFLUSH", 0x1F: "ALLCLOSE", 0x23: "CONCTRL", 0x24: "KEYCTRL", 0x30: "VERNUM", 0x31: "KEEPPR"}

# ---- what to analyse -------------------------------------------------------------------------------------------
# file, display name, container, extra seeds (known jump tables), data files the game loads (from the loader)
TARGETS = [
    dict(name="BOSC.X", path=os.path.join(D, "BOSC.X"), kind="hu",
         desc="game executable (Human68k HU, relocatable)",
         seeds=[0xCF58]),            # file loader (docs/original-formats.md load map); nothing in the code calls it directly
    dict(name="BOSMUS.R", path=os.path.join(D, "orig", "BOSMUS.R"), kind="raw",
         desc="resident music/sound driver (TRAP #0 API, YM2151 + MSM6258)",
         word_tables=[(0x1E, 4),      # jsr $1e(pc,d0.w): command table of 4 word offsets relative to 0x1E
                     (0x610, 32)],   # jsr $610(pc,d0.w): track commands FF..E0
        seeds=[0x3B0, 0xBCC,         # interrupt vectors (YM2151 timer, DMA end), installed with lea
               0x536, 0x54C, 0x562]),  # modulator waveforms, called through a pointer
]
ASSETS = [  # (file, what it is) - from the loader at BOSC.X 0xCF4A and docs/original-formats.md asset table
    ("BOSCOLG.DAT", "graphic palette"), ("BOSCOLS.DAT", "sprite/BG palette"), ("PALETST.DAT", "palette animation"),
    ("RDATA.DAT", "path table (x,y pairs)"), ("LOGO.GRD", "title logo"), ("XLOGO.GRD", "title logo, dark variant"),
    ("DRIVE.GRD", "intro battleship (4bpp)"), ("PLANET.GRD", "planet 48x48"), ("CHRGRP.DAT", "8bpp tiles: stations, asteroids"),
    ("PCGDATA.DAT", "BG tiles + ASCII font"), ("CHRSPR.DAT", "16x16 sprites"), ("CHRSUB.DAT", "player ship/beam patterns"),
    ("music.DAT", "26 songs (bytecode + FM voices)"), ("efect.DAT", "15 sound effects (bytecode)"),
    ("ADPCM.DAT", "ADPCM sample bank"), ("pcmef.dat", "ADPCM sound-effect bank"),
]

# routine names known from the analysis notes in docs/ (everything else is shown by address only)
NAMES = {"BOSC.X": {0x04BE: "vblank interrupt handler", 0x6DEA: "text record writer (BG page 1)", 0xA0A0: "attract / title state machine",
                    0xA298: "start screen painter", 0xC708: "wait for vblank", 0xCF58: "asset file loader"}}

# ---- binary loading --------------------------------------------------------------------------------------------
class Binary:
    def __init__(self, t):
        self.name, self.desc = t["name"], t["desc"]
        raw = open(t["path"], "rb").read()
        self.reloc_targets = set()
        if t["kind"] == "hu":
            assert raw[:2] == b"HU", "not an HU executable"
            tsize, rsize = struct.unpack(">I", raw[0x0C:0x10])[0], struct.unpack(">I", raw[0x18:0x1C])[0]
            self.text = raw[64:64 + tsize]
            rel, i, pos = raw[64 + tsize:64 + tsize + rsize], 0, 0
            while i + 2 <= len(rel):                     # u16 deltas, 1 = a u32 delta follows, 0 = end
                v = struct.unpack(">H", rel[i:i + 2])[0]; i += 2
                if v == 1:
                    v = struct.unpack(">I", rel[i:i + 4])[0]; i += 4
                if v == 0: break
                pos += v
                if pos + 4 <= len(self.text):
                    self.reloc_targets.add(struct.unpack(">I", self.text[pos:pos + 4])[0])
            self.entry = 0
        else:
            self.text, self.entry = raw, 0
        self.word_seeds = list(t.get("seeds", []))
        for base, n in t.get("word_tables", []):
            for k in range(n):
                self.word_seeds.append((base + struct.unpack(">H", self.text[base + 2 * k:base + 2 * k + 2])[0]) & 0xFFFF)
        self.md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_M68K_000)
        self.md.detail = False
        self.insn_cache = {}

    def decode(self, a):
        """-> (size, mnemonic, op_str) | ('F', word) for line-F | None if undecodable. Cached."""
        if a in self.insn_cache: return self.insn_cache[a]
        r = None
        if 0 <= a and a + 2 <= len(self.text) and a % 2 == 0:
            w = (self.text[a] << 8) | self.text[a + 1]
            if (w & 0xF000) == 0xF000:
                r = (2, "dos", "$%04x" % w)
            else:
                for i in self.md.disasm(self.text[a:a + 10], a, 1):
                    r = (i.size, i.mnemonic, i.op_str)
        self.insn_cache[a] = r
        return r

TERM = re.compile(r"^(rts|rte|rtr|rtd|bra(\.[bws])?|jmp)$")
CALL = re.compile(r"^(bsr(\.[bws])?|jsr)$")
COND = re.compile(r"^(b(hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le|hs|lo)|db(t|f|ra|hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le))(\.[bws])?$")
HEXV = re.compile(r"\$([0-9a-fA-F]+)")

def target_of(op):
    m = HEXV.match(op.strip().split(",")[-1].strip()) if op else None
    if op and not m:
        m = re.match(r"^\$([0-9a-fA-F]+)(\.[lw])?$", op.strip())
    return int(m.group(1), 16) if m else None

def branch_target(mn, op):
    ops = [x.strip() for x in op.split(",")]
    t = ops[-1]
    m = re.match(r"^\$([0-9a-fA-F]+)(\.[lw])?$", t)
    return int(m.group(1), 16) if m else None

def run_region(b, start, entries, follow_calls):
    """Descend from start. Returns (visited {addr: size}, calls set, bad flag). Branches followed, calls optionally."""
    seen, work, calls, bad = {}, [start], set(), False
    while work:
        a = work.pop()
        while True:
            if a in seen: break
            ins = b.decode(a)
            if ins is None: bad = True; break
            size, mn, op = ins
            if b.text[a:a + 2] == b"\x00\x00":
                bad = True; break                          # zero word (ori.b #0,d0) = data/padding, not code
            seen[a] = size
            if CALL.match(mn):
                t = branch_target(mn, op)
                if t is not None:
                    calls.add(t)
                    if follow_calls: work.append(t)
            elif TERM.match(mn):
                t = branch_target(mn, op) if mn.startswith("bra") else None
                if t is not None:
                    if t in entries and t != start: calls.add(("tail", t))
                    else: work.append(t)
                break
            elif COND.match(mn):
                t = branch_target(mn, op)
                if t is not None: work.append(t)
            a += size
    return seen, calls, bad

def sweep_call_targets(b):
    """Call targets seen by a linear sweep of the whole segment (finds callers in code the descent never reached)."""
    md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_M68K_000)
    md.skipdata = True
    out = set()
    for i in md.disasm(b.text, 0):
        if CALL.match(i.mnemonic):
            t = branch_target(i.mnemonic, i.op_str)
            if t is not None and 0 < t < len(b.text) and t % 2 == 0: out.add(t)
    return out

def analyze(b):
    L = len(b.text)
    entries = {b.entry} | set(b.word_seeds)
    # pass 1: discover entries (jsr/bsr targets, validated relocated code pointers)
    cand = {t for t in b.reloc_targets if 0 < t < L and t % 2 == 0} | sweep_call_targets(b)
    changed, valid_cand = True, set()
    while changed:
        changed = False
        for s in sorted(entries | valid_cand):
            _, calls, _ = run_region(b, s, entries, False)
            for c in calls:
                if isinstance(c, int) and 0 <= c < L and c not in entries:
                    entries.add(c); changed = True
        for t in sorted(cand - entries - valid_cand):
            seen, calls, bad = run_region(b, t, entries, False)
            first = b.decode(t)
            if not bad and len(seen) >= 3 and first:
                valid_cand.add(t); changed = True        # relocated pointer that decodes as clean code to a terminator
    entries |= valid_cand
    # pass 2: per-routine extent, features
    funcs, covered = {}, {}
    for e in sorted(entries):
        seen, calls, bad = run_region(b, e, entries, False)
        if not seen: continue
        f = dict(addr=e, insns=len(seen), calls=set(), tails=set(), iocs=collections.Counter(), dos=collections.Counter(),
                 hw=collections.Counter(), computed=0, bad=bad)
        for c in calls:
            (f["tails"] if isinstance(c, tuple) else f["calls"]).add(c[1] if isinstance(c, tuple) else c)
        addrs = sorted(seen)
        f["lo"], f["hi"] = addrs[0], addrs[-1] + seen[addrs[-1]]
        f["bytes"] = sum(seen.values())
        f["span"] = seen
        targets = set()
        for a in addrs:                                   # branch targets reset the D0 tracker
            _, mn, op = b.decode(a)
            if COND.match(mn) or mn.startswith("bra"):
                t = branch_target(mn, op)
                if t is not None: targets.add(t)
        d0 = None
        for a in addrs:
            size, mn, op = b.decode(a)
            if a in targets: d0 = None
            if mn == "dos":
                f["dos"][int(op[1:], 16) & 0xFF] += 1
            ops = [x.strip() for x in re.split(r",(?![^()]*\))", op)] if op else []
            if re.match(r"^move(q|\.[bwl])?$", mn) and len(ops) == 2 and ops[1] == "d0":
                m = re.match(r"^#\$([0-9a-fA-F]+)$", ops[0])
                d0 = (int(m.group(1), 16) & 0xFF if mn == "moveq" else int(m.group(1), 16)) if m else None
            elif len(ops) == 2 and ops[1] == "d0" and mn not in ("cmp", "cmp.b", "cmp.w", "cmp.l", "tst"):
                d0 = None
            if mn.startswith("trap") and ops == ["#$f"]:
                f["iocs"][d0 if d0 is not None else -1] += 1
                d0 = None
            if CALL.match(mn): d0 = None
            if mn in ("jmp", "jsr") and ops and (ops[0].startswith("(") or "(pc" in ops[0] or re.match(r"^\$?-?[0-9a-f]*\((a\d|pc)", ops[0])):
                f["computed"] += 1
            for v in HEXV.findall(op or ""):
                v = int(v, 16)
                if v >= 0xC00000:
                    for lo, hi, n in HW:
                        if lo <= v < hi: f["hw"][n] += 1; break
        funcs[e] = f
        for a, s in seen.items(): covered[a] = s
    return funcs, covered

# ---- source tags -----------------------------------------------------------------------------------------------
TAG = re.compile(r"@port\s+(\S+:\S+)(?:\s+(full|partial|data|na))?([^\n*@]*)", re.I)

def scan_tags():
    tags = []
    for dp, _, fs in os.walk(os.path.join(ROOT, "src")):
        for fn in sorted(fs):
            if not fn.endswith((".c", ".h", ".cpp", ".S", ".s")): continue
            p = os.path.join(dp, fn)
            for ln, line in enumerate(open(p, errors="replace"), 1):
                for m in TAG.finditer(line):
                    ref = m.group(1)
                    note = m.group(3).strip().rstrip("*/ ").strip()
                    tags.append(dict(ref=ref, status=(m.group(2) or "full").lower(), note=note,
                                     where="%s:%d" % (os.path.relpath(p, ROOT).replace(os.sep, "/"), ln)))
    return tags

def weight(s): return 1.0 if s == "full" else 0.5

def pct(a, b): return "%.1f%%" % (100.0 * a / b) if b else "n/a"

def bar(a, b, w=20):
    n = int(round(w * a / b)) if b else 0
    return "`" + "#" * n + "." * (w - n) + "`"

# ---- report ----------------------------------------------------------------------------------------------------
def input_wiring():
    """Every input bit declared in src/title.h must be produced by every port's main.c (the @port tags cannot see this)."""
    src = os.path.join(ROOT, "src")
    bits = re.findall(r"^#define\s+(TI_\w+)", open(os.path.join(src, "title.h"), encoding="utf-8").read(), re.M)
    gaps = []
    for port in ("sdl", "psp"):
        code = open(os.path.join(src, port, "main.c"), encoding="utf-8").read()
        code = re.sub(r"/\*.*?\*/", "", code, flags=re.S)
        gaps += ["src/%s/main.c never sends %s" % (port, b) for b in bits if not re.search(r"\b%s\b" % b, code)]
    return gaps


def main():
    tags = scan_tags()
    res = {}
    for t in TARGETS:
        b = Binary(t)
        funcs, covered = analyze(b)
        res[t["name"]] = (b, funcs, covered)

    status = {}                      # key -> (status, where, note)
    def mark(key, st, where, note):
        old = status.get(key)
        if old is None or weight(st) > weight(old[0]): status[key] = (st, where, note)
        elif old is not None and weight(st) == weight(old[0]): status[key] = (old[0], old[1] + ", " + where, old[2] or note)

    unmatched = []
    excluded = {}                    # bn -> {addr: (status, where, note, bytes)}
    for tg in sorted(tags, key=lambda t: t["status"] not in ("data", "na")):
        ref, parts = tg["ref"], tg["ref"].split(":")
        if ref.lower().startswith("asset:"):
            mark(("asset", parts[1].lower()), tg["status"], tg["where"], tg["note"]); continue
        if len(parts) < 2 or parts[0] not in res:
            unmatched.append((tg, "unknown binary or malformed reference")); continue
        bn = parts[0]; b, funcs, _ = res[bn]
        kind = parts[1].lower()
        if kind == "iocs" and len(parts) == 3: mark((bn, "iocs", int(parts[2], 16)), tg["status"], tg["where"], tg["note"])
        elif kind == "dos" and len(parts) == 3: mark((bn, "dos", int(parts[2], 16)), tg["status"], tg["where"], tg["note"])
        elif kind == "hw" and len(parts) == 3: mark((bn, "hw", parts[2].upper()), tg["status"], tg["where"], tg["note"])
        else:
            try: a = int(parts[1], 16)
            except ValueError: unmatched.append((tg, "cannot parse address")); continue
            hit = funcs.get(a)
            if tg["status"] in ("data", "na"):
                if hit is None: unmatched.append((tg, "0x%X is not the start of a routine found by the analysis" % a)); continue
                excluded.setdefault(bn, {})[a] = (tg["status"], tg["where"], tg["note"], hit["bytes"]); continue
            if hit is None:
                hit = next((f for f in funcs.values() if a in f["span"] or f["lo"] <= a < f["hi"]), None)
            if hit is None: unmatched.append((tg, "address 0x%X is not inside any routine found by the analysis" % a)); continue
            mark((bn, "fn", hit["addr"]), tg["status"], tg["where"] + (" (via 0x%X)" % a if hit["addr"] != a else ""), tg["note"])

    for bn, ex in excluded.items():
        b, funcs, covered = res[bn]
        for a in ex:
            f = funcs.pop(a, None)
            if f:
                for k in f["span"]: covered.pop(k, None)
        for k in [k for k in status if k[0] == bn and k[1] == "fn" and k[2] not in funcs]: status.pop(k)
    L = []
    w = L.append
    now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    w("# Port coverage\n")
    w("_Generated by `tools/port_coverage.py` on %s. Do not edit by hand: rerun the script._\n" % now)
    w("What the engine in `src/` covers of the original X68000 program. Covered items are the ones declared with `@port` tags in the "
      "sources (syntax in the script header). `partial` counts as half.\n")

    # --- summary
    rows = []
    for bn, (b, funcs, covered) in res.items():
        full = sum(1 for a in funcs if status.get((bn, "fn", a), ("",))[0] == "full")
        part = sum(1 for a in funcs if status.get((bn, "fn", a), ("",))[0] == "partial")
        fb = sum(f["bytes"] for f in funcs.values())
        sc = sum(f["bytes"] * weight(status[(bn, "fn", a)][0]) for a, f in funcs.items() if (bn, "fn", a) in status)
        rows.append((bn, len(funcs), full, part, fb, sc))
    w("**These figures count `@port` tags written by whoever ported the code. Nothing here compiles, runs or compares "
      "behaviour, so 100% would not mean the game works.**\n")
    gaps = input_wiring()
    w("## Input wiring\n")
    w("\n".join("- MISSING: " + g for g in gaps) if gaps else "Every input bit is sent by both ports (presence in the source only).")
    w("")
    for g in gaps:
        print("INPUT GAP: " + g)
    w("## Summary\n")
    w("| Area | Done | Partial | Total | Weighted coverage | |\n|---|---|---|---|---|---|")
    tot_n = tot_s = 0
    for bn, n, full, part, fb, sc in rows:
        w("| %s routines | %d | %d | %d | %s (by code bytes: %s) | %s |" % (bn, full, part, n, pct(full + .5 * part, n), pct(sc, fb), bar(full + .5 * part, n)))
    iocs_all = collections.Counter(); dos_all = collections.Counter(); hw_all = collections.Counter()
    for bn, (b, funcs, _) in res.items():
        for f in funcs.values():
            for k, v in f["iocs"].items(): iocs_all[(bn, k)] += v
            for k, v in f["dos"].items(): dos_all[(bn, k)] += v
            for k, v in f["hw"].items(): hw_all[(bn, k)] += v
    def cat(label, items, kind):
        d = sum(1 for k in items if status.get((k[0], kind, k[1]), ("",))[0] == "full")
        p = sum(1 for k in items if status.get((k[0], kind, k[1]), ("",))[0] == "partial")
        w("| %s | %d | %d | %d | %s | %s |" % (label, d, p, len(items), pct(d + .5 * p, len(items)), bar(d + .5 * p, len(items))))
    cat("IOCS calls (distinct)", [k for k in iocs_all if k[1] >= 0], "iocs")
    cat("DOS calls (distinct)", list(dos_all), "dos")
    cat("Hardware devices touched", list(hw_all), "hw")
    ad = sum(1 for f, _ in ASSETS if status.get(("asset", f.lower()), ("",))[0] == "full")
    ap = sum(1 for f, _ in ASSETS if status.get(("asset", f.lower()), ("",))[0] == "partial")
    w("| Data files decoded | %d | %d | %d | %s | %s |" % (ad, ap, len(ASSETS), pct(ad + .5 * ap, len(ASSETS)), bar(ad + .5 * ap, len(ASSETS))))
    w("")

    # --- tag problems
    if unmatched:
        w("## Tags that match nothing\n")
        w("Fix the tag or the analysis; these are not counted.\n")
        for tg, why in unmatched: w("- `%s` at %s - %s" % (tg["ref"], tg["where"], why))
        w("")

    def fn_section(bn):
        b, funcs, covered = res[bn]
        w("## %s - %s\n" % (bn, b.desc))
        code_bytes = sum(covered.values())
        w("Text segment %d bytes; %d routines found, reaching %d bytes of instructions (%s of the segment). The rest is data "
          "(tables, strings, buffers) or code the descent could not reach (computed jumps).\n" % (len(b.text), len(funcs), code_bytes, pct(code_bytes, len(b.text))))
        callers = collections.defaultdict(set)
        for a, f in funcs.items():
            for c in f["calls"] | f["tails"]: callers[c].add(a)
        done = [(a, f) for a, f in sorted(funcs.items()) if (bn, "fn", a) in status]
        miss = [(a, f) for a, f in sorted(funcs.items()) if (bn, "fn", a) not in status]
        if done:
            w("### Covered\n")
            w("| Routine | Name | Bytes | Status | Engine code | Note |\n|---|---|---|---|---|---|")
            for a, f in done:
                st, wh, nt = status[(bn, "fn", a)]
                w("| 0x%04X | %s | %d | %s | %s | %s |" % (a, NAMES.get(bn, {}).get(a, ""), f["bytes"], st, wh, nt))
            w("")
        def feat(f):
            x = []
            if f["iocs"]: x.append("IOCS " + ",".join(("%02X" % k if k >= 0 else "?") + (IOCS.get(k) and "(" + IOCS[k] + ")" or "") for k in sorted(f["iocs"])))
            if f["dos"]: x.append("DOS " + ",".join("%02X%s" % (k, DOS.get(k) and "(" + DOS[k] + ")" or "") for k in sorted(f["dos"])))
            if f["hw"]: x.append("hw " + ",".join(sorted(f["hw"])))
            if f["computed"]: x.append("%d computed jump" % f["computed"])
            return "; ".join(x)
        def need(a):                     # missing routines called by already-covered routines come first
            return (-sum(1 for c in callers[a] if (bn, "fn", c) in status), -len(callers[a]), a)
        w("### Still missing (%d routines, %d bytes)\n" % (len(miss), sum(f["bytes"] for _, f in miss)))
        w("Ordered by how many already-covered routines call them, then by total callers. `callers` = routines that call or "
          "tail-jump to it, `calls` = routines it calls.\n")
        w("<details><summary>show all %d</summary>\n" % len(miss))
        w("| Routine | Name | Bytes | Callers | Calls | Touches |\n|---|---|---|---|---|---|")
        for a, f in sorted(miss, key=lambda x: need(x[0])):
            w("| 0x%04X | %s | %d | %d | %d | %s |" % (a, NAMES.get(bn, {}).get(a, ""), f["bytes"], len(callers[a]), len(f["calls"] | f["tails"]), feat(f)))
        w("\n</details>\n")
        # gaps
        spans = sorted(covered.items())
        gaps, pos = [], 0
        for a, s in spans:
            if a > pos: gaps.append((pos, a))
            pos = max(pos, a + s)
        if pos < len(b.text): gaps.append((pos, len(b.text)))
        nz = lambda g: sum(1 for x in b.text[g[0]:g[1]] if x)
        gaps = [g for g in gaps if nz(g) >= 16]
        big = sorted(gaps, key=lambda g: -nz(g))[:15]
        ex = excluded.get(bn, {})
        if ex:
            w("### Excluded from the count (%d)\n" % len(ex))
            w("`data` = the analysis took a variable or table for a routine; `na` = code with no use outside the X68000.\n")
            w("| Address | Bytes | Status | Tagged in | Note |\n|---|---|---|---|---|")
            for a in sorted(ex):
                st, wh, nt, by = ex[a]
                w("| 0x%04X | %d | %s | %s | %s |" % (a, by, st, wh, nt))
            w("")
        w("### Largest unclassified regions with content (data, or code the analysis did not reach)\n")
        w("| From | To | Bytes | Non-zero bytes |\n|---|---|---|---|")
        for lo, hi in big: w("| 0x%04X | 0x%04X | %d | %d |" % (lo, hi, hi - lo, sum(1 for x in b.text[lo:hi] if x)))
        w("")

    for bn in res: fn_section(bn)

    # --- IOCS / DOS / hardware
    w("## IOCS calls used by BOSC.X and BOSMUS.R\n")
    w("Number comes from the last write to D0 before `TRAP #15`; `?` = could not be resolved statically. Names are from memory of "
      "the X68000 manuals and only filled in where the author is sure.\n")
    w("| Call | Name | Sites | Status | Engine code |\n|---|---|---|---|---|")
    for (bn, k), n in sorted(iocs_all.items(), key=lambda x: (x[0][0], x[0][1])):
        st = status.get((bn, "iocs", k))
        w("| %s 0x%s | %s | %d | %s | %s |" % (bn, "%02X" % k if k >= 0 else "??", IOCS.get(k, ""), n, st[0] if st else "missing", st[1] if st else ""))
    w("\n## DOS calls (line-F `$FFxx`)\n")
    w("| Call | Name | Sites | Status | Engine code |\n|---|---|---|---|---|")
    for (bn, k), n in sorted(dos_all.items()):
        st = status.get((bn, "dos", k))
        w("| %s 0x%02X | %s | %d | %s | %s |" % (bn, k, DOS.get(k, ""), n, st[0] if st else "missing", st[1] if st else ""))
    w("\n## Hardware devices touched\n")
    w("Counted from absolute addresses in $C00000-$EFFFFF that appear in instructions. Register access through address registers "
      "(`lea $e80000,a0` is counted, `(a0)` offsets are not) is only seen at the load.\n")
    w("| Device | Sites | Status | Engine code |\n|---|---|---|---|")
    for (bn, k), n in sorted(hw_all.items()):
        st = status.get((bn, "hw", k))
        w("| %s %s | %d | %s | %s |" % (bn, k, n, st[0] if st else "missing", st[1] if st else ""))
    w("\n## Data files\n")
    w("| File | Contents | Status | Engine code |\n|---|---|---|---|")
    for f, what in ASSETS:
        st = status.get(("asset", f.lower()))
        w("| %s | %s | %s | %s |" % (f, what, st[0] if st else "missing", st[1] if st else ""))
    w("")
    w("## Not measurable yet\n")
    w("- Game logic reached only through computed jumps (`jmp d(pc,dN)` tables) is invisible to the descent; routines in the "
      "\"computed jump\" column of the missing list are where to look.\n"
      "- Game-state behaviour (what the original does per frame in each attract/play state) is only as complete as the routines above.")
    open(OUT, "w", encoding="utf-8").write("\n".join(L) + "\n")
    print("wrote", os.path.relpath(OUT, ROOT))
    for bn, n, full, part, fb, sc in rows:
        print("%s: %d routines, %d full, %d partial" % (bn, n, full, part))
    if unmatched: print("WARNING: %d unmatched @port tags" % len(unmatched))

if __name__ == "__main__":
    main()
