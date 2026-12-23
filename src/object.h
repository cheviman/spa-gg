/* spa-gg: what the objects' code files share: objects.c (the act's list, the common objects) and each zone's (zone_*.c),
   which are in code banks of their own. objects_step (objects.c) brings the list's objects in play, steps the common
   ones and calls the act's zone (act.zone), which steps its own: each file goes through objects[] and leaves the types
   that are not its own alone. Points are the level's, Y bottom-up; a hit box is (x, y, width, height) from the object's
   point, turned over by its flips. */
#ifndef OBJECT_H
#define OBJECT_H

#include "acts.h"
#include "banked.h"
#include "objects.h"
#include <stdint.h>

#define OBJECTS 28                  /* in play at once */
#define NO_SLOT 0xFF                /* made in play: not in the act's list */

/* what the act's list has by its type, spa's numbers: the common ones; the ones made in play from 80h, the zones' own from
   ZONE_MADE */
enum
{
	SPIKES_BTM = 0x01, SPIKES_TOP, PATH_SWAP, SPRING_U, SPRING_D, SPRING_L, SPRING_R, SPRING_LU2, SPRING_RU, SPRING_LU, SPRING_RU2,
	ITEM, PUZZLE, LAMP_POST, SIGNPOST, CAPSULE, BOSS = 0x12, RAMP = 0x14, RAMP_END, PIPE, PIPE_END,
	SPARKLE = 0x80, LOST_RING, BOOM, FLICKY, ICON, SHELL, DUST,
	ZONE_MADE = 0x90
};
#define ZONE_FIRST 0x18             /* the list's types from here are the zones' (and the boss) */
#define IS_ZONE(type) ((type) >= ZONE_FIRST && (type) < SPARKLE || (type) >= ZONE_MADE || (type) == BOSS)
#define FRESH 0xFF                  /* the state a zone's object comes with from the list: its zone starts it */

/* an object in play: 32 bytes, whose places the assembly has as numbers (object_code.h, object_loop.h, objects.c, sprites.c's
   sprites_show) */
typedef struct
{
	uint8_t type;                   /* 0: free */
	uint8_t slot;                   /* its place in the act's list */
	uint8_t state, timer;
	int16_t x, y;
	uint8_t x_frac, y_frac;
	int16_t speed_x, speed_y;
	int16_t home;                   /* where it started from (Y; the platforms' X or Y) */
	int16_t last_x, last_y;         /* the player's place at its last step (path swaps, corkscrews) */
	uint8_t flip;                   /* 80h mirrored, 40h upside down */
	uint8_t ani;                    /* counts the steps of its animation */
	uint8_t a, b, c, d;             /* each type's own */
	uint8_t arg[4];                 /* its arguments in the act's list */
	uint8_t held, held2;            /* sprites_draw's */
} Object;

#define ARG(o, n) ((o)->arg[(n) - 1])           /* its argument 1 to 4 */

/* the act's list, in its bank (acts.h): the first object of each 192x192 cell, by rows; an object's 10 bytes, spa's: the
   type, the parameter, X, Y (bottom-up), its 4 arguments */
#define object_cells ((const uint8_t *)OBJECT_CELLS_AT)
#define act_objects ((const uint8_t *)ACT_OBJECTS_AT)

typedef struct { int8_t x, y; uint8_t w, h; } Box;

extern Object objects[OBJECTS];
extern uint8_t gone[ACT_MAX_OBJECTS];           /* 1: in play, 2: destroyed for the act; 4 for each block gone of a wall */

extern int8_t plr_bottom, plr_top;              /* the player's body box from its point: its X is -7 to 7 */
extern int8_t atk_bottom, atk_top;              /* its attack box's (attacks set) */
extern uint8_t has_body, attacks;
extern int16_t near_x, near_y;                  /* the player's place, less 64 */
extern int16_t far_x, far_y;                    /* the camera's, less 64 */

#define ZONE_RAM 96
extern uint8_t zone_ram[ZONE_RAM];              /* the act's zone's own variables (a struct over it), 0 as an act starts */

uint8_t object_random(void) __banked;           /* a random byte */
void object_explode(Object *o, uint8_t badnik) __banked;        /* BadnikDestroy: the player in the air over it bounces; a badnik frees its Flicky */

void zone_neo_south_island(void) __banked;      /* a zone's step: its objects' */
void zone_secret_plant(void) __banked;
void zone_cosmic_casino(void) __banked;
void zone_aquatic_relix(void) __banked;
void zone_sky_chase(void) __banked;
void zone_aerobase(void) __banked;
void zone_gigantic_angel(void) __banked;
void zone_last_utopia(void) __banked;
void last_utopia_fall(void) __banked;           /* its bad end's step (zone_last_utopia_end.c) */
void zone_chaotic_space(void) __banked;

#endif
