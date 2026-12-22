/* spa-gg: Neo South Island's boss (boss.c) */
#ifndef BOSS_H
#define BOSS_H

#include "banked.h"
#include <stdint.h>

extern uint8_t boss_on;             /* 1: it is there, boss_step runs each step; 2: another zone's, its zone_*.c's to step */

/* the act's trigger (Obj12) at (x, y): 1 when the player touched it and the boss begins */
uint8_t boss_touch(int16_t x, int16_t y) __banked;
void boss_step(void) __banked;      /* after the objects' step */

#endif
