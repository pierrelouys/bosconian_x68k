/* Temporary sound test on the start screen, to check the sound port by ear. Not part of the original game. */
#ifndef SOUNDTEST_H
#define SOUNDTEST_H
enum { ST_SONG_PREV = 1, ST_SONG_NEXT = 2, ST_FX_PREV = 4, ST_FX_NEXT = 8, ST_PCM_PREV = 16, ST_PCM_NEXT = 32, ST_STOP = 64 };
void soundtest_input(unsigned held);   /* ST_* bits currently held; acts on new presses, logs them to perf.log */
#endif
