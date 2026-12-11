#ifndef SETTINGS_H
#define SETTINGS_H
/* settings.ini, next to the executable (SDL: working directory, PSP: the EBOOT folder). Written with the defaults when missing.
   Everything that is not part of the original game lives here: debug / performance logs and the display options. */
typedef struct {
    int debug;        /* [debug] log=1: debug.log gets the dlog() lines                      (default 0) */
    int perf;         /* [debug] perf=1: perf.log, one line per second                       (default 0) */
    int scale_mode;   /* [video] scale: PSP 0 = 1:1, 1 = fit height, 2 = stretch (SELECT menu saves it) (default 1) */
    int fullscreen;   /* [video] fullscreen=1: SDL desktop full screen (Alt+Enter saves it)  (default 0) */
    int vsync_lock;   /* [video] vsync_lock=1: PSP runs one game tick per LCD refresh (SELECT menu saves it) (default 1) */
    int music_vol;    /* [audio] music=0..100 (PSP SELECT menu), 50 = nominal level          (default 50) */
    int sfx_vol;      /* [audio] sfx=0..100   (PSP SELECT menu), 50 = nominal level          (default 50) */
} Settings;
extern Settings settings;
void settings_load(void);                         /* call once at start */
void settings_save(void);
void dlog(const char *fmt, ...);                  /* debug.log line (only when [debug] log=1) */
#endif
