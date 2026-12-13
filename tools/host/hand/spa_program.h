/* spa-gg: the PC's spa_program.h for src/spa_hand.c (tools/check_hand.py): spa-decomp's program.h, the Game Gear's
   banked calls nothing, and spa's own functions under the names the Game Gear's build keeps them by (tools/host/hand.c
   has them call spa's) */
#include "program.h"
#define __banked

uint32_t spa_RefreshPalettes(uint32_t xix);
