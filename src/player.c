/* Player ship, shots, scroll, map collisions.
   @port BOSC.X:7910 full  @port BOSC.X:7602 full  @port BOSC.X:7046 partial  state of the refresh columns/rows only, the tile blits (0x710C/0x7130 via 0x6E44) are the renderer's job
   @port BOSC.X:7716 full  @port BOSC.X:773E full  @port BOSC.X:90CC full  @port BOSC.X:717C full  @port BOSC.X:715A full  @port BOSC.X:71BC full
   @port BOSC.X:7288 full  @port BOSC.X:7298 full  @port BOSC.X:72D0 full  @port BOSC.X:7BAA full  @port BOSC.X:78DE full  @port BOSC.X:0620 full  (sprite list: hook)
   Variables keep the original's addresses in the program image because the asteroid scatter reads that area as random numbers. */
#include "player.h"
#include "game.h"
#include "world.h"
#include "score.h"

#define P(a) world_peek16(a)
#define W(a, v) world_poke16((a), (unsigned)(v))
#define S(a) ((int)(int16_t)world_peek16(a))
static uint32_t p32(unsigned a) { return ((uint32_t)P(a) << 16) | P(a + 2); }
static void w32(unsigned a, uint32_t v) { W(a, v >> 16); W(a + 2, v & 0xFFFF); }
static unsigned held;
void radar_sprite(unsigned d1, unsigned d2, unsigned pat) {     /* 0x7716 */
    W(0x446, 3);
    game_hooks.sprite((int)((d1 & 0xFFFF) >> 4) + 0xD0, (int)((d2 & 0xFFFF) >> 4) + 0x78, pat);
    W(0x446, 1);
}
void player_pad(unsigned h) { held = h; }
static void snd_bf26(unsigned d0) { game_hooks.sound(d0 + (P(0xA794) ? 0 : 8)); }   /* 0xBF26 */

unsigned player_rng(void) {
    unsigned i = (P(0x904A) + 2) & 0x7E; W(0x904A, i);
    unsigned d0 = (~held) & 0xFF;                       /* the byte read from the joystick port 0xE9A001 */
    d0 = (d0 + P(0x9048) + P(0x904C + i)) & 0xFFFF;
    d0 = ((d0 >> 1) | (d0 << 15)) & 0xFFFF;
    W(0x9048, d0); return d0;
}

static unsigned input_bits(void) { return (held & 0xF) | ((held & 0x60) ? 0x60 : 0); }   /* 0x773E: 1 up, 2 down, 4 left, 8 right, 0x60 fire */

/* 0x717C: map tile under a screen point; also returns its tile coordinates */
static unsigned tile_at(int d1, int d2, int *tx, int *ty) {
    d1 = (int16_t)(d1 - 0x61 + S(0x75EC)); d2 = (int16_t)(d2 - 0x81 + S(0x75F0));
    if (d2 < 0) d2 += 0x600;
    if (d2 >= 0x600) d2 -= 0x600;
    d1 = (d1 & 0x3FF) >> 3; d2 = (d2 & 0x7FFF) >> 3;
    *tx = d1; *ty = d2;
    return world_get(d1, d2);
}
static void score_tbl(unsigned a) { uint16_t d[7]; for (int i = 0; i < 7; i++) d[i] = (uint16_t)P(a + 2 * i); score_add(d); }

int map_hit(int d1, int d2) {                       /* 0x71BC */
    int tx, ty; unsigned t = tile_at(d1, d2, &tx, &ty);
    if (t < 0x10) return 0;
    if (t >= 0x40) return 2;
    int sx = ((tx << 3) - S(0x75EC) + 0x68) & 0xFF, sy = ((ty << 3) - S(0x75F0) + 0x88) & 0xFF;   /* 0x715A */
    if (t >= 0x14) { fx_explode(1, sx, sy, 0, 0); score_tbl(0x726C); game_hooks.sound(0x203); }
    else {
        fx_explode(0, sx, sy, 0, 0);
        if (P(0x95B0)) snd_bf26(0x307);
        score_tbl(0x727A);
    }
    if (t < 0x20) {                                 /* the 2x2 piece is removed */
        unsigned a = 0x7302 + (t & 3) * 4;
        tx += (int16_t)P(a); ty += (int16_t)P(a + 2);
        world_set(tx, ty, 0); world_set(tx + 1, ty, 0); world_set(tx + 1, ty + 1, 0); world_set(tx, ty + 1, 0);
    }
    return 1;
}
int map_hit_box6(int d1, int d2) {                  /* 0x7298 */
    int r; d1 -= 6; d2 -= 6;
    if ((r = map_hit(d1, d2))) return r;
    d1 += 12; if ((r = map_hit(d1, d2))) return r;
    d2 += 12; if ((r = map_hit(d1, d2))) return r;
    d1 -= 12; return map_hit(d1, d2);
}
int map_hit_ship(int d1, int d2) {                  /* 0x72D0 */
    int r; d1 -= 4; d2 -= 4;
    if ((r = map_hit(d1, d2))) return r;
    d1 += 8; if ((r = map_hit(d1, d2))) return r;
    d2 += 8; if ((r = map_hit(d1, d2))) return r;
    d1 -= 8; return map_hit(d1, d2);
}
int bullet_hit_point(int d1, int d2) {              /* 0x7BAA */
    for (unsigned a = 0x77CA, n = 0; n < 8; n++, a += 10) {
        if (!P(a)) continue;
        int dx = (int)(int16_t)P(a + 6) - d1, dy = (int)(int16_t)P(a + 8) - d2;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx >= 10 || dy >= 10) continue;
        W(a, 0xFFFF); return 1;
    }
    return 0;
}
int player_zone_hit(int d1, int d2) {               /* 0x78DE */
    if (P(0x78DC) == 0 && d1 > 0x5D && d2 > 0x7D && d1 < 0x73 && d2 < 0x93) { W(0x78DC, 1); return 1; }
    return 0;
}

/* 0x7046: which map column/row has to be refreshed on the graphic plane; only the bookkeeping words 0x7042/0x7044 are kept */
static void refresh_state(void) {
    int d1 = (((int)P(0x75EC) >> 3) - 0xD) & 0x7F;
    unsigned d3 = ((unsigned)P(0x7042) - (unsigned)d1) & 0x7F;
    if (d3 == 1) W(0x7042, d1);                                         /* 0x7130: column blit */
    else if (d3 == 0x7B) W(0x7042, (P(0x7042) + 1) & 0x7F);             /* 0x7130 after d1 = 0x7042 + 0x1F */
    int d2 = ((int)P(0x75F0) >> 3) - 0xD;
    if (d2 < 0) d2 += 0xC0;
    d3 = ((unsigned)P(0x7044) - (unsigned)d2) & 0xFFFF;
    if (d3 == 1 || d3 == 0xFF41) W(0x7044, d2);                         /* 0x710C: row blit */
    else if (d3 == 0xFFFB || d3 == 0xBB) {
        d2 = (int)P(0x7044) + 1; if (d2 >= 0xC0) d2 -= 0xC0;
        W(0x7044, d2);                                                  /* 0x710C after d2 = +0x1F */
    }
}

void scroll_update(void) {                          /* 0x7602 */
    int d3 = S(0x7600);
    W(0x0AC8, d3 != 0);
    if (d3 < S(0x75FE)) { d3 += 4; W(0x7600, d3); W(0x0AC8, 0); }
    int32_t d1 = (int32_t)S(0x75FA) * d3, d2 = (int32_t)S(0x75FC) * d3;
    w32(0x448, (uint32_t)d1); w32(0x44C, (uint32_t)d2);
    w32(0x75EC, p32(0x75EC) + (uint32_t)d1); w32(0x75F0, p32(0x75F0) + (uint32_t)d2);
    d1 >>= 1; d2 >>= 1;
    w32(0x75E4, p32(0x75E4) + (uint32_t)d1); w32(0x75E8, p32(0x75E8) + (uint32_t)d2);
    int x = S(0x75EC); if (x < 0) x += 0x400; if (x >= 0x400) x -= 0x400; W(0x75EC, x);
    int y = S(0x75F0); if (y < 0) y += 0x600; if (y >= 0x600) y -= 0x600; W(0x75F0, y);
    W(0x30, (P(0x75EC) - 0x58) & 0x1FF); W(0x32, (P(0x75F0) - 0x78) & 0x1FF);
    W(0x34, P(0x75E4) & 0x1FF); W(0x36, P(0x75E8) & 0x1FF);
    refresh_state();
    W(0x78DA, P(0x78DA) + 1);
    if (P(0x78DA) & 8) radar_sprite(P(0x75EC), P(0x75F0), 0x177);   /* radar marker, blinking */
}
void scroll_regs(int *gx, int *gy, int *sx, int *sy) { *gx = (int)P(0x30); *gy = (int)P(0x32); *sx = (int)P(0x34); *sy = (int)P(0x36); }

/* @port BOSC.X:790C data  variables 0x790C/0x790E (demo input)  @port BOSC.X:7BE6 data  ship explosion vectors (8 bytes each) */
void player_update(void) {                          /* 0x7910 */
    unsigned d7 = 0;
    if (P(0x78DC) == 0) {
        if (P(0x7C2E) == 1) {                       /* demo: random stick every 16 frames */
            W(0x790E, (P(0x790E) + 1) & 0xF);
            if (P(0x790E) == 0) W(0x790C, (player_rng() & 0xF) | 0x60);
            d7 = P(0x790C);
        } else d7 = input_bits();
        if (P(0x75E2) == 0) d7 = 0;
        int m = S(0x789A + 2 * (d7 & 0xF));
        if (m >= 0) W(0x3C, m);
        unsigned a = 0x78BA + 4 * P(0x3C);
        W(0x75FA, P(a)); W(0x75FC, P(a + 2));
        if (d7 & 0x60) {
            W(0x75F8, P(0x75F8) + 1);
            if (S(0x75F8) >= 0x12 || P(0x75F4) == 0) { W(0x75F4, 1); W(0x75F6, 1); W(0x75F8, 0); }
            else W(0x75F6, 0);
        } else { W(0x75F4, 0); W(0x75F8, 0); W(0x75F6, 0); }
        game_hooks.sprite(0x68, 0x88, ((P(0x78DA) & 4) << 8) + 0xB7D);
        int r = enemy_hit_caa(0x68, 0x88);
        if (!r) r = enemy_hit_a84(0x68, 0x88);
        if (!r) r = map_hit_ship(0x68, 0x88);
        if (r) { W(0x78DC, 1); if (r == 2) W(0x75E0, 1); }
    } else {                                        /* 0x7A46: ship destroyed */
        if (P(0x78DC) == 1) {
            snd_bf26(0x301);
            if (P(0x95B0)) fx_explode(0, 0x68, 0x88, 0, 0);
        }
        unsigned f = P(0x78DC);
        if (f < 9 && !P(0x95B0)) { unsigned a = 0x7BE6 + 8 * f; fx_explode(1, 0x68, 0x88, (int32_t)p32(a), (int32_t)p32(a + 4)); }
        W(0x78DC, P(0x78DC) + 1);
        W(0x75FE, 0); W(0x7600, 0); W(0x75F6, 0);
    }
    /* 0x7AC0: new shots */
    if (P(0x75F6)) {
        unsigned a0 = 0x77CA + P(0x77C8);
        if (!P(a0) && !P(a0 + 0xA) && !P(a0 + 0x14) && !P(a0 + 0x1E)) {
            unsigned dir = P(0x3C), a1 = 0x781A + (dir << 4), tile = (dir & 3) + 0xF48, n = P(0x75E2);
            if (n > 3) n = 3;
            for (unsigned k = 0; k <= n; k++, a0 += 10, a1 += 4) {
                W(a0, tile); W(a0 + 2, P(a1)); W(a0 + 4, P(a1 + 2)); W(a0 + 6, 0x68); W(a0 + 8, 0x88);
            }
            W(0x77C8, P(0x77C8) ^ 0x28);
            if (P(0x95B0)) game_hooks.sound(0x310);
        }
    }
    /* 0x7B3C: move the 8 shots */
    for (unsigned a6 = 0x77CA, n = 0; n < 8; n++, a6 += 10) {
        unsigned d3 = P(a6);
        if (!d3) continue;
        if (d3 & 0x8000) { W(a6, 0); continue; }
        int d1 = (int16_t)(P(a6 + 2) + P(a6 + 6)), d2 = (int16_t)(P(a6 + 4) + P(a6 + 8));
        if (d1 < 0 || d1 >= 0xD0 || d2 < 0x18 || d2 >= 0xF8) { W(a6, 0); continue; }
        W(a6 + 6, d1); W(a6 + 8, d2);
        game_hooks.sprite(d1, d2, d3);
        if (map_hit(d1, d2)) W(a6, 0xFFFF);
    }
}

/* ---- not ported yet: stand-ins, so the rest of the frame can run ---- */
