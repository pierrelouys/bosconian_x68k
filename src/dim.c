/* DIM / Human68k FAT12 reader (mirror of tools/dim_extract.py, root directory only).
   Replaces the original's file access: dim_open = disk mount, dim_read = open + read + close.
   @port BOSC.X:C724 full  file read (FILES/OPEN/READ/CLOSE): dim_read
   @port BOSC.X:dos:3D full  OPEN
   @port BOSC.X:dos:3F full  READ
   @port BOSC.X:dos:3E full  CLOSE */
#include "dim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#ifndef BOS_WEB
#include <dirent.h>
#endif

struct Disk { unsigned char *img; size_t len; int bps, spc, nroot, root_off, data_off, csize; unsigned char *fat; };

static unsigned be16(const unsigned char *p) { return (p[0] << 8) | p[1]; }
static unsigned le16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned le32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

Disk *dim_open(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return NULL; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = (unsigned char *)malloc(n);
    if (!d || fread(d, 1, n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
    fclose(f);
    return dim_open_mem(d, (size_t)n);
}

#ifndef BOS_WEB
/* No fixed file name: every entry of dir whose name ends in ".dim" (any case) is tried, in the order the file system lists them, and the first one
   that opens as a disk image wins. */
Disk *dim_open_dir(const char *dir) {
    DIR *dd = opendir(dir);
    if (!dd) { fprintf(stderr, "cannot read folder %s\n", dir); return NULL; }
    struct dirent *e;
    Disk *k = NULL;
    while (!k && (e = readdir(dd)) != NULL) {
        size_t n = strlen(e->d_name);
        if (n < 5 || tolower((unsigned char)e->d_name[n - 4]) != '.' || tolower((unsigned char)e->d_name[n - 3]) != 'd' ||
            tolower((unsigned char)e->d_name[n - 2]) != 'i' || tolower((unsigned char)e->d_name[n - 1]) != 'm') continue;
        char path[512];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        k = dim_open(path);
    }
    closedir(dd);
    if (!k) fprintf(stderr, "no usable .dim in %s\n", dir);
    return k;
}
#endif

/* The image already in memory (the browser build gets it from JavaScript). Takes ownership of the malloc'd buffer d, also on failure. */
Disk *dim_open_mem(unsigned char *d, size_t n) {
    Disk *k = (Disk *)calloc(1, sizeof *k);
    if (!k) { free(d); return NULL; }
    if (n >= 256 && memcmp(d + 0xAB, "DIFC HEADER", 11) == 0) {
        static const int bps[] = {1024, 512, 512, 1024, 0, 0, 0, 0, 0, 512};
        static const int spt[] = {8, 9, 15, 9, 0, 0, 0, 0, 0, 18};
        static const int ntr[] = {154, 160, 160, 154, 0, 0, 0, 0, 0, 160};
        int t = d[0];
        if (t > 9 || !bps[t]) { fprintf(stderr, "unsupported DIM type %d\n", t); free(d); free(k); return NULL; }
        size_t tsz = (size_t)bps[t] * spt[t];
        k->len = tsz * ntr[t];
        k->img = (unsigned char *)calloc(1, k->len);
        size_t p = 256;
        for (int tr = 0; tr < ntr[t]; tr++) {
            if (d[1 + tr]) {
                if (p + tsz > (size_t)n) { fprintf(stderr, "DIM truncated\n"); free(d); free(k->img); free(k); return NULL; }
                memcpy(k->img + tr * tsz, d + p, tsz); p += tsz;
            }
        }
        free(d);
    } else if (n == 1261568) { k->img = d; k->len = n; }
    else { fprintf(stderr, "not a DIM / raw 2HD image\n"); free(d); free(k); return NULL; }

    unsigned char *b = k->img;                      /* Human68k BPB is big-endian */
    int bps = be16(b + 0x12), spc = b[0x14], nfat = b[0x15], rsv = be16(b + 0x16);
    int nroot = be16(b + 0x18), spf = b[0x1D];
    if (!bps || !spc || !nfat || !spf || !nroot) { fprintf(stderr, "no valid BPB\n"); dim_close(k); return NULL; }
    k->bps = bps; k->spc = spc; k->nroot = nroot; k->csize = spc * bps;
    k->root_off = (rsv + nfat * spf) * bps;
    k->data_off = k->root_off + ((nroot * 32 + bps - 1) / bps) * bps;
    k->fat = k->img + rsv * bps;
    return k;
}

static unsigned fat_next(Disk *k, unsigned c) {
    unsigned o = c * 3 / 2, v = k->fat[o] | (k->fat[o + 1] << 8);
    return (c & 1) ? (v >> 4) : (v & 0xFFF);
}

unsigned char *dim_read(Disk *d, const char *want, size_t *size) {
    for (int i = 0; i < d->nroot; i++) {
        unsigned char *e = d->img + d->root_off + i * 32;
        if (e[0] == 0) break;
        if (e[0] == 0xE5 || (e[0x0B] & 0x18)) continue;      /* deleted, volume label, directory */
        char name[32]; int n = 0;
        for (int j = 0; j < 8; j++) if (e[j] && e[j] != ' ') name[n++] = e[j];
        for (int j = 0x0C; j < 0x16; j++) if (e[j] && e[j] != ' ') name[n++] = e[j];
        if (e[8] != ' ') {
            name[n++] = '.';
            for (int j = 8; j < 11; j++) if (e[j] != ' ') name[n++] = e[j];
        }
        name[n] = 0;
        if (n >= 31) continue;
        int same = (int)strlen(want) == n;
        for (int j = 0; same && j < n; j++) if (tolower((unsigned char)name[j]) != tolower((unsigned char)want[j])) same = 0;
        if (!same) continue;
        unsigned c = le16(e + 0x1A), sz = le32(e + 0x1C), got = 0;
        unsigned char *out = (unsigned char *)malloc(sz ? sz : 1);
        unsigned guard = 0;
        while (c >= 2 && c < 0xFF0 && got < sz && guard++ < 4096) {
            size_t o = (size_t)d->data_off + (size_t)(c - 2) * d->csize;
            unsigned take = d->csize < sz - got ? d->csize : sz - got;
            if (o + take > d->len) break;
            memcpy(out + got, d->img + o, take); got += take;
            c = fat_next(d, c);
        }
        if (size) *size = got;
        return out;
    }
    return NULL;
}

void dim_close(Disk *d) { if (d) { free(d->img); free(d); } }
