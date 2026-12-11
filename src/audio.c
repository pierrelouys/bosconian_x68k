/* Mixer and hardware side of the sound driver: YM2151 timers, MSM6258 + DMA playback.

   @port asset:ADPCM.DAT full
   @port asset:pcmef.dat full
   @port BOSMUS.R:03B0 full  YM2151 timer interrupt: A = effects, B = music, A first when both are due
   @port BOSMUS.R:0422 full  timer reload / flag reset (periods below)
   @port BOSMUS.R:0C24 full  ADPCM clock, divider and pan selection
   @port BOSMUS.R:hw:ADPCM full  MSM6258 decoder and rates
   @port BOSMUS.R:hw:DMAC partial  only what ADPCM playback needs
   @port BOSMUS.R:hw:PPI partial  ADPCM rate/pan bits */
#include "audio.h"
#include "music.h"
#include "opm.h"
#include "perf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OPM_CLOCK 4000000
#define CHUNK 256
#define BANK_HDR 0x2E                       /* sample table: 96 x { u32 offset, u8 0, u8 name_len, u16 data_len } */
#define SLOTS 96
#define QUEUE 16

typedef struct { int16_t *pcm; int len; } Sample;
static Sample bank[2][SLOTS];
static uint8_t *music_dat, *efect_dat;

/* ADPCM: bank 0 (ADPCM.DAT) is the drums the music sequencer keys (follow the music slider, x0.85 like the FM music), bank 1
   (pcmef.dat) is the ADPCM effects (sfx slider). FM: per channel by who plays it, see opm.c. Q8, 50 -> nominal. */
static volatile int gain_bank[2] = { 217, 256 };
static int voice_bank;
void audio_set_volume(int music, int sfx) {
    gain_bank[0] = music * 217 / 50; gain_bank[1] = sfx * 256 / 50;
    opm_set_volume(music, sfx);
}

static const int16_t *voice_pcm;            /* playing ADPCM sample, NULL = DMA idle */
static int voice_len, voice_pan;
static uint32_t voice_pos, voice_frac, voice_step;   /* integer position + 16-bit fraction */

static int64_t left_a, left_b;              /* time to the next timer overflow, in OPM clocks * AUDIO_RATE */
static volatile uint16_t queue[QUEUE];
static volatile unsigned q_head, q_tail;
#define BARRIER() __asm__ volatile("" ::: "memory")   /* single producer / single consumer; PSP and x86 */

/* ---- hardware used by music.c ---- */
void hw_opm_write(int reg, int val, int sfx) { opm_write(reg, val, sfx); }
int hw_adpcm_len(int b, int i) { return i >= 0 && i < SLOTS ? bank[b][i].len : 0; }
void hw_adpcm_stop(void) { voice_pcm = NULL; }
void hw_adpcm_start(int b, int i, int rate, int pan) {
    static const int div[3] = { 1024, 768, 512 };
    if (!hw_adpcm_len(b, i)) return;
    unsigned clock = 4000000;
    if (rate >= 2) { clock = 8000000; rate -= 2; }
    if (rate > 2) rate = 2;
    voice_step = (uint32_t)(((uint64_t)clock << 16) / ((uint64_t)div[rate] * AUDIO_RATE));
    voice_bank = b; voice_pcm = bank[b][i].pcm; voice_len = bank[b][i].len; voice_pos = voice_frac = 0; voice_pan = pan;
}

/* MSM6258: 4-bit OKI ADPCM, 12-bit signal, LOW nibble first. The decoder restarts for every sample, so all
   samples are decoded once at load time (high-nibble-first gives a drifting DC offset, checked on all samples). */
static void decode(const uint8_t *in, int bytes, int16_t *out) {
    static const int16_t step[49] = { 16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,
        173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552 };
    static const int8_t move[8] = { -1,-1,-1,-1,2,4,6,8 };
    int x = 0, s = 0;
    for (int i = 0; i < bytes * 2; i++) {
        int n = (i & 1) ? in[i >> 1] >> 4 : in[i >> 1] & 15;
        int st = step[s], d = st >> 3;
        if (n & 1) d += st >> 2;
        if (n & 2) d += st >> 1;
        if (n & 4) d += st;
        x += (n & 8) ? -d : d;
        if (x > 2047) x = 2047; else if (x < -2048) x = -2048;
        out[i] = (int16_t)(x * 16);
        s += move[n & 7];
        if (s < 0) s = 0; else if (s > 48) s = 48;
    }
}

/* @port BOSMUS.R:009E full  skip the bank header (fixed length) */
static int load_bank(Disk *d, const char *name, Sample *out) {
    size_t sz;
    uint8_t *p = dim_read(d, name, &sz);
    if (!p || sz < BANK_HDR + SLOTS * 8) { fprintf(stderr, "missing %s on disk image\n", name); free(p); return -1; }
    for (int i = 0; i < SLOTS; i++) {
        const uint8_t *e = p + BANK_HDR + i * 8;
        size_t off = ((size_t)e[0] << 24) | ((size_t)e[1] << 16) | ((size_t)e[2] << 8) | e[3];
        size_t skip = ((size_t)e[4] << 8) | e[5], len = ((size_t)e[6] << 8) | e[7];
        if (!off || !len || off + skip >= sz) continue;
        if (off + skip + len > sz) len = sz - off - skip;      /* the last entry of each file is truncated */
        out[i].pcm = malloc(len * 2 * sizeof(int16_t));
        if (!out[i].pcm) { free(p); return -1; }
        decode(p + off + skip, (int)len, out[i].pcm);
        out[i].len = (int)len * 2;
    }
    free(p);
    return 0;
}

int audio_init(Disk *d) {
    size_t ms, es;
    music_dat = dim_read(d, "music.DAT", &ms);
    efect_dat = dim_read(d, "efect.DAT", &es);
    if (!music_dat || !efect_dat) { fprintf(stderr, "missing music.DAT / efect.DAT on disk image\n"); return -1; }
    if (load_bank(d, "ADPCM.DAT", bank[0]) || load_bank(d, "pcmef.dat", bank[1])) return -1;
    opm_init(OPM_CLOCK, AUDIO_RATE);
    music_init(music_dat, ms, efect_dat, es);
    left_a = (int64_t)64 * (1024 - music_timer_a()) * AUDIO_RATE;
    left_b = (int64_t)1024 * (256 - music_timer_b()) * AUDIO_RATE;
    q_head = q_tail = 0;
    return 0;
}

void audio_trap0(uint16_t d0) {
    unsigned h = q_head, next = (h + 1) % QUEUE;
    if (next == q_tail) return;                 /* full: drop (the audio device is not running) */
    queue[h] = d0;
    BARRIER();
    q_head = next;
}

static void mix(int16_t *out, int frames) {
    int32_t fm[CHUNK * 2];
    uint64_t t0 = perf_clock_us();
    opm_render(fm, frames);
    uint64_t t1 = perf_clock_us();
    for (int n = 0; n < frames; n++) {
        int gs = gain_bank[voice_bank];
        int32_t l = fm[2 * n], r = fm[2 * n + 1];             /* FM already scaled per channel (music x0.69, was 0.81; effects x0.81) */
        if (voice_pcm) {
            int a = voice_pcm[voice_pos];
            int b = voice_pos + 1 < (uint32_t)voice_len ? voice_pcm[voice_pos + 1] : a;
            int v = ((a + (((b - a) * (int)(voice_frac >> 2)) >> 14)) >> 1) * gs >> 8;   /* FM/ADPCM balance: by choice */
            if (voice_pan & 1) l += v;
            if (voice_pan & 2) r += v;
            voice_frac += voice_step;
            voice_pos += voice_frac >> 16; voice_frac &= 0xFFFF;
            if (voice_pos >= (uint32_t)voice_len) { voice_pcm = NULL; music_adpcm_end(); }
        }
        out[2 * n] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        out[2 * n + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
    perf_audio_part(PA_OPM, (uint32_t)(t1 - t0)); perf_audio_part(PA_MIX, (uint32_t)(perf_clock_us() - t1));
}

void audio_render(int16_t *out, int frames) {
    uint64_t tq = perf_clock_us();
    while (q_tail != q_head) {
        BARRIER();
        music_trap0(queue[q_tail]);
        q_tail = (q_tail + 1) % QUEUE;
    }
    perf_audio_part(PA_TRAP, (uint32_t)(perf_clock_us() - tq));
    while (frames > 0) {
        int64_t next = left_a < left_b ? left_a : left_b;
        int n = (int)((next + OPM_CLOCK - 1) / OPM_CLOCK);
        if (n < 1) n = 1;
        if (n > frames) n = frames;
        if (n > CHUNK) n = CHUNK;
        mix(out, n); perf_audio_chunk(n);
        out += 2 * n; frames -= n;
        left_a -= (int64_t)n * OPM_CLOCK;
        left_b -= (int64_t)n * OPM_CLOCK;
        /* timer A: 64 * (1024 - CLKA) clocks, timer B: 1024 * (256 - CLKB) clocks */
        if (left_a <= 0) { uint64_t tf = perf_clock_us(); music_tick_effects(); perf_audio_part(PA_FX, (uint32_t)(perf_clock_us() - tf)); left_a += (int64_t)64 * (1024 - music_timer_a()) * AUDIO_RATE; }
        if (left_b <= 0) { uint64_t tm = perf_clock_us(); music_tick_music(); perf_audio_part(PA_MUSIC, (uint32_t)(perf_clock_us() - tm)); left_b += (int64_t)1024 * (256 - music_timer_b()) * AUDIO_RATE; }
    }
}

void audio_shutdown(void) {
    voice_pcm = NULL;
    for (int b = 0; b < 2; b++)
        for (int i = 0; i < SLOTS; i++) { free(bank[b][i].pcm); bank[b][i].pcm = NULL; bank[b][i].len = 0; }
    free(music_dat); free(efect_dat); music_dat = efect_dat = NULL;
}
