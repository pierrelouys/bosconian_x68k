#include "soundtest.h"
#include "audio.h"
#include "perf.h"
#include <stdio.h>

static int step(int v, int d, int n) { return (v + d + n) % n; }

void soundtest_input(unsigned held) {
    static unsigned prev;
    static int song = 0, fx = 0, pcm = 0;      /* 0 = nothing selected yet */
    unsigned hit = held & ~prev;
    prev = held;
    uint16_t d0;
    if (hit & (ST_SONG_PREV | ST_SONG_NEXT)) { song = step(song, hit & ST_SONG_NEXT ? 1 : -1, 27); if (!song) song = hit & ST_SONG_NEXT ? 1 : 26; d0 = (uint16_t)(0x0100 | song); }
    else if (hit & (ST_FX_PREV | ST_FX_NEXT)) { fx = step(fx, hit & ST_FX_NEXT ? 1 : -1, 16); if (!fx) fx = hit & ST_FX_NEXT ? 1 : 15; d0 = (uint16_t)(0x0200 | fx); }
    else if (hit & (ST_PCM_PREV | ST_PCM_NEXT)) { pcm = step(pcm, hit & ST_PCM_NEXT ? 1 : -1, 19); if (!pcm) pcm = hit & ST_PCM_NEXT ? 1 : 18; d0 = (uint16_t)(0x0300 | (pcm - 1)); }
    else if (hit & ST_STOP) d0 = 0x0100;
    else return;
    audio_trap0(d0);
    char msg[32];
    snprintf(msg, sizeof msg, "[BOS-SND] trap0 %04X", d0);
    perf_note(msg);
}
