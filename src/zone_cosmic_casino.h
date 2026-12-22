/* spa-gg: what zone_cosmic_casino.c and its boss's file share */
#ifndef ZONE_COSMIC_CASINO_H
#define ZONE_COSMIC_CASINO_H

#include "object.h"

#define CC_BOSS_FLOOR (ZONE_MADE + 1)           /* after zone_cosmic_casino.c's own */
#define CC_ZONE_RAM 32                          /* zone_ram's first bytes are the zone's, its first one the cycle; the boss's come after */

void cosmic_casino_boss(Object *o) __banked;    /* the BOSS object's step (the trigger, then the boss itself), the floor's, an explosion's */
void cosmic_casino_boss_show(void) __banked;    /* while boss_on, after all the objects */

#endif
