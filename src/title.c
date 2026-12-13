/* Start screen = original layer stack, static final state of the title scene:
   GVRAM (256-colour graphic plane: bg colour 8 + LOGO.GRD at (256,64), scrolled X=0x100)
   + BG1 (64x64 map, scroll 0,256) + BG0 (same map, scroll 0,0), 8x8 4bpp tiles, tile pixel 0 = transparent.
   Text records come from BOSC.X exactly as routine 0x6DEA parses them (x, y, palette, chars; 1=next, 0=end).
   This file holds the state and the logic only; drawing is done by each port (src/sdl/title_sw.c, src/psp/title_ge.c).
   Formats and routine addresses: see docs/original-formats.md and docs/engine-notes.md. Coverage of the original is tracked with port tags (tools/port_coverage.py).

   @port asset:BOSCOLG.DAT full
   @port asset:BOSCOLS.DAT full
   @port asset:PALETST.DAT full
   @port asset:LOGO.GRD full
   @port asset:PCGDATA.DAT full
   @port BOSC.X:hw:PALETTE partial graphic + sprite/BG palettes loaded and animated; no brightness/contrast */
#include "title.h"
#include "audio.h"
#include "score.h"
#include "world.h"
#include "game.h"
#include "player.h"
static void hooks_install(void);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HU_HDR 64
#define REC_PANEL 0xD201   /* right-hand panel + playfield blanks */
#define REC_CREDITS 0x9D52 /* (c) 1981 NAMCO / ARRANGED BY ... */

static uint16_t gpal_raw[256], spal_raw[256];   /* raw GRB+I words; BG/sprite entry == 0x0000 is transparent */
static unsigned char *grd_logo, *grd_xlogo, *pcg, *code, *palst, *grd_drive, *grd_planet, *chrsub_dat, patmem[192 * 128];
static size_t chrsub_len;
static uint16_t vbl;                           /* shadow counter $3E of the original vblank handler */
static size_t code_len;
static uint16_t bgmap[64 * 64];
static TitleState st;
static void attract_enter(void);
static void panel(void);
static unsigned pending_hit, prev_in, held_in;   /* latched presses (A500) */

uint32_t title_rgb(unsigned w) {
    unsigned g = (w >> 11) & 31, r = (w >> 6) & 31, b = (w >> 1) & 31, i = w & 1;
    unsigned R = (((r << 1) | i) * 255) / 63, G = (((g << 1) | i) * 255) / 63, B = (((b << 1) | i) * 255) / 63;
    return 0xFF000000u | (R << 16) | (G << 8) | B;
}

static unsigned char *need(Disk *d, const char *n, size_t *sz) {
    unsigned char *p = dim_read(d, n, sz);
    if (!p) fprintf(stderr, "missing %s on disk image\n", n);
    return p;
}

static void parse_palette(const unsigned char *p, uint16_t *raw) {
    for (int i = 0; i < 256; i++) raw[i] = (uint16_t)((p[i * 2] << 8) | p[i * 2 + 1]);
}

/* @port BOSC.X:6DEA full  text-record parser; writes the engine's bgmap instead of BG page RAM */
static void put_records(size_t a) {
    a += HU_HDR;
    for (;;) {
        if (a + 3 > code_len) return;
        unsigned x = code[a], y = code[a + 1], pal = code[a + 2]; a += 3;
        for (;;) {
            if (a >= code_len) return;
            unsigned c = code[a++];
            if (c < 2) { if (c == 0) return; break; }
            if (c < 0x60) c -= 0x20;
            if (x < 64 && y < 64) bgmap[y * 64 + x] = (uint16_t)((pal << 8) + c);
            x++;
        }
    }
}

/* ---- data read straight from the program image ---- */
static unsigned rd16(size_t a) { a += HU_HDR; return (unsigned)(code[a] << 8 | code[a + 1]); }
static unsigned rd32(size_t a) { return rd16(a) << 16 | rd16(a + 2); }

#define REC_SCORETABLE 0x9DEF
#define REC_MENU 0x9EF8
#define REC_PUSH 0x9DAE
#define REC_ROUND 0x9C76      /* "ROUND" number cell, digits patched at 0x9C79/0x9C7A */
#define REC_LIVES_CLR 0x9C7C
#define REC_MT_HEAD 0xAAD6
#define MT_TEXT 0xAB5F        /* 14 entries x 26 bytes */
#define MT_CMD 0xACCC         /* 14 words: TRAP #0 command, 0 = exit */
#define LEVEL_TEXT_PTRS 0xA51E
#define REC_NIGHT 0xA074      /* "YORU OSOKU MADE / GOKURO-SAMA.." */
#define DATE_TABLE 0x9F82     /* 4 x (u32 BCD month<<8|day, u32 text record) */

/* @port BOSC.X:CF58 partial  loads 6 of the 16 data files (+XLOGO), the title text records and the hi-score; no game init */
int title_init(Disk *d) {
    size_t s;
    unsigned char *pg = need(d, "BOSCOLG.DAT", &s), *ps = need(d, "BOSCOLS.DAT", &s);
    grd_logo = need(d, "LOGO.GRD", &s);
    grd_xlogo = need(d, "XLOGO.GRD", &s);         /* @port asset:XLOGO.GRD  dark title logo, 192x80 8bpp */
    pcg = need(d, "PCGDATA.DAT", &s);
    code = need(d, "BOSC.X", &code_len);
    palst = need(d, "PALETST.DAT", &s);
    grd_drive = need(d, "DRIVE.GRD", &s);         /* @port asset:DRIVE.GRD  160x512 4bpp, colours 0x80+n */
    grd_planet = need(d, "PLANET.GRD", &s);        /* @port asset:PLANET.GRD  48x48 8bpp graphic colours, drawn by 0xBE86 */
    if (grd_planet && s < 48 * 48) { free(grd_planet); grd_planet = 0; }
    size_t ns, nb;
    /* @port asset:CHRSPR.DAT  sprite patterns 0x40..0xBF  @port asset:CHRGRP.DAT  192 map tiles 8x8 8bpp */
    unsigned char *chrspr = need(d, "CHRSPR.DAT", &ns), *chrsub = need(d, "CHRSUB.DAT", &nb);
    size_t ng; unsigned char *chrgrp = need(d, "CHRGRP.DAT", &ng);
    if (!chrgrp || ng < 12288) return -1;
    if (!grd_drive || !grd_planet || !chrspr || !chrsub || ns < 16384 || nb < 128) return -1;
    memcpy(patmem, pcg, 8192); memcpy(patmem + 8192, chrspr, 16384);
    chrsub_dat = chrsub; chrsub_len = nb;          /* kept: the vblank reloads patterns 0x7D..0x7F from it every frame (0x5E6) */
    free(chrspr);
    if (!pg || !ps || !grd_logo || !grd_xlogo || !pcg || !code || !palst || s < 512) return -1;
    parse_palette(pg, gpal_raw); parse_palette(ps, spal_raw);
    free(pg); free(ps);
    score_init(code + HU_HDR);
    world_init(code, code_len); /* whole file: world.c relocates a copy of the text like the loader */
    {   /* @port asset:RDATA.DAT  at 0xE3D2: 256 direction vectors (0x8648), then the arctangent table of the aiming routine (0x85E0) */
        size_t nr = 0; unsigned char *rdata = need(d, "RDATA.DAT", &nr);
        int bad = !rdata || nr < 0x802 || world_load(0xE3D2, rdata, nr) != 0;
        free(rdata);
        if (bad) return -1;
    }
    memset(bgmap, 0, sizeof bgmap);
    st.gpal = gpal_raw; st.spal = spal_raw; st.logo = grd_logo; st.xlogo = grd_xlogo; st.pcg = pcg; st.bgmap = bgmap; st.drive = grd_drive; st.planet = grd_planet; st.pat_mem = patmem;
    st.chrgrp = chrgrp; st.map = world_map(); st.stars = world_stars();
    st.plane = PLANE_EMPTY;
    hooks_install();
    /* @port BOSC.X:CF16 full  start-up sequence in the original order (the two 0xC654 screen-mode calls are the ports' video setup)
       @port BOSC.X:D142 full  text VRAM clear: the engine has no text plane, nothing to clear
       @port BOSC.X:C8F4 na  start-up IOCS 0x80 hook: checks a ROM routine's code bytes and patches a jump into it; no use off the X68000
       @port BOSC.X:C94C na  the patched-in part of that hook (self-modifying jsr/jmp)
       @port BOSC.X:C892 full  start-up check, always 0 in the original (the 0xCF0E song-0x103 hang is unreachable) */
    st.nspr = 0;               /* 0xD156 */
    world_stars_init();        /* @port BOSC.X:D176 full  start-up star field, from the pristine relocated image (0xCF2A) */
    panel();                   /* 0xD1BE */
    put_records(0xD1CA); st.bg_gen++;   /* start-up credit text shown while the files load (0xCF58) */
    attract_enter();           /* 0x96AA -> 0xA2E2 */
    return 0;
}

/* ---- screens ---- */
/* Not code (relocated pointers to text records the analysis took for routines; the records are drawn by put_records):
   @port BOSC.X:9004 data  text records (condition panel blank, 0x903A)
   @port BOSC.X:9C68 data  text records (BLAST OFF! erase)
   @port BOSC.X:9C76 data  text record ROUND number cell
   @port BOSC.X:9C7A data  inside the ROUND record (digits patched at 0x9C79/0x9C7A)
   @port BOSC.X:9C7C data  text record spare-ship area clear
   @port BOSC.X:C652 data  word before 0xC654
   @port BOSC.X:0454 data  inside the PAUSE! record at 0x450 (x=9 y=12 pal=1, text); records 0x450 / 0x45A (blank) / 0x464 (key-combo message, rows 3..5) are drawn by the pause code in title.c */
static void panel(void) {            /* @port BOSC.X:D1BE full  right-hand panel + blanks */
    put_records(REC_PANEL); st.bg_gen++;
}
static void scores(void) { score_draw(bgmap); st.bg_gen++; }    /* @port BOSC.X:7C74 full */

/* @port BOSC.X:9C94 full  round number (74a2+1) in the panel */
static void round_draw(unsigned level) {
    unsigned q = (level + 1) / 10, r = (level + 1) % 10;
    bgmap[28 * 64 + 30] = (uint16_t)(0x600 + (q ? 0x10 + q : 0));
    bgmap[28 * 64 + 31] = (uint16_t)(0x600 + 0x10 + r);
    st.bg_gen++;
}
/* @port BOSC.X:9CD0 full  @port BOSC.X:9D24 full (the loop tail of 0x9CD0)  spare ships: up to 4 icons, 5+ shows a number tile */
static void lives_draw(unsigned lives) {
    put_records(REC_LIVES_CLR);
    unsigned n = lives > 4 ? 4 : lives;
    for (unsigned i = 0; i < n; i++) {
        uint16_t *a = bgmap + 25 * 64 + 24 + i * 2;
        a[0] = 0x6EE; a[1] = 0x6FE; a[64] = 0x6EF; a[65] = 0x6FF;
    }
    if (lives > 4) bgmap[26 * 64 + 31] = (uint16_t)rd16(0x9D2A + 2 * (lives - 5));
    st.bg_gen++;
}

static void sound(unsigned d0) { audio_trap0((uint16_t)d0); }

/* ---- scene state machine ---- */
enum { S_ATTRACT, S_MENU, S_MUSIC, S_WAIT, S_INTRO, S_GAME };
static int scene;
static unsigned a09e;               /* attract counter */
static int menu_idx, mt_idx;
static unsigned wait_left;
static int demo_blast;              /* demo: inside the blocking BLAST OFF! wait of 0x9862, attract counter held */
static int req_level = -1, req_mode;  /* pending game start (the game itself is not ported yet) */

static void attract_enter(void) {   /* @port BOSC.X:96B0 full (0x96AA+6: back to the title loop, jumped to from 0x9852)  @port BOSC.X:A2E2 full  entry of the title loop: counter 0, scoring locked */
    st.nspr = 0; st.drive_on = 0; demo_blast = 0;
    a09e = 0; scene = S_ATTRACT; score_lock(1);
}

static void plane_paint(int mode) { st.plane = mode; }   /* @port BOSC.X:A298 full  @port BOSC.X:A4B2 full  (the plane is a mode, not pixels: the 192x80 8bpp logo copy 0xA4B2 is the renderers' logo texture) */

static void menu_cursor(int from, int to) {
    if (from >= 0) bgmap[(52 + from) * 64 + 3] = 0x13F;
    bgmap[(52 + to) * 64 + 3] = 0x101;
    st.bg_gen++;
}

/* @port BOSC.X:A300 full  button pressed on the title: jingle, level menu */
static void menu_enter(void) {
    sound(0x010C);
    st.nspr = 0;                      /* the demo may have left sprites; the vblank empties the list every frame */
    st.gx = 0; st.bg1x = 0;
    st.gx = 0x100;
    panel(); scores();
    put_records(REC_MENU);
    plane_paint(PLANE_NORMAL);
    menu_idx = 0; menu_cursor(-1, 0);
    scene = S_MENU;
}

static void music_draw(void) {
    unsigned a = MT_TEXT + 26 * (unsigned)mt_idx;
    put_records(a); st.bg_gen++;
}
/* @port BOSC.X:ACEC full  music test mode (cursor = list entry, button = play, last entry exits) */
static void music_enter(void) {
    put_records(REC_MT_HEAD); mt_idx = 0; music_draw(); scene = S_MUSIC;
}

static int intro_idx, intro_f, intro_y, intro_v;
/* $36: Y scroll of the star page (graphic page 1), outside the game tick */
static void star_scroll(int d) { world_poke16(0x36, (unsigned)((int)world_peek16(0x36) + d) & 0x1FF); }
/* @port BOSC.X:0620 full  add a sprite to this frame's list (rejects the list full and x/y outside 0..0x10F) */
static void sprite_add(int x, int y, unsigned pat) {
    if (st.nspr >= 0x80 || x < 0 || y < 0 || x >= 0x110 || y >= 0x110) return;
    st.spr[st.nspr++] = (Sprite){ x, y, pat, world_peek16(0x446) & 3 };   /* 0x650: the priority word $446 */
}
/* One iteration of the 0x17F+1 frame loop at 0xA67A: the ship flies down (speed clamped to +-2 px/frame, accelerating
   back at 1/16 px/frame^2) while DRIVE.GRD is written two rows per frame (0xA702) and the plane scrolls up two rows
   per frame (0xA6E6) = the battleship slides down the screen, bottom edge first.
   @port BOSC.X:A702 full  @port BOSC.X:A768 full  @port BOSC.X:A6E6 full  (the plane is not materialised: one texture + a y offset) */
static void intro_step(void) {
    intro_v -= 0x1000;
    int v = intro_v > 0x20000 ? 0x20000 : intro_v < -0x20000 ? -0x20000 : intro_v;
    intro_y += v;
    st.nspr = 0;
    world_poke16(0x3C, 0);                           /* 0xA6C8 clr.w $3C every frame: the ship pattern is angle 0 whatever angle the last game ended on */
    sprite_add(0x28 * intro_idx + 0x30, (int16_t)(intro_y >> 16), 0xF7D);
    st.drive_y = 2 * (intro_f + 1) - 512;
    star_scroll(-1);                       /* 0xA6D8 */
}

/* @port BOSC.X:A5E2 full  round intro: texts, ship sprite, battleship and star scroll over the 0x180-frame loop */
static int intro_from_game;           /* the intro was requested by the game flow (0x97A2), not by the menu */
static void intro_begin(int level_idx) {
    world_poke16(0xAD86, 0); world_poke16(0xAD88, 0);   /* 0xA5E2: continues / ships lost counters cleared at every intro (read by the results screen 0xBC70) */
    unsigned level = (unsigned)level_idx * 16;
    panel(); scores(); round_draw(level); lives_draw(intro_from_game ? game_lives() : 3);
    plane_paint(PLANE_EMPTY);
    put_records(rd32(LEVEL_TEXT_PTRS + 4 * (unsigned)level_idx));
    st.gx = 0;
    sound(0x0104); game_note_music(0x104);
    req_level = (int)level; req_mode = 0;
    intro_idx = level_idx; intro_f = 0; intro_y = -98 * 65536; intro_v = 0xB3000;   /* 0xA64E */
    st.drive_on = 1; st.drive_y = -512; st.nspr = 0;
    scene = S_INTRO;
}
static void game_start(int level_idx) {      /* @port BOSC.X:A3A4 full  menu entries 1..3 */
    sound(0x010D);
    score_reset(); score_lock(0);
    intro_from_game = 0;
    intro_begin(level_idx);
}
static void game_intro_hook(int level_idx) { intro_from_game = 1; intro_begin(level_idx); }   /* 0x97A2 -> 0xA5E2 */
/* "ORIGINAL": 0x10D, scoring on, plane cleared, 0x111, 0x168 frames */
static void game_start_original(void) {
    sound(0x010D);
    score_lock(0);
    panel(); score_reset(); scores(); round_draw(0);
    plane_paint(PLANE_EMPTY);
    sound(0x0111);
    req_level = 0; req_mode = 1;
    scene = S_WAIT; wait_left = 0x168;
}

/* playfield view: map + stars from the scroll state (0x75EC/0x75F0, $34/$36) */
static void view_game(void) {
    int gx, gy;
    st.plane = PLANE_GAME; st.drive_on = 0;
    st.wx = (int)world_peek16(0x75EC); st.wy = (int)world_peek16(0x75F0);
    scroll_regs(&gx, &gy, &st.sx, &st.sy);
}

/* @port BOSC.X:A1B6 full  02:xx o'clock message; @port BOSC.X:A1DA full  date greetings (system clock instead of IOCS TIMEGET/DATEGET) */
static void greetings(void) {
    time_t t = time(NULL); struct tm *tm = localtime(&t);
    if (!tm) return;
    if (tm->tm_hour == 2) { put_records(REC_NIGHT); sound(0x0108); }
    unsigned bcd = (unsigned)(((tm->tm_mon + 1) / 10) << 12 | ((tm->tm_mon + 1) % 10) << 8 | (tm->tm_mday / 10) << 4 | tm->tm_mday % 10);
    for (int i = 0; i < 4; i++)
        if (rd32(DATE_TABLE + 8 * (unsigned)i) == bcd) { put_records(rd32(DATE_TABLE + 8 * (unsigned)i + 4)); sound(0x0108); break; }
    st.bg_gen++;
}

/* @port BOSC.X:A0A0 full  one frame of the title loop */
static void attract_step(void) {
    unsigned c = ++a09e;
    if (c == 1 || c == 0x348) { st.gx = 0x2C; st.bg1x = 0xD4; }
    else if (c == 2) { panel(); scores(); put_records(REC_CREDITS); plane_paint(PLANE_NORMAL); }
    else if (c == 0x12C || c == 0x474) { st.plane = PLANE_DARK; }          /* A4D0: dark-background logo copied over the visible half */
    else if (c == 0x349) { panel(); scores(); put_records(REC_PUSH); plane_paint(PLANE_NORMAL); }
    else if (c == 0x690) { game_demo_begin(); demo_blast = 1; view_game(); }   /* A1A2: gameplay demo */
    else if (c > 0x690 && c < 0xCA8) {                                       /* A204: the demo plays itself */
        int over = game_demo_tick();
        view_game();
        if (over) a09e = 0xCA7;
    }
    else if (c == 0xCA8) {                                                   /* A22E: score table */
        st.nspr = 0;
        plane_paint(PLANE_EMPTY); st.gx = 0; st.bg1x = 0x100;
        panel(); scores(); put_records(REC_SCORETABLE);
        sound(0x0110);
    }
    else if (c > 0xCA8 && c < 0x13EC) { if (st.bg1x) st.bg1x = (st.bg1x + 1) & 0x1FF; star_scroll(1); }   /* A27C: table slides in, then 0xA12C */
    else if (c >= 0x13EC) a09e = 0;
    else {                                                                   /* A10C: slide-in */
        if (st.bg1x) st.bg1x--;
        if (st.gx != 0x100) st.gx++;
        star_scroll(1);                                                     /* 0xA12C */
    }
}

static void begin_game(void) {       /* the title/intro is over: 0x96BC */
    scene = S_GAME;
    game_begin((unsigned)req_level, req_mode);
}
static void h_records(unsigned a) { put_records(a); st.bg_gen++; }
static void h_cell(int row, int col, unsigned v) { bgmap[row * 64 + col] = (uint16_t)v; st.bg_gen++; }
static void h_sprites_clear(void) { st.nspr = 0; }          /* @port BOSC.X:D156 full */
static void h_panel(void) { panel(); }
static void h_scores(void) { scores(); }
static void h_sprite(int x, int y, unsigned pat) { sprite_add(x, y, pat); }
static const GameHooks hooks = { sound, h_records, h_panel, h_scores, round_draw, lives_draw, h_cell, h_sprites_clear, game_intro_hook, h_sprite };

static void hooks_install(void) { game_hooks = hooks; }

/* Vblank part 0x5E6..0x612 with 0x614 (64-word copy to PCG RAM): pattern 0x7D = CHRSUB ship angle $3C (128 B each),
   patterns 0x7E/0x7F = CHRSUB + 0x400 + $3A * 256 (base pulse frame, two patterns). Out-of-file reads are skipped.
   @port BOSC.X:0614 full  @port asset:CHRSUB.DAT */
static void pcg_update(void) {
    size_t a = (size_t)((world_peek16(0x3C) << 7) & 0xFFFF), b = 0x400 + (size_t)((world_peek16(0x3A) << 8) & 0xFFFF);
    int ch = 0;
    if (a + 128 <= chrsub_len && memcmp(patmem + 0x7D * 128, chrsub_dat + a, 128)) { memcpy(patmem + 0x7D * 128, chrsub_dat + a, 128); ch = 1; }
    if (b + 256 <= chrsub_len && memcmp(patmem + 0x7E * 128, chrsub_dat + b, 256)) { memcpy(patmem + 0x7E * 128, chrsub_dat + b, 256); ch = 1; }
    if (ch) st.pat_gen++;
}

/* @port BOSC.X:04F2 full  vblank handler: scroll regs (0x50C..0x55C, in title_update), palette animation (0x566..0x59A, here), sprite list copy (0x5A0..0x5DC: st.spr / st.nspr), pattern reload (0x5E6, pcg_update); checked against the disassembly */
static void palette_step(void) {
    vbl = (uint16_t)(vbl + 8);
    const unsigned char *f = palst + (vbl & 0x1E0);
    for (int i = 0; i < 16; i++) gpal_raw[0xF0 + i] = (uint16_t)((f[i * 2] << 8) | f[i * 2 + 1]);
    gpal_raw[1] = spal_raw[1] = gpal_raw[0xF2];
    st.pal_gen++;
}

int title_start_role(void) { return scene == S_ATTRACT || scene == S_MENU ? 1 : scene == S_MUSIC ? 2 : 0; }   /* PSP START: 1 = acts as FIRE, 2 = nothing, 0 = pause */

/* One video frame (vblank rate, ~55.5 Hz): scene logic, then the vblank handler. */
void title_update(void) {
    unsigned hit = pending_hit; pending_hit = 0;     /* @port BOSC.X:A500 full  new presses only */
    /* @port BOSC.X:04BE full  pause: "PAUSE!" at (9,12), everything but the sound frozen until pressed again; the key-combo easter egg at 0x464 is not ported */
    static int paused;
    /* @port BOSC.X:04B2 full  pause key sense (BITSNS group 0 bit 1 = ESC): TI_PAUSE, Esc (SDL) / START (PSP) */
    if (hit & TI_PAUSE) { paused = !paused; put_records(paused ? 0x450 : 0x45A); st.bg_gen++; return; }
    /* @port BOSC.X:04D2 full  while paused, the key combo (group 0xA == 0x1C) draws the message records 0x464 (rows 3..5) and sends 0x0108 every poll;
       unpausing redraws only 0x45A (the PAUSE! line), so the message stays in the BG map as in the original */
    if (paused) { if (held_in & TI_EGG) { put_records(0x464); st.bg_gen++; sound(0x108); } return; }
    switch (scene) {
    case S_ATTRACT:
        if (demo_blast) {                             /* no counter, no button check until 0x9862 returns */
            if (game_demo_blast()) { demo_blast = 0; greetings(); }
            view_game();
            break;
        }
        attract_step();
        if (demo_blast) break;
        if (hit & TI_FIRE) menu_enter();             /* A2F4..A2FE: button wait */
        break;
    case S_MENU:                                     /* @port BOSC.X:A360 full */
        if (hit & TI_FIRE) {
            if (menu_idx == 4) music_enter();
            else if (menu_idx == 3) game_start_original();
            else game_start(menu_idx);
        } else if (hit & (TI_UP | TI_DOWN)) {
            int n = menu_idx + ((hit & TI_UP) ? -1 : 1);
            if (n < 0) n = 4;
            if (n >= 5) n = 0;
            menu_cursor(menu_idx, n); menu_idx = n;
        }
        break;
    case S_MUSIC:
        if (hit & TI_FIRE) {
            unsigned cmd = rd16(MT_CMD + 2 * (unsigned)mt_idx);
            if (cmd) sound(cmd);
            else { sound(0x0100); attract_enter(); }       /* A2DC: stop music, back to the title loop */
        } else if (hit & (TI_UP | TI_DOWN)) {
            mt_idx += (hit & TI_UP) ? -1 : 1;
            if (mt_idx < 0) mt_idx = 13;
            if (mt_idx > 13) mt_idx = 0;
            music_draw();
        }
        break;
    case S_INTRO:
        intro_step();
        if (++intro_f >= 0x180) {
            if (scene == S_INTRO && intro_from_game) { scene = S_GAME; intro_from_game = 0; game_intro_done(); }
            else begin_game();
        }
        break;
    case S_GAME:
        if (game_frame(hit)) { attract_enter(); }               /* 0x96B0: back to the title loop */
        else if (game_eos()) {                                  /* end of set 0xBC70: page 0 as game_eos() describes, $30/$32, stars $34/$36, BG1 X $38 */
            const EosView *e = game_eos();
            st.plane = PLANE_EOS; st.eos_rows = e->rows; st.eos_clr = e->clr; st.eos_planet = e->planet;
            scroll_regs(&st.gx, &st.gy, &st.sx, &st.sy);
            st.bg1x = (int)world_peek16(0x38) & 0x1FF; st.drive_on = 0;
        }
        else view_game();
        break;
    case S_WAIT:
        if (wait_left && --wait_left == 0) {
            begin_game();
        }
        break;
    }
    st.sx = (int)world_peek16(0x34) & 0x1FF; st.sy = (int)world_peek16(0x36) & 0x1FF;   /* vblank 0x538: $34/$36 -> page 1 scroll, every screen */
    palette_step();
    pcg_update();
    score_tick();
}

/* Latches presses (A500: bits newly set since the last read). held = TI_* bits. */
void title_input(unsigned held) {
    pending_hit |= held & ~prev_in & (TI_UP | TI_DOWN | TI_FIRE | TI_PAUSE);
    prev_in = held; held_in = held;
    player_pad(held);
}

const TitleState *title_state(void) { return &st; }

void title_shutdown(void) {
    score_save();
    free(grd_drive); free(chrsub_dat); chrsub_dat = NULL; chrsub_len = 0; free(grd_planet); grd_planet = NULL; free(grd_logo); free(grd_xlogo); free(pcg); free(code); free(palst);
    grd_logo = grd_xlogo = pcg = code = palst = NULL;
}
