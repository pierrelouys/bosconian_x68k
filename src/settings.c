#include <time.h>
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define INI_FILE "settings.ini"
Settings settings = { 0, 0, 1, 0, 1, 50, 50 };
static FILE *lf;

void settings_save(void) {
    FILE *f = fopen(INI_FILE, "w");
    if (!f) return;
    fprintf(f, "; Bosconian settings\n[debug]\nlog=%d      ; 1 = write debug.log\nperf=%d     ; 1 = write perf.log (frame cost, one line per second)\n\n"
               "[video]\nscale=%d    ; PSP: 0 = 1:1, 1 = fit height, 2 = stretch (changed with the SELECT menu)\nfullscreen=%d  ; SDL: 1 = desktop full screen (Alt+Enter)\nvsync_lock=%d  ; PSP: 1 = one tick per LCD refresh (59.94 Hz, 8%% faster), 0 = original 55.46 Hz\n\n[audio]\nmusic=%d  ; PSP: 0..100, 50 = nominal\nsfx=%d    ; PSP: 0..100, 50 = nominal\n",
            settings.debug, settings.perf, settings.scale_mode, settings.fullscreen, settings.vsync_lock, settings.music_vol, settings.sfx_vol);
    fclose(f);
}

void settings_load(void) {
    FILE *f = fopen(INI_FILE, "r");
    if (!f) { settings_save(); return; }
    char line[128], sec[32] = "";
    while (fgets(line, sizeof line, f)) {
        char *c = strpbrk(line, ";#\r\n"); if (c) *c = 0;
        char *p = line; while (*p == ' ' || *p == '\t') p++;
        if (*p == '[') { char *e = strchr(p, ']'); if (e) { *e = 0; snprintf(sec, sizeof sec, "%s", p + 1); } continue; }
        char *eq = strchr(p, '='); if (!eq) continue;
        *eq = 0; int v = atoi(eq + 1);
        char *k = p + strlen(p); while (k > p && (k[-1] == ' ' || k[-1] == '\t')) *--k = 0;
        if (!strcmp(sec, "debug") && !strcmp(p, "log")) settings.debug = v != 0;
        else if (!strcmp(sec, "debug") && !strcmp(p, "perf")) settings.perf = v != 0;
        else if (!strcmp(sec, "video") && !strcmp(p, "scale")) settings.scale_mode = v < 0 || v > 2 ? 1 : v;
        else if (!strcmp(sec, "video") && !strcmp(p, "fullscreen")) settings.fullscreen = v != 0;
        else if (!strcmp(sec, "video") && !strcmp(p, "vsync_lock")) settings.vsync_lock = v != 0;
        else if (!strcmp(sec, "audio") && !strcmp(p, "music")) settings.music_vol = v < 0 ? 0 : v > 100 ? 100 : v;
        else if (!strcmp(sec, "audio") && !strcmp(p, "sfx")) settings.sfx_vol = v < 0 ? 0 : v > 100 ? 100 : v;
    }
    fclose(f);
}

void dlog(const char *fmt, ...) {
    if (!settings.debug) return;
    static clock_t t0;
    if (!lf) {
        lf = fopen("debug.log", "w"); if (!lf) { settings.debug = 0; return; }
        t0 = clock(); time_t now = time(NULL); char ts[32]; strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&now));
        fprintf(lf, "build %s %s | log started %s\n", __DATE__, __TIME__, ts);
    }
    { time_t now = time(NULL); char ts[32]; strftime(ts, sizeof ts, "%H:%M:%S", localtime(&now));
      fprintf(lf, "[%s +%8.3fs] ", ts, (double)(clock() - t0) / CLOCKS_PER_SEC); }
    va_list ap; va_start(ap, fmt); vfprintf(lf, fmt, ap); va_end(ap);
    fputc('\n', lf); fflush(lf);
}
