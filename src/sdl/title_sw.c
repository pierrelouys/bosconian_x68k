/* SDL port: software compositor of the start screen into an XRGB8888 framebuffer (SDL only; the PSP draws with the GE instead).
   @port BOSC.X:hw:GVRAM partial one 256-colour plane, static logo, no scroll or drive/planet/XLOGO drawing
   @port BOSC.X:hw:PCG_BG partial BG page 1 tile map + 4bpp patterns, no BG page 0 */
#include "title_sw.h"

static uint32_t gpal[256], spal[256];
static unsigned pal_gen = ~0u;

/* @port BOSC.X:iocs:C8 partial  BGSCRLST: scroll applied at draw time, one page only */
static void draw_bg(const TitleState *s, uint32_t *fb, int sx, int sy) {
    for (int py = 0; py < SCR_H; py++) {
        int my = (py + sy) & 511;
        for (int px = 0; px < SCR_W; px++) {
            int mx = (px + sx) & 511;
            unsigned e = s->bgmap[(my >> 3) * 64 + (mx >> 3)];
            const unsigned char *t = s->pcg + (e & 255) * 32 + (my & 7) * 4 + ((mx & 7) >> 1);
            unsigned n = (mx & 1) ? (*t & 15) : (*t >> 4);   /* high nibble = left pixel */
            unsigned ci = ((e >> 8) & 15) * 16 + n;
            if (n && s->spal[ci]) fb[py * SCR_W + px] = spal[ci];   /* colour 0 and palette word 0 = transparent */
        }
    }
}

/* @port BOSC.X:hw:SPRITE_REGS full  16x16 sprites of one priority level; list drawn backwards so the lower sprite number is in front */
static void draw_sprites(const TitleState *s, uint32_t *fb, unsigned prio) {
    for (int i = s->nspr - 1; i >= 0; i--) {
        const Sprite *p = &s->spr[i];
        if (p->prio != prio) continue;
        const unsigned char *pat = s->pat_mem + (p->pat & 255) * 128;
        for (int py = 0; py < 16; py++)
            for (int px = 0; px < 16; px++) {
                int sx = (p->pat & 0x4000) ? 15 - px : px, sy = (p->pat & 0x8000) ? 15 - py : py;
                const unsigned char *t = pat + ((sx >> 3) * 2 + (sy >> 3)) * 32 + (sy & 7) * 4 + ((sx & 7) >> 1);   /* blocks TL,BL,TR,BR */
                unsigned n = (sx & 1) ? (*t & 15) : (*t >> 4);
                int X = p->x - 16 + px, Y = p->y - 16 + py;
                if (n && X >= 0 && X < SCR_W && Y >= 0 && Y < SCR_H) fb[Y * SCR_W + X] = spal[((p->pat >> 8) & 15) * 16 + n];
            }
    }
}

/* @port BOSC.X:A298 full  graphic plane as a mode: colour 8 + LOGO, colour 0 + XLOGO, or empty
   @port BOSC.X:A0A0 partial  attract state machine in title.c: slide-in, logo swap, score table, level menu, music test, demo */
void title_render(uint32_t *fb) {
    const TitleState *s = title_state();
    if (s->pal_gen != pal_gen) {
        for (int i = 0; i < 256; i++) { gpal[i] = title_rgb(s->gpal[i]); spal[i] = title_rgb(s->spal[i]); }
        pal_gen = s->pal_gen;
    }
    unsigned bg = s->plane == PLANE_NORMAL ? PLANE_COLOR : 0;
    const unsigned char *g = s->plane == PLANE_DARK ? s->xlogo : s->logo;
    if (s->plane == PLANE_GAME) {                /* @port BOSC.X:6E44 full  @port BOSC.X:710C full  @port BOSC.X:7130 full  map read directly (see title.h) */
        for (int y = 0; y < SCR_H; y++) {
            int wy = (s->wy - 0x78 + y) % 1536; if (wy < 0) wy += 1536;
            for (int x = 0; x < SCR_W; x++) {
                int wx = (s->wx - 0x58 + x) & 1023;
                unsigned t = s->map[(wy >> 3) * 128 + (wx >> 3)], c = t < 192 ? s->chrgrp[t * 64 + (wy & 7) * 8 + (wx & 7)] : 0;
                if (!c) c = s->stars[((y + s->sy) & 511) * 512 + ((x + s->sx) & 511)];
                fb[y * SCR_W + x] = gpal[c];
            }
        }
    } else if (s->plane == PLANE_EOS) {          /* end of set (0xBC70): page 0 = DRIVE rows / PLANET over the star page */
        for (int y = 0; y < SCR_H; y++) {
            int r = (y + s->gy) & 511;
            for (int x = 0; x < SCR_W; x++) {
                int px = (x + s->gx) & 511;
                unsigned c = 0;
                if (s->eos_planet && r >= 88 && r < 136 && px >= 32 && px < 80) c = s->planet[(r - 88) * 48 + (px - 32)];
                else if (r >= s->eos_clr && r < s->eos_rows && px >= 16 && px < 176) {
                    unsigned b = s->drive[r * 80 + ((px - 16) >> 1)], n = ((px - 16) & 1) ? (b & 15) : (b >> 4);
                    if (n) c = 0x80 + n;
                }
                if (!c) c = s->stars[((y + s->sy) & 511) * 512 + ((x + s->sx) & 511)];
                fb[y * SCR_W + x] = gpal[c];
            }
        }
    } else
    for (int y = 0; y < SCR_H; y++)             /* graphic plane, X scroll gx, logo at plane (256, LOGO_Y) */
        for (int x = 0; x < SCR_W; x++) {
            int px = (x + s->gx) & 511;
            unsigned idx = bg;
            if (s->plane != PLANE_EMPTY && y >= LOGO_Y && y < LOGO_Y + LOGO_H && px >= 256 && px < 256 + LOGO_W)
                idx = g[(y - LOGO_Y) * LOGO_W + (px - 256)];
            if (!idx) idx = s->stars[((y + s->sy) & 511) * 512 + ((x + s->sx) & 511)];   /* page 1 through colour 0 */
            fb[y * SCR_W + x] = gpal[idx];
        }
    if (s->drive_on)                             /* intro battleship on the graphic plane (colours 0x80+n) */
        for (int y = 0; y < SCR_H; y++) {
            int k = y - s->drive_y;
            if (k < 0 || k >= 512) continue;
            for (int x = 0; x < 160; x++) {
                unsigned b = s->drive[k * 80 + (x >> 1)], n = (x & 1) ? (b & 15) : (b >> 4);
                if (n) fb[y * SCR_W + 16 + x] = gpal[0x80 + n];
            }
        }
    draw_sprites(s, fb, 1);                      /* back to front ($E82500 = 0x12E4): sprites 1, BG1, sprites 2, BG0, sprites 3 */
    draw_bg(s, fb, s->bg1x, BG1_Y);
    draw_sprites(s, fb, 2);
    draw_bg(s, fb, 0, 0);
    draw_sprites(s, fb, 3);
}
