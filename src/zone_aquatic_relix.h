/* spa-gg: what zone_aquatic_relix.c and its boss's file share */
#ifndef ZONE_AQUATIC_RELIX_H
#define ZONE_AQUATIC_RELIX_H

#include "object.h"

#define KNUX_EMERALD (ZONE_MADE + 5)            /* after zone_aquatic_relix.c's own */

void knuckles(Object *o) __banked;              /* the BOSS object's step: the trigger, then he himself */
void knuckles_emerald(Object *o) __banked;

#endif
