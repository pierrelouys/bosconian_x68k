/* Enemy bases and their cannons, enemy shots, score popups.
   @port BOSC.X:80BE full  @port BOSC.X:0B26 full  @port BOSC.X:8028 full  @port BOSC.X:8070 full  @port BOSC.X:85E0 full
   Base records: 8 x 0x22 bytes at 0x7392: +0 state (0 destroyed, 1 / 2.. type), +2/+4 map tile origin, +6/+8 world position,
   +0xA..: six cannons of 4 bytes (hit points / state, fire timer). Variables keep the original's addresses (see player.c). */
#include "base.h"
#include "game.h"
#include "world.h"
#include "score.h"
#include "player.h"
#include "enemy.h"

#define P(a) world_peek16(a)
#define W(a, v) world_poke16((a), (unsigned)(v))
#define S(a) ((int)(int16_t)world_peek16(a))
static uint32_t p32(unsigned a) { return ((uint32_t)P(a) << 16) | P(a + 2); }
static void w32(unsigned a, uint32_t v) { W(a, v >> 16); W(a + 2, v & 0xFFFF); }
static void score_tbl(unsigned a) { uint16_t d[7]; for (int i = 0; i < 7; i++) d[i] = (uint16_t)P(a + 2 * i); score_add(d); }   /* 0x7CB2 */
static void snd_bf26(unsigned d0) { game_hooks.sound(d0 + (P(0xA794) ? 0 : 8)); }   /* @port BOSC.X:BF26 full  0xBF26 */
static unsigned b8(unsigned a) { return (P(a & ~1u) >> ((a & 1) ? 0 : 8)) & 0xFF; }   /* byte of the image */
static int i16(int v) { return (int)(int16_t)v; }

/* 0x0B26: enemy shots, 16 records of 0x14 bytes at 0x65E */
static void shots_update(void) {
    for (unsigned a6 = 0x65E, n = 0; n < 16; n++, a6 += 0x14) {
        if (P(a6) == 0) continue;
        uint32_t d1 = p32(a6 + 0xC) + p32(a6 + 4) - p32(0x448);
        uint32_t d2 = p32(a6 + 0x10) + p32(a6 + 8) - p32(0x44C);
        w32(a6 + 0xC, d1); w32(a6 + 0x10, d2);
        int x = (int16_t)(d1 >> 16), y = (int16_t)(d2 >> 16);
        if (x < 0 || y < 0 || x >= 0xD0 || y >= 0x100) { W(a6, 0); continue; }
        W(a6 + 2, P(a6 + 2) + 1);
        game_hooks.sprite(x, y, (int)(((P(a6 + 2) & 0x18) >> 3) + 0xF48));
        if (map_hit(x, y) == 1) W(a6, 0);
    }
}

/* 0x85E0: d0 = angle byte (0..255) of the vector from (x,y) to the ship (0x68,0x88) */
unsigned aim_angle(int x, int y) {
    unsigned d0 = 0;
    int d3 = i16(0x68 - x), d5 = d3 < 0 ? -d3 : d3;
    int d4 = i16(0x88 - y), d6 = d4 < 0 ? -d4 : d4;
    if (d6 > d5) {
        if (d4 < 0) d0 = 0x80;
        int q = i16(((int32_t)d3 * 256) / d4) + 0x100;
        return (0x140 - P(0xE7D2 + 2 * (unsigned)(q & 0xFFFF)) + d0) & 0xFF;
    }
    if (d5 == 0) return 0;
    if (d3 < 0) d0 = 0x80;
    int q = i16(((int32_t)d4 * 256) / d3) + 0x100;
    return (P(0xE7D2 + 2 * (unsigned)(q & 0xFFFF)) + d0) & 0xFF;
}

/* 0x8028: popup (4 slots of 0x10 bytes at 0x7F88, shown 0x5A frames) and the points of table entry idx */
void popup_spawn(int x, int y, unsigned idx) {
    unsigned pat = P(0x7F7C + 2 * idx);
    W(0x7F7A, P(0x7F7A) + 0x10);
    unsigned a1 = 0x7F88 + (P(0x7F7A) & 0x30);
    W(a1, 0x5A); W(a1 + 2, x); W(a1 + 4, 0); W(a1 + 6, y); W(a1 + 8, 0); W(a1 + 10, pat);
    score_tbl(0x7FC8 + 16 * idx);
}

/* 0x8070 */
void popups_update(void) {
    for (unsigned a0 = 0x7F88, n = 0; n < 4; n++, a0 += 0x10) {
        if (P(a0) == 0) continue;
        W(a0, P(a0) - 1);
        uint32_t d1 = p32(a0 + 2) - p32(0x448), d2 = p32(a0 + 6) - p32(0x44C);
        w32(a0 + 2, d1); w32(a0 + 6, d2);
        game_hooks.sprite((int16_t)(d1 >> 16), (int16_t)(d2 >> 16), (int)P(a0 + 10));
    }
}

static const struct { int16_t x, y; int32_t vx, vy; } debris[4] = {   /* 0x8462 */
    { -8, -8, -0x4000, -0x4000 }, { 8, -8, 0x4000, -0x4000 }, { -8, 8, -0x4000, 0x4000 }, { 8, 8, 0x4000, 0x4000 } };

/* 0x83A4: the core is gone: bonus, sound, the 8x8 tile picture removed from the map, debris */
static void base_destroyed(unsigned a6) {
    W(0x8C2A, 0xB4);
    int x = S(0x7E72), y = S(0x7E74);
    popup_spawn(x, y, 5);
    if (P(0x95B0)) game_hooks.sound(0x116);
    snd_bf26(0x304);
    unsigned a0 = P(a6) < 2 ? 0x8492 : 0x8512;
    W(a6, 0);
    for (int ty = 0; ty < 8; ty++)
        for (int tx = 0; tx < 8; tx++, a0 += 2)
            if (P(a0) == 0) world_set(tx + S(a6 + 2), ty + S(a6 + 4), 0);
    for (int i = 0; i < 4; i++) fx_explode(0, x + debris[i].x, y + debris[i].y, debris[i].vx, debris[i].vy);   /* 0x0D0E */
    W(0x7E6E, P(0x7E6E) + 1);
}

void bases_update(void) {
    shots_update();                                           /* 0x0B26 */
    W(0x7E64, 0); W(0x91E8, P(0x91E8) + 1);
    int d0;
    for (;;) {                                                /* 0x80D0: pulse timers 0x7E66 / 0x7E68 -> 0x3A */
        if (S(0x7E66) > 0) {
            W(0x7E66, P(0x7E66) - 1);
            unsigned d1 = P(0x7E66);
            if (d1 == 0x1C) W(0x7E64, 1);
            d0 = i16(8 - (int)(d1 >> 2));
            if (d0 < 0) d0 = 0;
            break;
        }
        if (P(0x7E68) != 0) {
            W(0x7E68, P(0x7E68) - 1);
            d0 = (int)(P(0x7E68) >> 2);
            if (d0 > 8) d0 = 8;
            break;
        }
        W(0x7E66, P(0x7E6A)); W(0x7E68, P(0x7E6C));
    }
    W(0x3A, d0); W(0x7E6E, 0);
    for (unsigned a6 = 0x7392, n = 0; n < 8; n++, a6 += 0x22) {
        if (P(a6) == 0) { W(0x7E6E, P(0x7E6E) + 1); continue; }
        int d1 = S(a6 + 6), d2 = S(a6 + 8);
        radar_sprite(P(a6 + 6), P(a6 + 8), 0x277);
        d1 = i16(d1 - S(0x75EC)); if (d1 >= 0x200) d1 = i16(d1 - 0x400); if (d1 <= -0x200) d1 = i16(d1 + 0x400);
        d2 = i16(d2 - S(0x75F0)); if (d2 >= 0x300) d2 = i16(d2 - 0x600); if (d2 <= -0x300) d2 = i16(d2 + 0x600);
        if (d1 < -0x90 || d2 < -0x90 || d1 > 0x90 || d2 > 0x90) continue;   /* off screen */
        d1 += 0x68; d2 += 0x88;
        W(0x7E72, d1); W(0x7E74, d2);
        if (P(0x75E0) && d1 >= 0x42 && d2 >= 0x62 && d1 <= 0x8E && d2 <= 0xAE) {   /* the ship rams the base */
            W(0x75E0, 0); base_destroyed(a6); continue;
        }
        game_hooks.sprite(d1, d2, (int)(P(a6) + 0x7D));
        W(0x91E8, 0);
        if (P(0x7E64) == 1 && S(0x74A2) >= 3) {
            unsigned d3;
            if (P(a6) == 1) d3 = d1 >= 0x68 ? 0x40 : 0xC0; else d3 = d2 <= 0x88 ? 0x80 : 0;
            enemy_spawn_88c2(1, d1, d2, d3);                   /* 0x88C2 */
        }
        if (bullet_hit_point(d1, d2) && S(0x3A) >= 5) { base_destroyed(a6); continue; }
        W(0x7E70, 0);
        unsigned a4 = 0x7E8A, a3 = 0x7EBA, a5 = a6 + 0xA;
        if (P(a6) != 1) { a4 = 0x7EA2; a3 = 0x7F1A; }
        for (int k = 0; k < 6; k++, a3 += 0x10, a4 += 4, a5 += 4) {
            if (P(a5) == 0) { W(0x7E70, P(0x7E70) + 1); continue; }
            int cx = S(0x7E72) + S(a4), cy = S(0x7E74) + S(a4 + 2);
            if (cx < 0 || cy < 0x18 || cx > 0xD0 || cy > 0xF8) { W(a5, P(0x7E76)); W(a5 + 2, 0xF); continue; }   /* off screen: recharge */
            if (bullet_hit_point(cx, cy)) {                    /* cannon destroyed */
                W(a5, 0);
                fx_explode(1, cx, cy, 0, 0);                   /* 0x0CFA */
                score_tbl(0x7FC8);
                game_hooks.sound(0x20C);
                W(0x7E70, P(0x7E70) + 1);
                continue;
            }
            if (P(a5) != 1) { W(a5, P(a5) - 1); game_hooks.sprite(cx, cy, 0x40); continue; }   /* hit, flashing */
            int fire = 1;
            if (S(a5 + 2) >= 0xD && (P(0x8C2A) & 3) != 0) fire = 0;
            if (fire) {
                W(a5 + 2, P(a5 + 2) - 1);
                if (P(a5 + 2) == 0) {
                    W(a5 + 2, P(0x7E78));
                    unsigned dir = ((aim_angle(cx, cy) + 7) & 0xF0) >> 4;
                    if (b8(a3 + dir) == 0)
                        enemy_spawn_acc(cx, cy);          /* 0x0ACC */
                }
            }
            int t = S(a5 + 2); if (t >= 0xD) t = 0xC;
            game_hooks.sprite(cx, cy, (int)P(0x7E7A + (t & 0xC)));
        }
        if (S(0x7E70) >= 6) base_destroyed(a6);                /* all six cannons gone */
    }
}
