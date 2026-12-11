#ifndef SCORE_H
#define SCORE_H
#include <stdint.h>
/* Score state of the original (BOSC.X 0x7C2E..0x7C4F): 7 decimal digits per score, most significant first, units of 10
   (the panel prints a fixed "0" after the digits). hi-score starts at the value stored in the program. */
void score_init(const unsigned char *code_text);   /* loads the initial hi-score from the program image (text segment) */
void score_reset(void);                              /* 1UP score = 0 */
void score_lock(int locked);                         /* 0x7C2E: nonzero = points are not added (attract mode) */
void score_add(const uint16_t digits[7]);            /* digits least significant first; also updates the hi-score */
void score_draw(uint16_t *bgmap);                    /* writes both scores into the BG map (panel rows 4 and 6) */
unsigned score_digit(int i);                        /* 1UP digit i, most significant first */
unsigned score_hi_digit(int i);                     /* hi-score digit i, most significant first (words 0x7C32 + 2i) */
int score_hi_flag(void);                             /* 0x7C30: 1UP beat or tied the hi-score */
void score_save(void);                              /* writes hiscore.dat if the hi-score changed (also on reset and shutdown) */
void score_tick(void);                              /* once per frame: delayed save (every 256 frames while changed) */
#endif
