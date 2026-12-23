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

/* PushHitboxes: the solid objects' boxes near the player, which objects.c leaves for his next step (none: push_count
   0). A probe that finds no ground looks at them, and coll_chk4 at their tops before the ground */
typedef struct
{
	const int16_t *owner;           /* the object's X and Y */
	uint8_t sides;                  /* the solid ones: 1 top, 2 bottom, 4 left, 8 right */
	uint8_t left, right, top, bottom;       /* from push_x, push_y; all of them in it */
} PushBox;
#ifdef SPA
#define PUSH_BOXES 1                    /* (spa's C has its own collision: nothing here runs, and the RAM is short) */
#else
#define PUSH_BOXES 10
#endif
extern PushBox push_boxes[PUSH_BOXES];
extern uint8_t push_count;
extern int16_t push_x, push_y;
extern const int16_t *push_owner;   /* whose box the last push was */

/* ChkPushHbTop, Bottom, Left, Right (side 1, 2, 4, 8): the push that takes the point out of a box it is in by that side,
   up to 16 pixels; 0 when there is none */
int16_t box_push(uint8_t side, int16_t x, int16_t y);       /* (the bank of collision.c and player.c) */

/* At an act's start, after act_load: its rows and banks, and no cell kept */
void coll_start(void) __banked;

/* BGCollChk1..4: from a point, within a reach of pixels, on the plane (0: plane 1, else plane 2); in the bank of
   collision.c and player.c */
void coll_near1(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach);  /* a wall, scanning left */
void coll_near2(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach);  /* a wall, scanning right */
void coll_near3(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach);  /* a ceiling, scanning down */
void coll_near4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach);  /* a floor, scanning up */
void coll_side(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach, uint8_t side) __banked;     /* coll_near1 to 3 (side), from any bank */
void coll_chk4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked;  /* coll_near4, from any bank */

/* SineVals: sin(angle) and cos(angle) (0x100 the turn) times a factor, 8.8 */
void coll_sine(uint8_t angle, int16_t factor, int16_t *cosine, int16_t *sine) __banked;

/* CalcAngle: the angle of the vector (x, y) */
uint8_t coll_atan(int16_t x, int16_t y) __banked;

#endif
