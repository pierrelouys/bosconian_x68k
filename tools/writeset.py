#!/usr/bin/env python3
"""Layer 1 of the port check (AGENTS.md section B/C): write-set diff of BOSC.X against the C port.

1. Recursive-descent disassembly from the entry point (no linear sweep, so data words never desync it).
   Seeds: entry, every branch/jsr/jmp target, plus code pointers found in relocated longs that sit in data.
2. Every memory write with an absolute address (direct, or through an An loaded by lea/movea abs in the same
   straight-line block) is collected: address, size, instruction, value (if immediate), routine.
3. The C sources (comments stripped) are scanned for address literals; an original write address with no C
   literal covering it is reported, ranked.
Usage: python3 tools/writeset.py [--bosc data/orig_x68k/BOSC.X] [--src src] [-o disasm/writeset_report.txt]"""
import sys, re, os, glob, argparse, collections
import capstone

ap = argparse.ArgumentParser()
ap.add_argument('--bosc', default='data/orig_x68k/BOSC.X')
ap.add_argument('--src', default='src')
ap.add_argument('-o', default='disasm/writeset_report.txt')
a = ap.parse_args()

raw = open(a.bosc, 'rb').read()
HDR = 0x40
u32 = lambda o: int.from_bytes(raw[o:o + 4], 'big')
entry, tsize, dsize, bss, rsize = u32(8), u32(12), u32(16), u32(20), u32(24)
img = raw[HDR:HDR + tsize + dsize]
# relocation table (Human68k): positions of absolute 32-bit pointers
rel, p, ptr = [], HDR + tsize + dsize, 0
end = p + rsize
while p < end:
    w = int.from_bytes(raw[p:p + 2], 'big'); p += 2
    if w == 1:
        d = u32(p); p += 4
    else:
        d = w
    if d & 1: d &= ~1; kind = 'w'
    else: kind = 'l'
    ptr += d; rel.append((ptr, kind))
rel_l = [x for x, k in rel if k == 'l']

md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_M68K_000)
md.detail = False
ins = {}                     # addr -> (size, mnem, ops, bytes)
def dec(ad):
    if ad in ins: return ins[ad]
    for it in md.disasm(img[ad:ad + 12], ad, 1):
        ins[ad] = (it.size, it.mnemonic, it.op_str, bytes(it.bytes)); return ins[ad]
    ins[ad] = None; return None

def split(ops):
    out, d, cur = [], 0, ''
    for ch in ops:
        if ch == '(': d += 1
        if ch == ')': d -= 1
        if ch == ',' and d == 0: out.append(cur.strip()); cur = ''
        else: cur += ch
    if cur.strip(): out.append(cur.strip())
    return out

ABS = re.compile(r'^\$([0-9a-f]+)(?:\.[wl])?$')
BR = re.compile(r'^(b(?!set|clr|chg|tst)[a-z]{1,2}|dbra|db[a-z]{1,2})(\.[sbwl])?$')
def target(ops):
    m = ABS.match(ops.split(',')[-1].strip())
    return int(m.group(1), 16) if m else None

routines, unresolved, junk = {}, [], []
work = [(entry, entry)]
seen_routine = {entry}
def add_routine(t, why):
    if 0 <= t < len(img) and t % 2 == 0 and t not in seen_routine:
        seen_routine.add(t); work.append((t, t))
visited = {}
def descend(start, rt):
    stack = [start]
    while stack:
        ad = stack.pop()
        while 0 <= ad < len(img) and ad % 2 == 0:
            if ad in visited: break
            if int.from_bytes(img[ad:ad + 2], 'big') in (0xFF00, 0xFF4C): break   # DOS _EXIT / _EXIT2 never return
            i = dec(ad)
            if not i: junk.append((ad, rt)); break
            visited[ad] = rt
            sz, mn, ops, _ = i
            base = mn.split('.')[0]
            if base in ('rts', 'rte', 'rtr'): break
            if base in ('jmp', 'jsr'):
                t = target(ops)
                if t is not None:
                    if base == 'jsr': add_routine(t, 'jsr')
                    else: stack.append(t)
                else: unresolved.append((ad, mn, ops, rt))
                if base == 'jmp': break
            elif BR.match(mn) and base not in ('bsr',) or base == 'bsr':
                t = target(ops)
                if t is not None:
                    if base == 'bsr': add_routine(t, 'bsr')
                    else: stack.append(t)
                if base in ('bra',): break
            elif base == 'trap' and ops.strip() in ('#$f',): pass
            ad += sz
while work:
    s, r = work.pop(); descend(s, r)
# seeds from relocated longs in non-code positions (jump tables / pointer tables)
changed = True
while changed:
    changed = False
    code = set()
    for ad in visited: code.update(range(ad, ad + ins[ad][0]))
    for pos in rel_l:
        if pos in code or pos + 3 in code: continue
        v = int.from_bytes(img[pos:pos + 4], 'big')
        if v % 2 or v >= len(img) or v in visited or v in seen_routine: continue
        # accept only if it decodes as >=6 plausible instructions ending in a terminator
        ad, n, ok = v, 0, False
        while n < 40:
            i = dec(ad)
            if not i or ad in code and ad not in visited: break
            n += 1; b = i[1].split('.')[0]
            if b in ('rts', 'rte', 'rtr', 'bra', 'jmp'): ok = n >= 3; break
            ad += i[0]
        if ok:
            seen_routine.add(v); descend(v, v); changed = True

# write-set extraction
SIZ = {'b': 1, 'w': 2, 'l': 4}
DST_LAST = re.compile(r'^(move|moveq|clr|add|addq|addi|sub|subq|subi|or|ori|and|andi|eor|eori|neg|negx|not|bset|bclr|bchg|asl|asr|lsl|lsr|rol|ror|roxl|roxr|abcd|sbcd|nbcd|tas|s[a-z]{1,2}|movem|move16)$')
NOTWRITE = {'sub', 'subq', 'subi'}  # still writes; kept for clarity
writes = []   # (addr, size, mnem, ops, ins_addr, routine, imm)
areg = {}
targets = set()
for ad, (sz, mn, ops, _) in ((k, ins[k]) for k in visited):
    b = mn.split('.')[0]
    t = target(ops)
    if b in ('bsr','bra','jsr','jmp') or BR.match(mn):
        if t is not None: targets.add(t)
order = sorted(visited)
for ad in order:
    sz, mn, ops, _ = ins[ad]
    b, _, s = mn.partition('.')
    size = SIZ.get(s, 2 if b in ('bset','bclr','bchg') and False else 0)
    if ad in targets or (ad - 0 in targets): areg = {}
    o = split(ops)
    if b in ('lea', 'movea', 'move') and len(o) == 2 and re.fullmatch(r'a[0-6]', o[1]):
        m = re.match(r'^#?\$([0-9a-f]+)(?:\.[wl])?$', o[0])
        if m and (b == 'lea' or o[0].startswith('#')): areg[o[1]] = int(m.group(1), 16)
        elif b == 'lea' and (m2 := re.match(r'^\$?(-?[0-9a-f]+)\((a[0-6])\)$', o[0])) and m2.group(2) in areg and False: pass
        else: areg.pop(o[1], None)
        continue
    if b in ('jsr', 'bsr', 'trap'): areg = {}
    if b in ('rts',) or b.startswith('b') and BR.match(mn) and b != 'bset' and b not in ('bclr','bchg','btst'): 
        if b in ('rts','bra'): areg = {}
    if not o or not DST_LAST.match(b): continue
    if b in ('moveq',): continue
    d = o[-1]
    if b == 'movem' and not (len(o) == 2 and not re.match(r'^(d|a)\d|^\$', o[0]) is None): pass
    addr, via = None, ''
    m = ABS.match(d)
    if m: addr = int(m.group(1), 16)
    else:
        m = re.match(r'^(?:\$?(-?[0-9a-f]*))?\((a[0-6])\)(\+)?$', d)
        m3 = re.match(r'^(-)?\$?([0-9a-f]+)\((a[0-6])\)$', d)
        if m and m.group(2) in areg and not d.startswith('-('): addr = areg[m.group(2)] + (int(m.group(1), 16) if m.group(1) not in (None, '') else 0); via = m.group(2)
        elif m3 and m3.group(3) in areg: addr = areg[m3.group(3)] + (-1 if m3.group(1) else 1) * int(m3.group(2), 16); via = m3.group(3)
        elif re.match(r'^\(a[0-6]\)\+$', d):
            r = d[1:3]
            if r in areg: addr = areg[r]; via = r; areg[r] += size or 2
    if addr is None: continue
    if b == 'movem': size = 2
    if b in ('bset', 'bclr', 'bchg', 'tas') : size = 1
    if b in ('asl','asr','lsl','lsr','rol','ror','roxl','roxr') and len(o) != 1: continue
    if b.startswith('s') and b not in ('sub','subq','subi','sbcd') and size == 0: size = 1
    imm = None
    if len(o) == 2 and (m := re.match(r'^#\$?(-?[0-9a-f]+)$', o[0])): imm = o[0]
    if b == 'clr': imm = '#0'
    writes.append((addr, size or 2, mn, ops, ad, visited[ad], imm, via))

# C side
txt = ''; ctxt = ''
for f in glob.glob(a.src + '/**/*.[ch]', recursive=True):
    t = open(f, errors='replace').read()
    ctxt += ' '.join(re.findall(r'/\*.*?\*/|//[^\n]*', t, flags=re.S))
    t = re.sub(r'/\*.*?\*/', ' ', t, flags=re.S); t = re.sub(r'//[^\n]*', ' ', t)
    txt += '\n' + t
lits = collections.Counter(int(x, 16) for x in re.findall(r'\b0[xX]([0-9A-Fa-f]{1,5})\b', txt))
cw = collections.Counter(int(x, 16) for x in re.findall(r'\b(?:W|w32|world_poke16|put|world_load)\s*\(\s*(?:&?[\w.]+\s*,\s*)?0[xX]([0-9A-Fa-f]{1,5})', txt))
litk = sorted(lits)
cm = collections.Counter(int(x, 16) for x in re.findall(r'(?:0[xX]|\$)([0-9A-Fa-f]{3,5})\b', ctxt))
import bisect
def c_cover(addr, size, table):
    # exact hit, or a C literal at a (word/long)-aligned start inside the written bytes
    for x in range(addr, addr + size):
        if x in table: return x
    return None
def nearest(addr, table):
    ks = sorted(table); i = bisect.bisect_right(ks, addr) - 1
    return ks[i] if i >= 0 and addr - ks[i] < 0x100 else None

byaddr = collections.defaultdict(list)
for w in writes: byaddr[(w[0] & ~1) if w[1] >= 2 else w[0]].append(w)
miss, near, ok, comment = [], [], [], []
for k, ws in byaddr.items():
    sz = max(w[1] for w in ws)
    hit = c_cover(k, sz, lits); hw = c_cover(k, sz, cw)
    rts = {w[5] for w in ws}
    row = (k, sz, ws, rts, hit, hw)
    if hit is None and c_cover(k, sz, cm) is not None: comment.append(row); continue
    if hit is None:
        n = nearest(k, lits)
        (near if n is not None else miss).append(row + (n,))
    else: ok.append(row)

def fmt(row):
    k, sz, ws, rts, hit, hw, *n = row
    s = ', '.join('%04X:%s %s' % (w[4], w[2], w[3]) for w in ws[:3])
    imm = sorted({w[6] for w in ws if w[6]})
    return '%06X .%s  sites=%d routines=%d  %s%s%s' % (k, 'bwl'[{1: 0, 2: 1, 4: 2}.get(sz, 1)], len(ws), len(rts), s, ('  imm=' + ','.join(imm[:4])) if imm else '', ('  [nearest C literal %X]' % n[0]) if n and n[0] else '')
rank = lambda r: (-len(r[2]), r[0])
def sect(rows, title, note):
    out.append('\n## %s (%d)\n%s' % (title, len(rows), note))
    for r in sorted(rows, key=rank): out.append(fmt(r))
out = ['Write-set diff BOSC.X vs C port (generated by tools/writeset.py; do not edit)',
       'code bytes reached: %d in %d instructions, %d routines; unresolved indirect jumps: %d; undecodable targets: %d; C address literals: %d'
       % (sum(ins[a][0] for a in visited), len(visited), len(seen_routine), len(unresolved), len(junk), len(lits)),
       'absolute writes found: %d at %d distinct word addresses' % (len(writes), len(byaddr)),
       'coverage by C address literal: %d/%d addresses; written via a C write call: %d' % (len(ok), len(byaddr), sum(1 for r in ok if r[5] is not None))]
sect(comment, 'A0. only mentioned in a C comment (state mirrored in a C static; check the static by hand)', 'Not a missing write by itself; confirm the C static gets the same init/updates.')
sect(miss, 'A. NEVER WRITTEN BY C (no C literal anywhere near)', 'Highest priority: missing initialisation / clear / table load. Check each by hand against the routine.')
sect(near, 'B. only a nearby C literal (record field or table element?)', 'Likely record fields indexed from a base; confirm the offset is really written (stride loops).')
sect([r for r in ok if r[5] is None], 'C. C mentions the address but never in a write call', 'Read only in C, or written through a computed path; confirm.')
out.append('\n## D. indirect jumps/jsr not resolved statically (jump tables)')
for ad, mn, ops, rt in unresolved: out.append('%04X (routine %04X): %s %s' % (ad, rt, mn, ops))
out.append('\n## E. descent hit undecodable bytes (data words / bad target)')
for ad, rt in junk: out.append('%04X (from routine %04X)' % (ad, rt))
out.append('\n## F. routines found: ' + ' '.join('%04X' % r for r in sorted(seen_routine)))
open(a.o, 'w').write('\n'.join(out) + '\n')
print('\n'.join(out[:5]))
print('A: %d  B: %d  C: %d  -> %s' % (len(miss), len(near), len([r for r in ok if r[5] is None]), a.o))
