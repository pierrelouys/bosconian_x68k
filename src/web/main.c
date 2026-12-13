/* Browser front-end (WebAssembly, WASI "reactor"): no SDL, no Emscripten, no threads. web/bosconian.js owns the page: it loads this module, passes the
   disk image in, calls bos_frame() from requestAnimationFrame and bos_audio_mix() from a ScriptProcessor, and draws the RGBA picture to a canvas.
   Same engine and same software compositor (src/sdl/title_sw.c) as the SDL build; only the loop, the input and the audio device differ.
   Built by `bash build.sh web` (no CMake, no Makefile: one clang command line, see build.sh).
   @port BOSC.X:C708 full  wait for vblank: the same fixed-rate tick as the SDL build, driven by bos_frame()'s clock
   @port BOSC.X:0000 full  program entry: bos_start() / bos_frame()
   @port BOSC.X:iocs:6C partial  VDISPST: fixed 55.46 Hz tick stands in for the vblank interrupt
   @port BOSC.X:iocs:10 partial  CRTMOD: fixed 256x256 picture, lines 24..231 shown */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../audio.h"
#include "../dim.h"
#include "../perf.h"
#include "../score.h"
#include "../settings.h"
#include "../sdl/title_sw.h"

#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
#define EXPORT(n) __attribute__((export_name(n)))

/* hi-score: 7 bytes in the page's localStorage (the browser has no files; score.c calls these when BOS_WEB is defined) */
IMPORT("js_hi_load") int js_hi_load(unsigned char *b7);          /* 1 = found */
IMPORT("js_hi_save") void js_hi_save(const unsigned char *b7);
int web_hi_load(unsigned char *b7) { return js_hi_load(b7); }
void web_hi_save(const unsigned char *b7) { js_hi_save(b7); }

/* The panel records at 0xD201 fill BG rows 0..2 and 29..31 with solid black: the picture is lines 24..231 of the 256x256 mode (as in src/sdl/main.c). */
#define VIEW_Y 24
#define VIEW_H 208
#define FRAME_MS (1000.0 / 55.46)         /* X68000 15 kHz 256x256 refresh */
#define AUDIO_MAX 4096                    /* frames per bos_audio_mix call */

static uint32_t fb[SCR_W * SCR_H];        /* XRGB from title_render */
static uint32_t rgba[SCR_W * VIEW_H];     /* what the canvas wants: bytes R,G,B,A */
static int16_t abuf[AUDIO_MAX * 2];
static Disk *disk;
static int started;
static double acc, last;

uint64_t perf_clock_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

/* wasi-libc has no time zones (no tzset, localtime = UTC). The title's greetings and the debug log read localtime(), so this replaces it
   (the linker prefers it over libc's) with UTC plus the offset the page passed to bos_start. */
static long tz_east_s;
struct tm *localtime(const time_t *t) {
    time_t l = *t + tz_east_s;
    return gmtime(&l);
}

/* Only used when the module is linked as a WASI command (build.sh falls back to that when the toolchain has no reactor start file). */
int main(void) { return 0; }

EXPORT("bos_alloc") void *bos_alloc(unsigned n) { return malloc(n ? n : 1); }

/* dim = the disk image, malloc'd through bos_alloc (this takes it over). east_min = minutes the browser's clock is east of UTC: the title's
   date / 02:xx greetings (0xA1B6 / 0xA1DA) read the local time, see localtime() above. Returns 0, or 1 = not a disk image, 2 = a file is
   missing on it (the reason is on stderr), 3 = sound data missing. */
EXPORT("bos_start") int bos_start(unsigned char *dim, unsigned len, int east_min) {
    tz_east_s = east_min * 60;
    if (started) return 0;
    disk = dim_open_mem(dim, len);
    if (!disk) return 1;
    if (title_init(disk) != 0) return 2;
    if (audio_init(disk) != 0) return 3;
    started = 1;
    return 0;
}

/* One display frame. now_ms = performance.now(), input = TI_* bits. Runs as many game ticks as the clock owes (like the SDL loop), draws the
   scene, and returns the RGBA picture (SCR_W x VIEW_H pixels, see bos_fb). */
EXPORT("bos_frame") void bos_frame(double now_ms, unsigned input) {
    if (!started) return;
    title_input(input);
    if (last == 0) last = now_ms;
    acc += now_ms - last; last = now_ms;
    if (acc > 250) acc = 250;                          /* tab was in the background: no catch-up burst */
    while (acc >= FRAME_MS) { title_update(); acc -= FRAME_MS; }
    title_render(fb);
    const uint32_t *s = fb + VIEW_Y * SCR_W;
    for (int i = 0; i < SCR_W * VIEW_H; i++) {
        uint32_t c = s[i];                              /* 0xFFRRGGBB */
        rgba[i] = 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
    }
}
EXPORT("bos_fb") const void *bos_fb(void) { return rgba; }

/* Sound: the page pulls interleaved S16 stereo at bos_audio_rate() in blocks of at most AUDIO_MAX frames. */
EXPORT("bos_audio_rate") int bos_audio_rate(void) { return AUDIO_RATE; }
EXPORT("bos_audio_buf") const void *bos_audio_buf(void) { return abuf; }
EXPORT("bos_audio_mix") void bos_audio_mix(int frames) {
    if (frames > AUDIO_MAX) frames = AUDIO_MAX;
    if (!started || frames <= 0) { memset(abuf, 0, sizeof abuf); return; }
    audio_render(abuf, frames);
}

/* The page calls this when it is being closed or hidden: writes the hi-score if it changed since the last save. */
EXPORT("bos_flush") void bos_flush(void) { if (started) score_save(); }
