/* spa-gg: the special stage (special_stage.c) */
#ifndef SPECIAL_STAGE_H
#define SPECIAL_STAGE_H

#include <stdint.h>

#define SPECIAL_CLEARED 1               /* enough rings: the emerald of stages 0 to 5 */
#define SPECIAL_CONTINUE 2              /* the flower was taken: a continue more */
#define SPECIAL_NO_EMERALD 0x80         /* with the stage's number: spa's second kind of entry, no flowers and no emerald to keep */
#define SPECIAL_TAILS 0x20           /* the player is Tails */

/* the stage (0 to 5, 6 and 7 spa's tests) from the fade in from white to the fade out to it; leaves the screen off.
   Returns SPECIAL_ flags, and the rings in special_rings */
uint8_t special_stage(uint8_t stage) __banked;
extern uint8_t special_rings;
void special_end(void) __banked;         /* the acts' variables the stage was over (SS_RAM) as at the console's start: 0 */

/* its results (special_result.c), from the white to black, counted into the score: the flags special_stage gave, the emeralds got so
   far (a bit each, this one's in), Tails' name in the title. The screen stays off */
void special_result(uint8_t flags, uint8_t emeralds, uint8_t tails) __banked;

#endif
