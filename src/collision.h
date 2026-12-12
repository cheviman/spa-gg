/* spa-gg: the level's collision (collision.c), spa's player_collision.c and level.c's GetCollValue over the
   act's data as tools/pack_collision.py packs it. A probe gives the push (spa's HL) and the angle (spa's E). */
#ifndef COLLISION_H
#define COLLISION_H

#include "banked.h"
#include <stdint.h>

extern int16_t coll_push;           /* the push a probe found: 0 none */
extern uint8_t coll_angle;          /* its angle; with no push, the low byte of the map address spa ended at */
extern uint8_t coll_radius_x, coll_radius_y;    /* CollRadiusX, CollRadiusY (Obj_LoadCollRad) */
extern uint8_t coll_reach_x, coll_reach_y;      /* CollReachX, CollReachY (CalcPlrMoveSpd) */

/* At an act's start: the tables of its rows */
void coll_start(void) __banked;

/* BGCollChk1..4: from a point, within a reach of pixels, on the plane (0: plane 1, else plane 2) */
void coll_chk1(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked;  /* a wall, scanning left */
void coll_chk2(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked;  /* a wall, scanning right */
void coll_chk3(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked;  /* a ceiling, scanning down */
void coll_chk4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked;  /* a floor, scanning up */

/* SineVals: sin(angle) and cos(angle) (0x100 the turn) times a factor, 8.8 */
void coll_sine(uint8_t angle, int16_t factor, int16_t *cosine, int16_t *sine) __banked;

/* CalcAngle: the angle of the vector (x, y) */
uint8_t coll_atan(int16_t x, int16_t y) __banked;

#endif
