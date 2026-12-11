/* @port BOSC.X:9862 full  @port BOSC.X:9874 full  @port BOSC.X:96AA partial  @port BOSC.X:96BC full  @port BOSC.X:96CC full  @port BOSC.X:96DA full  @port BOSC.X:96E6 partial  @port BOSC.X:973E partial  @port BOSC.X:97AA partial  @port BOSC.X:97EC full  @port BOSC.X:9822 full  @port BOSC.X:9A64 partial  round setup in the original order: map clear, bases (0x74B4), asteroid scatter, 0x8870, counters, then the difficulty table; the rest of the setup is not traced yet
   @port BOSC.X:8870 full  counters copied from the stale values of the previous round (slot table cleared), 0x8C2A = 0x15E, 0x922C = 0, condition text cleared
   @port BOSC.X:903A full  records 0x9004
   Variables of the original that sit in the program image between 0x7000 and 0x8800 are written there too (world_poke16): the asteroid scatter
   reads that range as its random numbers, so the map depends on them. */
#include "game.h"
#include "settings.h"
#include "world.h"
#include "score.h"
#include "player.h"
#include "base.h"
#include "enemy.h"
#include <stdio.h>
GameParams game;
GameHooks game_hooks;
static unsigned lives_n, extra_digit, last_music;   /* 0x95B2, 0x95B6, 0x95B8 */
static int mode_orig;


static int lo(int v, int m) { return v < m ? m : v; }   /* the original's signed cmp/bge clamps */
static int hi(int v, int m) { return v > m ? m : v; }
static void put(int *f, unsigned addr, int v) { *f = v; world_poke16(addr, (unsigned)v & 0xFFFF); }

/* @port BOSC.X:A8E0 full  @port BOSC.X:0A22 full  @port BOSC.X:6F8E full  state; the first screen draw (0x7020 loop via 0x6E44) is the renderer's job  @port BOSC.X:D156 full  sprite list cleared
   Called by game_params_init in the order of 0x9862. */
static void game_round_reset(unsigned level, int original) {
    /* 0xA8E0: 16 records of 16 bytes at 0xA798 cleared, 0xAA28 = 0x78 */
    for (unsigned i = 0; i < 16; i++) world_poke16(0xA798 + 16 * i, 0);
    world_poke16(0xAA28, 0x78);
    /* 0x0A22: three 16-entry tables (stride 0x14) cleared, 40 words at 0x77CA cleared, 0x8C18 = per-round value (0xFFFF in ORIGINAL) */
    for (unsigned i = 0; i < 16; i++) { world_poke16(0x65E + 0x14 * i, 0); world_poke16(0x79E + 0x14 * i, 0); world_poke16(0x8DE + 0x14 * i, 0); }
    for (unsigned i = 0; i < 40; i++) world_poke16(0x77CA + 2 * i, 0);
    game.v8c18 = original ? 0xFFFF : (int)world_peek16(0xBF34 + 2 * level);
    world_poke16(0x8C18, (unsigned)game.v8c18);
    /* 0x6F8E: start scroll from 0x6DE8 (set by 0x74B4); the 8x8 tiles at map column 60, rows y-4.. are cleared (player start) */
    world_poke16(0x75EC, 0x200);          /* 0x6F8E: move.w #$200,$75EC (start x = map column 64; disassembly showed it as junk after the data word 0x6F8C) */
    unsigned d7 = world_peek16(0x6DE8);
    world_poke16(0x75F0, d7);
    d7 >>= 3;
    world_poke16(0x6F8C, d7); game.scroll_y = (int)d7;
    world_poke16(0x7042, 0x31);
    world_poke16(0x7044, d7 - 0xF);
    world_poke16(0x003C, 0); world_poke16(0x7600, 0);
    game_hooks.sprites_clear();           /* 0xD156 (0xE82600 priority register: hardware, not needed) */
    for (unsigned r = 0; r < 8; r++) {
        unsigned y = (d7 - 4 + r) & 0xFFFF;
        if (y < WORLD_H_TILES) for (unsigned c = 0; c < 8; c++) world_set((int)(60 + c), (int)y, 0);
    }
}

/* 0x9862 up to the scatter: a new round's map (0x9874 onwards is round_screen, also used alone after a lost ship) */
static void round_world(unsigned level, int original) {
    world_poke16(0x74A2, level);          /* round - 1 */
    world_poke16(0x95B0, (unsigned)original);
    world_clear();                        /* 0x6ED8 */
    world_place_bases(level, original);   /* 0x74B4 */
    world_generate(level);                /* 0x6EEE */
}
void game_params_init(unsigned level, int original);
/* 0x9874..0x9A5C: panel, counters, round state, difficulty */
static void round_screen(unsigned level, int original) {
    int d;
    game_hooks.panel(); game_hooks.scores(); game_hooks.round_draw(level); game_hooks.lives_draw(lives_n);   /* 0xD1BE 0x7C74 0x9C94 0x9CD0 */
    /* 0x8870 (before this round's difficulty is known: the copies come from the previous round's values) */
    for (unsigned i = 0; i < 16; i++) world_poke16(0x8768 + 16 * i, 0);
    game.v8c22 = (int)world_peek16(0x8C1A); game.v8c24 = (int)world_peek16(0x8C1C);
    game.v8c26 = (int)world_peek16(0x8C1E); game.v8c28 = (int)(world_peek16(0x8C1E) >> 1);
    world_poke16(0x8C22, (unsigned)game.v8c22); world_poke16(0x8C24, (unsigned)game.v8c24);
    world_poke16(0x8C26, (unsigned)game.v8c26); world_poke16(0x8C28, (unsigned)game.v8c28);
    world_poke16(0x8C2A, 0x15E); world_poke16(0x922C, 0);
    game_hooks.records(0x9004);                           /* 0x903A */
    game_round_reset(level, original);    /* 0xA8E0, 0x0A22, 0x6F8E */
    /* 0x98A4..0x98CC */
    put(&game.v8c2a, 0x8C2A, 0xC8); put(&game.v8c2c, 0x8C2C, 0); put(&game.v78dc, 0x78DC, 0);
    put(&game.v7e6e, 0x7E6E, 0); put(&game.v91e8, 0x91E8, 0); put(&game.v95ae, 0x95AE, 0);
    /* 0x98D4.. difficulty */
    if (original) {                       /* 0x98D4: mode ORIGINAL */
        unsigned n = level + 1;
        d = hi(4 + 8 * (int)(n / 6) + 2 * (int)(n % 6), 0x32);   /* 0x98EA..0x98FE: remainder added twice (add.w d0,d1 at 0x98F6 and 0x98F8) */
    } else {                              /* 0x990C: LEVEL 1..3 (round 1/17/33 + n) */
        int a = (int)(level & 0x30);
        d = ((a >> 1) + a + 3 * (int)(level & 0xF)) >> 1;
    }
    put(&game.diff, 0x95B4, d);
    dlog("round start: round=%u mode=%s difficulty=%d", level + 1, original ? "ORIGINAL" : "LEVEL", d);
    put(&game.v7e78, 0x7E78, lo(200 - 5 * d, 0x1E));
    put(&game.v7e76, 0x7E76, lo(0xBE - 6 * d, 1));
    put(&game.v8766, 0x8766, hi(5 * d, 0x96));
    put(&game.v8916, 0x8916, 3 * d + 0x2C);
    put(&game.v891a, 0x891A, 2 * d + 0x5C);
    put(&game.v75fe, 0x75FE, hi(8 * d + 0x130, 0x1C0));
    put(&game.v0aca, 0x0ACA, hi(5 * d + 0x58, 0xE0));
    put(&game.v8c20, 0x8C20, lo(0x78 - 2 * d, 0x23));
    put(&game.v8c1e, 0x8C1E, lo(200 - 4 * d, 0x41));
    put(&game.v8c1c, 0x8C1C, lo(0x708 - 30 * d, 0x384));
    put(&game.v8c1a, 0x8C1A, lo(0x2328 - 360 * d, 0x19C8));
    world_poke16(0x75E2, 0);              /* 0x9A5C */
}

/* 0x9862: complete round start */
void game_params_init(unsigned level, int original) { round_world(level, original); round_screen(level, original); }

/* ================= game flow: 0x96AA .. 0x9858 ================= */
enum { G_OFF, G_BLAST, G_RUN, G_INTRO, G_CLEAR_WAIT, G_CONT, G_HISCORE, G_EOS };
static int gstate, wait_n, cont_d, cont_n, level_cur;

static void music_set(unsigned d0) {      /* @port BOSC.X:9694 full  0x9694: new music command only when it changed (0x95B8) */
    if (d0 == last_music) return;
    last_music = d0; game_hooks.sound(d0 & 0xFFF);
}
static void music_select(unsigned level) { /* @port BOSC.X:967A full */
    if (!mode_orig) music_set(world_peek16(0x95BA + 2 * level));
}
void game_note_music(unsigned cmd) { last_music = cmd; }   /* 0xA646: the intro stores 0x104 in 0x95B8 */
int game_active(void) { return gstate != G_OFF; }
unsigned game_lives(void) { return lives_n; }

/* 0x9A64..0x9AC6: after the screen setup, "BLAST OFF!" is shown for 0x29 frames */
static void blast_begin(void) {
    game_hooks.records(0x9C5A);                          /* BLAST OFF! / ______ / 1UP etc. */
    player_update(); scroll_update(); bases_update();          /* 0x7910, 0x7602, 0x80BE: first frame before the countdown */
    game_hooks.sound(0x300 + (world_peek16(0xA794) ? 0 : 8));   /* 0xBF26 */
    wait_n = 0x29; gstate = G_BLAST;
}
static void blast_end(void) {
    world_poke16(0x75E2, 1);
    game_hooks.records(0x9C68);                          /* erases BLAST OFF! */
    if (mode_orig) music_set(0x115);
    gstate = G_RUN;
}

static EosView eos;
const EosView *game_eos(void) { return eos.on ? &eos : 0; }

static void round_begin(void) {            /* 0x96CC: music, new map, round start */
    eos.on = 0;
    music_select((unsigned)level_cur);
    game_params_init((unsigned)level_cur, mode_orig);
    blast_begin();
}
static void respawn(void) {                /* 0x96DA: same map, next ship */
    music_select((unsigned)level_cur);
    round_screen((unsigned)level_cur, mode_orig);
    blast_begin();
}

void game_begin(unsigned level, int original) {   /* 0x96BC (score and lives were reset by the title: 0x7C52 / 0xA3C4) */
    mode_orig = original; level_cur = (int)level;
    extra_digit = 5; lives_n = 3;
    world_poke16(0x74A2, level);
    round_begin();
}

/* @port BOSC.X:7DE2 full  new hi-score screen: text records 0x7D7E, the 8 hi-score words 0x7C32 as 2x2 big digits
   (tile quads at 0x7D2E + 8*digit) on BG page 1 from row 16 col 4 (each leading zero moves the start one tile right;
   all zero = no screen), then 0x5DC frames (ORIGINAL 0x168) with 0x36 += 1 & 0x1FF per frame, a button (0x60) ends it. */
static int hiscore_screen(void) {
    unsigned d[8], i = 0;
    game_hooks.records(0x7D7E);
    for (int k = 0; k < 7; k++) d[k] = score_hi_digit(k);
    d[7] = world_peek16(0x7C40);
    int col = 4;
    while (i < 8 && d[i] == 0) { col++; i++; }
    if (i == 8) return 0;
    for (; i < 8; i++, col += 2) {
        unsigned a = 0x7D2E + 8 * (d[i] & 0x1FFF);
        game_hooks.cell(16, col,     world_peek16(a));
        game_hooks.cell(16, col + 1, world_peek16(a + 2));
        game_hooks.cell(17, col,     world_peek16(a + 4));
        game_hooks.cell(17, col + 1, world_peek16(a + 6));
    }
    world_poke16(0x36, (world_peek16(0x36) + 1) & 0x1FF);   /* first of the count + 1 iterations runs in this frame */
    wait_n = mode_orig ? 0x168 : 0x5DC;
    return 1;
}

/* 0x97CC..: game over after the hi-score check */
static int game_over_rest(void) {
    game_hooks.sound(0x100);
    unsigned limit = mode_orig ? 0x63 : 0x30;
    if (limit <= (unsigned)level_cur) { gstate = G_OFF; return 1; }          /* back to the title (0x96B0) */
    game_hooks.panel();                                    /* 0x97EC: continue screen */
    game_hooks.records(0x9BF8);
    game_hooks.scores(); game_hooks.round_draw((unsigned)level_cur);
    if (!mode_orig) { last_music = 0x109; game_hooks.sound(0x109); }
    cont_d = 0x415; cont_n = 0x3C; gstate = G_CONT;
    return 0;
}
/* 0x97AA: game over */
static int game_over(void) {
    if (score_hi_flag()) {                                 /* 0x97AA: new hi-score: jingle, then the screen 0x7DE2 */
        game_hooks.sound(mode_orig ? 0x112 : 0x107);
        if (hiscore_screen()) { gstate = G_HISCORE; return 0; }
    }
    return game_over_rest();
}
static void eos_begin(void);
static void round_clear(void) {           /* 0x973E */
    level_cur++; world_poke16(0x74A2, (unsigned)level_cur);
    if (mode_orig) {
        if (level_cur < 0x63) { round_begin(); return; }
        game_hooks.records(0x9BEA); wait_n = 0x12D; gstate = G_CLEAR_WAIT; return;   /* 0x9758: 0x12D frames, then game over */
    }
    if (level_cur & 0xF) { round_begin(); return; }
    game.diff = level_cur >> 4;                            /* 0x95B4 */
    world_poke16(0x95B4, (unsigned)game.diff);
    eos_begin();                                           /* 0xBC70, then 0x9798 (diff >= 3: game over) or the intro */
}
/* ================= end of a 16-round set: 0xBC70 .. 0xBF24 =================
   @port BOSC.X:BC70 full  results screen + DRIVE.GRD scrolling up through graphic page 0 + (after round 48) PLANET.GRD and the ending texts
   @port BOSC.X:A494 full  GVRAM fill: only used here (page 0 rows 256..511 cleared), kept as EosView.clr / the empty rows
   @port BOSC.X:BE34 full  3-digit big number (hundreds, tens, units; no zero blanking)
   @port BOSC.X:BE52 full  one 2x2 big digit from 0x7D2E
   Graphic page 0 is not materialised: EosView says which DRIVE rows sit in which page rows (see game.h). */
enum { E_SETUP, E_RUN, E_FADE, E_REC, E_SLIDE, E_WAIT, E_DONE };
static int esub, e_d0, e_cnt, e_y, e_wait;   /* e_d0 = loop counter 0x708..0, e_cnt = 0xBC64, e_y = 0xBC6E */
static unsigned e_recp, e_durp;              /* 0xBC66 / 0xBC6A in the text phase */

static void big_digit(int row, int col, unsigned d) {      /* 0xBE52 */
    unsigned a = 0x7D2E + ((8 * d) & 0xFFFF);
    game_hooks.cell(row, col,     world_peek16(a));
    game_hooks.cell(row, col + 1, world_peek16(a + 2));
    game_hooks.cell(row + 1, col,     world_peek16(a + 4));
    game_hooks.cell(row + 1, col + 1, world_peek16(a + 6));
}
static void big_number3(int row, int col, unsigned v) {    /* 0xBE34: divu #100, divu #10 (ext.l of the word) */
    unsigned n = (unsigned)(int32_t)(int16_t)v;
    unsigned q = (n / 100) & 0xFFFF, r = (n % 100) & 0xFFFF;
    big_digit(row, col, q);
    big_digit(row, col + 2, r / 10);
    big_digit(row, col + 4, r % 10);
}
static void reg_add(unsigned a, int d) { world_poke16(a, (world_peek16(a) + (unsigned)d) & 0x1FF); }

static void eos_begin(void) {
    eos.on = 1; eos.rows = 0; eos.clr = 0; eos.planet = 0;  /* 0xA494: page 0 rows 256..511 = 0 */
    world_poke16(0x30, 0); world_poke16(0x32, 0x100); world_poke16(0x38, 0x100);
    game_hooks.sprites_clear();
    esub = E_SETUP; gstate = G_EOS;                           /* first vblank (0xBC98) */
}
static void eos_after(void);
static void eos_text_start(void) {                            /* 0xBE86..0xBECC */
    eos.planet = 1;                                            /* PLANET.GRD 48x48 8bpp at page 0 (32, 88) */
    game_hooks.sound(0x10A);
    e_recp = 0xAF20; e_durp = 0xAF38; esub = E_REC;
}
/* One frame of 0xBC70; returns like game_frame. */
static int eos_frame(void) {
    game_hooks.sprites_clear();                               /* the vblank empties the sprite list every frame ($40 = 0) */
    for (;;) switch (esub) {
    case E_SETUP:                                             /* 0xBC9E..0xBD18 */
        game_hooks.panel(); game_hooks.scores(); game_hooks.lives_draw(lives_n); game_hooks.round_draw((unsigned)level_cur);
        game_hooks.records(world_ptr(0xAD8A + 4 * (unsigned)game.diff));
        big_number3(45, 9, world_peek16(0xAD86));             /* $EBF692: continues */
        big_number3(50, 9, world_peek16(0xAD88));             /* $EBF912: ships lost */
        game_hooks.sound(0x106);
        e_cnt = 0; e_y = 0x29E; e_d0 = 0x708; esub = E_RUN;
        /* fall through: first loop iteration in this frame */
    case E_RUN:                                               /* 0xBD1C..0xBE24 */
        if (e_d0 <= 0x528 && e_cnt <= 0x300) {
            reg_add(0x32, 1);
            e_y--;
            world_poke16(0x3C, 0);                            /* ship pattern 0x7D at angle 0 */
            game_hooks.sprite(0x30, e_y, 0xF7D);
            game_hooks.sprite(0x58, e_y, 0xF7D);
            game_hooks.sprite(0x80, e_y, 0xF7D);
            if (e_cnt < 0x200) eos.rows = e_cnt + 1;          /* DRIVE row e_cnt -> page row e_cnt (x 16..175, colour 0x80+n) */
            else eos.clr = e_cnt - 0x200 + 1;                 /* 0xBDD2: from page row 0 the rows are cleared again */
            e_cnt++;
        }
        reg_add(0x36, -1);
        if (world_peek16(0x38)) reg_add(0x38, 1);
        if (--e_d0 < 0) {
            if (game.diff != 3) esub = E_DONE;
            else { game_hooks.sound(0x100); e_wait = 0x66; esub = E_FADE;   /* 0x65 vblanks, drawing in the frame after */ }   /* 0xBE6E */
        }
        return 0;
    case E_FADE:
        if (--e_wait > 0) return 0;
        eos_text_start(); break;
    case E_REC: {                                             /* 0xBECC: next text record, then its hold time */
        game_hooks.records(world_ptr(e_recp)); e_recp += 4;
        e_wait = (int)world_peek16(e_durp); e_durp += 2;
        if (!e_wait) { esub = E_DONE; break; }
        reg_add(0x38, 1); esub = E_SLIDE; return 0;
    }
    case E_SLIDE:                                             /* 0xBEF4: BG1 slides 256 pixels */
        if (world_peek16(0x38) & 0xFF) { reg_add(0x38, 1); return 0; }
        esub = E_WAIT; e_wait--; return 0;                    /* 0xBF14: first of the hold frames */
    case E_WAIT:
        if (e_wait > 0) { e_wait--; return 0; }
        esub = E_REC; break;
    case E_DONE:
        eos_after(); return gstate == G_OFF;
    }
}
static void eos_after(void) {                                  /* back in 0x9798 */
    if (game.diff >= 3) { if (game_over()) gstate = G_OFF; return; }
    gstate = G_INTRO; game_hooks.intro(game.diff);             /* 0xA5E2, then 0x96CC */
}
void game_intro_done(void) { if (gstate == G_INTRO) round_begin(); }

/* @port BOSC.X:9AC8 full  one frame of the round. Returns 0 = running, 1 = ship lost, 2 = round cleared.
   The debug key check at 0x9BBC (IOCS key sense) and the shift-key flag 0xA794 are keyboard features of the X68000 and are left out. */
static int game_tick(void) {
    player_update();                                         /* 0x7910 */
    scroll_update();                                         /* 0x7602 */
    if (world_peek16(0x7E6E) == 8) {                         /* all bases destroyed */
        world_poke16(0x95AE, world_peek16(0x95AE) + 1);
        world_poke16(0x7600, 0); world_poke16(0x75FE, 0); world_poke16(0x75E2, 0);
    } else {
        bases_update();
        if ((int16_t)world_peek16(0x78DC) <= 0) { enemy_director(); drift_update(); }
    }
    explosions_big_update(); explosions_small_update(); popups_update();
    if (world_peek16(0x78DC) == 1 && (mode_orig || lives_n == 0)) music_set(0x100);        /* 0x9B32 */
    unsigned cnt = world_peek16(0x95AE);
    if (cnt == (unsigned)((mode_orig << 5) + 0x40)) {                                       /* 0x9B58: last enemies left */
        if (mode_orig) music_set(0x113);
        else if (world_peek16(0x961A + 2 * world_peek16(0x74A2)) == 0) music_set(0x100);
    }
    if (world_peek16(0x78DC) >= 0x80) return 1;
    if ((int)((mode_orig << 7) + 0x80) <= (int16_t)cnt) return 2;
    return 0;
}

/* @port BOSC.X:A1A2 full  demo start: 0x74A2 = 1, then the complete round start 0x9862 (mode 0x95B0 and the spare ships are
   whatever the last game left; no round music select). The date/hour greetings that follow are drawn by title.c. */
void game_demo_begin(void) {
    mode_orig = world_peek16(0x95B0) != 0;
    level_cur = 1; eos.on = 0;
    game_params_init(1, mode_orig);
    blast_begin();
}
int game_demo_blast(void) {
    if (--wait_n > 0) return 0;
    blast_end(); gstate = G_OFF;               /* the title loop, not game_frame, drives the demo */
    return 1;
}
/* @port BOSC.X:A204 full  one demo frame (the button check is the title loop's) */
int game_demo_tick(void) {
    game_hooks.sprites_clear();
    return game_tick();
}

int game_frame(unsigned hit) {
    switch (gstate) {
    case G_BLAST:
        if (--wait_n <= 0) blast_end();
        break;
    case G_CLEAR_WAIT:
        if (--wait_n <= 0) return game_over();
        break;
    case G_RUN: {
        if (!GAME_TICK_READY) { fprintf(stderr, "[BOS] round start done (frame tick 0x9AC8 not ported yet): back to the title\n"); gstate = G_OFF; return 1; }
        if (extra_digit == score_digit(3)) {              /* 0x96E6: extra ship */
            extra_digit ^= 5; lives_n++;
            game_hooks.lives_draw(lives_n); game_hooks.sound(0x201);
        }
        game_hooks.sprites_clear();
        int r = game_tick();
        if (r < 1) break;
        if (r == 1) {                                       /* 0x971E: ship lost */
            world_poke16(0xAD88, world_peek16(0xAD88) + 1);
            if (lives_n == 0) return game_over();
            lives_n--;
            if (world_peek16(0x7E6E) != 8) { respawn(); break; }
        }
        round_clear();
        break;
    }
    case G_EOS:
        return eos_frame();
    case G_HISCORE:                                         /* 0x7E3A loop: input check after the vblank, then the next iteration */
        if ((hit & 0x60) || --wait_n < 0) return game_over_rest();
        world_poke16(0x36, (world_peek16(0x36) + 1) & 0x1FF);
        break;
    case G_CONT: {                                          /* 0x9822..0x9858: TIME_5 countdown, a button continues */
        if (hit & 0x60) {                                   /* 0x9858 */
            world_poke16(0xAD86, world_peek16(0xAD86) + 1);
            score_reset(); extra_digit = 5; lives_n = 3;
            round_begin(); break;
        }
        if (--cont_n <= 0) {
            cont_d--; game_hooks.cell(24, 14, (unsigned)cont_d);
            if (cont_d <= 0x410) { gstate = G_OFF; return 1; }
            cont_n = 0x3C;
        }
        break;
    }
    default: break;
    }
    return 0;
}
