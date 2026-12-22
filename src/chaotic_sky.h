/* spa-gg: Chaotic Space's sky (chaotic_sky.c): the stars' dark, the horizon and the sea are the backdrop's colour, changed at each
   line of the horizon while the screen is drawn */
#ifndef CHAOTIC_SKY_H
#define CHAOTIC_SKY_H

#include "object.h"
#include "sprites.h"

#define SKY_LINES 29                /* the horizon's, down to where the sea is one colour */
#define SKY_COLOURS 9               /* line 0's entries: the backdrop over the horizon, then the boss's */

/* It is over gone[] (object.h), which an act with no list of objects does not use: objects_start clears it, and that ends the sky */
typedef struct
{
	uint8_t on;
	uint8_t first;                              /* the VDP's line when the horizon's colours are to begin */
	uint8_t shown;                              /* the line at whose end the horizon's interrupt comes */
	uint8_t stage;                              /* the frame's line interrupts so far */
	uint8_t tops[4];                            /* the last steps' lines, until each one is shown */
	uint8_t made, next;                         /* the next one's place, and the next to show */
	uint8_t count;                              /* the first of colours[] that are sent: 1, the sky's alone */
	uint16_t colours[SKY_COLOURS];
	uint16_t lines[SKY_LINES];
	uint16_t glow;                              /* the sprites' entry SKY_GLOW */
	Object *there[OBJECTS + 1];                 /* zone_chaotic_space.c's: the step's objects, 0 after the last */
} Sky;
#define sky (*(Sky *)gone)
#define SKY_GLOW 3

void sky_start(void);
void sky_top(uint8_t line);         /* once in each step, with interrupts on: the horizon's line on the Pocket's screen in it */

#endif
