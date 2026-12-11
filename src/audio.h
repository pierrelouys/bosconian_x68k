/* Sound engine shared by both ports: loads the sound data from the disk image, runs the driver's two timers in
   sample time, mixes YM2151 + ADPCM. The ports only feed audio_render's output to their audio device. */
#ifndef AUDIO_H
#define AUDIO_H
#include <stdint.h>
#include "dim.h"
#define AUDIO_RATE 44100

int audio_init(Disk *disk);                   /* 0 = ok. Call before the audio device starts. */
/* Game thread: queue a TRAP #0 call (see music.h). Executed at the start of the next audio_render. */
void audio_trap0(uint16_t d0);
/* Audio thread: interleaved stereo S16 at AUDIO_RATE. */
void audio_render(int16_t *out, int frames);
void audio_set_volume(int music, int sfx);    /* 0..100, 50 = nominal; music = FM, sfx = ADPCM voices */
void audio_shutdown(void);                    /* after the audio device has stopped */
#endif
