#ifndef TITLE_H
#define TITLE_H
#include <stdint.h>
#include "dim.h"
#define SCR_W 256
#define SCR_H 256
#define LOGO_W 192            /* LOGO.GRD, 8bpp indices, drawn on the graphic plane at screen (0, LOGO_Y) */
#define LOGO_H 80
#define LOGO_Y 64
#define PLANE_COLOR 8         /* graphic plane colour outside the logo */
#define BG1_Y 256              /* BG1 Y scroll; BG0 is (0,0); same 64x64 map */

/* What a renderer needs. Palettes are the raw X68000 words GGGGGRRRRRBBBBBI (256 each); pal_gen changes whenever
   title_update changed a palette. BG map entry = palette<<8 | tile; tile pixel 0 and palette word 0x0000 are transparent;
   tiles are 8x8 4bpp, 32 B each, high nibble = left pixel. Renderers live in the ports (src/sdl, src/psp). */
typedef struct { int x, y; unsigned pat, prio; } Sprite;   /* as 0x620 stores it: x,y with the +16 hardware offset; pat = flipV<<15 | flipH<<14 | palette<<8 | pattern */
/* prio = $446: 1 = behind BG1 and BG0, 2 = between them, 3 = in front of both. Within a level an earlier list entry is in front. */
/* Graphic page 1 (stars, scroll sx/sy) lies behind page 0 in every mode and shows wherever page 0 is colour 0. */
enum { PLANE_NORMAL, PLANE_DARK, PLANE_EMPTY, PLANE_GAME, PLANE_EOS };   /* graphic plane: bg colour 8 + LOGO / bg colour 0 + XLOGO / all colour 0 / in-game playfield (map + star page) */
typedef struct {
    const uint16_t *gpal, *spal;
    const unsigned char *logo, *xlogo, *pcg;
    const uint16_t *bgmap;
    unsigned pal_gen;
    unsigned bg_gen;      /* changes whenever bgmap changed */
    int plane;            /* PLANE_* */
    int gx;               /* graphic plane X scroll ($30); the logo sits at plane x=256, so screen x = 256 - gx */
    const unsigned char *drive;   /* DRIVE.GRD: 160x512, 4bpp (n>0 -> graphic colour 0x80+n), high nibble = left pixel */
    int drive_on, drive_y;        /* intro battleship: screen y of its row 0, drawn at x=16 */
    unsigned pat_gen;     /* changes whenever pat_mem changed (vblank pattern reload 0x5E6: 0x7D..0x7F) */
    const unsigned char *pat_mem; /* PCG patterns 0..191, 128 B each (16x16 sprites: TL,BL,TR,BR 8x8 blocks); 0..63 = BG tiles */
    int nspr; Sprite spr[128];    /* sprites of this frame (0x620 list, layered by prio) */
    /* PLANE_GAME: page 0 = the 128x192 world map of CHRGRP tiles (colour 0 transparent), page 1 = star field. The original keeps the map
       in a 64x64-tile ring on the graphic plane refreshed at the scroll edge (0x6E44/0x710C/0x7130); the engine reads the map directly:
       screen pixel (x,y) shows world pixel (wx - 0x58 + x, wy - 0x78 + y), wrapping at 1024 x 1536. */
    const unsigned char *chrgrp;  /* CHRGRP.DAT: 192 tiles 8x8 8bpp (graphic palette indices) */
    const unsigned char *map;     /* world_map(): 128 x 192 tile numbers */
    const unsigned char *stars;   /* world_stars(): 512x512 colour bytes, 0 = none */
    int wx, wy;                   /* 0x75EC / 0x75F0: ship position in the world (pixels) */
    int sx, sy;                   /* 0x34 / 0x36: star page scroll */
    int bg1x;             /* BG1 X scroll ($38); BG0 is fixed at (0,0), BG1 Y = 256 */
    /* PLANE_EOS (end of set 0xBC70): page 0 scrolled by (gx, gy) over the star page (sx, sy). Page row r (0..511) shows DRIVE row r
       at x 16..175 when eos_clr <= r < eos_rows (nibble 0 transparent), PLANET at page (32..79, 88..135) when eos_planet (0 transparent). */
    int gy, eos_rows, eos_clr, eos_planet;
    const unsigned char *planet;  /* PLANET.GRD: 48x48, 8bpp graphic palette indices */
} TitleState;
/* input bits, as the original's 0x773E/0x7A500 reader: */
#define TI_UP 1
#define TI_DOWN 2
#define TI_LEFT 4
#define TI_RIGHT 8
#define TI_FIRE 0x60
#define TI_EGG 0x80            /* pause-screen key combo of 0x4D2 (BITSNS group 0xA == 0x1C): F3+F4+F5 (SDL) / L+R (PSP), held */
#define TI_PAUSE 0x10          /* ESC in the original (SDL: Esc; PSP: START) */

/* Loads the assets the start screen needs from the disk image. 0 = ok. */
int title_init(Disk *disk);
/* Advance one video frame (palette animation). Call at the vblank rate, ~55.5 Hz. */
void title_update(void);
int title_start_role(void);   /* PSP START key: 0 = pause (game running), 1 = same as FIRE (title / menu), 2 = ignored (music test) */
const TitleState *title_state(void);
/* held = OR of TI_* bits. Presses are latched until the next title_update. */
void title_input(unsigned held);
/* GGGGGRRRRRBBBBBI -> 0xFFRRGGBB (I = LSB of each 6-bit channel) */
uint32_t title_rgb(unsigned w);
void title_shutdown(void);
#endif
