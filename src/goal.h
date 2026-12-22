/* spa-gg: act 2's end, the capsule (goal.c) */
#ifndef GOAL_H
#define GOAL_H

#include "banked.h"
#include <stdint.h>

extern uint8_t goal_state;          /* 0 until it is seen without the boss (objects_start and the boss put it so) */

/* a step of the capsule at the point (x, y), standing: the player is on its button. How far the button has gone down in it */
uint8_t goal_step(int16_t x, int16_t y, uint8_t standing) __banked;

#endif
