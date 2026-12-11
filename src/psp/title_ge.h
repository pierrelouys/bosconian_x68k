#ifndef TITLE_GE_H
#define TITLE_GE_H
#include "../title.h"
void title_ge_init(void);      /* once after title_init: builds the GE textures and vertex lists (load time, not per frame) */
void title_ge_palette(void);   /* per frame, CPU: rebuilds the two CLUTs when title_update changed a palette */
void title_ge_flush(void);     /* per frame, CPU: writes the rebuilt CLUTs back to RAM for the GE */
#define SCALE_MODES 3
void title_ge_scale_set(int m);   /* from settings.ini */
void title_ge_draw(void *target);      /* per frame: GE commands only; call between sceGuStart and sceGuFinish */
#endif
