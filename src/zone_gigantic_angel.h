/* spa-gg: what Gigantic Angel's two files share. They are in a bank each: zone_gigantic_angel.c has the zone's step and its things,
   zone_gigantic_angel_badniks.c its badniks and act 2's scene */
#ifndef ZONE_GIGANTIC_ANGEL_H
#define ZONE_GIGANTIC_ANGEL_H

enum
{
	PISTON = 0x4F, SIDE_SPRING, CRUSHER_DOWN, CRUSHER_UP, ARROW, SLIDER, TWO_HALVES, RISER, SINKER, PLATFORM_Y, PLATFORM_X,
	SWITCH_SLIDE, SWITCH_FAR, BAR, WHEEL, TUBE, TUBE_OPEN, LAVA, NUT, CRAB, SLICER, STAR,
	BLADES = ZONE_MADE, SPIKE, CLAW, GA_EGGMAN, GA_BOMB, GA_BLAST, GA_BURST, GA_SHOT, GA_PIECE
};

/* the zone's own variables */
typedef struct
{
	uint8_t step, turn;                         /* LvlCycle1: its remainder and quotient by 68, of 4 turns */
	uint8_t reach;                              /* how far out the arrows are, 0: in */
	uint8_t scene, scene_step;                  /* act 2's: where it is, and since how many steps */
	uint8_t bridge;                             /* the steps since the bridge broke, from 1 */
	uint8_t eggman, held_eggman;                /* his frame */
	/* wheel()'s, in its step (at fixed addresses they cost less than on the stack) */
	int8_t wheel_x, wheel_y;                    /* a platform from the centre */
	int8_t wheel_player_x, wheel_player_y;      /* the player's feet */
	int8_t wheel_near_x, wheel_near_y;          /* the platform nearest to him, */
	uint8_t wheel_near, wheel_which;            /* how far it is and which, */
	uint8_t wheel_player;                       /* looked for if 1 */
	uint8_t wheel_n, wheel_half;
	uint16_t wheel_at, wheel_length, wheel_gap;
	int16_t wheel_screen_x, wheel_screen_y;     /* the centre on the Pocket's screen */
} Zone;
#define zone (*(Zone *)zone_ram)

#define STANDS_ON(place) (player.stand_obj && stand_at == (place))      /* ChkPlrHolder */

void gigantic_angel_badnik_start(Object *o) __banked;       /* one the list brought in: its first state */
void gigantic_angel_badnik(Object *o) __banked;             /* its step */
void gigantic_angel_boss(void) __banked;                    /* after all the objects, with boss_on: act 2's boss on the screen */
void gigantic_angel_scene(void) __banked;                   /* act 2's start, until zone.scene is SCENE_OVER */

enum
{
	SCENE_START, SCENE_WAIT, SCENE_RUN, SCENE_SKID, SCENE_STAND, SCENE_LOOK, SCENE_PAN, SCENE_LAUGH, SCENE_FALL, SCENE_OVER
};

#endif
