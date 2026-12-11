/* PSP settings menu: SELECT opens it over the frozen game. Up/down move the cursor, left/right (or Cross) change the
   highlighted value, Circle / SELECT / the RESUME row close it. Changes show at once and are saved when it closes. */
#include "menu.h"
#include "title_ge.h"
#include "../settings.h"
#include "../audio.h"
#include <pspctrl.h>
#include <pspgu.h>
#include <intraFont.h>
#include <stdint.h>
#include <stdio.h>

enum { IT_SCALE, IT_SPEED, IT_MUSIC, IT_SFX, IT_RESUME, IT_COUNT };

static intraFont *font;
static int is_open, cur, changed;
static unsigned prev, held;                    /* held: buttons that closed the menu, hidden from the game until released */

void menu_init(void) {
    intraFontInit();
    font = intraFontLoad("flash0:/font/ltn8.pgf", INTRAFONT_CACHE_ASCII);
}

int menu_active(void) { return is_open; }

static void change(int d) {
    if (cur == IT_SCALE) settings.scale_mode = (settings.scale_mode + d + SCALE_MODES) % SCALE_MODES;
    else if (cur == IT_SPEED) settings.vsync_lock ^= 1;
    else if (cur == IT_MUSIC || cur == IT_SFX) {
        int *v = cur == IT_MUSIC ? &settings.music_vol : &settings.sfx_vol;
        *v += 5 * d; if (*v < 0) *v = 0; if (*v > 100) *v = 100;
        audio_set_volume(settings.music_vol, settings.sfx_vol);
        changed = 1; return;
    }
    else return;
    title_ge_scale_set(settings.scale_mode);
    changed = 1;
}

static void close_menu(unsigned buttons) {
    is_open = 0; held = buttons;
    if (changed) settings_save();              /* once, not on every step: memory stick writes stall */
    changed = 0;
}

unsigned menu_input(unsigned buttons) {
    unsigned hit = buttons & ~prev;
    prev = buttons;
    if (!is_open) {
        if (hit & PSP_CTRL_SELECT) { is_open = 1; cur = IT_SCALE; return 0; }
        held &= buttons;
        return buttons & ~held;
    }
    if (hit & (PSP_CTRL_SELECT | PSP_CTRL_CIRCLE)) close_menu(buttons);
    else if (hit & PSP_CTRL_UP) cur = (cur + IT_COUNT - 1) % IT_COUNT;
    else if (hit & PSP_CTRL_DOWN) cur = (cur + 1) % IT_COUNT;
    else if (hit & PSP_CTRL_LEFT) change(-1);
    else if (hit & PSP_CTRL_RIGHT) change(1);
    else if (hit & PSP_CTRL_CROSS) { if (cur == IT_RESUME) close_menu(buttons); else change(1); }
    return 0;
}

typedef struct { uint32_t c; float x, y, z; } Cvtx;

static void rect(int x0, int y0, int x1, int y1, uint32_t col) {
    Cvtx *v = sceGuGetMemory(2 * sizeof(Cvtx));
    v[0] = (Cvtx){ col, (float)x0, (float)y0, 0 };
    v[1] = (Cvtx){ col, (float)x1, (float)y1, 0 };
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

static void text(int x, int y, float size, uint32_t col, int align, const char *t) {
    if (!font) return;
    intraFontSetStyle(font, size, col, 0xFF000000, 0.0f, align);
    intraFontPrint(font, (float)x, (float)y, t);
}

#define ROW_Y(i) (96 + (i) * 24 + ((i) == IT_RESUME ? 8 : 0))   /* text baseline */

void menu_draw(void) {
    static const char *const scale_name[SCALE_MODES] = { "1:1", "FIT HEIGHT", "STRETCH" };
    if (!is_open) return;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    rect(0, 0, 480, 272, 0x60000000);                          /* dim the game */
    rect(88, 38, 392, 238, 0xFFC0C0C0);                        /* border */
    rect(90, 40, 390, 236, 0xF0201008);                        /* panel (ABGR) */
    rect(102, 70, 378, 71, 0xFF808080);                        /* title rule */
    rect(96, ROW_Y(cur) - 15, 384, ROW_Y(cur) + 7, 0xFF804000);   /* cursor bar */
    for (int i = IT_MUSIC; i <= IT_SFX; i++) {                  /* slider bars */
        int v = i == IT_MUSIC ? settings.music_vol : settings.sfx_vol;
        rect(236, ROW_Y(i) - 6, 316, ROW_Y(i) - 4, 0xFF606060);
        rect(236, ROW_Y(i) - 6, 236 + v * 80 / 100, ROW_Y(i) - 4, i == cur ? 0xFF00FFFF : 0xFFC0C0C0);
    }
    sceGuEnable(GU_TEXTURE_2D);
    text(240, 62, 1.2f, 0xFFFFFFFF, INTRAFONT_ALIGN_CENTER, "SETTINGS");
    for (int i = 0; i < IT_COUNT; i++) {
        uint32_t col = i == cur ? 0xFF00FFFF : 0xFFC0C0C0;
        if (i == IT_RESUME) { text(240, ROW_Y(i), 1.0f, col, INTRAFONT_ALIGN_CENTER, "RESUME"); continue; }
        char vb[8];
        text(108, ROW_Y(i), 1.0f, col, INTRAFONT_ALIGN_LEFT, i == IT_SCALE ? "SCALING" : i == IT_SPEED ? "SPEED" : i == IT_MUSIC ? "MUSIC" : "SFX");
        if (i == IT_MUSIC || i == IT_SFX) snprintf(vb, sizeof vb, "%d", i == IT_MUSIC ? settings.music_vol : settings.sfx_vol);
        text(360, ROW_Y(i), 1.0f, col, INTRAFONT_ALIGN_RIGHT,
             i == IT_SCALE ? scale_name[settings.scale_mode] : i == IT_SPEED ? (settings.vsync_lock ? "PSP 59.94 Hz" : "ORIGINAL 55.46 Hz") : vb);
        if (i == cur) {
            text(224, ROW_Y(i), 1.0f, col, INTRAFONT_ALIGN_LEFT, "<");
            text(376, ROW_Y(i), 1.0f, col, INTRAFONT_ALIGN_RIGHT, ">");
        }
    }
    text(240, 226, 0.75f, 0xFF909090, INTRAFONT_ALIGN_CENTER, "D-PAD: select / change    CIRCLE: back");
    sceGuDisable(GU_BLEND);
}
