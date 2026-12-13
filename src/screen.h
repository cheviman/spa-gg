/* spa-gg: the screens out of the act, from the K2GE's memory (screen.c) */
#ifndef SCREEN_H
#define SCREEN_H

#include <stdint.h>

/* what spa wrote to the K2GE since the last pass (board.c's board_write8) */
#define SCREEN_MAPS 1                   /* the planes' maps, their scroll, the planes' order */
#define SCREEN_PALETTES 2
#define SCREEN_TILES 4                  /* the character RAM (and screen_tile_dirty, the tiles') */
#define SCREEN_SPRITES 8                /* the sprites' table and their palettes' numbers */
#define SCREEN_ALL 15

extern uint8_t screen_dirty;
extern uint8_t screen_tile_dirty[64];
extern uint8_t screen_sprites_new;                      /* spa_video.c: spa has a new frame's sprites (the act) */

void screen_start(void) __banked;
void screen_frame(void) __banked;
void screen_act_start(void) __banked;
void screen_act_frame(void) __banked;

#endif
