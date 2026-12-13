#ifndef GAME_H
#define GAME_H
/* Round parameters derived from the round number at round start (BOSC.X 0x9862..0x9A5A, 0x8870).
   Field names are the original's variable addresses until their meaning is traced. */
typedef struct {
    int diff;                                  /* 0x95B4: difficulty step */
    int v7e78, v7e76, v8766, v8916, v891a, v75fe, v0aca, v8c20, v8c1e, v8c1c, v8c1a;
    int v8c18, scroll_y;                       /* 0x8C18; 0x6F8C: world scroll row in tiles (start: 0x6DE8 / 8) */
    int v8c22, v8c24, v8c26, v8c28, v8c2a, v8c2c, v78dc, v7e6e, v91e8, v95ae;
} GameParams;
extern GameParams game;

/* Services the game flow needs from the front end (title.c wires them to the BG map, the sound driver, the sprite list). */
typedef struct {
    void (*sound)(unsigned cmd);               /* TRAP #0 */
    void (*records)(unsigned addr);            /* 0x6DEA text records at a program address */
    void (*panel)(void);                       /* 0xD1BE */
    void (*scores)(void);                      /* 0x7C74 */
    void (*round_draw)(unsigned level);        /* 0x9C94 */
    void (*lives_draw)(unsigned lives);        /* 0x9CD0 */
    void (*cell)(int row, int col, unsigned v);/* one BG tile */
    void (*sprites_clear)(void);               /* 0xD156 */
    void (*intro)(int level_idx);              /* 0xA5E2: calls game_intro_done() when it has finished */
    void (*sprite)(int x, int y, unsigned pat);/* 0x0620: add a sprite to this frame's list */
} GameHooks;
extern GameHooks game_hooks;

/* GAME_TICK_READY: 1 = the frame tick 0x9AC8 is complete (all routines it calls are ported); 0 = end the game right after the round start (the old stand-in mode). */
#define GAME_TICK_READY 1
void game_begin(unsigned level, int original);   /* 0x96BC: after the title/intro, lives 3, first round */
int  game_frame(unsigned hit);                   /* one video frame of 0x96E6..0x9858; returns 1 when the game is over and the title loop resumes (0x96B0) */
void game_intro_done(void);                      /* the 0xA5E2 intro requested through game_hooks.intro has ended */
int  game_active(void);
/* Attract-mode gameplay demo (0xA1A2 / 0xA204). */
void game_demo_begin(void);                      /* round 2 set up by 0x9862, "BLAST OFF!" shown */
int  game_demo_blast(void);                      /* one frame of the BLAST OFF! wait; 1 = over (0x9862 returned) */
int  game_demo_tick(void);                       /* one frame of 0x9AC8; non-zero = ship lost / round cleared: demo over */
/* End-of-set screen 0xBC70: graphic page 0 as the original fills it (512x512, scrolled by $30/$32 = gx/gy).
   Page rows [clr, rows) hold DRIVE.GRD rows of the same number at x 16..175 (nibble n>0 = colour 0x80+n); all other rows are 0
   (transparent: the star page shows). planet = PLANET.GRD (48x48, 8bpp, 0 transparent) at page (32, 88). NULL when not shown. */
typedef struct { int on, rows, clr, planet; } EosView;
const EosView *game_eos(void);
void game_note_music(unsigned cmd);
unsigned game_lives(void);
void game_params_init(unsigned level, int original_mode);   /* level = 0x74A2 (round - 1) */
#endif
