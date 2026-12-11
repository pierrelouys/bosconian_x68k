/* Every microsecond between two log lines is charged to exactly one component (perf_mark charges the time since the
   previous mark), so the components add up to the total by construction. Printed values are in 0.01 ms, rounded so
   that their printed sum is exactly the printed total. */
#include "perf.h"
#include <stdio.h>
#include <string.h>

#define PERF_NAME(n) #n,
static const char *const name[P_COUNT] = { PERF_LIST(PERF_NAME) };
static FILE *fp;
static uint64_t t0, win, last, us[P_COUNT];
static unsigned frames;
static volatile uint32_t audio_us;                       /* only ever added to by the audio thread */
static uint32_t audio_seen;
static int echo;                                         /* 1 = lines also go to stdout (psplink terminal) */
void perf_echo(int on) { echo = on; }
static volatile uint32_t part_us[PA_COUNT], chunk_n, chunk_samples;
void perf_audio_part(int part, uint32_t us_) { part_us[part] += us_; }
void perf_audio_chunk(int samples) { chunk_n++; chunk_samples += (uint32_t)samples; }

void perf_init(const char *path, const char *info) {
    fp = fopen(path, "w");
    t0 = win = last = perf_clock_us();
    if (fp) { fprintf(fp, "[%8.3f] [BOS-PERF] start %s\n", 0.0, info); fflush(fp); if (echo) printf("[%8.3f] [BOS-PERF] start %s\n", 0.0, info); }
}

void perf_mark(int c) { uint64_t n = perf_clock_us(); us[c] += n - last; last = n; }

void perf_audio(uint32_t us_) { audio_us += us_; }

void perf_note(const char *msg) {
    if (!fp) return;
    fprintf(fp, "[%8.3f] %s\n", (perf_clock_us() - t0) / 1e6, msg);
    if (echo) printf("[%8.3f] %s\n", (perf_clock_us() - t0) / 1e6, msg);
    fflush(fp);
}

void perf_frame(void) {
    perf_mark(P_other);
    frames++;
    if (!fp || last - win < 1000000) return;
    uint64_t sum = last - win, d = 10ull * frames;       /* d us of one frame-sum = 0.01 ms per frame */
    unsigned q[P_COUNT], tot = (unsigned)((sum + d / 2) / d), have = 0, i;
    int64_t r[P_COUNT];
    for (i = 0; i < P_COUNT; i++) { q[i] = (unsigned)(us[i] / d); r[i] = (int64_t)(us[i] % d); have += q[i]; }
    for (; have < tot; have++) {                          /* largest remainder gets the missing 0.01 ms */
        int b = 0;
        for (i = 1; i < P_COUNT; i++) if (r[i] > r[b]) b = i;
        q[b]++; r[b] = -1;
    }
    char ln[768]; int o = 0;
    o += snprintf(ln + o, sizeof ln - o, "[%8.3f] [BOS-PERF] t=%us fps=%.1f | ms/frame: total=%u.%02u", (last - t0) / 1e6,
            (unsigned)((last - t0) / 1000000), frames * 1e6 / sum, tot / 100, tot % 100);
    for (i = 0; i < P_COUNT; i++) o += snprintf(ln + o, sizeof ln - o, " %s=%u.%02u", name[i], q[i] / 100, q[i] % 100);
    uint32_t au = audio_us - audio_seen;
    audio_seen += au;
    o += snprintf(ln + o, sizeof ln - o, " | audio_thread=%.2f [opm=%.2f mix=%.2f fx_tick=%.2f music_tick=%.2f trap=%.2f chunks/frame=%.1f samples/chunk=%.1f]\n", au / 1000.0 / frames,
            part_us[PA_OPM] / 1000.0 / frames, part_us[PA_MIX] / 1000.0 / frames, part_us[PA_FX] / 1000.0 / frames,
            part_us[PA_MUSIC] / 1000.0 / frames, part_us[PA_TRAP] / 1000.0 / frames, (double)chunk_n / frames,
            chunk_n ? (double)chunk_samples / chunk_n : 0.0);
    fputs(ln, fp);
    if (echo) { fputs(ln, stdout); fflush(stdout); }     /* PSPLINK terminal */
    memset((void *)part_us, 0, sizeof part_us); chunk_n = chunk_samples = 0;
    fflush(fp);
    memset(us, 0, sizeof us); frames = 0; win = last;
    perf_mark(P_log);                                     /* the write above belongs to the next window */
}
