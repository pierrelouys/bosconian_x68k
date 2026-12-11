/* World map generation. @port BOSC.X:6ED8 full  @port BOSC.X:6EEE full  @port BOSC.X:6E24 partial  store only, the plane blit (0x6E56) is the renderer's job
   The original draws its pseudo-random numbers from the words of its own code at 0x7000.., as they are in memory after Human68k
   has relocated the program (every absolute address in the code has the load address added). The engine does the same: it keeps
   a copy of the text segment and applies the X-file relocation table to it (world_init), with the load address WORLD_LOAD_BASE. */
#include "world.h"
#include <string.h>
#include <stdlib.h>
#define HU_HDR 64
#define IMAGE_END 0xEBD4u   /* the original loads RDATA.DAT past its text, at 0xE3D2..0xEBD3, and reads it like any other table */
#include <stdio.h>
/* Human68k load address of the text segment (memory block + 0x100). The original's value depends on what is resident in memory
   (HUMAN.SYS, BOSMUS, buffers); it is a free parameter here, define it differently at build time to change the map. */
#ifndef WORLD_LOAD_BASE
#define WORLD_LOAD_BASE 0x00010100u
#endif
static unsigned char *code;                /* relocated text segment, no header */
static size_t code_len;
#define MAP_OFF 0x0DE8u                    /* the map lives inside the program image at 0xDE8 (0x6000 bytes, ends at the variable 0x6DE8) */
#define MAP_SIZE (WORLD_W * WORLD_H_TILES)
static uint8_t dummy_map[MAP_SIZE];
#define map (code ? code + MAP_OFF : dummy_map)

static unsigned long be32(const unsigned char *p) { return (unsigned long)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* Human68k loader: the relocation table follows text+data as u16 deltas (1 = a u32 delta follows, 0 = end); each entry
   points at a u32 in the text to which the load address is added. */
void world_init(const unsigned char *file, size_t len) {
    free(code); code = NULL; code_len = 0;
    if (len < HU_HDR || file[0] != 'H' || file[1] != 'U') return;
    size_t tsize = be32(file + 12), dsize = be32(file + 16), rsize = be32(file + 24);
    if (HU_HDR + tsize + dsize + rsize > len) return;
    size_t isize = tsize > IMAGE_END ? tsize : IMAGE_END;
    code = calloc(isize, 1);
    if (!code) return;
    memcpy(code, file + HU_HDR, tsize); code_len = isize;
    const unsigned char *rel = file + HU_HDR + tsize + dsize;
    size_t i = 0, pos = 0;
    while (i + 2 <= rsize) {
        unsigned long v = (unsigned long)(rel[i] << 8 | rel[i + 1]); i += 2;
        if (v == 1) { if (i + 4 > rsize) break; v = be32(rel + i); i += 4; }
        if (v == 0) break;
        pos += v;
        if (pos + 4 > code_len) continue;
        unsigned long a = (be32(code + pos) + WORLD_LOAD_BASE) & 0xFFFFFFFFul;
        code[pos] = (unsigned char)(a >> 24); code[pos + 1] = (unsigned char)(a >> 16);
        code[pos + 2] = (unsigned char)(a >> 8); code[pos + 3] = (unsigned char)a;
    }
}
void world_clear(void) { memset(map, 0, MAP_SIZE); }
const uint8_t *world_map(void) { return map; }
/* A file the original loads into its own address space. 0 = ok. */
int world_load(unsigned a, const unsigned char *d, size_t n) {
    if (!code || a + n > code_len) return -1;
    memcpy(code + a, d, n);
    return 0;
}
/* never fail silently: an address outside the image means something was not loaded */
static void out_of_image(unsigned a) {
    static int told;
    if (!told) { told = 1; fprintf(stderr, "[BOS] BUG: access outside the program image at 0x%X\n", a); }
}
unsigned world_peek16(unsigned a) {
    if (a + 2 <= code_len) return (unsigned)(code[a] << 8 | code[a + 1]);
    out_of_image(a); return 0;
}
void world_poke16(unsigned a, unsigned v) {
    if (a + 2 <= code_len) { code[a] = (unsigned char)(v >> 8); code[a + 1] = (unsigned char)v; }
    else out_of_image(a);
}
unsigned world_get(int x, int y) { return map[(unsigned)(y % WORLD_H_TILES) * WORLD_W + (unsigned)(x & 127)]; }
void world_set(int x, int y, unsigned t) { unsigned i = (unsigned)y * WORLD_W + (unsigned)x; if (i < MAP_SIZE) map[i] = (uint8_t)t; }   /* 0x6E24 (linear index like the original: x = -1 / 128 reaches the neighbouring row) */

static unsigned w16(size_t a) { return a + 2 <= code_len ? (unsigned)(code[a] << 8 | code[a + 1]) : 0; }

/* 0x6EEE: for every 4x4 block (48 rows of 32 blocks) take two pseudo-random words; the first picks one of 8 pieces
   (table at 0x6E98, 8 bytes each: offset.w + 2x2 tiles), the second, masked to 14 bits, must be below the density limit
   (0x400 + 32 * level, at most 0x800); the piece is placed if its 2x2 cells are free. */
void world_generate(unsigned level) {
    unsigned lim = 0x400 + (level << 5);
    if (lim > 0x800) lim = 0x800;
    size_t r = 0x7000;                    /* a1: random words */
    unsigned d0 = 0;
    unsigned a0 = 0;                      /* byte offset into the map */
    for (int by = 0; by < 48; by++) {
        for (int bx = 0; bx < 32; bx++) {
            d0 = ((d0 >> 1) | (d0 << 15)) & 0xFFFF;               /* ror.w #1 */
            d0 = (d0 + w16(r)) & 0xFFFF; r += 2;
            size_t piece = 0x6E98 + (d0 & 0x38);
            d0 = (d0 + w16(r)) & 0xFFFF; r += 2;
            if ((d0 & 0x3FFF) < lim) {
                unsigned a3 = (a0 + w16(piece)) & 0xFFFF;
                if (a3 + 129 < MAP_SIZE && !map[a3] && !map[a3 + 1] && !map[a3 + 128] && !map[a3 + 129]) {
                    const unsigned char *t = code + piece + 2;
                    map[a3] = t[0]; map[a3 + 1] = t[1]; map[a3 + 128] = t[2]; map[a3 + 129] = t[3];
                }
            }
            a0 += 4;
        }
        a0 += 0x180;
    }
}

/* @port BOSC.X:74B4 full  enemy bases of the round: picks the layout (tables 0xBF94/0xC054 for LEVEL, 0x74A4/0xC114 for ORIGINAL), stores the
   start scroll (0x6DE8), writes the 8 base records (17 words each from 0x7392: type, x, y, centre x/y in pixels, 6 x (0xC8,0xC8))
   and stamps the 8x8-tile base picture (0x7312 / 0x7352) into the map. Everything is kept in the program image because the
   scatter (0x6EEE) reads these bytes as random words. level = 0x74A2. */
static unsigned w_ptr(unsigned a) {      /* a relocated pointer -> text offset */
    if (a + 4 > code_len) return 0;
    return (unsigned)((be32(code + a) - WORLD_LOAD_BASE) & 0xFFFFu);
}
/* @port BOSC.X:6EEC data  variable word before 0x6EEE (scatter) */
unsigned world_ptr(unsigned a) { return w_ptr(a); }
void world_place_bases(unsigned level, int original) {
    if (!code) return;
    unsigned a0, d0, tab, a6 = 0x7392;
    if (original) {
        world_poke16(0xA796, 0);
        tab = 0xC114;
        a0 = 0x74A4 + 4 * (level > 3 ? 3 : level);
        d0 = level;
        if (level > 0xC) d0 = (level - 0xC) % 6 + 0xC;
        d0 <<= 2;
    } else {
        world_poke16(0xA796, world_peek16(0xC5F2 + 2 * level));
        tab = 0xC054;
        a0 = 0xBF94 + 4 * level;
        d0 = level << 2;
    }
    world_poke16(0x7E6A, world_peek16(a0));     world_poke16(0x7E6C, world_peek16(a0 + 2));
    world_poke16(0x7E66, world_peek16(0x7E6A)); world_poke16(0x7E68, world_peek16(0x7E6C));
    unsigned a5 = w_ptr((tab + d0) & 0xFFFF);
    world_poke16(0x6DE8, world_peek16(a5)); a5 += 2;
    for (int i = 0; i < 8; i++) {
        unsigned t = world_peek16(a5), x = world_peek16(a5 + 2), y = world_peek16(a5 + 4); a5 += 6;
        world_poke16(a6, t); world_poke16(a6 + 2, x); world_poke16(a6 + 4, y);
        unsigned d3 = 0x18, d4 = 0x14, pic = 0x7312;
        if (t != 1) { d3 = 0x14; d4 = 0x18; pic = 0x7352; }
        world_poke16(a6 + 6, x * 8 + d3); world_poke16(a6 + 8, y * 8 + d4);
        a6 += 10;
        if (t && MAP_OFF + y * 128 + x + 7 * 128 + 8 <= MAP_OFF + MAP_SIZE)
            for (unsigned r = 0; r < 8; r++) memcpy(code + MAP_OFF + y * 128 + x + r * 128, code + pic + r * 8, 8);
        for (int k = 0; k < 12; k++) { world_poke16(a6, 0xC8); a6 += 2; }
    }
}

/* @port BOSC.X:D176 full  star field: graphic page 1 (512x512, one byte per pixel here) is cleared, then 600 stars of colour 0xF0..0xFF are
   placed from the program image's own words at 0x7000.. (long adds with ror #1, two longs per star; position = 18 bits of the second sum).
   Called once at start-up, right after the relocation, so it reads the pristine relocated image like the original does at 0xCF2A. */
static uint8_t stars[512 * 512];
void world_stars_init(void) {
    memset(stars, 0, sizeof stars);
    if (!code) return;
    unsigned long d0 = 0; size_t a = 0x7000;
    for (int i = 0; i < 0x258; i++) {
        if (a + 8 > code_len) break;
        d0 = (d0 + be32(code + a)) & 0xFFFFFFFFul; a += 4;
        d0 = ((d0 >> 1) | (d0 << 31)) & 0xFFFFFFFFul;
        unsigned col = (unsigned)(d0 & 0xF) + 0xF0;
        d0 = (d0 + be32(code + a)) & 0xFFFFFFFFul; a += 4;
        stars[d0 & 0x3FFFF] = (uint8_t)col;
    }
}
const uint8_t *world_stars(void) { return stars; }
