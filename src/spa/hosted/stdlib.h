/* spa-gg: SDCC's stdlib.h, and _Exit, which spa's runtime calls on its fault paths (src/spa/hosted/hosted.c) */
#ifndef SPA_GG_HOSTED_STDLIB_H
#define SPA_GG_HOSTED_STDLIB_H
#include_next <stdlib.h>

void _Exit(int status);
#endif
