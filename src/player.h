/* spa-gg: the player (player.c). The record keeps spa's layout byte for byte (program.h's Object with its Plr
   part, names.txt's fields), so that a step is compared with spa's record at 6708 (tools/compare_steps.py).
   The same C is built by SDCC for the ROM and by the PC's compiler for tools/host_test.py. */
#ifndef PLAYER_H
#define PLAYER_H

#include "banked.h"
#include <stdint.h>

#ifndef __SDCC
#pragma pack(push, 1)
#endif
typedef struct
{
	uint32_t state;         /* +00 spa's address of the routine the step runs (player.c's switch) */
	uint16_t prev, next, creator;   /* +04 the object list's links: not used by the port */
	uint8_t depth;          /* +0A */
	uint8_t flags;          /* +0B bit 0 static, 1 airborne, 2 the small box (rolled up, crouched), 3 rebound, 4 pushing, 5 shield, 6 invincible,
	                           7 his speeds do not move him */
	uint8_t signal, param;  /* +0C */
	uint16_t spr_key;       /* +0E */
	uint8_t angle;          /* +10 0x100 the turn */
	uint8_t x_frac;         /* +11 */
	int16_t x;              /* +12 */
	uint8_t spr_flags;      /* +14 bit 7 faces left */
	uint8_t y_frac;         /* +15 */
	int16_t y;              /* +16 bottom-up */
	int16_t gnd_speed;      /* +18 8.8 */
	int16_t speed_x;        /* +1A 8.8 */
	int16_t speed_y;        /* +1C 8.8 */
	uint32_t ani_script;    /* +1E */
	uint16_t ani_timer;     /* +22 */
	uint16_t ani_speed;     /* +24 */
	uint8_t spr_pal;        /* +26 */
	uint8_t pal_slot[2];    /* +27 */
	uint8_t coll_plane;     /* +29 */
	uint32_t lvl_data;      /* +2A */
	uint32_t body_box;      /* +2E */
	uint32_t atk_box;       /* +32 */
	uint8_t radius_x;       /* +36 */
	uint8_t radius_y;       /* +37 */
	uint16_t prev_x;        /* +38 */
	uint16_t prev_y;        /* +3A */
	uint16_t spdsh_charge;  /* +3C */
	uint16_t invinc_tmr;    /* +3E */
	uint16_t stand_obj;     /* +40 */
	uint16_t stand_prev_x;  /* +42 */
	uint16_t stand_prev_y;  /* +44 */
	uint8_t speed_up_tmr;   /* +46 */
	uint8_t blink_tmr;      /* +47 */
	uint8_t ctrl_lock_tmr;  /* +48 */
	uint8_t action;         /* +49 */
	uint8_t ani_frame;      /* +4A */
	uint8_t ani_tmr;        /* +4B */
} Player;
#ifndef __SDCC
#pragma pack(pop)
#endif

/* spa's pad bits (the Pocket's: input.c's ReadJoypad) */
#define PAD_UP 0x01
#define PAD_DOWN 0x02
#define PAD_LEFT 0x04
#define PAD_RIGHT 0x08
#define PAD_A 0x10
#define PAD_B 0x20
#define PAD_OPTION 0x40

extern uint8_t player_steps;        /* counts the steps: tools/compare_steps.py reads it with the record, and the objects take turns by it */
extern Player player;
extern uint8_t player_still;        /* the place he stands at is known (player.c): 0 at an act's start */
extern uint8_t pad_hold, pad_press; /* spa's Joypad +0 and +1 (4D40, 4D41) */

void player_step(void) __banked;
/* (tails_draw's) */
#define ST_PATH_MOVING 0x39A8B6UL
#define BOX_ROLL 0x3993A4UL
#define BOX_SPDASH 0x3993AAUL
#define ST_FAN_FLOAT 0x39A39EUL         /* only his speeds move him, with the collisions: an object gives him them (Plr_FanFloat, Plr_WindBlown) */
#define ST_DEATH_WAIT 0x39AA11UL        /* (and player_hold's) he is only drawn */
#define ST_HELD 0x39A302UL              /* an object holds him, rolled up, and moves him or gives him his speeds (Plr_FlipperHeld) */
void player_die(void);              /* (player.c's bank) */

/* what the objects do to him (objects.c), after his step */
uint8_t player_clear_pose(void) __banked;                           /* Plr_ActClear: 1 when he has taken his pose, on the ground */
void player_kill(void) __banked;                                    /* player_die */
void player_hurt(void) __banked;                                    /* Plr_Hurt: thrown back */
uint8_t player_spring(uint8_t dir, uint8_t red) __banked;            /* DoSpring: 1 when the spring threw him */
uint8_t player_path(uint16_t points, uint8_t flags, uint8_t way) __banked;    /* o14_MoveChk: 1 when he goes in */
extern const int16_t *stand_at;     /* the X and Y of the object he stands on, while player.stand_obj is 1 */
void player_corkscrew(int16_t x, int16_t y) __banked;               /* Plr_CScrewStart: round it, from the point */
void player_boost(uint8_t to_left) __banked;                         /* PlrSpeedBoost: off along the ground at full speed */
void player_launch(int16_t speed_x, int16_t speed_y, uint8_t again) __banked;     /* into the air, turning (again: for good) */
void player_let_go(uint8_t rolled) __banked;                        /* from ST_HELD: into the air, rolled to the right at 8 pixels a step, or still */
void player_corkscrew_end(void) __banked;                           /* on the ground again */
void player_hold(uint32_t script) __banked;                         /* an object has him, in a script (0: the one he is in): PLAYER_HELD */
#define PLAYER_HELD ((uint16_t)player.state == 0xAA11)

#endif
