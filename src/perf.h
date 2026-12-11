#ifndef PERF_H
#define PERF_H
#include <stdint.h>
/* Frame cost log. Cost centres: one name per entry, add a component by adding one X(). */
#define PERF_LIST(X) X(other) X(input) X(update) X(render) X(flush) X(draw) X(ge) X(vsync) X(log)
#define PERF_ENUM(n) P_##n,
enum { PERF_LIST(PERF_ENUM) P_COUNT };
uint64_t perf_clock_us(void);                            /* provided by each port */
void perf_init(const char *path, const char *info);      /* call right before the main loop */
void perf_mark(int c);                                   /* charge the time since the previous mark to component c */
void perf_frame(void);                                   /* top of every frame: charges the rest to "other", writes a line each second */
void perf_audio(uint32_t us);                            /* audio thread: time spent rendering; reported beside, not inside, the total */
enum { PA_OPM, PA_MIX, PA_FX, PA_MUSIC, PA_TRAP, PA_COUNT };
void perf_audio_part(int part, uint32_t us);             /* audio_render split: FM core, rest of the mix, effects tick, music tick, TRAP queue */
void perf_audio_chunk(int samples);                      /* one mix chunk of that many samples */
void perf_echo(int on);                                  /* call before perf_init: also print every line to stdout */
void perf_note(const char *msg);                         /* timestamped free-form line */
#endif
