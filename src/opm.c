/* YM2151 model: 8 channels x 4 operators, log-sine/exponential tables, hardware-style envelope generator,
   LFO, noise on channel 7. Written for this project from the chip's documented behaviour; it is not cycle exact
   (no operator pipeline delays, no DAC floating-point format, runs at the output rate instead of clock/64).

   @port BOSMUS.R:hw:OPM full  the chip itself */
#include "opm.h"
#ifdef OPM_VFPU
#include "psp/opm_vfpu.h"
#endif
#include <math.h>
#include <string.h>

enum { EG_ATTACK, EG_DECAY, EG_SUSTAIN, EG_RELEASE };
#define ATT_MAX 1023                       /* 10-bit attenuation, 0.09375 dB per step */

typedef struct {
    uint32_t phase, inc;                   /* top 10 bits of phase index the sine */
    int env, state;
    int am_mask, tl8;                      /* -1 / 0 from amsen, tl << 3: what op_out reads */
    uint8_t dt1, mul, tl, ks, ar, amsen, d1r, dt2, d2r, d1l, rr;
    uint8_t rt[4];                         /* cached rate_of() per envelope state, see refresh_rates() */
} Op;
typedef struct {
    Op op[4];                              /* register order: M1, M2, C1, C2 */
    uint8_t kc, kf, con, fb, pan, pms, ams;
    int fb1, fb2, pm;                      /* pm: LFO pitch offset the increments were computed with */
} Ch;

static Ch ch[8];
uint16_t opm_logsin[256], opm_exptab[256];      /* also read by opm_mips.S */
static uint32_t ftab[768];                 /* 20-bit phase increment * 16 of octave 7, per 1/64 semitone */
static uint32_t ratio;                     /* chip sample rate / output rate, 16.16 */
static uint32_t eg_frac, eg_step_q16, eg_cnt, lfo_acc, lfsr, noise_frac;
static uint8_t lfrq, amd, pmd, wave, lfo_hold, noise_en, nfrq, lfo_rnd;

static const uint8_t DT1[4][32] = {
    { 0 },
    { 0,0,0,0,1,1,1,1,1,1,1,1,2,2,2,2,2,3,3,3,4,4,4,5,5,6,6,7,8,8,8,8 },
    { 1,1,1,1,2,2,2,2,2,3,3,3,4,4,4,5,5,6,6,7,8,8,9,10,11,12,13,14,16,16,16,16 },
    { 2,2,2,2,2,3,3,3,4,4,4,5,5,6,6,7,8,8,9,10,11,12,13,14,16,17,19,20,22,22,22,22 },
};
static const uint8_t EG_INC[4][8] = {
    { 0,1,0,1,0,1,0,1 }, { 0,1,0,1,1,1,0,1 }, { 0,1,1,1,0,1,1,1 }, { 0,1,1,1,1,1,1,1 } };
static const uint8_t EG_FAST[4][8] = {
    { 1,1,1,1,1,1,1,1 }, { 1,1,1,2,1,1,1,2 }, { 1,2,1,2,1,2,1,2 }, { 1,2,2,2,1,2,2,2 } };

static int rate_of(const Ch *c, const Op *o, int r2) {      /* r2 = doubled 5-bit rate */
    if (!r2) return 0;
    int r = r2 + ((c->kc >> 2) >> (3 - o->ks));
    return r > 63 ? 63 : r;
}

/* the envelope rates only change when the rate registers or the key code are written: cached for the 14.7 kHz eg_tick */
static void refresh_rates(Ch *c) {
    for (int k = 0; k < 4; k++) {
        Op *o = &c->op[k];
        o->rt[EG_ATTACK] = (uint8_t)rate_of(c, o, o->ar * 2);
        o->rt[EG_DECAY] = (uint8_t)rate_of(c, o, o->d1r * 2);
        o->rt[EG_SUSTAIN] = (uint8_t)rate_of(c, o, o->d2r * 2);
        o->rt[EG_RELEASE] = (uint8_t)rate_of(c, o, o->rr * 4 + 2);
    }
}


#ifdef OPM_VFPU
/* Per-channel state of the float model (the envelope generator, LFO and registers are the shared code). */
static float vph[8][4], vfb1[8], vfb2[8];       /* phases in quarter-waves, feedback history */
static float vinca[8][4], vincb[8][4];          /* phase step: inca * vibrato + incb (DT1 does not follow vibrato) */
static float gain_tab[3072];                    /* 2^(-att/64), att = env + tl*8 + tremolo */
static float vib_tab[1025];                     /* 2^(pm/768), pm = -512..512 in 1/64 semitone */
#endif

static void update_inc(Ch *c) {
    static const uint8_t note[16] = { 0,1,2,3, 3,4,5,6, 6,7,8,9, 9,10,11,12 };   /* KC note code -> semitone */
    static const int dt2[4] = { 0, 384, 500, 608 };                              /* 0, 600, 781, 950 cents */
    int pitch = ((((c->kc >> 4) & 7) * 12 + note[c->kc & 15]) << 6) + c->kf + c->pm;
    for (int k = 0; k < 4; k++) {
        Op *o = &c->op[k];
        int p = pitch + dt2[o->dt2];
        if (p < 0) p = 0;
        if (p > 8 * 768 - 1) p = 8 * 768 - 1;
        int inc = (int)(ftab[p % 768] >> (7 - p / 768 + 4));
        int d = DT1[o->dt1 & 3][(c->kc >> 2) & 31];
        inc += (o->dt1 & 4) ? -d : d;
        if (inc < 0) inc = 0;
        uint32_t n = o->mul ? (uint32_t)inc * o->mul : (uint32_t)inc >> 1;
        o->inc = (uint32_t)((((uint64_t)n << 12) * ratio) >> 16);
    }
#ifdef OPM_VFPU
    {   /* the same increment as floats, split so the vibrato (2^(pm/768)) scales only the pitch part */
        int i = (int)(c - ch), base = (((c->kc >> 4) & 7) * 12 + note[c->kc & 15]) << 6;
        base += c->kf;
        for (int k = 0; k < 4; k++) {
            Op *o = &c->op[k];
            int p = base + dt2[o->dt2];
            if (p < 0) p = 0;
            if (p > 8 * 768 - 1) p = 8 * 768 - 1;
            float pf = ldexpf((float)ftab[p % 768], -(7 - p / 768 + 4));
            int d = DT1[o->dt1 & 3][(c->kc >> 2) & 31];
            float K = (o->mul ? (float)o->mul : 0.5f) * 4096.0f * ((float)ratio / 65536.0f) * 4.0f / 4294967296.0f;
            vinca[i][k] = pf * K; vincb[i][k] = ((o->dt1 & 4) ? -(float)d : (float)d) * K;
        }
    }
#endif
}

static void key(Ch *c, Op *o, int on) {
    if (on) {
        if (o->state != EG_RELEASE) return;
        o->state = EG_ATTACK; o->phase = 0;
#ifdef OPM_VFPU
        vph[c - ch][o - c->op] = 0.0f;
#endif
       
        if (rate_of(c, o, o->ar * 2) >= 62) { o->env = 0; o->state = EG_DECAY; }
    } else o->state = EG_RELEASE;
}

void opm_init(unsigned clock_hz, unsigned rate_hz) {
    const float pi = 3.14159265f;
    for (int i = 0; i < 256; i++) {
        opm_logsin[i] = (uint16_t)(-logf(sinf((i + 0.5f) * pi / 512.0f)) / logf(2.0f) * 256.0f + 0.5f);
        opm_exptab[i] = (uint16_t)(powf(2.0f, (255 - i) / 256.0f) * 1024.0f + 0.5f);
    }
    float fs = clock_hz / 64.0f;
    /* KC code for A is semitone 8 of the octave (the octave starts at C#); 440 Hz is A4 with a 3.579545 MHz clock */
    for (int i = 0; i < 768; i++) {
        float f = 440.0f * (clock_hz / 3579545.0f) * powf(2.0f, (i / 64.0f - 8.0f) / 12.0f + 3.0f);
        ftab[i] = (uint32_t)(f * 1048576.0f / fs * 16.0f + 0.5f);
    }
    ratio = (uint32_t)(fs / rate_hz * 65536.0f + 0.5f);
    eg_step_q16 = ratio / 3;                /* the envelope generator runs at a third of the sample rate */
    memset(ch, 0, sizeof ch);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 4; k++) { ch[i].op[k].env = ATT_MAX; ch[i].op[k].state = EG_RELEASE; }
    eg_frac = eg_cnt = lfo_acc = noise_frac = 0; lfsr = 1;
    lfrq = amd = pmd = wave = lfo_hold = noise_en = nfrq = lfo_rnd = 0;
#ifdef OPM_VFPU
    memset(vph, 0, sizeof vph); memset(vfb1, 0, sizeof vfb1); memset(vfb2, 0, sizeof vfb2);
    memset(vinca, 0, sizeof vinca); memset(vincb, 0, sizeof vincb);
    for (int i = 0; i < 3072; i++) gain_tab[i] = powf(2.0f, -i / 64.0f);
    for (int i = 0; i < 1025; i++) vib_tab[i] = powf(2.0f, (i - 512) / 768.0f);
#endif
}

/* Who plays an FM channel: channels 0..5 are always the music, 6 and 7 are lent to the effects (music.c, 0x1E0), so
   whoever wrote a channel last owns it. Nominal levels: music x0.6875, effects x0.8125; the sliders scale them (50 = 1.0). */
static uint8_t owner[8];                          /* 0 music, 1 effect */
static float gain_f[2] = { 11.0f / 16.0f, 13.0f / 16.0f };
static int gain_q[2] = { 176, 208 };              /* the same in Q8 for the integer core */
void opm_set_volume(int music, int sfx) {
    gain_f[0] = 11.0f / 16.0f * music / 50.0f; gain_f[1] = 13.0f / 16.0f * sfx / 50.0f;
    gain_q[0] = 11 * 16 * music / 50; gain_q[1] = 13 * 16 * sfx / 50;
}

void opm_write(int reg, int val, int sfx) {
    reg &= 255; val &= 255;
    if (reg >= 0x20) owner[reg & 7] = (uint8_t)sfx;
    else if (reg == 0x08) owner[val & 7] = (uint8_t)sfx;
    if (reg >= 0x40) {
        Ch *c = &ch[reg & 7];
        Op *o = &c->op[(reg >> 3) & 3];
        switch (reg >> 5) {
        case 2: o->dt1 = (val >> 4) & 7; o->mul = val & 15; update_inc(c); break;
        case 3: o->tl = val & 127; o->tl8 = o->tl << 3; break;
        case 4: o->ks = val >> 6; o->ar = val & 31; refresh_rates(c); break;
        case 5: o->amsen = val >> 7; o->am_mask = o->amsen ? -1 : 0; o->d1r = val & 31; refresh_rates(c); break;
        case 6: o->dt2 = val >> 6; o->d2r = val & 31; update_inc(c); refresh_rates(c); break;
        default: o->d1l = val >> 4; o->rr = val & 15; refresh_rates(c); break;
        }
        return;
    }
    if (reg >= 0x20) {
        Ch *c = &ch[reg & 7];
        switch (reg & 0x38) {
        case 0x20: c->pan = val >> 6; c->fb = (val >> 3) & 7; c->con = val & 7; break;   /* pan bit0 L, bit1 R */
        case 0x28: c->kc = val & 127; update_inc(c); refresh_rates(c); break;
        case 0x30: c->kf = val >> 2; update_inc(c); break;
        default:   c->pms = (val >> 4) & 7; c->ams = val & 3; break;
        }
        return;
    }
    switch (reg) {
    case 0x01: lfo_hold = val & 2; if (lfo_hold) lfo_acc = 0; break;
    case 0x08: {
        Ch *c = &ch[val & 7];                 /* bits 3..6 = M1, C1, M2, C2 */
        key(c, &c->op[0], val & 0x08); key(c, &c->op[2], val & 0x10);
        key(c, &c->op[1], val & 0x20); key(c, &c->op[3], val & 0x40);
        break; }
    case 0x0F: noise_en = val >> 7; nfrq = val & 31; break;
    case 0x18: lfrq = (uint8_t)val; break;
    case 0x19: if (val & 0x80) pmd = val & 127; else amd = (uint8_t)val; break;
    case 0x1B: wave = val & 3; break;
    default: break;                           /* timers (0x10-0x14) are run by audio.c */
    }
}

static void eg_tick(void) {
    eg_cnt++;
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 4; k++) {
            Ch *c = &ch[i];
            Op *o = &c->op[k];
            if (o->state == EG_RELEASE && o->env >= ATT_MAX) continue;   /* silent: nothing can change */
            if (o->state == EG_ATTACK && o->env == 0) o->state = EG_DECAY;
            if (o->state == EG_DECAY && o->env >= (o->d1l == 15 ? 31 * 32 : o->d1l * 32)) o->state = EG_SUSTAIN;
            int r = o->rt[o->state];
            if (r < 2) continue;
            int shift = r >> 2, s = shift < 11 ? 11 - shift : 0, inc;
            if (eg_cnt & ((1u << s) - 1)) continue;
            int idx = (eg_cnt >> s) & 7;
            if (r < 48) inc = EG_INC[r & 3][idx];
            else inc = r >= 60 ? 8 : EG_FAST[r & 3][idx] << (shift - 12);
            if (o->state == EG_ATTACK) {
                if (r < 62) o->env += (~o->env * inc) >> 4;
                if (o->env < 0) o->env = 0;
            } else {
                o->env += inc;
                if (o->env > ATT_MAX) o->env = ATT_MAX;
            }
        }
}

static inline int op_out(const Op *o, int mod, int am) {
    int att = o->env + o->tl8 + (am & o->am_mask);
    if (att >= 832) return 0;                  /* below the 13-bit output */
    unsigned p = ((o->phase >> 22) + (unsigned)mod) & 1023, q = p & 255;
    if (p & 256) q ^= 255;
    unsigned a = opm_logsin[q] + ((unsigned)att << 2), s = a >> 8;
    int v = s < 14 ? (int)(((unsigned)opm_exptab[a & 255] << 2) >> s) : 0;
    return (p & 512) ? -v : v;
}

static int noise_sign = 1;
/* channel 7 with noise on: C2 outputs +-(inverted envelope) instead of its sine */
static inline int noise_out(const Op *o) {
    int att = o->env + o->tl8;
    return att >= ATT_MAX ? 0 : noise_sign * ((ATT_MAX - att) << 1);
}

#ifndef OPM_VFPU                           /* the PSP build runs all 8 channels on the VFPU instead (src/psp/opm_vfpu.c) */
static int channel_out(Ch *c, int am, int noise) {
    Op *m1 = &c->op[0], *m2 = &c->op[1], *c1 = &c->op[2], *c2 = &c->op[3];
    int a = op_out(m1, c->fb ? (c->fb1 + c->fb2) >> (10 - c->fb) : 0, am), x, y, out;
    c->fb2 = c->fb1; c->fb1 = a;
#define OP(o, m) op_out(o, (m) >> 1, am)
#define LAST(m) (noise ? noise_out(c2) : OP(c2, m))
    switch (c->con) {
    case 0: x = OP(c1, a); y = OP(m2, x); out = LAST(y); break;
    case 1: x = OP(c1, 0); y = OP(m2, a + x); out = LAST(y); break;
    case 2: x = OP(c1, 0); y = OP(m2, x); out = LAST(a + y); break;
    case 3: x = OP(c1, a); y = OP(m2, 0); out = LAST(x + y); break;
    case 4: out = OP(c1, a); x = OP(m2, 0); out += LAST(x); break;
    case 5: out = OP(c1, a) + OP(m2, a); out += LAST(a); break;
    case 6: out = OP(c1, a) + OP(m2, 0); out += LAST(0); break;
    default: out = a + OP(c1, 0) + OP(m2, 0); out += LAST(0); break;
    }
#undef OP
#undef LAST
    for (int k = 0; k < 4; k++) c->op[k].phase += c->op[k].inc;
    return out;
}
#endif

static const int pm_depth[8] = { 0, 3, 6, 13, 32, 64, 256, 448 };  /* 5..700 cents in 1/64 semitone */

static void lfo_shape(int *am_out, int *pm_out) {
    int p = lfo_acc >> 22, am, pm;
    switch (wave) {
    case 0: am = 255 - p; pm = p < 128 ? p : p - 256; break;
    case 1: am = p < 128 ? 255 : 0; pm = p < 128 ? 127 : -128; break;
    case 2: am = p < 128 ? 255 - 2 * p : 2 * p - 256;
            pm = p < 64 ? 2 * p : p < 192 ? 255 - 2 * p : 2 * p - 512; break;
    default: am = lfo_rnd; pm = lfo_rnd - 128; break;
    }
    *am_out = (am * amd) >> 7;
    *pm_out = pm * pmd / 128;
}

#ifdef OPM_VFPU
/* PSP: samples are rendered in runs of RUN. Envelopes, LFO, volumes and pitch are updated once per run (0.36 ms), only
   the channels that can be heard are packed into groups of 4, and opm_vfpu_run does the per-sample work. */
#define RUN 16

static void render_run(int32_t *lr, int n) {
    /* modulation weights wxa wya wyx wza wzx wzy and carrier weights oa ox oy oz per connection (A=M1 X=C1 Y=M2 Z=C2) */
    static const float con_w[8][10] = {
        { 1,0,1,0,0,1, 0,0,0,1 }, { 0,1,1,0,0,1, 0,0,0,1 }, { 0,0,1,1,0,1, 0,0,0,1 }, { 1,0,0,0,1,1, 0,0,0,1 },
        { 1,0,0,0,0,1, 0,1,0,1 }, { 1,1,0,1,0,0, 0,1,1,1 }, { 1,0,0,0,0,0, 0,1,1,1 }, { 0,0,0,0,0,0, 1,1,1,1 } };
    static const uint8_t carriers[8] = { 8, 8, 8, 8, 0xC, 0xE, 0xE, 0xF };          /* bit k = operator index k */
    static const float fb_k[8] = { 0, 1 / 16.f, 1 / 8.f, 1 / 4.f, 1 / 2.f, 1, 2, 4 };   /* 2^(fb-5) */
    static OpmGroup grp[2];
    static float out[2][RUN * 2], c2[2][RUN * 4] __attribute__((aligned(16)));

    for (eg_frac += eg_step_q16 * (uint32_t)n; eg_frac >= 65536; eg_frac -= 65536) eg_tick();
    if (!lfo_hold) {
        uint32_t lfo_inc = (uint32_t)(((uint64_t)((16u | (lfrq & 15)) << (lfrq >> 4)) * ratio) >> 16);
        uint32_t prev = lfo_acc;
        lfo_acc = (lfo_acc + lfo_inc * (uint32_t)n) & 0x3FFFFFFF;
        if ((prev ^ lfo_acc) >> 22) lfo_rnd = (uint8_t)(lfsr >> 3);
    }
    int am, pm;
    lfo_shape(&am, &pm);

    int list[8], count = 0;
    for (int i = 0; i < 8; i++) {
        const Ch *c = &ch[i];
        int heard = 0;
        for (int k = 0; k < 4; k++)
            if ((carriers[c->con] >> k) & 1) heard |= c->op[k].env + c->op[k].tl8 < 832;
        if (heard && c->pan) list[count++] = i;
        else vfb1[i] = vfb2[i] = 0.0f;
    }

    int groups = (count + 3) / 4, noise_group = -1, noise_lane = 0;
    for (int g = 0; g < groups; g++) {
        int lanes = count - 4 * g > 4 ? 4 : count - 4 * g;
        memset(&grp[g], 0, sizeof grp[g]);
        for (int j = 0; j < lanes; j++) {
            int i = list[4 * g + j];
            const Ch *c = &ch[i];
            int vib = c->pms ? pm * pm_depth[c->pms] / 127 : 0;
            if (vib < -512) vib = -512;
            if (vib > 512) vib = 512;
            int trem = c->ams ? am << (c->ams - 1) : 0;
            for (int k = 0; k < 4; k++) {
                const Op *o = &c->op[k];
                grp[g].r[G_PH + k][j] = vph[i][k];
                grp[g].r[G_INC + k][j] = vinca[i][k] * vib_tab[vib + 512] + vincb[i][k];
                grp[g].r[G_GAIN + k][j] = gain_tab[o->env + o->tl8 + (trem & o->am_mask)];
            }
            grp[g].r[G_FB1][j] = vfb1[i]; grp[g].r[G_FB2][j] = vfb2[i]; grp[g].r[G_FBS][j] = fb_k[c->fb & 7];
            for (int w = 0; w < 6; w++) grp[g].r[G_WXA + w][j] = con_w[c->con][w] * 16.0f;
            for (int w = 0; w < 4; w++) grp[g].r[G_OA + w][j] = con_w[c->con][6 + w];
            float gf = gain_f[owner[i]];
            grp[g].r[G_PANL][j] = (float)(c->pan & 1) * gf; grp[g].r[G_PANR][j] = (float)((c->pan >> 1) & 1) * gf;
            if (i == 7) { noise_group = g; noise_lane = j; }
        }
    }
    if (groups == 2) opm_vfpu_run2(&grp[0], &grp[1], out[0], c2[0], out[1], c2[1], n);
    else if (groups == 1) opm_vfpu_run(&grp[0], out[0], c2[0], n);
    for (int g = 0; g < groups; g++) {
        int lanes = count - 4 * g > 4 ? 4 : count - 4 * g;
        for (int j = 0; j < lanes; j++) {
            int i = list[4 * g + j];
            for (int k = 0; k < 4; k++) { float p = grp[g].r[G_PH + k][j], q = p * 0.25f; int iq = (int)q; if ((float)iq > q) iq--;   /* floor without the library call */
                vph[i][k] = p - 4.0f * (float)iq; }
            vfb1[i] = grp[g].r[G_FB1][j]; vfb2[i] = grp[g].r[G_FB2][j];
        }
    }

    if (noise_en) {                              /* channel 7: C2 outputs the noise instead of its sine */
        uint32_t noise_step = (ratio * 2) / (32 - (nfrq > 30 ? 30 : nfrq));
        int att = ch[7].op[3].env + ch[7].op[3].tl8;
        float level = att >= ATT_MAX ? 0.0f : (float)((ATT_MAX - att) << 1) * (1.0f / 8192.0f);
        for (int t = 0; t < n; t++) {
            for (noise_frac += noise_step; noise_frac >= 65536; noise_frac -= 65536)
                lfsr = (lfsr >> 1) | (((lfsr ^ (lfsr >> 3)) & 1) << 16);
            if (noise_group < 0) continue;
            float d = (((lfsr & 1) ? level : -level) - c2[noise_group][4 * t + noise_lane]) * con_w[ch[7].con][9] * gain_f[owner[7]];
            if (ch[7].pan & 1) out[noise_group][2 * t] += d;
            if (ch[7].pan & 2) out[noise_group][2 * t + 1] += d;
        }
    }

    for (int t = 0; t < 2 * n; t++) {
        float v = 0.0f;
        for (int g = 0; g < groups; g++) v += out[g][t];
        lr[t] = (int32_t)(v * 8192.0f);
    }
}

void opm_render(int32_t *lr, int frames) {
    while (frames > 0) {
        int n = frames < RUN ? frames : RUN;
        render_run(lr, n);
        lr += 2 * n; frames -= n;
    }
}
#else
void opm_render(int32_t *lr, int frames) {
    uint32_t lfo_inc = (uint32_t)(((uint64_t)((16u | (lfrq & 15)) << (lfrq >> 4)) * ratio) >> 16);
    uint32_t noise_step = (ratio * 2) / (32 - (nfrq > 30 ? 30 : nfrq));
    for (int n = 0; n < frames; n++) {
        for (eg_frac += eg_step_q16; eg_frac >= 65536; eg_frac -= 65536) eg_tick();
        if (!lfo_hold) {
            uint32_t prev = lfo_acc;
            lfo_acc = (lfo_acc + lfo_inc) & 0x3FFFFFFF;
            if ((prev ^ lfo_acc) >> 22) lfo_rnd = (uint8_t)(lfsr >> 3);
        }
        if (noise_en) {                                  /* the noise generator is only heard on channel 7 with noise on */
            for (noise_frac += noise_step; noise_frac >= 65536; noise_frac -= 65536)
                lfsr = (lfsr >> 1) | (((lfsr ^ (lfsr >> 3)) & 1) << 16);
            noise_sign = (lfsr & 1) ? 1 : -1;
        }
        int am, pm;
        lfo_shape(&am, &pm);
        int32_t l = 0, r = 0;
        for (int i = 0; i < 8; i++) {
            Ch *c = &ch[i];
            int want = c->pms ? pm * pm_depth[c->pms] / 127 : 0;
            if (want != c->pm) { c->pm = want; update_inc(c); }
            if (c->op[0].state == EG_RELEASE && c->op[1].state == EG_RELEASE && c->op[2].state == EG_RELEASE &&
                c->op[3].state == EG_RELEASE && c->op[0].env >= 832 && c->op[1].env >= 832 &&
                c->op[2].env >= 832 && c->op[3].env >= 832) continue;
            int v = channel_out(c, c->ams ? am << (c->ams - 1) : 0, i == 7 && noise_en);
            v = v * gain_q[owner[i]] >> 8;
            if (c->pan & 1) l += v;
            if (c->pan & 2) r += v;
        }
        lr[2 * n] = l; lr[2 * n + 1] = r;
    }
}
#endif
