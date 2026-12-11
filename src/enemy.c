/* Enemy director and fighters.
   @port BOSC.X:8C50 full  @port BOSC.X:8DDC full  @port BOSC.X:8E34 full  @port BOSC.X:891E full  @port BOSC.X:8972 full  @port BOSC.X:899A full  @port BOSC.X:89BA full  @port BOSC.X:89EC full  @port BOSC.X:8A26 full (the type handlers of the 0x88F2 jump table, inlined in fighters_update)  @port BOSC.X:88C2 full  @port BOSC.X:8648 full  @port BOSC.X:8FAA full  @port BOSC.X:9020 full
   @port BOSC.X:9230 full  @port BOSC.X:9338 full  @port BOSC.X:0ACC full  @port BOSC.X:0A84 full  @port BOSC.X:0CAA full  @port BOSC.X:0CB0 full  @port BOSC.X:A8A0 full
   @port BOSC.X:AA2A full  @port BOSC.X:AA76 full  @port BOSC.X:A8FE full  @port BOSC.X:A92E full  @port BOSC.X:0CFA full  @port BOSC.X:0D0E full  @port BOSC.X:0D22 full  @port BOSC.X:0BA6 full  @port BOSC.X:0C12 full
   Fighter records: 16 x 0x10 bytes at 0x8768: +0 type (1..8), +2 phase timer, +4 age, +6 heading (byte), +8 / +0xC x / y as 16.16.
   8C2C = alert state of the director (0 normal, 1 condition yellow, 2 red-alert wait, 3 attack wave, 4 formation attack). */
#include "enemy.h"
#include "settings.h"
#include "base.h"
#include "game.h"
#include "world.h"
#include "score.h"
#include "player.h"

#define P(a) world_peek16(a)
#define W(a, v) world_poke16((a), (unsigned)(v))
#define S(a) ((int)(int16_t)world_peek16(a))
static uint32_t p32(unsigned a) { return ((uint32_t)P(a) << 16) | P(a + 2); }
static void w32(unsigned a, uint32_t v) { W(a, v >> 16); W(a + 2, v & 0xFFFF); }
static void score_tbl(unsigned a) { uint16_t d[7]; for (int i = 0; i < 7; i++) d[i] = (uint16_t)P(a + 2 * i); score_add(d); }   /* 0x7CB2 */
static void snd_bf26(unsigned d0) { game_hooks.sound(d0 + (P(0xA794) ? 0 : 8)); }
static int i16(int v) { return (int)(int16_t)v; }
static int absi(int v) { return v < 0 ? -v : v; }

/* 0x8648: (d1, d2) = table vector of angle * speed (muls.w) */
static void vec8648(unsigned ang, int d3, int32_t *d1, int32_t *d2) {
    unsigned a = 0xE3D2 + ((ang << 2) & 0xFFFF);
    *d1 = (int32_t)S(a) * (int16_t)d3; *d2 = (int32_t)S(a + 2) * (int16_t)d3;
}

/* ---------- enemy shots (table 0x65E), spawn 0x0ACC / hit 0x0A84 ---------- */
void enemy_spawn_acc(int x, int y) {
    if (P(0x0AC8) == 0) return;
    unsigned a1 = 0x65E; int n;
    for (n = 0; n < 16; n++, a1 += 0x14) if (P(a1) == 0) break;
    if (n == 16) return;
    W(a1, 1); W(a1 + 2, 0); W(a1 + 0xC, x); W(a1 + 0xE, 0); W(a1 + 0x10, y); W(a1 + 0x12, 0);
    unsigned d0 = aim_angle(x, y);
    int32_t d1, d2; vec8648(d0, (int)P(0x0ACA), &d1, &d2);
    w32(a1 + 4, (uint32_t)d1); w32(a1 + 8, (uint32_t)d2);
}
int enemy_hit_a84(int x, int y) {
    for (unsigned a = 0x65E, n = 0; n < 16; n++, a += 0x14)
        if (P(a) && absi(i16(S(a + 0xC) - x)) < 0xA && absi(i16(S(a + 0x10) - y)) < 0xA) { W(a, 0); return 1; }
    return 0;
}
/* ---------- explosions: 16 big (0x79E, counter 0xA1E) and 16 small (0x8DE, counter 0xA20) ---------- */
static void explode_rec(unsigned a0, unsigned cnt, int x, int y, int32_t d3, int32_t d4) {   /* 0x0D22 */
    W(cnt, P(cnt) + 1);
    a0 += (P(cnt) & 0xF) * 0x14;
    W(a0, 1); W(a0 + 2, 0); w32(a0 + 4, (uint32_t)d3); w32(a0 + 8, (uint32_t)d4); W(a0 + 0xC, x); W(a0 + 0xE, 0); W(a0 + 0x10, y); W(a0 + 0x12, 0);
}
void fx_explode(int big, int x, int y, int32_t d3, int32_t d4) {
    if (big) explode_rec(0x79E, 0xA1E, x, y, d3, d4); else explode_rec(0x8DE, 0xA20, x, y, d3, d4);
}
static int hit_expl(int r, int x, int y) {
    for (unsigned a = 0x8DE, n = 0; n < 16; n++, a += 0x14)
        if (P(a) && S(a + 2) < 0x11 && absi(i16(S(a + 0xC) - x)) < r && absi(i16(S(a + 0x10) - y)) < r) return 1;
    return 0;
}
int enemy_hit_caa(int x, int y) { return hit_expl(9, x, y); }
int enemy_hit_cb0(int x, int y) { return hit_expl(0x12, x, y); }
int enemy_hit_a8a0(int x, int y) {
    for (unsigned a = 0xA798, n = 0; n < 16; n++, a += 0x10)
        if (P(a) && absi(i16(S(a + 8) - x)) < 0xE && absi(i16(S(a + 0xC) - y)) < 0xE) return 1;
    return 0;
}
void explosions_big_update(void) {                      /* 0x0BA6 */
    for (unsigned a6 = 0x79E, n = 0; n < 16; n++, a6 += 0x14) {
        if (P(a6) == 0) continue;
        uint32_t d1 = p32(a6 + 0xC) + p32(a6 + 4) - p32(0x448), d2 = p32(a6 + 0x10) + p32(a6 + 8) - p32(0x44C);
        w32(a6 + 0xC, d1); w32(a6 + 0x10, d2);
        unsigned d3 = P(a6 + 2);
        if (i16(d3) >= 0x3F) W(a6, 0);
        W(a6 + 2, P(a6 + 2) + 1);
        game_hooks.sprite((int16_t)(d1 >> 16), (int16_t)(d2 >> 16), (int)P(0xD48 + ((d3 & 0xFC) >> 1)));
    }
}
void explosions_small_update(void) {                    /* 0x0C12: four 16x16 sprites per frame */
    for (unsigned a6 = 0x8DE, n = 0; n < 16; n++, a6 += 0x14) {
        if (P(a6) == 0) continue;
        uint32_t d1 = p32(a6 + 0xC) + p32(a6 + 4) - p32(0x448), d2 = p32(a6 + 0x10) + p32(a6 + 8) - p32(0x44C);
        w32(a6 + 0xC, d1); w32(a6 + 0x10, d2);
        unsigned d3 = P(a6 + 2);
        if (i16(d3) >= 0x3F) W(a6, 0);
        W(a6 + 2, P(a6 + 2) + 1);
        unsigned a5 = 0xD68 + ((d3 & 0xFC) << 1);
        int x = (int16_t)(d1 >> 16) - 8, y = (int16_t)(d2 >> 16) - 8;
        game_hooks.sprite(x, y, (int)P(a5));
        y += 0x10; game_hooks.sprite(x, y, (int)P(a5 + 2));
        x += 0x10; y -= 0x10; game_hooks.sprite(x, y, (int)P(a5 + 4));
        y += 0x10; game_hooks.sprite(x, y, (int)P(a5 + 6));
    }
}

/* ---------- fighters ---------- */
void enemy_spawn_88c2(unsigned kind, int x, int y, unsigned angle) {
    for (unsigned a0 = 0x8768, n = 0; n < 16; n++, a0 += 0x10) {
        if (P(a0)) continue;
        W(a0, kind); W(a0 + 2, 0x18); W(a0 + 4, 0); W(a0 + 6, angle); W(a0 + 8, x); W(a0 + 10, 0); W(a0 + 12, y); W(a0 + 14, 0);
        return;
    }
}
static void blink_8faa(void) {
    W(0x8E60, P(0x8E60) + 1);
    if (P(0x8E60) & 7) return;
    unsigned a0 = (P(0x8E60) & 8) ? 0x8E76 : 0x8E62;
    a0 += P(0x8C2C) << 2;
    game_hooks.records(world_ptr(a0));   /* the table holds relocated pointers (load base added), like 0xAD8A */
}
static int fighter_hit(int x, int y) {
    return player_zone_hit(x, y) || enemy_hit_cb0(x, y) || bullet_hit_point(x, y) || enemy_hit_a84(x, y) || enemy_hit_a8a0(x, y);
}
/* @port BOSC.X:0AC8 data  variable 0x0AC8 (enemy shot flag tested by 0x0ACC)
   @port BOSC.X:8592 data  4x4 tile picture (0x20..0x37) used only by 0x85A2, which nothing calls (dead code in the original: not ported) */
static void fighters_update(void) {                     /* 0x891E */
    W(0x8918, P(0x8918) & 0xFF); W(0x891C, P(0x891C) & 0xFF);
    W(0x8918, P(0x8918) + P(0x8916)); W(0x891C, P(0x891C) + P(0x891A));
    blink_8faa();
    unsigned f8918 = P(0x8918) >> 8, f891c = P(0x891C) >> 8;     /* the carry bytes the types test */
    for (unsigned a6 = 0x8768, n = 0; n < 16; n++, a6 += 0x10) {
        W(0x8764, 0);
        unsigned type = P(a6);
        if (!type) continue;
        W(a6 + 4, P(a6 + 4) + 1);
        int x = 0, y = 0;
        enum { TURN_TO, TURN_AWAY, SKIP, SLOW } act = SKIP;     /* what the type routine decided before 0x8A42 */
        switch (type) {
        case 1:                                          /* 0x8A26 */
            W(a6 + 2, P(a6 + 2) - 1);
            if (S(a6 + 2) >= 0) W(0x8764, 2);
            break;
        case 7: case 8:                                  /* 0x8972 */
            if (P(a6 + 2) != 0) { act = SLOW; break; }
            if (!f891c) break;
            { int a = S(a6 + 4); act = a < 0x23 ? TURN_TO : (a < 0x3C ? SKIP : TURN_AWAY); }
            break;
        case 2:                                          /* 0x899A */
            if (P(a6 + 2) != 0) { act = SLOW; break; }
            if (!f8918 || S(a6 + 4) < 0x18) break;
            act = TURN_TO; break;
        case 3:                                          /* 0x89BA */
            if (P(a6 + 2) != 0) { act = SLOW; break; }
            if (!f891c || S(a6 + 4) < 0x18) break;
            act = (P(a6 + 4) & 0x80) ? TURN_AWAY : TURN_TO; break;
        default:                                         /* 4..6: 0x89EC */
            if (f8918) act = TURN_AWAY;
            break;
        }
        if (act == SLOW) { W(a6 + 2, P(a6 + 2) - 3); W(0x8764, 1); }
        else if (act == TURN_TO || act == TURN_AWAY) {   /* 0x89DC / 0x89EC..0x8A24: turn the heading by 2 toward (or away from) the ship */
            unsigned d0 = aim_angle(S(a6 + 8), S(a6 + 12));
            if (act == TURN_AWAY) { if (!f8918) goto moved_on; d0 += 0x80; }
            unsigned d3 = P(a6 + 6);
            d0 = (d0 - d3) & 0xFF;
            if (d0) { if (d0 >= 0x80) d3 -= 4; d3 += 2; W(a6 + 6, d3 & 0xFF); }
        }
    moved_on:;
        /* 0x8A42: move */
        unsigned a5 = 0x871C + 8 * type;
        int d3 = i16((int)P(a5) + (int)P(0x8766));
        int mode = S(0x8764);
        if (mode >= 1) { if (mode == 1) { if (d3 <= 0x15E) d3 = 0x15E; } else d3 = 0; }
        int32_t v1, v2; vec8648(P(a6 + 6), d3, &v1, &v2);
        w32(0x8868, (uint32_t)v1); w32(0x886C, (uint32_t)v2);
        uint32_t d1 = (uint32_t)v1 + p32(a6 + 8), d2 = (uint32_t)v2 + p32(a6 + 12);
        if (mode != 1) { d1 -= p32(0x448); d2 -= p32(0x44C); }
        w32(a6 + 8, d1); w32(a6 + 12, d2);
        x = (int16_t)(d1 >> 16); y = (int16_t)(d2 >> 16);
        int gone = 0;
        if (mode != 1 && (x < 0 || y < 0x18 || x > 0xD0 || y > 0xF8)) gone = 1;
        if (!gone) {
            game_hooks.sprite(x, y, (int)((((P(a6 + 6) + 8) >> 4) & 0xF) + P(a5 + 2)));
            int hit = fighter_hit(x, y);
            int r = 0;
            if (!hit) { r = map_hit_box6(x, y); if (r == 1) hit = 1; }
            if (!hit) {
                if (type != 1 && r == 2 && S(a6 + 4) > 0x20) { W(a6 + 4, 0); W(a6 + 6, (P(a6 + 6) + 0x40) & 0xFF); }
                continue;
            }
            fx_explode(1, x, y, (int32_t)p32(0x8868), (int32_t)p32(0x886C));      /* 0x0CFA */
            game_hooks.sound(P(a5 + 6));
            score_tbl(0x865C + P(a5 + 4));
            if (type >= 4) {
                if (type >= 7) {                         /* 0x8B98 */
                    W(0x8C2C, 1); W(a6, 0);
                    popup_spawn(x, y, player_rng() & 3);
                } else {                                 /* 0x8BB6 */
                    W(a6, 0); W(0x922A, P(0x922A) + 1);
                    if (P(0x922A) == 4) popup_spawn(x, y, P(0x91EE));
                }
                continue;
            }
            W(a6, 0); continue;                          /* types 1..3: just gone */
        }
        /* 0x8BD6: left the area */
        if (type < 7) { W(a6, 0); continue; }
        if (type == 7) {                                 /* comes back as type 8, aimed at the ship */
            W(a6, 8); W(a6 + 2, 0x18); W(a6 + 4, 0); W(a6 + 6, aim_angle(S(a6 + 8), S(a6 + 12)));
            continue;
        }
        W(0x8C2C, 2); W(a6, 0);
    }
}

/* ---------- director ---------- */
static void spawn_pos(int *x, int *y, unsigned *ang) {  /* 0x8E34 */
    unsigned a0 = 0x869C + ((player_rng() & 3) << 2) + (P(0x3C) << 4);
    *x = S(a0); *y = S(a0 + 2);
    *ang = aim_angle(*x, *y);
}
static void spawn_timer(unsigned a6) {                   /* 0x8DDC */
    W(a6, P(a6) - 1);
    if (S(a6) >= 0) return;
    W(a6, P(0x8C1E));
    W(a6, P(a6) + (player_rng() & 0x1F));
    if (P(0x8C2C) == 2) W(a6, P(0x8C20));
    int x, y; unsigned ang; spawn_pos(&x, &y, &ang);
    enemy_spawn_88c2((player_rng() & 1) + 2, x, y, ang);
    if (P(0x95B0) && P(0x8C2C) != 2) game_hooks.sound(0x117);
}

static void formation_check(void) {                      /* 0x9230: start the formation attack */
    W(0x922C, P(0x922C) + 1);
    if (S(0x922C) < 0x320 || P(0x8C2C) == 3 || S(0x91E8) < 0x118) return;
    W(0x922C, 0); W(0x922E, P(0x8C2C)); W(0x8C2C, 4);
    if (P(0x95B0)) game_hooks.sound(0x118);
    for (int i = 0; i < 5; i++) W(0x91F2 + 6 * i, 1);
    unsigned a0 = 0x7392;
    for (int i = 0; i < 7; i++) { if (P(a0)) break; a0 += 0x22; }
    W(0x9214, P(a0 + 6)); W(0x9218, P(a0 + 8));
    unsigned d0 = player_rng() & 3; W(0x9116, d0);
    game_hooks.records(0x9118 + (d0 << 5));
    d0 = player_rng() & 1; if (S(0x74A2) >= 0x10) d0++;
    W(0x91EA, d0);
    a0 = 0x90FE + (d0 << 3);
    W(0x91EC, P(a0)); W(0x91EE, P(a0 + 2)); W(0x91F0, P(a0 + 4));
    W(0x922A, 0);
    w32(0x9210, 0x866C + 16 * d0);
    snd_bf26(0x302);
}

static void formation_attack(void) {                     /* 0x9338 */
    W(0x91E8, 0);
    int d1 = i16(S(0x9214) - S(0x75EC)), d2 = i16(S(0x9218) - S(0x75F0));
    if (d1 > 0x1FF) d1 = i16(d1 - 0x400);
    if (d1 < -0x200) d1 = i16(d1 + 0x400);
    if (d2 > 0x2FF) d2 = i16(d2 - 0x600);
    if (d2 < -0x300) d2 = i16(d2 + 0x600);
    d1 += 0x68; d2 += 0x88;
    W(0x921E, d1); W(0x9220, d2);
    unsigned ang = aim_angle(d1, d2); W(0x921C, ang);
    int d3 = 0x140;
    if (d1 >= 8 && d1 <= 0xC8 && d2 >= 0x28 && d2 <= 0xE8) d3 = i16((int)P(0x91F0) + (int)P(0x8766));
    int32_t v1, v2; vec8648(ang, d3, &v1, &v2);
    w32(0x9222, (uint32_t)v1); w32(0x9226, (uint32_t)v2);
    w32(0x9214, p32(0x9214) + (uint32_t)v1); w32(0x9218, p32(0x9218) + (uint32_t)v2);
    d1 = S(0x9214); d2 = S(0x9218);
    if (d2 < 0) d2 += 0x600;
    if (d2 >= 0x600) d2 -= 0x600;
    d1 &= 0x3FF;
    W(0x9214, d1); W(0x9218, d2);
    radar_sprite((unsigned)d1, (unsigned)d2, 0x477);
    unsigned a5 = 0x9198 + 20 * P(0x9116);
    for (unsigned a6 = 0x91F2, k = 0; k < 5; k++, a6 += 6, a5 += 4) {
        if (P(a6) == 0) continue;
        int x = i16(S(0x921E) + S(a5)), y = i16(S(0x9220) + S(a5 + 2));
        W(a6 + 2, x); W(a6 + 4, y);
        if (x < 0 || x >= 0xD0 || y < 0x18 || y >= 0xF8) continue;
        unsigned pat = ((((P(0x921C) + 7) & 0xFF) >> 4) + P(0x91EC)) & 0xFFFF;
        if (a6 != 0x91F2) pat += 0x400;
        game_hooks.sprite(x, y, (int)pat);
        if (!(player_zone_hit(x, y) || enemy_hit_cb0(x, y) || bullet_hit_point(x, y) || enemy_hit_a84(x, y) || map_hit_box6(x, y) == 1)) continue;
        W(a6, 0);
        fx_explode(1, x, y, (int32_t)p32(0x9222), (int32_t)p32(0x9226));
        score_tbl(p32(0x9210));
        game_hooks.sound(0x206);
    }
    if (P(0x91F2)) { fighters_update(); return; }        /* flagship alive: 0x95A8 */
    score_tbl(p32(0x9210));
    W(0x8C2C, P(0x922E)); W(0x922A, 0); W(0x922C, 0);
    if (P(0x95B0)) game_hooks.sound(P(0x922E) == 2 ? 0x119 : 0x116);
    for (unsigned a6 = 0x91F8, k = 0; k < 4; k++, a6 += 6) {
        if (P(a6) == 0) { W(0x922A, P(0x922A) + 1); continue; }
        enemy_spawn_88c2(P(0x91EA) + 4, S(a6 + 2), S(a6 + 4), P(0x921C));
    }
    if (P(0x922A) == 4) popup_spawn(S(0x91F4), S(0x91F6), P(0x91EE));
    fighters_update();
}

static void enemy_director_(void) {                              /* 0x8C50 */
    int d0 = S(0x8C18);
    if (d0 >= 0) {
        if (d0 <= 0x44) {
            game_hooks.records(d0 <= 0x10 ? 0x8C40 : 0x8C30);
            game_hooks.sprite(0x68, (d0 << 2) & 0xFFFF, 0xF78);
            if (P(0x8C18) == 0x20) W(0x75E2, 3);
        }
        W(0x8C18, P(0x8C18) - 1);
    }
    formation_check();                                   /* 0x9230 */
    int skip_dec = 0, to_timers = 0;
    if (S(0x8C22) <= 0xC8) {
        if (!P(0x95B0)) game_hooks.records((P(0x8E60) & 8) ? 0x9004 : 0x8FE8);   /* 0x9020 */
        if (P(0x8C22) == 0) {
            if (P(0x8C2C) == 1) { W(0x8C2C, 2); to_timers = 1; }
            skip_dec = 1;
        }
    }
    if (!to_timers) {
        if (!skip_dec) W(0x8C22, P(0x8C22) - 1);
        unsigned d7 = P(0x8C2C);
        if (d7 == 4) { formation_attack(); return; }
        if (P(0x8C2A) != 0) {
            W(0x8C2A, P(0x8C2A) - 1);
            if (P(0x8C2A) == 0 && S(0x8C22) > 0) snd_bf26(0x305);
            if (d7 != 3) { W(0x8C2C, 0); fighters_update(); return; }
        }
        if (d7 == 0) W(0x8C2C, 1);
        if (P(0x8C2C) == 2) {
            if (S(0x8C2E) < 0) { W(0x8C2E, 1); if (P(0x95B0)) game_hooks.sound(0x119); }
            W(0x8C2E, P(0x8C2E) - 1);
            if (P(0x8C2E) == 0) {
                snd_bf26(0x306);
                W(0x8C2E, P(0x95B0) ? 0x6E : 0xF0);
            }
        } else W(0x8C2E, 0xFFFF);
        if (P(0x8C2C) != 2) {
            W(0x8C24, P(0x8C24) - 1);
            if (S(0x8C24) < 0) {
                W(0x8C24, P(0x8C1C)); W(0x8C2C, 3);
                int x, y; unsigned ang; spawn_pos(&x, &y, &ang);
                enemy_spawn_88c2(7, x, y, ang);
                snd_bf26(0x303);
            }
        }
    }
    spawn_timer(0x8C26); spawn_timer(0x8C28);            /* 0x8DC8 */
    fighters_update();
}

/* ---------- drifting objects: 16 records of 0x10 bytes at 0xA798 (+0 active, +2 sprite, +6 heading, +8 / +0xC x / y as 16.16) ---------- */
static void drift_spawn_pos(int *x, int *y, unsigned *ang, unsigned *pat) {   /* 0xAA76: a random point just outside one of the four screen edges */
    unsigned d0 = player_rng();
    *ang = d0 & 0xFF; *pat = (d0 & 3) + 0x979;
    d0 = player_rng();
    if (d0 & 0x100) {
        *y = (d0 & 0x10) ? 0xF6 : 0x1A;
        *x = (player_rng() & 0x7F) + 0x28;
    } else {
        *x = (d0 & 0x10) ? 0xCE : 2;
        *y = (player_rng() & 0x7F) + 0x48;
    }
}
static void drift_move(void) {                           /* 0xA92E */
    for (int i = 0; i < 16; i++) {
        unsigned a6 = 0xA798 + 0x10 * i;
        if (P(a6) == 0) continue;
        int32_t v1, v2; vec8648(P(a6 + 6), 0x5A, &v1, &v2);
        w32(0xA898, (uint32_t)v1); w32(0xA89C, (uint32_t)v2);
        uint32_t d1 = (uint32_t)v1 + p32(a6 + 8) - p32(0x448), d2 = (uint32_t)v2 + p32(a6 + 0xC) - p32(0x44C);
        w32(a6 + 8, d1); w32(a6 + 0xC, d2);
        int x = (int16_t)(d1 >> 16), y = (int16_t)(d2 >> 16);
        for (int j = 0; j < 16; j++) {                   /* two objects touching swap their headings */
            unsigned a0 = 0xA798 + 0x10 * j;
            if (j == i || P(a0) == 0) continue;
            if (absi(i16(S(a0 + 8) - x)) < 0xE && absi(i16(S(a0 + 0xC) - y)) < 0xE) {
                unsigned t = P(a6 + 6); W(a6 + 6, P(a0 + 6)); W(a0 + 6, t);
            }
        }
        if (x < 0 || y < 0 || x > 0xD0 || y > 0xF8) { W(a6, 0); continue; }
        game_hooks.sprite(x, y, (int)P(a6 + 2));
        (void)player_zone_hit(x, y);                     /* 0x78DE, 0x7BAA, 0x0A84: results unused, the shots are absorbed */
        (void)bullet_hit_point(x, y);
        (void)enemy_hit_a84(x, y);
        if (map_hit_box6(x, y) == 2) W(a6 + 6, (P(a6 + 6) - 0x80) & 0xFF);   /* bounce off solid tiles */
    }
}
void drift_update(void) {                                /* 0xAA2A */
    if (P(0xA796) == 0) return;
    W(0xAA28, P(0xAA28) - 1);
    if (S(0xAA28) < 0) {
        W(0xAA28, (player_rng() & 7) + 0xB);
        int x, y; unsigned ang, pat; drift_spawn_pos(&x, &y, &ang, &pat);
        if (map_hit_box6(x, y) != 2) {                   /* 0xA8FE: first free slot */
            for (int i = 0; i < 16; i++) {
                unsigned a0 = 0xA798 + 0x10 * i;
                if (P(a0)) continue;
                W(a0, 1); W(a0 + 2, pat); W(a0 + 4, 0); W(a0 + 6, ang); W(a0 + 8, x); W(a0 + 10, 0); W(a0 + 12, y); W(a0 + 14, 0);
                break;
            }
        }
    }
    drift_move();
}

/* debug.log: one line each time the alert state 0x8C2C changes (0 green, 1 yellow, 2 red, 3 attack wave, 4 formation) */
void enemy_director(void) {
    static int prev = -1; static unsigned frame;
    enemy_director_();
    frame++;
    if (settings.debug && (int)P(0x8C2C) != prev) {
        dlog("alert: frame %u 8C2C %d -> %u (8C2A=%u 8C22=%d 8C24=%d 922C=%d 91E8=%d mode95B0=%u round=%d)", frame, prev, P(0x8C2C), P(0x8C2A), S(0x8C22), S(0x8C24), S(0x922C), S(0x91E8), P(0x95B0), S(0x74A2) + 1);
        prev = (int)P(0x8C2C);
    }
}
