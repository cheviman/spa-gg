/* spa-gg: an act on the screen (level.c) */
#ifndef LEVEL_H
#define LEVEL_H

extern unsigned int camera_x, camera_y, shown_x, shown_y;
extern unsigned int cache_resident, cache_most, cache_uploads, cache_full;

void level_start(unsigned int x, unsigned int y);
void level_scroll(int dx, int dy);
void level_flush(void);

#endif
