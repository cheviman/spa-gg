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

void level_rings_start(void);
void level_take_wall(unsigned int x, unsigned int y);
unsigned char level_take_ring(unsigned int x, unsigned int y);
void level_turn_rings(unsigned char timer);

#endif
