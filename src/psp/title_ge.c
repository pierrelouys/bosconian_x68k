/* PSP: the start screen is drawn by the GE and nothing else (no SDL, no CPU pixel writes). The CPU only prepares data:
   the graphic plane is one flat sprite + the logo as a T8 texture with the graphic CLUT; BG0/BG1 are the 8x8 4bpp tiles as one
   T4 texture (16x16 tiles) drawn as sprites, one batch per sub-palette selected through the CLUT start offset; transparency is
   CLUT alpha 0 + alpha test. Palette animation = rebuilding the CLUT, never touching pixels.
   @port BOSC.X:hw:GVRAM partial one 256-colour plane, static logo, no scroll or drive/planet/XLOGO drawing
   @port BOSC.X:hw:PCG_BG partial BG page 1 tile map + 4bpp patterns, no BG page 0
   @port BOSC.X:iocs:C8 partial  BGSCRLST: scroll baked into the vertex lists, one page only
   @port BOSC.X:A298 full  graphic plane as a mode (normal / dark / empty)
   @port BOSC.X:A0A0 partial  attract state machine in title.c: slide-in, logo swap, score table, level menu, music test, demo */
#include "../settings.h"
#include "title_ge.h"
#include "menu.h"
#include <pspkernel.h>
#include <pspgu.h>
#include <pspge.h>
#include <string.h>
#include <stdio.h>

/* The scene is drawn at 2x into an off-screen 512x416 buffer holding only the visible lines VIEW_Y..VIEW_Y+VIEW_H of the
   256x256 mode. PX/PY turn original screen coordinates into buffer coordinates; the GE scissor drops everything outside. */
#define VIEW_Y 24
#define VIEW_H 208
#define SS 2
#define SS_W (SCR_W * SS)
#define SS_H (VIEW_H * SS)
#define PX(x) ((float)((x) * SS))
#define PY(y) ((float)(((y) - VIEW_Y) * SS))
#define A16 __attribute__((aligned(16)))

typedef struct { float u, v, x, y, z; } Vtx;           /* GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D */
typedef struct { uint32_t c; float x, y, z; } Cvtx;    /* GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D */

static uint32_t gclut[256] A16, sclut[256] A16;
static unsigned char logo_tex[2][256 * 128] A16;       /* T8, LOGO and XLOGO padded to a power-of-2 texture */
static unsigned char tile_tex[128 * 128 / 2] A16;      /* T4, 16x16 tiles of 8x8 */
static unsigned char drive_tex[256 * 512 / 2] A16;     /* T4, DRIVE.GRD 160x512 padded to 256 wide */
static unsigned char spr_tex[256 * 256 / 2] A16;       /* T4, 192 sprite patterns of 16x16, 16 per row */
static unsigned char map_tex[128 * 128] A16;           /* T8, CHRGRP 192 tiles 8x8, 16 per row (colour = graphic palette index) */
static uint32_t mclut[256] A16;                        /* graphic CLUT with colour 0 transparent (map over the star page) */
static uint32_t dclut[16] A16;                         /* DRIVE: n = 0 transparent, n > 0 = graphic colour 0x80+n */
static unsigned char planet_tex[64 * 64] A16;          /* T8, PLANET.GRD 48x48 padded */
static uint16_t star_pos[700][2]; static unsigned char star_col[700]; static int nstars;
static Vtx verts[2 * 2 * 32 * 34] A16;                 /* 2 vertices per sprite, every visible cell of both layers (34 columns while scrolling) */
static unsigned vstart[2][16], vcount[2][16];   /* [0] = BG1, [1] = BG0 */          /* per layer, per sub-palette */
static unsigned gen = ~0u, bggen = ~0u;
static int bgx = -1;
static int dirty;

static uint32_t abgr(unsigned w) {                     /* title_rgb is 0xFFRRGGBB, the GE wants 0xAABBGGRR */
    uint32_t c = title_rgb(w);
    return (c & 0xFF00FF00u) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16);
}

static unsigned char blank_tile[256];                  /* BG tile t is empty (all 32 bytes 0): the tile set is fixed after title_ge_init, like tile_tex */
static void blank_init(const TitleState *s) {
    for (int t = 0; t < 256; t++) { int b = 1; for (int i = 0; i < 32; i++) if (s->pcg[t * 32 + i]) { b = 0; break; } blank_tile[t] = (unsigned char)b; }
}

/* Vertex lists for BG1 (X scroll baked in, Y = 256) then BG0 (0,0). Rebuilt on the CPU only when the map or a scroll changed. */
static void rebuild(const TitleState *s) {
    const int sx[2] = { s->bg1x, 0 }, sy[2] = { BG1_Y, 0 };
    unsigned n = 0;
    for (int l = 0; l < 2; l++) {
        unsigned fill[16];
        int col[64], colx[64], ncol = 0;                 /* the map columns that can be seen, with their screen x: the other ~30 are never walked */
        for (int c = 0; c < 64; c++) {
            int px = (c * 8 - sx[l]) & 511;
            if (px >= SCR_W && px < 512 - 7) continue;
            col[ncol] = c; colx[ncol++] = px >= 512 - 7 ? px - 512 : px;
        }
        for (int p = 0; p < 16; p++) vcount[l][p] = 0;
        for (int pass = 0; pass < 2; pass++) {          /* count per sub-palette, then place: two walks of the map, not 16 */
            if (pass) for (int p = 0; p < 16; p++) { vstart[l][p] = fill[p] = n; n += vcount[l][p]; }
            for (int cy = 0; cy < 32; cy++)
                for (int k = 0; k < ncol; k++) {
                    int px = colx[k];
                    unsigned e = s->bgmap[(sy[l] / 8 + cy) * 64 + col[k]], t = e & 255, p = (e >> 8) & 15;
                    if (blank_tile[t]) continue;
                    if (!pass) { vcount[l][p] += 2; continue; }
                    float u = (float)((t & 15) * 8), v = (float)((t >> 4) * 8), x = PX(px), y = PY(cy * 8);
                    verts[fill[p]++] = (Vtx){ u, v, x, y, 0 };
                    verts[fill[p]++] = (Vtx){ u + 8, v + 8, x + 8 * SS, y + 8 * SS, 0 };
                }
        }
    }
    bggen = s->bg_gen; bgx = s->bg1x;
    sceKernelDcacheWritebackRange(verts, n * sizeof(Vtx));
}

static unsigned patgen; static int texflush;
static void spr_pattern(const TitleState *s, int n) {   /* sprite pattern n: blocks TL,BL,TR,BR -> 16x16 in the T4 texture */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x += 2) {
            const unsigned char *b = s->pat_mem + n * 128 + ((x >> 3) * 2 + (y >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1);
            spr_tex[((n >> 4) * 16 + y) * 128 + (n & 15) * 8 + (x >> 1)] = (unsigned char)((*b << 4) | (*b >> 4));
        }
}

void title_ge_init(void) {
    const TitleState *s = title_state();
    for (int y = 0; y < LOGO_H; y++) {
        memcpy(logo_tex[0] + y * 256, s->logo + y * LOGO_W, LOGO_W);
        memcpy(logo_tex[1] + y * 256, s->xlogo + y * LOGO_W, LOGO_W);
    }
    for (int t = 0; t < 256; t++)                      /* X68000: high nibble = left pixel; GE T4: low nibble = left pixel */
        for (int r = 0; r < 8; r++)
            for (int j = 0; j < 4; j++) {
                unsigned char b = s->pcg[t * 32 + r * 4 + j];
                tile_tex[((t >> 4) * 8 + r) * 64 + (t & 15) * 4 + j] = (unsigned char)((b << 4) | (b >> 4));
            }
    for (int r = 0; r < 512; r++)                      /* DRIVE: same nibble swap */
        for (int j = 0; j < 80; j++) { unsigned char b = s->drive[r * 80 + j]; drive_tex[r * 128 + j] = (unsigned char)((b << 4) | (b >> 4)); }
    for (int n = 0; n < 192; n++) spr_pattern(s, n);
    patgen = s->pat_gen;
    for (int y = 0; y < 48; y++) memcpy(planet_tex + y * 64, s->planet + y * 48, 48);
    for (int t = 0; t < 192; t++)                      /* CHRGRP: 8x8 8bpp -> one T8 texture */
        for (int r = 0; r < 8; r++) memcpy(map_tex + ((t >> 4) * 8 + r) * 128 + (t & 15) * 8, s->chrgrp + t * 64 + r * 8, 8);
    for (int i = 0; i < 512 * 512 && nstars < 700; i++)   /* star page: list of the lit pixels, built once */
        if (s->stars[i]) { star_pos[nstars][0] = i & 511; star_pos[nstars][1] = i >> 9; star_col[nstars++] = s->stars[i]; }
    blank_init(s);
    rebuild(s);
    sceKernelDcacheWritebackAll();
}

void title_ge_palette(void) {
    const TitleState *s = title_state();
    if (s->bg_gen != bggen || s->bg1x != bgx) rebuild(s);
    if (s->pat_gen != patgen) {                        /* vblank reload of 0x7D..0x7F: re-swizzle those three only */
        for (int n = 0x7D; n <= 0x7F; n++) spr_pattern(s, n);
        patgen = s->pat_gen;
        sceKernelDcacheWritebackRange(spr_tex + 7 * 16 * 128, 16 * 128);   /* pattern row 7 (0x70..0x7F) */
        texflush = 1;                                  /* sceGuTexFlush needs an open list: done in title_ge_draw */
    }
    if (s->pal_gen == gen) return;
    gen = s->pal_gen;
    for (int i = 0; i < 256; i++) {
        gclut[i] = abgr(s->gpal[i]);
        mclut[i] = i ? gclut[i] : 0;
        if (i >= 0x80 && i < 0x90) dclut[i - 0x80] = i > 0x80 ? gclut[i] : 0;
        sclut[i] = (i & 15) && s->spal[i] ? abgr(s->spal[i]) : 0;   /* colour 0 and palette word 0 = transparent */
    }
    dirty = 1;
}

void title_ge_flush(void) {
    if (!dirty) return;
    dirty = 0;
    sceKernelDcacheWritebackRange(gclut, sizeof gclut);
    sceKernelDcacheWritebackRange(sclut, sizeof sclut);
    sceKernelDcacheWritebackRange(dclut, sizeof dclut);
    sceKernelDcacheWritebackRange(mclut, sizeof mclut);
}

/* page 1: star field (1 px points), scrolled by $34/$36; only the screen rectangle [x0,x1) x [y0,y1) */
static void draw_stars(const TitleState *s, int x0, int y0, int x1, int y1) {
    sceGuDisable(GU_TEXTURE_2D);
    Cvtx *st = sceGuGetMemory(2 * nstars * sizeof(Cvtx));
    int n = 0;
    for (int i = 0; i < nstars; i++) {
        int x = (star_pos[i][0] - s->sx) & 511, y = (star_pos[i][1] - s->sy) & 511;
        if (x < x0 || x >= x1 || y < y0 || y >= y1) continue;
        st[n++] = (Cvtx){ gclut[star_col[i]], PX(x), PY(y), 0 };
        st[n++] = (Cvtx){ gclut[star_col[i]], PX(x + 1), PY(y + 1), 0 };
    }
    if (n) sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, st);
}

/* End of set (0xBC70): page 0 rows [eos_clr, eos_rows) = DRIVE rows, seen through the (gx, gy) window as at most two
   straight runs of page rows (the window wraps at 512); PLANET on top. Both with colour 0 transparent over the stars. */
static void draw_eos(const TitleState *s) {
    draw_stars(s, 0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
    sceGuTexMode(GU_PSM_T4, 0, 0, 0);
    sceGuClutMode(GU_PSM_8888, 0, 0x0F, 0);
    sceGuClutLoad(2, dclut);
    sceGuTexImage(0, 256, 512, 256, drive_tex);
    int gy = s->gy & 511, gx = s->gx & 511;
    int runs[2][2] = { { gy, gy + SCR_H < 512 ? gy + SCR_H : 512 }, { 0, gy + SCR_H > 512 ? gy + SCR_H - 512 : 0 } };
    for (int k = 0; k < 2; k++) {
        int r0 = runs[k][0] > s->eos_clr ? runs[k][0] : s->eos_clr, r1 = runs[k][1] < s->eos_rows ? runs[k][1] : s->eos_rows;
        if (r0 >= r1) continue;
        int y0 = (r0 - gy) & 511, x0 = (16 - gx) & 511;
        Vtx *d = sceGuGetMemory(2 * sizeof(Vtx));
        d[0] = (Vtx){ 0, (float)r0, PX(x0), PY(y0), 0 };
        d[1] = (Vtx){ 160, (float)r1, PX(x0 + 160), PY(y0 + r1 - r0), 0 };
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, d);
    }
    if (s->eos_planet) {
        sceGuTexMode(GU_PSM_T8, 0, 0, 0);
        sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
        sceGuClutLoad(32, mclut);
        sceGuTexImage(0, 64, 64, 64, planet_tex);
        int x0 = (32 - gx) & 511, y0 = (88 - gy) & 511;
        Vtx *p = sceGuGetMemory(2 * sizeof(Vtx));
        p[0] = (Vtx){ 0, 0, PX(x0), PY(y0), 0 };
        p[1] = (Vtx){ 48, 48, PX(x0 + 48), PY(y0 + 48), 0 };
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, p);
    }                                                  /* alpha test stays on for the BG/sprite layers, as after the map */
}

static void draw_layer(int l) {                        /* 0 = BG1, 1 = BG0; sclut loaded, T4 mode */
    sceGuTexImage(0, 128, 128, 128, tile_tex);
    for (int p = 0; p < 16; p++)
        if (vcount[l][p]) {
            sceGuClutMode(GU_PSM_8888, 0, 0x0F, p);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, vcount[l][p], 0, verts + vstart[l][p]);
        }
}

/* sprites of one priority level, built per frame in the command list; backwards so the lower sprite number is in front */
static void draw_sprites(const TitleState *s, unsigned prio) {
    sceGuTexImage(0, 256, 256, 256, spr_tex);
    for (int i = s->nspr - 1; i >= 0; i--) {
        const Sprite *p = &s->spr[i];
        if (p->prio != prio) continue;
        float u = (float)((p->pat & 15) * 16), v = (float)(((p->pat & 255) >> 4) * 16);
        float u0 = (p->pat & 0x4000) ? u + 16 : u, u1 = (p->pat & 0x4000) ? u : u + 16;
        float v0 = (p->pat & 0x8000) ? v + 16 : v, v1 = (p->pat & 0x8000) ? v : v + 16;
        float x = PX(p->x - 16), y = PY(p->y - 16);
        Vtx *q = sceGuGetMemory(2 * sizeof(Vtx));
        q[0] = (Vtx){ u0, v0, x, y, 0 };
        q[1] = (Vtx){ u1, v1, x + 16 * SS, y + 16 * SS, 0 };
        sceGuClutMode(GU_PSM_8888, 0, 0x0F, (p->pat >> 8) & 15);
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, q);
    }
}

static void draw_scene(void) {
    const TitleState *s = title_state();
    if (texflush) { sceGuTexFlush(); texflush = 0; }
    sceGuEnable(GU_SCISSOR_TEST);                      /* the visible part of the screen at 2x; scrolled content must not leak past it */
    sceGuScissor(0, 0, SS_W, SS_H);
    /* Not sceGuClear: it only covers the display size (480x272), this buffer is 512x416. The uncleared part kept every
       old frame (trails and VRAM leftovers below line 272 of the playfield, where only transparent layers draw). */
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    Cvtx *z = sceGuGetMemory(2 * sizeof(Cvtx));
    z[0] = (Cvtx){ 0xFF000000, 0, 0, 0 };
    z[1] = (Cvtx){ 0xFF000000, SS_W, SS_H, 0 };
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, z);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);

    if (s->plane == PLANE_EOS) draw_eos(s);
    else if (s->plane == PLANE_GAME) {                      /* @port BOSC.X:6E44 full  @port BOSC.X:710C full  @port BOSC.X:7130 full  @port BOSC.X:6E56 full  map tiles drawn straight from the world map */
        draw_stars(s, 0, 0, SCR_W, SCR_H);
        sceGuEnable(GU_TEXTURE_2D);                    /* page 0: map, 8x8 tiles, colour 0 transparent */
        int ox = (s->wx - 0x58) & 1023, oy = ((s->wy - 0x78) % 1536 + 1536) % 1536;
        int c0 = ox >> 3, r0 = oy >> 3, fx = ox & 7, fy = oy & 7;
        Vtx *m = sceGuGetMemory(2 * 33 * 33 * sizeof(Vtx));
        int k = 0;
        for (int j = 0; j < 33; j++)
            for (int i = 0; i < 33; i++) {
                unsigned t = s->map[((r0 + j) % 192) * 128 + ((c0 + i) & 127)];
                if (!t || t >= 192) continue;
                float u = (float)((t & 15) * 8), v = (float)((t >> 4) * 8), x = PX(i * 8 - fx), y = PY(j * 8 - fy);
                m[k++] = (Vtx){ u, v, x, y, 0 };
                m[k++] = (Vtx){ u + 8, v + 8, x + 8 * SS, y + 8 * SS, 0 };
            }
        if (k) {
            sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
            sceGuClutLoad(32, mclut);
            sceGuTexMode(GU_PSM_T8, 0, 0, 0);
            sceGuTexImage(0, 128, 128, 128, map_tex);
            sceGuEnable(GU_ALPHA_TEST);
            sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
            sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, k, 0, m);
        }
    } else {
    sceGuDisable(GU_TEXTURE_2D);                       /* graphic plane background */
    uint32_t bgc = gclut[s->plane == PLANE_NORMAL ? PLANE_COLOR : 0];
    Cvtx *c = sceGuGetMemory(2 * sizeof(Cvtx));
    c[0] = (Cvtx){ bgc, PX(0), PY(0), 0 };
    c[1] = (Cvtx){ bgc, PX(SCR_W), PY(SCR_H), 0 };
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, c);
    if (s->plane == PLANE_NORMAL) {                    /* colour 8 hides page 1 except through the logo's colour-0 pixels */
        int x0 = 256 - s->gx, x1 = x0 + LOGO_W;
        if (x0 < 0) x0 = 0;
        if (x1 > SCR_W) x1 = SCR_W;
        if (x0 < x1) {
            Cvtx *h = sceGuGetMemory(2 * sizeof(Cvtx));
            h[0] = (Cvtx){ gclut[0], PX(x0), PY(LOGO_Y), 0 };
            h[1] = (Cvtx){ gclut[0], PX(x1), PY(LOGO_Y + LOGO_H), 0 };
            sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, h);
            draw_stars(s, x0, LOGO_Y, x1, LOGO_Y + LOGO_H);
        }
    } else draw_stars(s, 0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_TEXTURE_2D);

    if (s->plane != PLANE_EMPTY) {                     /* logo at plane x=256, scrolled by gx */
        sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
        sceGuClutLoad(32, mclut);                      /* colour 0 transparent */
        sceGuEnable(GU_ALPHA_TEST);
        sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
        sceGuTexMode(GU_PSM_T8, 0, 0, 0);
        sceGuTexImage(0, 256, 128, 256, logo_tex[s->plane == PLANE_DARK]);
        int lx = 256 - s->gx;
        Vtx *v = sceGuGetMemory(2 * sizeof(Vtx));
        v[0] = (Vtx){ 0, 0, PX(lx), PY(LOGO_Y), 0 };
        v[1] = (Vtx){ LOGO_W, LOGO_H, PX(lx + LOGO_W), PY(LOGO_Y + LOGO_H), 0 };
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    }

    if (s->drive_on) {                                 /* intro battleship: graphic colours 0x80+n, n=0 not drawn */
        sceGuTexMode(GU_PSM_T4, 0, 0, 0);
        sceGuClutMode(GU_PSM_8888, 0, 0x0F, 0);
        sceGuClutLoad(2, dclut);
        sceGuTexImage(0, 256, 512, 256, drive_tex);
        sceGuEnable(GU_ALPHA_TEST);
        sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
        Vtx *d = sceGuGetMemory(2 * sizeof(Vtx));
        d[0] = (Vtx){ 0, 0, PX(16), PY(s->drive_y), 0 };
        d[1] = (Vtx){ 160, 512, PX(16 + 160), PY(s->drive_y + 512), 0 };
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, d);
    }
    }

    sceGuClutLoad(32, sclut);                          /* back to front: sprites 1, BG1, sprites 2, BG0, sprites 3 */
    sceGuTexMode(GU_PSM_T4, 0, 0, 0);
    draw_sprites(s, 1);
    draw_layer(0);
    draw_sprites(s, 2);
    draw_layer(1);
    draw_sprites(s, 3);
    sceGuDisable(GU_SCISSOR_TEST);
}

/* Output pass. The 2x picture is scaled to the LCD once:
   - 1:1 (256x208): nearest, picks one texel of each 2x2 block = the original pixels.
   - FIT HEIGHT / STRETCH: bilinear FROM THE 2x PICTURE ("sharp bilinear"). Plain nearest from 1x makes source pixels 1 or 2
     screen pixels wide depending on position, so shapes wobble while scrolling; plain bilinear from 1x blends across a
     whole source pixel. From 2x the blend is confined to half a source pixel at each edge and every pixel keeps its weight.
     (2x is the largest useful factor here: a 3x picture would be shrunk by more than half and bilinear would skip texels.)
   VRAM: two 8888 frame buffers, then this buffer (512x416x4); there is no depth buffer (nothing uses it). */
#define OFF_FB (2 * 512 * 272 * 4)
static int scale_mode = 1;
void title_ge_scale_set(int m) { scale_mode = (m % SCALE_MODES + SCALE_MODES) % SCALE_MODES; }

/* intrafont (SELECT menu) leaves its own GE state behind (MODULATE texture function, blend, CLUT/texture mode, colour):
   every frame starts from the state main.c sets up, otherwise the picture never comes back after the overlay. */
static void ge_reset_state(void) {
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuColor(0xFFFFFFFF);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuScissor(0, 0, 512, 272);
}

void title_ge_draw(void *target) {
    ge_reset_state();
    sceGuDrawBufferList(GU_PSM_8888, (void *)OFF_FB, 512);
    draw_scene();
    sceGuDrawBufferList(GU_PSM_8888, target, 512);
    sceGuScissor(0, 0, 480, 272);                        /* draw_scene left the off-screen scissor set */
    sceGuDisable(GU_ALPHA_TEST);
    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    if (scale_mode == 0) sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    else sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexImage(0, 512, 512, 512, (void *)((unsigned)sceGeEdramGetAddr() + OFF_FB));
    sceGuTexFlush();
    int w = scale_mode == 0 ? SCR_W : scale_mode == 1 ? (SCR_W * 272 + VIEW_H / 2) / VIEW_H : 480;
    int h = scale_mode == 0 ? VIEW_H : 272;
    int x0 = (480 - w) / 2, y0 = (272 - h) / 2;
    for (int u = 0; u < SS_W; u += 32) {                 /* narrow strips: one big quad thrashes the GE texture cache */
        Vtx *q = sceGuGetMemory(2 * sizeof(Vtx));
        q[0] = (Vtx){ (float)u, 0, x0 + (float)(u * w) / SS_W, (float)y0, 0 };
        q[1] = (Vtx){ (float)(u + 32), SS_H, x0 + (float)((u + 32) * w) / SS_W, (float)(y0 + h), 0 };
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, q);
    }
    menu_draw();
    ge_reset_state();
}
