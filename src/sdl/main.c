/* SDL2 front-end: opens the .dim, shows the start screen, plays sound. Keyboard as in the original (see the input block in main): keypad steers, Space/F1/F2/F3 fire, Esc pauses, window close quits.
   The temporary sound test is replaced by the original's MUSIC TEST MODE (last menu entry).
   bosconian.exe [game.dim]  (default: the first .dim in data/)
   bosconian.exe --trace SONG [TICKS] [game.dim] prints the driver's register writes without opening a window, for
   comparison with: python3 tools/music_dump.py SONG TICKS   (compare with diff --strip-trailing-cr)
   @port BOSC.X:C708 full  wait for vblank: the loop's fixed-rate frame tick
   @port BOSC.X:0000 full  program entry (supervisor mode, screen mode, timer, 0x96AA, exit): this main()
   @port BOSC.X:C654 full  screen/sprite/BG/palette init: this port's video setup
   @port BOSC.X:iocs:6C partial  VDISPST: fixed 55.46 Hz tick stands in for the vblank interrupt
   @port BOSC.X:iocs:10 partial  CRTMOD: fixed 256x256 window, no other modes
   @port BOSC.X:hw:CRTC partial  256x256 output only, no raster/scroll registers */
#include "../settings.h"
#include <SDL.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "title_sw.h"
#include "../audio.h"
#include "../music.h"
#include "../perf.h"

/* The panel records at 0xD201 fill BG rows 0..2 and 29..31 with solid black: the picture is lines 24..231 of the 256x256 mode. */
#define VIEW_Y 24
#define VIEW_H 208
#define ZOOM 3

uint64_t perf_clock_us(void) {
    uint64_t c = SDL_GetPerformanceCounter(), f = SDL_GetPerformanceFrequency();
    return c / f * 1000000 + c % f * 1000000 / f;
}

static void audio_cb(void *user, Uint8 *stream, int bytes) {
    (void)user;
    uint64_t t = perf_clock_us();
    audio_render((int16_t *)stream, bytes / 4);
    perf_audio((uint32_t)(perf_clock_us() - t));
}

static int trace(int song, unsigned ticks, const char *path) {
    Disk *disk = path ? dim_open(path) : dim_open_dir("data");
    if (!disk || audio_init(disk) != 0) return 1;
    music_trace = stdout;
    if (music_trap0((uint16_t)(0x0100 | (song & 0xFF))) != 0) return 1;
    for (music_trace_tick = 0; music_trace_tick < ticks; music_trace_tick++) music_tick_music();
    audio_shutdown(); dim_close(disk);
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "--trace")) {
#ifdef _WIN32
        if (AttachConsole(ATTACH_PARENT_PROCESS)) { freopen("CONOUT$", "w", stdout); freopen("CONOUT$", "w", stderr); }   /* -mwindows build: no console window of its own */
#endif
        return trace(atoi(argv[2]), argc > 3 ? (unsigned)atoi(argv[3]) : 200, argc > 4 ? argv[4] : NULL);
    }
    settings_load();
    Disk *disk = argc > 1 ? dim_open(argv[1]) : dim_open_dir("data");     /* no argument: the first .dim in data/, whatever its name */
    if (!disk) { fprintf(stderr, "usage: %s [game.dim]   (without an argument: the first .dim in data/)\n", argv[0]); return 1; }
    if (title_init(disk) != 0 || audio_init(disk) != 0) return 1;
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");   /* no Windows bitmap stretching: 3x stays 3x */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_Window *w = SDL_CreateWindow("Bosconian", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCR_W * ZOOM, VIEW_H * ZOOM, SDL_WINDOW_RESIZABLE);
    if (settings.fullscreen) SDL_SetWindowFullscreen(w, SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_Renderer *r = SDL_CreateRenderer(w, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_RenderSetLogicalSize(r, SCR_W, VIEW_H);
    SDL_Texture *t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCR_W, SCR_H);
    static uint32_t fb[SCR_W * SCR_H];
    int run = 1;
    double acc = 0, last = SDL_GetTicks();
    const double frame_ms = 1000.0 / 55.46;      /* X68000 15 kHz 256x256 refresh */
    if (settings.perf) perf_init("perf.log", "sdl");
    dlog("start sdl");
    SDL_AudioSpec want = { 0 };
    want.freq = AUDIO_RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audio_cb;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);   /* SDL converts if the device differs */
    if (dev) SDL_PauseAudioDevice(dev, 0);
    else fprintf(stderr, "SDL audio: %s (continuing without sound)\n", SDL_GetError());
    while (run) {
        perf_frame();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) run = 0;
            if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER) && (e.key.keysym.mod & KMOD_ALT))
                SDL_SetWindowFullscreen(w, (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP); settings.fullscreen = (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0; settings_save();   /* Alt+Enter; the logical size keeps the aspect ratio */
        }
        const Uint8 *keys = SDL_GetKeyboardState(NULL);
        /* keyboard exactly as the original reads it at 0x773E (IOCS BITSNS groups 8, 9, 0xA, 6) and 0x4B2 (group 0 bit 1):
           up = keypad 7/8/9, down = keypad 1/2/3, left = keypad 7/4/1, right = keypad 9/6/3, fire = Space / HELP / XF1 / XF2, pause = Esc.
           PC keys for the X68000-only ones: XF1 = F1, XF2 = F2, HELP = F3, "kigou" = F4, "touroku" = F5 (the pause-screen combo of 0x4D2 = F3+F4+F5). */
        #define K(c) (keys[SDL_SCANCODE_##c] != 0)
        unsigned in = 0;
        /* the arrow keys and Z/X stand in for the joystick the original reads with IOCS JOYGET (0x773E), P for Esc */
        if (K(KP_7) || K(KP_8) || K(KP_9) || K(UP)) in |= TI_UP;
        if (K(KP_1) || K(KP_2) || K(KP_3) || K(DOWN)) in |= TI_DOWN;
        if (K(KP_7) || K(KP_4) || K(KP_1) || K(LEFT)) in |= TI_LEFT;
        if (K(KP_9) || K(KP_6) || K(KP_3) || K(RIGHT)) in |= TI_RIGHT;
        if (K(SPACE) || K(Z) || K(X) || K(F1) || K(F2) || K(F3)) in |= TI_FIRE;
        if (K(ESCAPE) || K(P)) in |= TI_PAUSE;
        if (K(F3) && K(F4) && K(F5)) in |= TI_EGG;
        #undef K
        title_input(in);
        perf_mark(P_input);
        double now = SDL_GetTicks(); acc += now - last; last = now;
        if (acc > 250) acc = 250;
        while (acc >= frame_ms) { title_update(); acc -= frame_ms; }
        perf_mark(P_update);
        title_render(fb);
        perf_mark(P_render);
        SDL_UpdateTexture(t, NULL, fb, SCR_W * 4);
        perf_mark(P_flush);
        SDL_RenderClear(r);
        const SDL_Rect view = { 0, VIEW_Y, SCR_W, VIEW_H };
        SDL_RenderCopy(r, t, &view, NULL);
        perf_mark(P_draw);
        SDL_RenderPresent(r);
        perf_mark(P_vsync);
    }
    if (dev) SDL_CloseAudioDevice(dev);          /* waits for the callback to finish */
    audio_shutdown(); title_shutdown(); dim_close(disk);
    SDL_DestroyTexture(t); SDL_DestroyRenderer(r); SDL_DestroyWindow(w); SDL_Quit();
    return 0;
}
