/* BOSMUS.R, the resident music driver: track bytecode interpreter and the TRAP #0 API the game calls.
   Platform independent. It only produces YM2151 register writes and ADPCM start/stop requests (the hw_* functions,
   implemented in audio.c). tools/music_dump.py is the Python reference model of the same code. */
#ifndef MUSIC_H
#define MUSIC_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* music = music.DAT, efect = efect.DAT; both are kept by reference and written to (loop counters), as on the original. */
void music_init(uint8_t *music, size_t music_len, uint8_t *efect, size_t efect_len);
/* TRAP #0 with D0.W: 00xx init (xx=0) / read-and-clear song-end flag, 01nn song nn (0 = stop), 02nn effect nn
   (0 = stop), 03nn ADPCM effect nn from pcmef.dat. Returns D0 (0 ok, 0xFF flag was set, -1 bad argument). */
int music_trap0(uint16_t d0);
void music_tick_music(void);        /* YM2151 timer B interrupt */
void music_tick_effects(void);      /* YM2151 timer A interrupt */
unsigned music_timer_a(void);       /* current 10-bit CLKA value */
unsigned music_timer_b(void);       /* current 8-bit CLKB value */
void music_adpcm_end(void);         /* DMA end interrupt: the ADPCM sample finished */
extern FILE *music_trace;           /* if set, log register writes in the format of tools/music_dump.py */
extern unsigned music_trace_tick;

/* hardware, provided by audio.c. bank 0 = ADPCM.DAT, 1 = pcmef.dat. rate = driver rate code 0..4, pan: 1 L, 2 R */
void hw_opm_write(int reg, int val, int sfx);   /* sfx = 1: written by an effect track (FM channels 6/7 are shared with the music) */
int hw_adpcm_len(int bank, int index);
void hw_adpcm_start(int bank, int index, int rate, int pan);
void hw_adpcm_stop(void);
#endif
