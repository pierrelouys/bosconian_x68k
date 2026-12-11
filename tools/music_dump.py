#!/usr/bin/env python3
"""Reference model of the BOSMUS.R track interpreter (no sound). Mirrors src/music.c field by field and routine by
routine, so the two can be compared on the register-write log.

    python3 tools/music_dump.py SONG [TICKS]        song 1..26 (TRAP #0 0x01xx argument), log OPM writes / PCM events
    python3 tools/music_dump.py --all               one summary line per song (sanity check over all songs)
    python3 tools/music_dump.py --effect N [TICKS]  effect 1..15 from efect.DAT on tracks 6/7

Timing is in timer ticks (music: timer B, effects: timer A); see README "Sound" for the driver map.
"""
import os, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ORIG = os.path.join(ROOT, "data", "orig_x68k")
KC = [(n // 12) << 4 | [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14][n % 12] for n in range(96)]   # table at 0xB28
CARRIERS = [8, 8, 8, 8, 12, 14, 14, 15]                                                        # 0x8FA
VOL_ATT = [0x2a, 0x28, 0x25, 0x22, 0x20, 0x1d, 0x1a, 0x18, 0x15, 0x12, 0x10, 0x0d, 0x0a, 0x08, 0x05, 0x02]  # 0x94A
IDLE = -1                                         # 0x7BC: 7F F1 00 (rest 127, end)

def s16(v): return v - 0x10000 if v & 0x8000 else v
def s32(v): v &= 0xFFFFFFFF; return v - 0x100000000 if v & 0x80000000 else v

def load_blocks(path):
    d = open(path, "rb").read()
    out, p = [], 0
    while p + 12 <= len(d):
        sz = struct.unpack(">H", d[p:p + 2])[0]
        if sz < 12: break
        out.append(bytearray(d[p:p + sz])); p += sz   # kept and written to (loop counters), as on the original
    return out

class Slot:
    def __init__(s): s.delay0 = s.delay = 0; s.step0 = s.step = s.acc = 0; s.cnt0 = s.period = s.cnt = 0; s.kind = -1

class Track:
    def __init__(t): t.__dict__.update(ptr=IDLE, d=None, cnt=1, gate=0, vol=0, pan7=0, kon=0, ch=0, fa=0, fb=0, q=8, pan=0,
                                        kdelay=0, kwait=0, voice=None, trans=0, ptgt=0, pcur=0, plast=0xFFFF, bdelay=0,
                                        cmask=0, bacc=0, bstep=0); t.s = [Slot(), Slot()]

class Driver:
    def __init__(s, songs, effects, log):
        s.songs, s.effects, s.log = songs, effects, log
        s.mus = [Track() for _ in range(9)]; s.eff = [Track() for _ in range(2)]
        for t in s.eff: t.fb = 0xC0
        s.sync = [0] * 9; s.r1b = 0; s.noise = 0; s.eff_prio = 0; s.n_eff = 0; s.tb = 0xC8; s.ta = 0x80
        s.mus_vt = s.eff_vt = None; s.t = 0

    def w(s, t, r, v):                            # 0xBB0: writes of a suspended track are dropped
        if t is not None and t.fb & 0x80: return
        if r == 0x12: s.tb = v
        s.log("%6d  %s  %02X=%02X" % (s.t, "e" if t is not None and t.fb & 0x40 else "m", r, v & 0xFF))

    # ---- commands from the game (TRAP #0) ----
    def play(s, n):                               # 0x154
        b = d = s.songs[n - 1]
        s.mus_d, s.mus_vt = d, struct.unpack(">H", b[4:6])[0]
        tt = struct.unpack(">H", b[2:4])[0]
        for i, t in enumerate(s.mus):
            t.d = d; t.ptr = struct.unpack(">H", b[tt + 2 * i:tt + 2 * i + 2])[0]
            s.init_track(t, i); t.fa &= 0x10; t.fb &= 0xA0; s.key_off(t)
        s.sync = [0] * 9
        s.w(None, 0x19, 0); s.w(None, 0x19, 0x80); s.w(None, 0x0F, 0); s.noise = 0; s.w(None, 0x12, 0xC8)

    def stop(s):                                  # 0x34C
        for t in s.mus: t.cnt = 1; t.ptr = IDLE; s.key_off(t)

    def effect(s, n):                             # 0x1E0
        b = d = s.effects[n - 1]
        prio = struct.unpack(">H", b[struct.unpack(">H", b[6:8])[0]:][:2])[0]
        if s.n_eff and prio < s.eff_prio: return
        s.eff_prio = prio; s.eff_d, s.eff_vt = d, struct.unpack(">H", b[4:6])[0]
        tt = struct.unpack(">H", b[2:4])[0] + 0x0C
        n_act = 0
        for i, t in enumerate(s.eff):
            ch = 6 + i; m = s.mus[ch]
            t.d = d; t.ptr = struct.unpack(">H", b[tt + 2 * i:tt + 2 * i + 2])[0]
            if d[t.ptr] == 0xF1:
                if m.fb & 0x80: s.key_off(t); t.fb |= 0x80; m.fb |= 0x20
                continue
            s.init_track(t, ch); t.fa = 0x10; t.fb = 0x40; s.key_off(t)
            m.fb = (m.fb | 0x80) & ~0x20; n_act += 1
        s.n_eff = n_act; s.ta = 0x80

    def init_track(s, t, n):                      # 0x2E8
        t.vol, t.pan7, t.ch = 8, 0xC0, n
        if n == 8: t.vol, t.pan7, t.ch = 4, 3, 0xFF
        t.cnt = 1; t.q = 8; t.plast = 0xFFFF; t.s[0].kind = t.s[1].kind = -1; t.kon = n
        t.s[0].acc = t.s[1].acc = 0; t.kdelay = 0; t.trans = 0

    # ---- one timer interrupt ----
    def tick_music(s):
        for t in s.mus: s.seq(t); s.mod(t); s.out(t)
    def tick_effects(s):
        for t in s.eff:
            if not (t.fb & 0x80): s.seq(t); s.mod(t); s.out(t)

    def seq(s, t):                                # 0x578
        if t.fa & 4: s.wait_tick(t); return
        if not (t.fa & 8):
            t.gate = (t.gate - 1) & 255
            if t.gate == 0: s.key_off(t)
        t.cnt = (t.cnt - 1) & 255
        if t.cnt == 0: s.fetch(t)

    def wait_tick(s, t):                          # 0x872
        if t.fb & 0x40: return
        i = s.mus.index(t)
        if s.sync[i]: s.sync[i] = 0; t.fa &= ~4; s.fetch(t)

    def fetch(s, t):                              # 0x59C
        d = t.d; a = t.ptr
        t.fa &= ~0x88; t.bacc = 0
        while True:
            if a == IDLE: t.cnt = 0x7F; t.ptr = IDLE; return
            c = d[a]; a += 1
            if c < 0x80:
                t.cnt = c if c else 0x80; t.ptr = a; return
            if c < 0xE0:
                t.ptgt = ((((c & 0x7F) << 8) | 0x14) + t.trans) & 0xFFFF
                t.fa |= 1; t.kwait = t.kdelay
                dur = d[a]; a += 1
                t.cnt = dur
                g = ((t.q * dur) >> 3) & 255
                t.gate = g if g else 1
                t.ptr = a
                s.log("%6d  %s  ch%-2d note %02X dur %3d gate %3d" % (s.t, "e" if t.fb & 0x40 else "m",
                      t.ch if t.ch != 0xFF else 8, c & 0x7F, dur, t.gate))
                return
            a = s.cmd(t, c, a)
            if a is None: return

    def cmd(s, t, c, a):
        d = t.d; i = 0xFF - c; eff = t.fb & 0x40; pcm = t.ch == 0xFF
        rw = lambda o: struct.unpack(">H", bytes(d[o:o + 2]))[0]
        if i == 0:                                # FF tempo (music: timer B, effect: timer A)
            v = d[a]; a += 1
            if eff: s.ta = ((v << 4) - 0xC00) & 0x3FF
            else: s.w(None, 0x12, v)              # $BB6: not muted when the channel is borrowed
        elif i == 1:                              # FE FM: raw write (data, reg word); PCM: don't-cut flag
            if not pcm: s.w(t, rw(a + 1) & 0xFF, d[a]); a += 3
            else: t.fa = (t.fa | 2) if d[a] else (t.fa & ~2); a += 1
        elif i == 2:                              # FD voice
            vid = d[a]; a += 1
            p = s.eff_vt if eff else s.mus_vt
            vd = d
            while vd[p] != vid: p += 0x27
            t.voice = p + 1; t.fb |= 2
        elif i == 3:                              # FC pan
            if not pcm: t.pan = d[a]; t.fb |= 4
            else: t.pan7 = d[a]
            a += 1
        elif i == 4: t.vol = d[a]; a += 1; t.fb |= 1          # FB volume
        elif i == 5:                              # FA softer (0x6C4)
            v = t.vol
            if v & 0x80:
                if v != 0xFF: t.vol += 1; t.fb |= 1
            elif v: t.vol -= 1; t.fb |= 1
        elif i == 6:                              # F9 louder (0x6E2)
            v = t.vol
            if v & 0x80:
                if v != 0x80: t.vol -= 1; t.fb |= 1
            elif v != 15: t.vol += 1; t.fb |= 1
        elif i == 7: t.q = d[a]; a += 1                       # F8 gate ratio /8
        elif i == 8: t.fa |= 8                                # F7 tie
        elif i == 9:                              # F6 send sync
            if not eff: s.sync[d[a]] = 0xFF
            a += 1
        elif i == 10:                             # F5 wait sync
            if eff: return a
            n = s.mus.index(t)
            if s.sync[n]: s.sync[n] = 0; t.fa &= ~4; return a
            t.fa |= 4; t.ptr = a; return None
        elif i == 11: o = s16(rw(a)); a += 2; d[a + o] = d[a + o + 1]           # F4 loop counter reload
        elif i == 12:                             # F3 leave loop on last pass
            o = s16(rw(a)); a += 2
            if d[a + o] == 1: a = a + o + 4
        elif i == 13:                             # F2 loop end: counter, reload, rel16 from the counter
            d[a] = (d[a] - 1) & 255
            if d[a] == 0: a += 4
            else: a += s16(rw(a + 2))
        elif i == 14:                             # F1 jump rel16 / end
            if eff:
                s.key_off(t); t.fb |= 0x80; s.mus[t.ch].fb |= 0x20; s.n_eff -= 1
                t.ptr = IDLE; t.cnt = 0x7F; return None
            hi = d[a]; a += 1
            if hi == 0: t.ptr = IDLE; t.cnt = 0x7F; return None
            a = a + 1 + s16(hi << 8 | d[a])
        elif i == 15: t.kdelay = d[a]; a += 1                 # F0 key-on delay
        elif i == 16: t.vol = d[a]; a += 1                    # EF volume, applied at next voice/volume change
        elif i == 17: t.trans = rw(a); a += 2                 # EE transpose (1/256 semitone)
        elif i == 18:                             # ED noise
            if not eff: s.noise = d[a]
            s.w(t, 0x0F, d[a]); a += 1
        elif i == 19:                             # EC pitch bend: delay, rel16 step (<<10)
            t.bdelay = d[a]; t.bstep = s32(s16(rw(a + 1)) << 10); t.fa |= 0x80; a += 3
        elif i == 20: a = s.slot_setup(t, 1, d, a, 5)         # EB second modulator
        elif i == 21:                             # EA second modulator on/off
            if d[a]: t.fa |= 0x20
            else: t.fa &= ~0x20; t.s[1].acc = 0
            a += 1
        elif i == 29: pass                        # E2 song-end flag (read back by the game through TRAP #0 0x00xx)
        return a

    def slot_setup(s, t, k, d, a, bit):          # 0x9DA
        sl = t.s[k]; kind = d[a]; sl.delay0 = d[a + 1]; sl.delay = 0
        per = struct.unpack(">H", bytes(d[a + 2:a + 4]))[0]; step = s32(s16(struct.unpack(">H", bytes(d[a + 4:a + 6]))[0]) << 10)
        if kind == 0: c0 = (per << 1) & 0xFFFF; per = (per << 2) & 0xFFFF
        elif kind == 1: per = (per << 1) & 0xFFFF; c0 = per
        else: c0 = per; per = (per << 1) & 0xFFFF
        sl.kind = kind; sl.acc = 0; sl.cnt0 = sl.cnt = c0; sl.period = per; sl.step0 = sl.step = step
        if step: t.fa |= 1 << bit
        else: t.fa &= ~(1 << bit)
        return a + 6

    def mod(s, t):                                # 0x4E0
        if t.ch == 0xFF: return
        if t.fa & 0x80 and t.kwait & 0x80:
            if t.bdelay: t.bdelay -= 1
            else: t.bacc = s32(t.bacc + t.bstep)
        for k, bit in ((0, 0x40), (1, 0x20)):
            if t.fa & bit:
                sl = t.s[k]
                if sl.delay: sl.delay -= 1; continue
                if sl.kind == 0:                  # saw: ramp, value negated at the end of each period
                    sl.acc = s32(sl.acc + sl.step); sl.cnt = (sl.cnt - 1) & 0xFFFF
                    if sl.cnt == 0: sl.cnt = sl.period; sl.acc = s32(-sl.acc)
                elif sl.kind == 1:                # square
                    sl.acc = sl.step; sl.cnt = (sl.cnt - 1) & 0xFFFF
                    if sl.cnt == 0: sl.cnt = sl.period; sl.step = s32(-sl.step)
                elif sl.kind == 2:                # triangle
                    sl.acc = s32(sl.acc + sl.step); sl.cnt = (sl.cnt - 1) & 0xFFFF
                    if sl.cnt == 0: sl.cnt = sl.period; sl.step = s32(-sl.step)

    def out(s, t):                                # 0x430
        if not (t.fa & 1): s.pitch(t); return
        t.kwait = (t.kwait - 1) & 255
        if not (t.kwait & 0x80): s.pitch(t); return
        if t.ch != 0xFF:
            if t.fb & 0x20:                       # 0x498: channel returned by an effect
                t.fb = (t.fb & 0x5F) | 3; t.plast = 0xFFFF
                if t.ch == 7: s.w(t, 0x0F, s.noise)
            s.load_voice(t); s.apply_vol(t); s.apply_pan(t)
            if not (t.fa & 0x10):
                for sl in t.s:                    # 0x4C6
                    sl.delay = sl.delay0
                    if sl.delay0: sl.step = sl.step0; sl.acc = 0; sl.cnt = sl.cnt0
                if t.fa & 2: s.w(t, 0x01, 2); s.w(t, 0x01, 0)
        t.pcur = t.ptgt; s.pitch(t); s.key_on(t); t.fa &= ~1

    def pitch(s, t):                              # 0xAEA
        if t.ch == 0xFF: return
        p = (t.pcur + (t.bacc >> 16) + (t.s[0].acc >> 16) + (t.s[1].acc >> 16)) & 0xFFFC
        if p == t.plast: return
        t.plast = p
        s.w(t, 0x30 + t.ch, p & 0xFF); s.w(t, 0x28 + t.ch, KC[(p >> 8) % 96] if (p >> 8) < 96 else 0x7E)

    def load_voice(s, t):                         # 0x89A
        if not (t.fb & 2): return
        t.fb &= ~2
        d, v = t.d, t.voice
        for k in range(24): s.w(t, 0x40 + t.ch + 8 * k, d[v + k])
        t.pan7 = d[v + 24]; t.cmask = CARRIERS[d[v + 24] & 7]
        t.kon = ((d[v + 25] << 3) | t.ch) & 0xFF
        a = v + 26                                # 0x984 LFO block
        if d[a + 4] or d[a + 3] & 0x7F:
            s.r1b = (s.r1b & 0xC0) | (d[a] & 0x3F); s.w(t, 0x1B, s.r1b)
            t.fa = (t.fa | 2) if d[a + 1] else (t.fa & ~2)
            s.w(t, 0x18, d[a + 2]); s.w(t, 0x19, d[a + 3]); s.w(t, 0x19, d[a + 4]); s.w(t, 0x38 + t.ch, d[a + 5])
        else:
            t.fa &= ~2; s.w(t, 0x38 + t.ch, 0)
        s.slot_setup(t, 0, d, a + 6, 6)
        t.fb |= 5

    def apply_vol(s, t):                          # 0x902
        if not (t.fb & 1): return
        t.fb &= ~1
        v = t.vol
        att = (v & 0x7F) if v & 0x80 else VOL_ATT[v & 15]
        for k in range(4):
            if t.cmask >> k & 1:
                tl = t.d[t.voice + 4 + k] + att
                s.w(t, 0x60 + t.ch + 8 * k, 0x7F if tl > 0x7F else tl)

    def apply_pan(s, t):                          # 0x95A
        if not (t.fb & 4): return
        t.fb &= ~4
        t.pan7 = ((t.pan << 6) | (t.pan7 & 0x3F)) & 0xFF
        s.w(t, 0x20 + t.ch, t.pan7)

    def key_on(s, t):                             # 0xA52
        if t.fa & 0x10: return
        t.fa |= 0x10
        if t.ch != 0xFF: s.w(t, 0x08, t.kon)
        else: s.log("%6d  m  pcm play %d rate %d pan %d" % (s.t, t.pcur >> 8, t.vol, t.pan7 & 3))

    def key_off(s, t):                            # 0xA6E
        if not (t.fa & 0x10): return
        t.fa &= ~0x10
        if t.ch != 0xFF: s.w(t, 0x08, t.kon & 7)
        elif not (t.fa & 2) and not (t.fb & 0x80): s.log("%6d  m  pcm stop" % s.t)

def main():
    args = [x for x in sys.argv[1:] if not x.startswith("--")]
    songs = load_blocks(os.path.join(ORIG, "music.DAT")); effects = load_blocks(os.path.join(ORIG, "efect.DAT"))
    if "--all" in sys.argv:
        for i in range(len(songs)):
            ev = []
            drv = Driver(songs, effects, ev.append); drv.play(i + 1)
            try:
                for drv.t in range(20000): drv.tick_music()
                err = ""
            except Exception as e: err = " ERROR at tick %d: %r" % (drv.t, e)
            notes = sum(" note " in x for x in ev); pcm = sum("pcm play" in x for x in ev)
            idle = sum(t.ptr == IDLE for t in drv.mus)
            print("song %2d: %5d B, TB %02X (%.1f Hz), %5d FM/%4d PCM notes in 20000 ticks, %d/9 tracks ended%s" %
                  (i + 1, len(songs[i]), drv.tb, 4e6 / (1024 * (256 - drv.tb)), notes - pcm and notes, pcm, idle, err))
        return
    if "--effect" in sys.argv:
        drv = Driver(songs, effects, print); drv.effect(int(args[0])); n = int(args[1]) if len(args) > 1 else 200
        for drv.t in range(n): drv.tick_effects()
        return
    drv = Driver(songs, effects, print); drv.play(int(args[0]) if args else 12)
    for drv.t in range(int(args[1]) if len(args) > 1 else 200): drv.tick_music()

if __name__ == "__main__":
    main()
