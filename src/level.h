/* spa-gg: an act on the screen (level.c) */
#ifndef LEVEL_H
#define LEVEL_H

extern unsigned int camera_x, camera_y, shown_x, shown_y;
extern unsigned int cache_resident, cache_most, cache_uploads, cache_full, level_jumps;

void level_start(int x, int y);
void level_move(int x, int y);
void level_scroll(int dx, int dy);
void level_flush(void);
void level_flush_isr(void);

#endif
