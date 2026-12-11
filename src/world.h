#ifndef WORLD_H
#define WORLD_H
#include <stdint.h>
#include <stddef.h>
#define WORLD_W 128
#define WORLD_H_TILES 192
/* The world map of a round: one byte per 8x8 CHRGRP tile (CHRGRP.DAT, 8bpp 8x8), 128 x 192, 0 = empty space. */
void world_init(const unsigned char *file, size_t len); /* BOSC.X file: relocates a copy of its text (the pseudo-random source) like the Human68k loader */
int world_load(unsigned a, const unsigned char *d, size_t n);   /* data file into the program image */
unsigned world_peek16(unsigned a);                  /* the program image is the game's memory: variables inside 0x7000..0x8800 are part of the random source */
void world_poke16(unsigned a, unsigned v);
unsigned world_ptr(unsigned a);                    /* 32-bit pointer stored in the image -> text offset */
void world_place_bases(unsigned level, int original); /* 0x74B4 */
void world_stars_init(void);                        /* 0xD176 */
const uint8_t *world_stars(void);                   /* 512x512 colour bytes (0 = none, else 0xF0..0xFF) */
void world_clear(void);                             /* 0x6ED8 */
void world_generate(unsigned level);                /* 0x6EEE: scatter asteroids for round level+1 (level = 0x74A2) */
void world_set(int x, int y, unsigned tile);        /* 0x6E24: store one tile */
unsigned world_get(int x, int y);
const uint8_t *world_map(void);
#endif
