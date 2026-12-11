/* PSP front-end: opens the .dim, shows the start screen, plays sound. Cross/Circle = joystick buttons,
   HOME = quit. START = pause. SELECT = freeze + settings menu (menu.c). D-pad steers the ship; up/down + Cross/Circle: title menu (MUSIC TEST MODE is its last entry).
   Everything on screen is drawn by the GE (see title_ge.c); there is no CPU framebuffer and SDL is never used.
   @port BOSC.X:C708 full  wait for vblank: the loop's fixed-rate frame tick
   @port BOSC.X:0000 full  program entry (supervisor mode, screen mode, timer, 0x96AA, exit): this main()
   @port BOSC.X:C654 full  screen/sprite/BG/palette init: this port's video setup
   @port BOSC.X:iocs:6C partial  VDISPST: fixed 55.46 Hz tick stands in for the vblank interrupt
   @port BOSC.X:iocs:10 partial  CRTMOD: fixed 256x256 output, no other modes
   @port BOSC.X:hw:CRTC partial  256x256 output only, no raster/scroll registers */
#include "../settings.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <psppower.h>
#include <pspaudio.h>
#include <stdio.h>
#include <string.h>
#include "title_ge.h"
#include "menu.h"
#include "../audio.h"
#include "../perf.h"
#include "../score.h"

PSP_MODULE_INFO("bosconian", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);

#define BUF_W 512
#define LCD_W 480
#define LCD_H 272
#define FRAME_SIZE (BUF_W * LCD_H * 4)

static unsigned int __attribute__((aligned(16))) list[65536];
static volatile int run = 1;

#define AUDIO_FRAMES 256                        /* multiple of 64; 5.8 ms. The synth takes ~half the CPU and outranks the main thread:
                                                   with 1024 it ran in ~11 ms bursts that made the game miss vblanks */
static int audio_channel = -1;
static int16_t __attribute__((aligned(64))) audio_buf[2][AUDIO_FRAMES * 2];

uint64_t perf_clock_us(void) { return (uint64_t)sceKernelGetSystemTimeWide(); }

static int exit_cb(int a, int b, void *c) { run = 0; return 0; }
static int cb_thread(SceSize n, void *p) {
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", exit_cb, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

/* sceAudioOutputPannedBlocking returns once the previous buffer is playing, so two buffers alternate */
static int audio_thread(SceSize n, void *p) {
    for (int i = 0; run; i ^= 1) {
        uint64_t t = perf_clock_us();
        audio_render(audio_buf[i], AUDIO_FRAMES);
        perf_audio((uint32_t)(perf_clock_us() - t));
        sceAudioOutputPannedBlocking(audio_channel, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX, audio_buf[i]);
    }
    return 0;
}

int main(int argc, char **argv) {
    int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);

    Disk *disk = dim_open("data/Bosconian.dim");
    if (!disk || title_init(disk) != 0 || audio_init(disk) != 0) return 1;
    title_ge_init();
    menu_init();

    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
    sceGuDispBuffer(LCD_W, LCD_H, (void *)FRAME_SIZE, BUF_W);
    sceGuOffset(2048 - LCD_W / 2, 2048 - LCD_H / 2);
    sceGuViewport(2048, 2048, LCD_W, LCD_H);
    sceGuScissor(0, 0, LCD_W, LCD_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuEnable(GU_ALPHA_TEST);                        /* CLUT alpha 0 = transparent */
    sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceGuDisplay(GU_TRUE);
    guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTVSYNC);

    settings_load();
    int psplink = argc > 0 && argv && !strncmp(argv[0], "host", 4);
    if (psplink) settings.debug = settings.perf = 1;   /* PSPLINK run (host0:/): perf + debug logging on by default */
    audio_set_volume(settings.music_vol, settings.sfx_vol);
    title_ge_scale_set(settings.scale_mode);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    scePowerSetClockFrequency(166, 166, 83);            /* 16.6x the 10 MHz 68000 of the X68000; XMB default for homebrew is 222/111 (133/66 measured: 59.3 fps avg, dips) */
    char info[64];
    snprintf(info, sizeof info, "cpu=%dMHz bus=%dMHz", scePowerGetCpuClockFrequency(), scePowerGetBusClockFrequency());
    if (psplink) perf_echo(1);
    if (settings.perf) perf_init("perf.log", info);

    dlog("start psp %s", info);

    /* the audio thread runs above the main thread (priority 0x20) so rendering never starves the output */
    int au = -1;
    audio_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, AUDIO_FRAMES, PSP_AUDIO_FORMAT_STEREO);
    if (audio_channel >= 0) au = sceKernelCreateThread("audio", audio_thread, 0x12, 0x4000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0);
    if (au >= 0) sceKernelStartThread(au, 0, 0);
    else perf_note("[BOS-SND] no audio channel/thread, continuing without sound");

    const uint64_t frame_us = (uint64_t)(1000000.0 / 55.46);   /* X68000 15 kHz 256x256 refresh */
    uint64_t acc = 0, prev = perf_clock_us();
    unsigned prev_vc = sceDisplayGetVcount();
    void *draw_fb = (void *)0;                          /* GU draw buffer offset in VRAM */
    while (run) {
        perf_frame();
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(&pad, 1);
        int ax = pad.Lx - 128, ay = pad.Ly - 128;            /* analog stick as a digital stick, dead zone 48 of 128 */
        unsigned raw = pad.Buttons | (ay < -48 ? PSP_CTRL_UP : 0) | (ay > 48 ? PSP_CTRL_DOWN : 0) |
                       (ax < -48 ? PSP_CTRL_LEFT : 0) | (ax > 48 ? PSP_CTRL_RIGHT : 0);
        unsigned b = menu_input(raw);
        title_input((b & PSP_CTRL_UP ? TI_UP : 0) | (b & PSP_CTRL_DOWN ? TI_DOWN : 0) | (b & PSP_CTRL_LEFT ? TI_LEFT : 0) |
                    (b & PSP_CTRL_RIGHT ? TI_RIGHT : 0) | (b & PSP_CTRL_START ? (title_start_role() == 0 ? TI_PAUSE : 0) : 0) |
                    ((b & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) == (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER) ? TI_EGG : 0) |
                    (b & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE) || (b & PSP_CTRL_START && title_start_role() == 1) ? TI_FIRE : 0));
        perf_mark(P_input);

        uint64_t now = perf_clock_us(); acc += now - prev; prev = now;
        if (acc > 250000) acc = 250000;
        /* The LCD refreshes at ~59.94 Hz. Ticking at 55.46 Hz means about 4.5 refreshes a second show no new tick, which is
           visible as a hitch in every scroll. vsync_lock: one tick per refresh (counted, so a late frame catches up). Sound
           is timed by the audio thread and does not change. */
        unsigned vc = sceDisplayGetVcount(), nv = vc - prev_vc; prev_vc = vc;
        if (menu_active()) { acc = 0; }
        else if (settings.vsync_lock) { acc = 0; for (unsigned i = 0; i < nv && i < 4; i++) title_update(); }
        else while (acc >= frame_us) { title_update(); acc -= frame_us; }
        perf_mark(P_update);

        title_ge_palette();
        perf_mark(P_render);

        title_ge_flush();
        perf_mark(P_flush);

        sceGuStart(GU_DIRECT, list);
        title_ge_draw(draw_fb);
        sceGuFinish();
        perf_mark(P_draw);

        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
        perf_mark(P_ge);

        draw_fb = sceGuSwapBuffers();                   /* latched, flips at the vblank even if audio delays this thread */
        sceDisplayWaitVblankStart();
        perf_mark(P_vsync);
    }
    if (au >= 0) { sceKernelWaitThreadEnd(au, NULL); sceKernelDeleteThread(au); }
    if (audio_channel >= 0) sceAudioChRelease(audio_channel);
    audio_shutdown();
    score_save();
    sceGuTerm();
    return 0;
}
