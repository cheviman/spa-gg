/* spa-gg: the act's end, from the goal to the next act (tally.c) */
#ifndef TALLY_H
#define TALLY_H

#include "banked.h"
#include <stdint.h>

extern uint8_t tally_phase;
#define TALLY_STILL 2               /* from this phase on the level's layer stays as it is: the text is over it */

uint8_t over_step(void) __banked;   /* a step after a death's wait, between sprites_prepare() and sprites_end(): GAME OVER or
                                       TIME OVER if it is one, and the fade; 1: over */
uint8_t tally_step(void) __banked;  /* a step with act_cleared set, after the camera's; 1: over, the next act */

#endif
