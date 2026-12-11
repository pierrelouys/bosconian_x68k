/* Port of BOSMUS.R (offsets in comments are into orig/BOSMUS.R). Same state and order of operations as the original,
   so the YM2151 sees the same writes. Keep in step with tools/music_dump.py.

   @port BOSMUS.R:0000 partial   entry / installer: engine loads the files itself, nothing stays resident
   @port BOSMUS.R:0082 full      TRAP #0 command 0: init, song-end flag
   @port BOSMUS.R:0026 full      TRAP #0 command 1: play / stop song
   @port BOSMUS.R:004A full      TRAP #0 command 2: sound effect
   @port BOSMUS.R:006E full      TRAP #0 command 3: ADPCM effect
   @port asset:music.DAT full
   @port asset:efect.DAT full */
#include "music.h"
#include <string.h>

#define IDLE (-1)                   /* 0x7BC: the idle stream "7F F1 00" (rest 127, end) */

typedef struct {                    /* software modulator, 0x18 bytes in the original */
    uint8_t delay0, delay, kind;    /* kind: 0 saw, 1 square, 2 triangle */
    int32_t step0, step, acc;
    uint16_t cnt0, period, cnt;
} Slot;

typedef struct {                    /* 0x56 bytes in the original */
    uint8_t *d;                     /* block (song or effect) the track plays from */
    unsigned len;
    int ptr;
    uint8_t idx;                    /* 0..8 music, 0..1 effects */
    uint8_t cnt, gate, vol, pan7, kon, ch, fa, fb, q, pan, kdelay, kwait, bdelay, cmask;
    uint16_t trans, ptgt, pcur, plast;
    int voice;                      /* offset of the voice data in d, -1 none */
    int32_t bacc, bstep;
    Slot s[2];
} Track;

static const uint8_t KC[96] = {     /* 0xB28 */
#define OCT(o) o+0, o+1, o+2, o+4, o+5, o+6, o+8, o+9, o+10, o+12, o+13, o+14
    OCT(0x00), OCT(0x10), OCT(0x20), OCT(0x30), OCT(0x40), OCT(0x50), OCT(0x60), OCT(0x70)
#undef OCT
};
static const uint8_t CARRIERS[8] = { 8, 8, 8, 8, 12, 14, 14, 15 };   /* 0x8FA */
static const uint8_t VOL_ATT[16] = {                                 /* 0x94A */
    0x2a, 0x28, 0x25, 0x22, 0x20, 0x1d, 0x1a, 0x18, 0x15, 0x12, 0x10, 0x0d, 0x0a, 0x08, 0x05, 0x02 };

static Track mus[9], eff[2];
static uint8_t *songs, *effects;
static size_t songs_len, effects_len;
static unsigned mus_vt, eff_vt;     /* voice table offsets */
static uint8_t sync_flag[9], r1b, noise, n_eff, tb = 0xC8, end_flag;
static uint16_t ta = 0x80, eff_prio;
static uint8_t pcm_busy, pcm_prio;  /* $e(a5), $f(a5) */
FILE *music_trace;
unsigned music_trace_tick;

static unsigned rd(const Track *t, int a) { return a >= 0 && (unsigned)a < t->len ? t->d[a] : 0; }
static unsigned rd16(const Track *t, int a) { return (rd(t, a) << 8) | rd(t, a + 1); }
static int rs16(const Track *t, int a) { return (int16_t)rd16(t, a); }
static unsigned be16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static int32_t add32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static int32_t neg32(int32_t a) { return (int32_t)(0u - (uint32_t)a); }

/* @port BOSMUS.R:0BB6 full  unconditional OPM write */
static void opm(const Track *t, int reg, int val) {
    if (music_trace)
        fprintf(music_trace, "%6u  %c  %02X=%02X\n", music_trace_tick, t && (t->fb & 0x40) ? 'e' : 'm', reg, val & 0xFF);
    hw_opm_write(reg, val & 0xFF, t && (t->fb & 0x40));
}
/* @port BOSMUS.R:0BB0 full  writes of a track whose channel is borrowed by an effect are dropped */
static void w(const Track *t, int reg, int val) { if (!(t->fb & 0x80)) opm(t, reg, val); }

/* ---- ADPCM (0xBEE, 0xC8A, 0xBCC) ---- */
/* @port BOSMUS.R:0C8A full */
static void pcm_stop(void) { pcm_busy = 0; hw_adpcm_stop(); }
/* @port BOSMUS.R:0BEE full  start DMA playback; rate/pan programming of 0xC24 is done by hw_adpcm_start */
static void pcm_start(int bank, int index, int rate, int pan) {
    pcm_busy = 2;
    if (music_trace && bank == 0)
        fprintf(music_trace, "%6u  m  pcm play %d rate %d pan %d\n", music_trace_tick, index, rate, pan);
    /* IOCS-style pan: 0 and 3 are swapped before going to the PPI, so 1 = left, 2 = right, 3 = both, 0 = off */
    hw_adpcm_start(bank, index, rate, pan);
}
/* @port BOSMUS.R:0BCC full  DMA end interrupt */
void music_adpcm_end(void) { pcm_busy = pcm_prio = 0; }

/* @port BOSMUS.R:0298 full  ADPCM effect; a lower number has priority over a higher one */
static void pcm_effect(int n) {
    int pr = (n + 1) & 0xFF;
    if (pcm_prio && pr > pcm_prio) return;
    pcm_prio = (uint8_t)pr;
    if (!hw_adpcm_len(1, n)) return;
    if (pcm_busy) pcm_stop();
    pcm_start(1, n, 4, 3);          /* D1 = 0x0403: 15625 Hz, both sides */
}

/* ---- key on / off, pitch, volume ---- */
/* @port BOSMUS.R:0A52 full */
static void key_on(Track *t) {
    if (t->fa & 0x10) return;
    t->fa |= 0x10;
    if (t->ch != 0xFF) { w(t, 0x08, t->kon); return; }
    int n = t->pcur >> 8;
    if (pcm_busy && pcm_prio) return;          /* an ADPCM effect is playing: the drum is dropped */
    if (pcm_busy) pcm_stop();
    if (hw_adpcm_len(0, n)) pcm_start(0, n, t->vol, t->pan7 & 3);
}
/* @port BOSMUS.R:0A6E full */
static void key_off(Track *t) {
    if (!(t->fa & 0x10)) return;
    t->fa &= ~0x10;
    if (t->ch != 0xFF) { w(t, 0x08, t->kon & 7); return; }
    if (!pcm_prio && !(t->fa & 2) && !(t->fb & 0x80)) {
        if (music_trace) fprintf(music_trace, "%6u  m  pcm stop\n", music_trace_tick);
        pcm_stop();
    }
}
/* @port BOSMUS.R:0AEA full */
static void pitch(Track *t) {
    if (t->ch == 0xFF) return;
    unsigned p = (t->pcur + (unsigned)(t->bacc >> 16) + (unsigned)(t->s[0].acc >> 16) + (unsigned)(t->s[1].acc >> 16)) & 0xFFFC;
    if (p == t->plast) return;
    t->plast = (uint16_t)p;
    w(t, 0x30 + t->ch, p & 0xFF);
    w(t, 0x28 + t->ch, (p >> 8) < 96 ? KC[p >> 8] : 0x7E);
}
/* @port BOSMUS.R:09DA full */
static void slot_setup(Track *t, int k, int a, int bit) {
    Slot *sl = &t->s[k];
    unsigned kind = rd(t, a), per = rd16(t, a + 2), c0;
    int32_t step = rs16(t, a + 4) * 1024;
    sl->delay0 = (uint8_t)rd(t, a + 1); sl->delay = 0;
    if (kind == 0) { c0 = per << 1; per <<= 2; }
    else if (kind == 1) { per <<= 1; c0 = per; }
    else { c0 = per; per <<= 1; }
    sl->kind = (uint8_t)kind; sl->acc = 0;
    sl->cnt0 = sl->cnt = (uint16_t)c0; sl->period = (uint16_t)per; sl->step0 = sl->step = step;
    if (step) t->fa |= 1 << bit; else t->fa &= ~(1 << bit);
}
/* @port BOSMUS.R:089A full  load a voice: 24 operator registers, algorithm, key-on mask, LFO, first modulator */
static void load_voice(Track *t) {
    if (!(t->fb & 2)) return;
    t->fb &= ~2;
    int v = t->voice;
    for (int k = 0; k < 24; k++) w(t, 0x40 + t->ch + 8 * k, rd(t, v + k));
    t->pan7 = (uint8_t)rd(t, v + 24); t->cmask = CARRIERS[t->pan7 & 7];
    t->kon = (uint8_t)((rd(t, v + 25) << 3) | t->ch);
    /* @port BOSMUS.R:0984 full  LFO block */
    int a = v + 26;
    if (rd(t, a + 4) || (rd(t, a + 3) & 0x7F)) {
        /* @port BOSMUS.R:0B9C full  register 0x1B keeps its CT bits */
        r1b = (uint8_t)((r1b & 0xC0) | (rd(t, a) & 0x3F)); w(t, 0x1B, r1b);
        if (rd(t, a + 1)) t->fa |= 2; else t->fa &= ~2;
        w(t, 0x18, rd(t, a + 2)); w(t, 0x19, rd(t, a + 3)); w(t, 0x19, rd(t, a + 4)); w(t, 0x38 + t->ch, rd(t, a + 5));
    } else {
        t->fa &= ~2; w(t, 0x38 + t->ch, 0);
    }
    slot_setup(t, 0, a + 6, 6);
    t->fb |= 5;
}
/* @port BOSMUS.R:0902 full  attenuate the carriers' total level */
static void apply_vol(Track *t) {
    if (!(t->fb & 1)) return;
    t->fb &= ~1;
    if (t->voice < 0) return;
    unsigned att = (t->vol & 0x80) ? (t->vol & 0x7F) : VOL_ATT[t->vol & 15];
    for (int k = 0; k < 4; k++)
        if (t->cmask >> k & 1) {
            unsigned tl = rd(t, t->voice + 4 + k) + att;
            w(t, 0x60 + t->ch + 8 * k, tl > 0x7F ? 0x7F : tl);
        }
}
/* @port BOSMUS.R:095A full */
static void apply_pan(Track *t) {
    if (!(t->fb & 4)) return;
    t->fb &= ~4;
    t->pan7 = (uint8_t)((t->pan << 6) | (t->pan7 & 0x3F));
    w(t, 0x20 + t->ch, t->pan7);
}

/* ---- sequencer ---- */
/* one F0..FF / E0..EF command; returns the next read position, or -2 when the track stops reading for this tick */
#define STOP_READING (-2)
static int command(Track *t, unsigned c, int a) {
    int eff_track = t->fb & 0x40, pcm = t->ch == 0xFF, o;
    switch (c) {
    /* @port BOSMUS.R:065C full */
    case 0xFF: {                    /* tempo: timer B (music) or timer A (effect); not muted by borrowing */
        unsigned v = rd(t, a++);
        if (eff_track) ta = (uint16_t)(((v << 4) - 0xC00) & 0x3FF);
        else { tb = (uint8_t)v; opm(t, 0x12, v); }
        break; }
    /* @port BOSMUS.R:07C0 full */
    case 0xFE:                      /* FM: raw register write (data, reg.w); PCM: don't-cut flag */
        if (!pcm) { w(t, rd16(t, a + 1) & 0xFF, rd(t, a)); a += 3; }
        else { if (rd(t, a)) t->fa |= 2; else t->fa &= ~2; a++; }
        break;
    /* @port BOSMUS.R:0690 full */
    case 0xFD: {                    /* voice by id */
        unsigned id = rd(t, a++), p = eff_track ? eff_vt : mus_vt;
        while (p + 0x27 <= t->len && t->d[p] != id) p += 0x27;
        if (p + 0x27 <= t->len) { t->voice = (int)p + 1; t->fb |= 2; }
        break; }
    /* @port BOSMUS.R:0716 full */
    case 0xFC:                      /* pan */
        if (!pcm) { t->pan = (uint8_t)rd(t, a); t->fb |= 4; } else t->pan7 = (uint8_t)rd(t, a);
        a++;
        break;
    /* @port BOSMUS.R:06B8 full */
    case 0xFB: t->vol = (uint8_t)rd(t, a++); t->fb |= 1; break;
    /* @port BOSMUS.R:06C4 full */
    case 0xFA:                      /* softer */
        if (t->vol & 0x80) { if (t->vol != 0xFF) { t->vol++; t->fb |= 1; } }
        else if (t->vol) { t->vol--; t->fb |= 1; }
        break;
    /* @port BOSMUS.R:06E2 full */
    case 0xF9:                      /* louder */
        if (t->vol & 0x80) { if (t->vol != 0x80) { t->vol--; t->fb |= 1; } }
        else if (t->vol != 15) { t->vol++; t->fb |= 1; }
        break;
    /* @port BOSMUS.R:0704 full */
    case 0xF8: t->q = (uint8_t)rd(t, a++); break;                 /* gate time in 1/8 */
    /* @port BOSMUS.R:072E full */
    case 0xF7: t->fa |= 8; break;                                 /* tie */
    /* @port BOSMUS.R:0828 full */
    case 0xF6:                                                    /* send sync */
        if (!eff_track && rd(t, a) < 9) sync_flag[rd(t, a)] = 0xFF;
        a++;
        break;
    /* @port BOSMUS.R:0840 full */
    case 0xF5:                                                    /* wait for sync */
        if (eff_track) break;
        if (sync_flag[t->idx]) { sync_flag[t->idx] = 0; t->fa &= ~4; break; }
        t->fa |= 4; t->ptr = a;
        return STOP_READING;
    /* @port BOSMUS.R:0752 full */
    case 0xF4:                                                    /* reload a loop counter */
        o = rs16(t, a); a += 2;
        if (a + o >= 0 && (unsigned)(a + o + 1) < t->len) t->d[a + o] = t->d[a + o + 1];
        break;
    /* @port BOSMUS.R:0760 full */
    case 0xF3:                                                    /* leave the loop on its last pass */
        o = rs16(t, a); a += 2;
        if (rd(t, a + o) == 1) a += o + 4;
        break;
    /* @port BOSMUS.R:0774 full */
    case 0xF2:                                                    /* loop end: counter, reload, rel16 */
        if (a < 0 || (unsigned)a >= t->len) break;
        t->d[a]--;
        if (t->d[a] == 0) a += 4; else a += rs16(t, a + 2);
        break;
    /* @port BOSMUS.R:078C full */
    case 0xF1:                                                    /* jump rel16 / end */
        if (eff_track) {
            key_off(t); t->fb |= 0x80; mus[t->ch].fb |= 0x20; n_eff--;
            t->ptr = IDLE; t->cnt = 0x7F;
            return STOP_READING;
        }
        if (rd(t, a) == 0) { t->ptr = IDLE; t->cnt = 0x7F; return STOP_READING; }
        a += 2 + rs16(t, a);
        break;
    /* @port BOSMUS.R:0806 full */
    case 0xF0: t->kdelay = (uint8_t)rd(t, a++); break;            /* key-on delay */
    /* @port BOSMUS.R:0822 full */
    case 0xEF: t->vol = (uint8_t)rd(t, a++); break;               /* volume, used at the next voice/volume change */
    /* @port BOSMUS.R:070A full */
    case 0xEE: t->trans = (uint16_t)rd16(t, a); a += 2; break;    /* transpose, 1/256 semitone */
    /* @port BOSMUS.R:080C full */
    case 0xED:                                                    /* noise */
        if (!eff_track) noise = (uint8_t)rd(t, a);
        w(t, 0x0F, rd(t, a++));
        break;
    /* @port BOSMUS.R:0736 full */
    case 0xEC:                                                    /* pitch bend: delay, step */
        t->bdelay = (uint8_t)rd(t, a); t->bstep = rs16(t, a + 1) * 1024; t->fa |= 0x80; a += 3;
        break;
    /* @port BOSMUS.R:07E2 full */
    case 0xEB: slot_setup(t, 1, a, 5); a += 6; break;             /* second modulator */
    /* @port BOSMUS.R:07EE full */
    case 0xEA:
        if (rd(t, a)) t->fa |= 0x20; else { t->fa &= ~0x20; t->s[1].acc = 0; }
        a++;
        break;
    /* @port BOSMUS.R:0652 full */
    case 0xE2: end_flag = 1; break;                               /* read back by the game with TRAP #0 00xx */
    /* @port BOSMUS.R:0650 full */
    default: break;
    }
    return a;
}
/* @port BOSMUS.R:059C full  read the stream up to the next note or rest */
static void fetch(Track *t) {
    int a = t->ptr;
    t->fa &= ~0x88; t->bacc = 0;
    for (int guard = 0; guard < 1024; guard++) {          /* guard: broken data must not hang the audio thread */
        if (a == IDLE || a < 0 || (unsigned)a >= t->len) break;
        unsigned c = t->d[a++];
        if (c < 0x80) { t->cnt = (uint8_t)(c ? c : 0x80); t->ptr = a; return; }    /* rest */
        if (c < 0xE0) {                                                            /* note */
            t->ptgt = (uint16_t)((((c & 0x7F) << 8) | 0x14) + t->trans);
            t->fa |= 1; t->kwait = t->kdelay;
            unsigned dur = rd(t, a++);
            t->cnt = (uint8_t)dur;
            uint8_t g = (uint8_t)((t->q * dur) >> 3);
            t->gate = g ? g : 1;
            t->ptr = a;
            if (music_trace)
                fprintf(music_trace, "%6u  %c  ch%-2d note %02X dur %3u gate %3d\n", music_trace_tick,
                        (t->fb & 0x40) ? 'e' : 'm', t->ch != 0xFF ? t->ch : 8, c & 0x7F, dur, t->gate);
            return;
        }
        a = command(t, c, a);
        if (a == STOP_READING) return;
    }
    t->cnt = 0x7F; t->ptr = IDLE;
}
/* @port BOSMUS.R:0578 full  gate and duration counters; 0x872 = waiting for a sync */
static void seq(Track *t) {
    if (t->fa & 4) {
        if (!(t->fb & 0x40) && sync_flag[t->idx]) { sync_flag[t->idx] = 0; t->fa &= ~4; fetch(t); }
        return;
    }
    if (!(t->fa & 8) && --t->gate == 0) key_off(t);
    if (--t->cnt == 0) fetch(t);
}
/* @port BOSMUS.R:04E0 full  pitch bend and the two modulators (0x51E..0x576) */
static void modulate(Track *t) {
    if (t->ch == 0xFF) return;
    if ((t->fa & 0x80) && (t->kwait & 0x80)) {
        if (t->bdelay) t->bdelay--; else t->bacc = add32(t->bacc, t->bstep);
    }
    for (int k = 0; k < 2; k++) {
        if (!(t->fa & (k ? 0x20 : 0x40))) continue;
        /* @port BOSMUS.R:051E full */
        Slot *sl = &t->s[k];
        if (sl->delay) { sl->delay--; continue; }
        /* @port BOSMUS.R:0536 full  saw */
        if (sl->kind == 0) {
            sl->acc = add32(sl->acc, sl->step);
            if (--sl->cnt == 0) { sl->cnt = sl->period; sl->acc = neg32(sl->acc); }
        /* @port BOSMUS.R:054C full  square */
        } else if (sl->kind == 1) {
            sl->acc = sl->step;
            if (--sl->cnt == 0) { sl->cnt = sl->period; sl->step = neg32(sl->step); }
        /* @port BOSMUS.R:0562 full  triangle */
        } else if (sl->kind == 2) {
            sl->acc = add32(sl->acc, sl->step);
            if (--sl->cnt == 0) { sl->cnt = sl->period; sl->step = neg32(sl->step); }
        }
    }
}
/* @port BOSMUS.R:0430 full  delayed key-on with voice/volume/pan setup (0x498, 0x4C6), else pitch update */
static void output(Track *t) {
    if (!(t->fa & 1)) { pitch(t); return; }
    t->kwait--;
    if (!(t->kwait & 0x80)) { pitch(t); return; }
    if (t->ch != 0xFF) {
        /* @port BOSMUS.R:0498 full */
        if (t->fb & 0x20) {                       /* channel handed back by an effect: reload everything */
            t->fb = (uint8_t)((t->fb & 0x5F) | 3); t->plast = 0xFFFF;
            if (t->ch == 7) opm(t, 0x0F, noise);
        }
        load_voice(t); apply_vol(t); apply_pan(t);
        /* @port BOSMUS.R:04C6 full */
        if (!(t->fa & 0x10)) {
            for (int k = 0; k < 2; k++) {
                Slot *sl = &t->s[k];
                sl->delay = sl->delay0;
                if (sl->delay0) { sl->step = sl->step0; sl->acc = 0; sl->cnt = sl->cnt0; }
            }
            if (t->fa & 2) { w(t, 0x01, 2); w(t, 0x01, 0); }
        }
    }
    t->pcur = t->ptgt; pitch(t); key_on(t); t->fa &= ~1;
}

/* @port BOSMUS.R:03E8 full  timer B: all nine music tracks */
void music_tick_music(void) {
    for (int i = 0; i < 9; i++) { seq(&mus[i]); modulate(&mus[i]); output(&mus[i]); }
}
/* @port BOSMUS.R:0402 full  timer A: the two effect tracks */
void music_tick_effects(void) {
    for (int i = 0; i < 2; i++)
        if (!(eff[i].fb & 0x80)) { seq(&eff[i]); modulate(&eff[i]); output(&eff[i]); }
}
unsigned music_timer_a(void) { return ta; }
unsigned music_timer_b(void) { return tb; }

/* ---- commands ---- */
/* @port BOSMUS.R:02E8 full */
static void init_track(Track *t, int n) {
    t->vol = 8; t->pan7 = 0xC0; t->ch = (uint8_t)n;
    if (n == 8) { t->vol = 4; t->pan7 = 3; t->ch = 0xFF; }
    t->cnt = 1; t->q = 8; t->plast = 0xFFFF; t->kon = (uint8_t)n;
    t->s[0].kind = t->s[1].kind = 0xFF;
    t->s[0].acc = t->s[1].acc = 0; t->kdelay = 0; t->trans = 0;
}
/* @port BOSMUS.R:0346 full */
/* @port BOSMUS.R:0340 full  nth block of a .DAT: every block starts with its own size */
static uint8_t *block(uint8_t *p, size_t len, int n, unsigned *size) {
    size_t o = 0;
    for (;;) {
        if (o + 12 > len) return NULL;
        unsigned sz = be16(p + o);
        if (sz < 12 || o + sz > len) return NULL;
        if (--n == 0) { *size = sz; return p + o; }
        o += sz;
    }
}
/* @port BOSMUS.R:034C full */
static void stop(void) {
    for (int i = 0; i < 9; i++) { mus[i].cnt = 1; mus[i].ptr = IDLE; key_off(&mus[i]); }
}
/* @port BOSMUS.R:0154 full */
static int play(int n) {
    unsigned len;
    uint8_t *b = n > 0 ? block(songs, songs_len, n, &len) : NULL;
    if (!b) return -1;
    unsigned tt = be16(b + 2);
    if (tt + 18 > len) return -1;
    mus_vt = be16(b + 4);
    for (int i = 0; i < 9; i++) {
        Track *t = &mus[i];
        t->d = b; t->len = len; t->ptr = (int)be16(b + tt + 2 * i);
        init_track(t, i); t->fa &= 0x10; t->fb &= 0xA0; key_off(t);
    }
    memset(sync_flag, 0, sizeof sync_flag);
    opm(NULL, 0x19, 0); opm(NULL, 0x19, 0x80); opm(NULL, 0x0F, 0); noise = 0; tb = 0xC8; opm(NULL, 0x12, 0xC8);
    return 0;
}
/* @port BOSMUS.R:01E0 full  effects take FM channels 6 and 7 away from the music while they play */
static int effect(int n) {
    unsigned len;
    uint8_t *b = block(effects, effects_len, n, &len);
    if (!b) return -1;
    unsigned prio_at = be16(b + 6), tt = be16(b + 2) + 0x0C;
    if (prio_at + 2 > len || tt + 4 > len) return -1;
    unsigned prio = be16(b + prio_at);
    if (n_eff && prio < eff_prio) return 0;
    eff_prio = (uint16_t)prio; eff_vt = be16(b + 4);
    int active = 0;
    for (int i = 0; i < 2; i++) {
        Track *t = &eff[i], *m = &mus[6 + i];
        t->d = b; t->len = len; t->ptr = (int)be16(b + tt + 2 * i);
        if (rd(t, t->ptr) == 0xF1) {             /* this effect does not use the channel */
            if (m->fb & 0x80) { key_off(t); t->fb |= 0x80; m->fb |= 0x20; }
            continue;
        }
        init_track(t, 6 + i); t->fa = 0x10; t->fb = 0x40; key_off(t);
        m->fb = (uint8_t)((m->fb | 0x80) & ~0x20); active++;
    }
    n_eff = (uint8_t)active;
    ta = 0x80;
    opm(NULL, 0x10, 0x20); opm(NULL, 0x11, 0);
    return 0;
}
/* @port BOSMUS.R:00C8 full  reset: all keys off (0xB88), ADPCM stopped, tracks idle */
static void reset(void) {
    /* @port BOSMUS.R:0B88 full  all keys off */
    for (int ch = 0; ch < 8; ch++) opm(NULL, 0x08, ch);
    pcm_stop(); pcm_prio = 0;
    for (int i = 0; i < 9; i++) { mus[i].cnt = 1; mus[i].ptr = IDLE; mus[i].fb = 0; }
    for (int i = 0; i < 2; i++) { eff[i].cnt = 1; eff[i].ptr = IDLE; eff[i].fb = 0xC0; }
    eff_prio = 0; n_eff = 0;
}

void music_init(uint8_t *music, size_t music_len, uint8_t *efect, size_t efect_len) {
    songs = music; songs_len = music_len; effects = efect; effects_len = efect_len;
    memset(mus, 0, sizeof mus); memset(eff, 0, sizeof eff);
    for (int i = 0; i < 9; i++) { mus[i].idx = (uint8_t)i; mus[i].q = 8; mus[i].plast = 0xFFFF; mus[i].voice = -1; }
    for (int i = 0; i < 2; i++) { eff[i].idx = (uint8_t)i; eff[i].q = 8; eff[i].plast = 0xFFFF; eff[i].voice = -1; }
    memset(sync_flag, 0, sizeof sync_flag);
    r1b = noise = end_flag = pcm_busy = pcm_prio = 0; tb = 0xC8; ta = 0x80;
    reset();
}

/* @port BOSMUS.R:0004 full  TRAP #0 dispatcher: D0 high byte = command, low byte = argument */
int music_trap0(uint16_t d0) {
    int cmd = d0 >> 8, arg = d0 & 0xFF;
    switch (cmd) {
    case 0:
        if (!arg) { reset(); return 0; }
        if (!end_flag) return 0;
        end_flag = 0;
        return 0xFF;
    case 1: if (!arg) { stop(); return 0; } return play(arg);
    case 2: if (!arg) { stop(); return 0; } return effect(arg);      /* 0x62: 0200 stops the music, as 0100 */
    case 3: pcm_effect(arg); return 0;
    default: return -1;
    }
}
