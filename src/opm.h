/* YM2151 (OPM) synthesiser: what the sound driver writes to, rendered to stereo PCM. Integer only at run time. */
#ifndef OPM_H
#define OPM_H
#include <stdint.h>
void opm_init(unsigned clock_hz, unsigned rate_hz);   /* X68000: 4000000 Hz */
void opm_write(int reg, int val, int sfx);   /* sfx = 1: an effect track writes (decides which volume the channel follows) */
void opm_set_volume(int music, int sfx);     /* 0..100, 50 = nominal; per FM channel by who played it last */
void opm_render(int32_t *lr, int frames);             /* overwrites lr with interleaved L,R sums (not clamped) */
#endif
