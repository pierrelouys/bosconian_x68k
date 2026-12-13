/* Score keeping and panel digits. @port BOSC.X:7C52 full  @port BOSC.X:7C74 full  @port BOSC.X:7C92 full  @port BOSC.X:7CB2 full */
#include "score.h"
#include "world.h"
#include "game.h"
#include <stdio.h>
static uint16_t hi[7], sc[7];
static int lock = 1, hiflag;

/* Hi-score file (not in the original, which keeps the hi-score in memory only and starts from 0x7C32 every run): 7 bytes, one digit each,
   next to the executable (SDL: working directory, PSP: the EBOOT folder). Read at start, written when the hi-score changed. */
#define HI_FILE "hiscore.dat"
static int dirty, flush_wait;
#ifdef BOS_WEB                                   /* browser: the page keeps the 7 bytes in localStorage (src/web/main.c, web/bosconian.js) */
int web_hi_load(unsigned char *b7);              /* 1 = found */
void web_hi_save(const unsigned char *b7);
#endif
static void hi_load(void) {
    unsigned char b[7];
#ifdef BOS_WEB
    int ok = web_hi_load(b);
#else
    FILE *f = fopen(HI_FILE, "rb");
    if (!f) return;
    int ok = fread(b, 1, 7, f) == 7;
    fclose(f);
#endif
    for (int i = 0; ok && i < 7; i++) if (b[i] > 9) ok = 0;
    if (ok) for (int i = 0; i < 7; i++) hi[i] = b[i];
}
void score_save(void) {
    if (!dirty) return;
    unsigned char b[7]; for (int i = 0; i < 7; i++) b[i] = (unsigned char)hi[i];
#ifdef BOS_WEB
    web_hi_save(b);
#else
    FILE *f = fopen(HI_FILE, "wb");
    if (f) { fwrite(b, 1, 7, f); fclose(f); }
#endif
    dirty = 0;
}
void score_tick(void) { if (dirty && ++flush_wait >= 256) { flush_wait = 0; score_save(); } }   /* never a file write per kill */

void score_init(const unsigned char *t) {
    for (int i = 0; i < 7; i++) hi[i] = (uint16_t)((t[0x7C32 + i * 2] << 8) | t[0x7C33 + i * 2]);
    hi_load();
}
/* @port BOSC.X:7C4A data  1UP score digit words  @port BOSC.X:7C4E data  1UP score last digit word */
/* @port BOSC.X:7C52 full  1UP score cleared (also the flags 0x7C30) */
void score_reset(void) { score_save(); for (int i = 0; i < 7; i++) sc[i] = 0; hiflag = 0; }
void score_lock(int l) { lock = l; world_poke16(0x7C2E, (unsigned)l); }   /* 0x7C2E: also selects the demo input in 0x7910 */
int score_hi_flag(void) { return hiflag; }

/* @port BOSC.X:7C92 full  leading zeros blank (tile 0, palette 6), then digit + 0x610 */
static void digits(uint16_t *row, const uint16_t *v) {
    int started = 0;
    for (int i = 0; i < 7; i++) {
        if (v[i]) started = 1;
        row[i] = (uint16_t)(started ? 0x610 + v[i] : 0x600);
    }
}
/* @port BOSC.X:7C74 full  hi-score at BG (24,4), 1UP score at (24,6) */
void score_draw(uint16_t *bgmap) { digits(bgmap + 4 * 64 + 24, hi); digits(bgmap + 6 * 64 + 24, sc); }

/* @port BOSC.X:7CB2 full  decimal add with carry, overflow = 9999999, then hi-score update (ties update too), then the panel redraw 0x7C74 */
void score_add(const uint16_t add[7]) {
    if (!lock) {
        int carry = 0;
        for (int i = 6, k = 0; i >= 0; i--, k++) {
            int s = sc[i] + add[k] + carry;
            carry = s >= 10;
            sc[i] = (uint16_t)(carry ? s - 10 : s);
        }
        if (carry) for (int i = 0; i < 7; i++) sc[i] = 9;
    }
    int beat = 1;
    for (int i = 0; i < 7; i++) {
        if (hi[i] > sc[i]) { beat = 0; break; }
        if (hi[i] < sc[i]) break;
    }
    if (beat) { hiflag = 1; for (int i = 0; i < 7; i++) { if (hi[i] != sc[i]) dirty = 1; hi[i] = sc[i]; } }
    game_hooks.scores();                              /* 0x7CB2 ends in bra 0x7C74 on every path: the panel digits are redrawn */
}

/* digit i of the 1UP score, most significant first (words 0x7C42 + 2i); the extra-ship check (0x96E6) compares word 0x7C48 = digit 3 */
unsigned score_hi_digit(int i) { return i >= 0 && i < 7 ? hi[i] : 0; }
unsigned score_digit(int i) { return i >= 0 && i < 7 ? sc[i] : 0; }
