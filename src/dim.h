#ifndef DIM_H
#define DIM_H
#include <stddef.h>
typedef struct Disk Disk;
Disk *dim_open(const char *path);                         /* .dim (DIFC) or raw 2HD image */
Disk *dim_open_dir(const char *dir);                        /* first *.dim (any name, any case) in dir that opens; NULL if none. Not in the browser build */
Disk *dim_open_mem(unsigned char *buf, size_t len);       /* same, from memory; takes ownership of the malloc'd buffer */
unsigned char *dim_read(Disk *d, const char *name, size_t *size); /* malloc'd, case-insensitive root file */
void dim_close(Disk *d);
#endif
