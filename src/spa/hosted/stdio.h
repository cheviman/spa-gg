/* spa-gg: SDCC's stdio.h, and what spa's runtime asks of a hosted C library besides (docs/spa_decomp_notes.md, 10):
   FILE, stderr, fprintf, snprintf, fflush. The runtime uses them only on its fault paths, where the Game Gear
   stops anyway (src/spa/hosted/hosted.c); first on the include path of the runtime's files (tools/build.py) */
#ifndef SPA_GG_HOSTED_STDIO_H
#define SPA_GG_HOSTED_STDIO_H
#include_next <stdio.h>

typedef struct spa_gg_file FILE;
extern FILE *const stderr;
extern FILE *const stdout;
int fprintf(FILE *file, const char *format, ...);
int snprintf(char *text, size_t size, const char *format, ...);
int fflush(FILE *file);
#endif
