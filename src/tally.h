/* spa-gg: the act's end, from the goal to the next act (tally.c) */
#ifndef TALLY_H
#define TALLY_H

#include "banked.h"
#include <stdint.h>

extern uint8_t tally_phase;
#define TALLY_STILL 2               /* from this phase on the level's layer stays as it is: the text is over it */

/* The act goes on after its tally (Aerobase's act 2: its boss flees): TALLY_THEN before it; its text goes away, act_cleared is 1 again and
   this TALLY_GONE; then TALLY_END, with act_cleared 2, for the act's fade, or TALLY_OVER when it has gone to white by itself (Last
   Utopia's bad end: zone_last_utopia_end.c) */
extern uint8_t tally_then;
enum { TALLY_THEN = 1, TALLY_GONE, TALLY_END, TALLY_OVER };
#define TALLY_CLEAR 7               /* the phase of its text going away */

uint8_t over_step(void) __banked;   /* a step after a death's wait, between sprites_prepare() and sprites_end(): GAME OVER or
                                       TIME OVER if it is one, and the fade; 1: over */
uint8_t tally_step(void) __banked;  /* a step with act_cleared set, after the camera's; 1: over, the next act */

#endif
