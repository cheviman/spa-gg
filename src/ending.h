/* spa-gg: the endings and the credits (ending.c) */
#ifndef ENDING_H
#define ENDING_H
#include "banked.h"

/* The ending after Last Utopia (good 0) or after Chaotic Space (1), the credits, how each ends and, after the first, GET MORE CHAOS
   EMERALD!; it comes back when it is over, with the screen off and the music stopped. The title goes next */
void ending_play(unsigned char good) __banked;
extern unsigned char closing_x;                 /* for the good one: the left side of Chaotic Space's picture in its last step */

/* After Aquatic Relix's act 2 (its tally over): Eggman takes the emerald, the ruin falls, Knuckles' punch, and Tails' plane. It comes back
   as ending_play does; Sky Chase's card goes next */
void ruin_scene(void) __banked;

/* After Last Utopia with the six emeralds: Eggman gets into the machine of Chaotic Space. It comes back as ending_play does; Chaotic
   Space's card goes next */
void chaos_scene(void) __banked;

#endif
