/* spa-gg: an act on the screen (level.c) */
#ifndef LEVEL_H
#define LEVEL_H

/* The step's work on what the frame interrupt also uses. Not SDCC's __critical: it asks the state with LD A,I, and a
   Z80 that takes an interrupt in that instruction answers "off", so they would stay off for good */
#define INTERRUPTS_OFF() __asm__("di")
#define INTERRUPTS_ON() __asm__("ei")

extern unsigned int camera_x, camera_y, shown_x, shown_y;
extern unsigned int level_jumps;

void level_start(int x, int y);
void level_move(int x, int y);
void level_scroll(int dx, int dy);
void level_commit(void);
void level_flush(void);
void level_flush_rest(void);
void level_flush_isr(void);

/* A rectangle of the name table over the act's cells (boss.c's body), written with the step's scroll after the queued
   cells: from the act's cell (level_patch_x, level_patch_y), its entries by rows; level_patch_rows 0: none. With a
   boss its two colours go too, and level_shake moves the act and the sprites down */
#define PATCH_ROWS 6
#define PATCH_COLUMNS 10
extern unsigned int level_patch_cells[PATCH_ROWS * PATCH_COLUMNS];
extern unsigned int level_patch_x, level_patch_y, level_window_x;
extern unsigned int level_patch_colours[2];     /* line 1's entries BOSS_SKIN and BOSS_OUTLINE */
extern unsigned char level_patch_on;             /* the step's flush has them to send */
extern unsigned char level_patch_rows, level_patch_columns, level_shake;
void level_queue_tile(unsigned int tile, unsigned char slot);       /* a tile by the act's numbers, for a slot of no cell */

void level_rings_start(void);
void level_take_wall(unsigned int x, unsigned int y);
unsigned char level_take_ring(unsigned int x, unsigned int y);
void level_turn_rings(unsigned char timer);

#endif
