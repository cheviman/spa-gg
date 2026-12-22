/* spa-gg: what the cartridge's RAM keeps (src/save.c) */
#ifndef SAVE_H
#define SAVE_H
#include <stdint.h>

extern uint8_t save_next;           /* StoryNextLevel: the act after the last one ended, 0xFF: none yet */
extern uint8_t save_cleared;        /* ClearedLevel: the farthest it has been */
extern uint8_t save_emeralds;       /* EmeraldMask: a bit for each special stage */
extern uint8_t save_seen;           /* SeenFlags: SEEN_BAD, SEEN_GOOD, the endings seen to their end */
#define SEEN_BAD 1
#define SEEN_GOOD 2

void save_load(void) __banked;      /* at the start: those and the options, if there is a save */
void save_write(void) __banked;     /* all of it as it is now */
void save_act(uint8_t next) __banked;       /* SaveActResult: an act's end, the next one is */
#endif
