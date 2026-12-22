/* spa-gg: the act's objects (objects.c): springs, spikes, monitors, badniks, platforms and the rest of spa's objects.txt */
#ifndef OBJECTS_H
#define OBJECTS_H

#include "banked.h"
#include <stdint.h>

extern uint8_t act_cleared;         /* steps since the signpost was touched (0: not yet), up to ACT_CLEAR_STEPS */
#define ACT_CLEAR_STEPS 220

void objects_start(void) __banked;  /* an act's start: none is in play, none was destroyed */
void objects_step(void) __banked;   /* after the player's step, between sprites_prepare() and sprites_end() */
void objects_sparkle(int16_t x, int16_t y) __banked;    /* a taken ring's, at a point of the level (y bottom-up) */
uint8_t objects_hurt(void) __banked;    /* what a boss does to the player (Plr_TakeHit): 1 when it hurt him */

#endif
