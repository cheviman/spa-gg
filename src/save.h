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

/* the puzzle: where each part is */
#define PUZZLE_PARTS 96
#define PART_NONE 0                 /* not found: only then is it in its act (objects.c) */
#define PART_PICKED 1               /* taken in the act that is played: puzzle_keep says what comes of it */
#define PART_IN(slot) ((uint8_t)((slot) + 2))       /* a slot of the stock (from 0) or of a board (from 99): puzzle.c */
extern uint8_t puzzle_parts[PUZZLE_PARTS + 2];      /* and after the parts: */
#define puzzle_pictures puzzle_parts[PUZZLE_PARTS]          /* DonePuzzleMask: a bit for each picture finished once */
#define puzzle_boards puzzle_parts[PUZZLE_PARTS + 1]        /* PuzzDoneBoards: and for each board that has one */
void puzzle_keep(uint8_t keep) __banked;    /* KeepGotPuzParts: the picked parts go to the stock, or back to their act */
void puzzle_stock(uint8_t part) __banked;   /* StockPuzPart: a part to the first free slot */
void puzzle_clear(void) __banked;           /* InitPuzzleMem: none found */

void save_load(void) __banked;      /* at the start: those and the options, if there is a save */
void save_write(void) __banked;     /* all of it as it is now */
void save_act(uint8_t next) __banked;       /* SaveActResult: an act's end, the next one is */
#endif
