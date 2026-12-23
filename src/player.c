/* spa-gg: the player, ported from spa's player.c, player_status.c and objects.c a routine at a time (the names in
   the comments are spa's). The record keeps spa's layout and spa's addresses in it (the state, the hit boxes), so
   that tools/host_test.py runs spa's routine and this one on the same state and compares them byte for byte.

   Elsewhere: the water's splash, air and colours (zone_aquatic_relix.c), the skid's dust (objects.c). Not ported: the debug free
   movement. The animation is anim.c's. */
#include "player.h"
#include "sound.h"
#include "collision.h"
#include "camera.h"
#include "anim.h"

#define ST_WALKING 0x399EE5UL
#define ST_WALK_STATE 0x399EF2UL
#define ST_STOP 0x3999F7UL
#define ST_ROLLING 0x399F3BUL
#define ST_IDLE_STATE 0x399A2BUL
#define ST_LOOK_UP 0x399A99UL
#define ST_LOOK_DOWN 0x399AF3UL
#define ST_JUMPING 0x39AA86UL
#define ST_LEAVE_GROUND 0x39AAC6UL
#define ST_JUMP_STATE 0x39AAEBUL
#define ST_FLOATING 0x39AAF7UL
#define ST_LOOK_UP_HOLD 0x399ABCUL
#define ST_CROUCH_STATE 0x399B19UL
#define ST_SPINDASH 0x399B98UL
#define ST_SPDSH_STATE 0x399BB7UL
#define ST_ROLL_STATE 0x399F48UL

#define ST_DEATH 0x39A9BFUL
#define ST_DEATH_FALL 0x39A9EAUL

#define ST_HURT 0x39AA54UL
#define ST_SPRING_JUMP 0x39A98AUL
#define ST_CSCREW_RIGHT 0x39A18EUL
#define ST_CSCREW_R_LOOP 0x39A1A1UL
#define ST_CSCREW_LEFT 0x39A23FUL
#define ST_CSCREW_L_LOOP 0x39A252UL
#define ST_PATH 0x39A8ABUL

#define BOX_STAND 0x39939EUL
#define BOX_SPDASH_ATK 0x3993B0UL
#define BOX_CROUCH 0x3993B6UL
#define BOX_INVINC 0x39C206UL

uint8_t player_steps;
Player player;
uint8_t pad_hold, pad_press;
uint8_t player_timer;               /* GlobalTimerLo */

static int16_t ground_sns_ofs;      /* GroundSnsOfs, CollSensorOfs */

int16_t water_level;

#ifndef SPA                             /* (--spa: spa's own C moves him) */
/* ---- moving ---- */

/* Obj_AddSpeedXY: X and Y, 16.8, plus the 8.8 speeds */
void add_speed_xy(void)
{
	uint8_t frac = player.y_frac + (uint8_t)player.speed_y;
	player.y = (int16_t)(player.y + (int8_t)(player.speed_y >> 8) + (frac < (uint8_t)player.speed_y));
	player.y_frac = frac;
	frac = player.x_frac + (uint8_t)player.speed_x;
	player.x = (int16_t)(player.x + (int8_t)(player.speed_x >> 8) + (frac < (uint8_t)player.speed_x));
	player.x_frac = frac;
}

/* water_level is spa's curWaterLevel: the height of the water's surface, from the act's start (acts.c's play_start), 0 in an act
   without water */
uint8_t in_water(void)       /* IsPlayerInWater, IsPosInWater: 8 pixels above the player at or under the water */
{
	return water_level && (int16_t)(player.y + 8) <= water_level;
}

/* The value without its sign */
int16_t magnitude(int16_t value)
{
	return value < 0 ? (int16_t)-value : value;
}

/* ---- hit boxes ---- */

/* Standing: the tall box, no attack box, a radius of 7 by 13. His Y is his middle's: up 3 pixels, what the radius grows from the roll's 10 */
void hbox_stand(void)        /* Plr_HBox_Stand */
{
	player.body_box = BOX_STAND;
	player.atk_box = 0;
	player.radius_x = 7;
	player.radius_y = 0x0D;
	player.y += 3;
	player.flags &= ~4;
}

/* Standing again, if he is not: the states that are not rolled up begin with it */
void hbox_unroll(void)       /* Plr_HBox_Unroll (DoPlrPal_Normal: the palette) */
{
	if (player.body_box == BOX_STAND)
		return;
	hbox_stand();
}

/* Plr_HBox_Crouch and Plr_HBox_Spdash: rolled up, 7 by 10 (DoPlrPal_*: the palette) */
void hbox_small(uint32_t body, uint32_t attack)
{
	if (player.body_box == body)
		return;
	player.body_box = body;
	player.atk_box = attack;
	player.flags |= 4;
	player.radius_x = 7;
	if (player.radius_y == 0x0A)
		return;
	player.radius_y = 0x0A;
	player.y -= 3;
}

/* Rolled up: the small box, which is his attack box too, and his middle 3 pixels down for the smaller radius */
void hbox_roll(void)         /* Plr_HBox_Roll */
{
	if (player.body_box == BOX_ROLL)
		return;
	player.body_box = BOX_ROLL;
	player.atk_box = BOX_ROLL;
	player.flags |= 4;
	player.radius_x = 7;
	if (player.radius_y == 0x0A)
		return;
	player.radius_y = 0x0A;
	player.y -= 3;
}

/* With no script (ani_script's low word FFFFh) setup_obj_ani shows the walk's, the run's or the roll's frame for his speed. He is on the
   ground and not pushing */
void default_ani(void)       /* Plr_DefaultAni */
{
	player.action = 0;
	player.ani_frame = 0;
	player.ani_tmr = 0;
	player.ani_script |= 0xFFFF;
	player.flags &= ~0x12;
}

/* ---- ground speed ---- */

/* Plr_ApplySlope and Plr_SlopeSpeed: the slope's pull, by the sine of the ground's angle */
void slope_speed(int16_t factor)
{
	int16_t cosine, pull;
	uint8_t angle;

	if ((uint8_t)(player.angle + 0x40) > 0x80)
		return;
	angle = player.angle;
	if (player.spr_flags & 0x80)
		angle -= 0x80;
	coll_sine(angle, 0x100, &cosine, &pull);
	if (pull >= 0xB5)
		pull += pull >> 1;
	pull = (int16_t)(((int32_t)pull * factor) >> 8);
	if (in_water())
		pull >>= 1;
	if (player.flags & 4)
	{
		if (player.gnd_speed < 0)
		{
			if (pull < 0)
				pull >>= 2;
		}
		else if (pull >= 0)
			pull >>= 2;
	}
	player.gnd_speed -= pull;
	if (player.gnd_speed > 0xF00)
		player.gnd_speed = 0xF00;
	if (player.gnd_speed < -0xF00)
		player.gnd_speed = -0xF00;
}

#ifndef SPA
uint8_t player_skids;               /* he braked in this step: objects.c's dust */
#endif

/* Plr_ChkSkid: a turn against a fast speed on nearly flat ground starts the skid and its animation */
uint8_t chk_skid(int16_t speed)
{
	if ((player.flags & 4) || (speed < 0x400 && speed > -0x300))
		return 0;
	if ((uint8_t)(player.angle + 0x20) > 0x40)
		return 0;
#ifndef SPA
	player_skids = 1;
#endif
	PLAYER_SOUND(0xA1);
	set_ani_script(ANI_SKID);
	hbox_unroll();
	return 1;
}

/* The friction with no key (and with the controls locked) */
void friction(int16_t accel)
{
	int16_t old = player.gnd_speed;

	player.gnd_speed += old < 0 ? accel : (int16_t)-accel;
	if ((old ^ player.gnd_speed) < 0)
	{
		player.gnd_speed = 0;
		return;
	}
	if (player.gnd_speed > 0xF00)
		player.gnd_speed = 0xF00;
	else if (player.gnd_speed < -0xF00)
		player.gnd_speed = -0xF00;
}

/* Plr_GroundAccel, toward the facing (0x80 faces left) or away from it */
void accel_key(uint8_t facing, int16_t accel, int16_t top, int16_t brake)
{
	int16_t add = accel, speed = player.gnd_speed;

	if ((player.spr_flags & 0x80) == facing)
	{
		if (speed < 0 && chk_skid(speed))
		{
			speed = -speed;
			add = brake;
			player.spr_flags ^= 0x80;
		}
	}
	else
	{
		add = brake;
		if (speed > 0)
			chk_skid(speed);
		else
		{
			player.spr_flags ^= 0x80;
			speed = -speed;
			add = accel;
		}
	}
	speed += add;
	if (add >= 0 && top < speed)
	{
		speed -= add;
		if (speed < top)
			speed = top;
	}
	player.gnd_speed = speed;
	if (add < 0)
	{
		if (speed > 0)
			return;
		player.gnd_speed = -speed;
		player.spr_flags ^= 0x80;
	}
	if (player.action == 6)
		player.ani_script |= 0xFFFF;
}

/* The pad's part of the ground speed, in 8.8 pixels a step (brake is negative): halved in the water; rolled up, the key to where he
   faces is ignored; with no key, or with the controls locked, only the friction */
void ground_accel(int16_t accel, int16_t top, int16_t brake)
{
	uint8_t hold = pad_hold;

	if (in_water())
	{
		accel >>= 1;
		top >>= 1;
		brake >>= 1;
	}
	if (player.flags & 4)                   /* Plr_IgnoreFwd */
		hold &= (player.spr_flags & 0x80) ? ~PAD_LEFT : ~PAD_RIGHT;
	if (player.ctrl_lock_tmr)
		friction(accel);
	else if (hold & PAD_LEFT)
		accel_key(0x80, accel, top, brake);
	else if (hold & PAD_RIGHT)
		accel_key(0, accel, top, brake);
	else
		friction(accel);
}

/* ---- the objects he stands on ---- */

const int16_t *stand_at;            /* the object's X and Y; the record's stand_obj says that there is one */

/* Plr_ChkStandObj: the object under him, by both of his sides, and its place */
static void chk_stand_obj(void)
{
	const int16_t *right_owner;
	int16_t y, push;

	player.stand_obj = 0;
	if (!push_count)
		return;
	y = player.y - player.radius_y - 8;
	push = box_push(1, player.x + player.radius_x, y);
	right_owner = push_owner;
	if (box_push(1, player.x - player.radius_x, y) <= push)
	{
		if (!push)
			return;
		push_owner = right_owner;
	}
	stand_at = push_owner;
	player.stand_obj = 1;
	player.stand_prev_x = stand_at[0];
	player.stand_prev_y = stand_at[1];
}

/* What he stands on has moved since chk_stand_obj kept its place: he moves as much */
static void move_with_obj(void)     /* Plr_MoveWithObj */
{
	if (!player.stand_obj)
		return;
	player.x += stand_at[0] - (int16_t)player.stand_prev_x;
	player.y += stand_at[1] - (int16_t)player.stand_prev_y;
}

/* Plr_CalcXYSpeed: the ground speed along the angle, then the move */
void calc_xy_speed(void)
{
	uint8_t angle = player.angle;

	if (player.spr_flags & 0x80)
		angle -= 0x80;
	coll_sine(angle, player.gnd_speed, &player.speed_x, &player.speed_y);
	if (!(player.flags & 0x80))
		add_speed_xy();
	move_with_obj();
}

/* ---- the ground ---- */

/* How far from his middle the probes start: his radius as it is now */
void load_coll(void)         /* Obj_LoadCollRad */
{
	coll_radius_x = player.radius_x;
	coll_radius_y = player.radius_y;
}

/* How many pixels the probes look at: what he has moved in this step and 1 more */
void move_reach(void)        /* CalcPlrMoveSpd */
{
	coll_reach_x = (uint8_t)(magnitude((int16_t)(player.x - player.prev_x)) + 1);
	coll_reach_y = (uint8_t)(magnitude((int16_t)(player.y - player.prev_y)) + 1);
}

/* Two probes and the one kept: coll_push and coll_angle are the second's, first_* the first's */
static int16_t first_push;
static uint8_t first_angle;

/* Of the two probes the first is kept (FIRST put it by) */
void keep_first(void)
{
	coll_push = first_push;
	coll_angle = first_angle;
}

#define FIRST() (first_push = coll_push, first_angle = coll_angle)

/* ChkFloorSens: the floor under both sides, the larger push */
void floor_sens(uint8_t reach)
{
	uint16_t y = (uint16_t)(player.y - coll_radius_y);

	coll_near4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, reach);
	FIRST();
	coll_near4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, reach);
	if (first_push > coll_push)
		keep_first();
}

/* Plr_ChkCeilSens: the ceiling over both sides, the larger push (down) */
void ceil_sens(uint8_t reach)
{
	uint16_t y = (uint16_t)(player.y + coll_radius_y);

	coll_near3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, reach);
	FIRST();
	coll_near3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, reach);
	if (coll_push > first_push)
		keep_first();
}

/* Plr_GroundColl's first part, on the floor or the ceiling: the one of the floor and the ceiling that is found
   alone, when its slope is near the player's angle. 1: the player was put there */
uint8_t floor_or_ceiling(void)
{
	int16_t floor_push;
	uint8_t floor_angle, difference;

	floor_sens(9);
	floor_push = coll_push;
	floor_angle = coll_angle;
	ceil_sens(9);
	if ((coll_push != 0) == (floor_push != 0))
		return 0;
	if (coll_push == 0)
	{
		coll_push = floor_push;
		coll_angle = floor_angle;
	}
	if (coll_angle == 0)
		return 0;
	difference = coll_angle - player.angle;
	if ((int8_t)difference < 0)
		difference = -difference;
	if (difference >= 0x40)
		return 0;
	player.y += coll_push;
	player.angle = coll_angle;
	return 1;
}

/* A wall pushes the player back: on its own quadrant's wall angle (wall) it pushes instead */
void wall_push(uint8_t wall)
{
	player.x += coll_push;
	player.x_frac = 0;
	if (coll_angle == wall)
		player.flags |= 0x10;
	else
		player.angle = coll_angle;
}

/* the larger push out of the solid objects' sides (4 left, 8 right) at his head and at his feet */
static int16_t sides_push(uint8_t side, int16_t x)
{
	const int16_t low = box_push(side, x, player.y - coll_radius_y), high = box_push(side, x, player.y + coll_radius_y);
	return side == 8 ? (low < high ? high : low) : (high < low ? high : low);
}

/* Plr_GroundColl: the walls ahead and the ground under the player, by the quadrant it moves in */
void ground_coll(void)
{
	uint8_t quadrant = player.angle;
	uint16_t x;

	load_coll();
	move_reach();
	if (player.spr_flags & 0x80)
		quadrant -= 0x80;
	if (player.gnd_speed < 0)
		quadrant -= 0x80;
	quadrant = (uint8_t)(quadrant + 0x20) & 0xC0;
	if (quadrant == 0x00)
	{
		ground_sns_ofs = player.angle > 0x80 ? -(int16_t)coll_radius_x : coll_radius_x;
		if (floor_or_ceiling())
			return;
		x = (uint16_t)(player.x + ground_sns_ofs);
		coll_near1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, coll_reach_x);
		FIRST();
		coll_near1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, coll_reach_x);
		if (first_push < coll_push)
			keep_first();
		if (coll_push)
			wall_push(0x40);
		else if (push_count)
			player.x += sides_push(8, player.x - ground_sns_ofs);
		return;
	}
	if (quadrant == 0x80)
	{
		ground_sns_ofs = coll_radius_x;
		if (player.angle == 0 || (int8_t)player.angle < 0)
			ground_sns_ofs = -ground_sns_ofs;
		if (floor_or_ceiling())
			return;
		x = (uint16_t)(player.x + ground_sns_ofs);
		coll_near2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, coll_reach_x);
		FIRST();
		coll_near2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, coll_reach_x);
		if (coll_push < first_push)
			keep_first();
		if (coll_push)
			wall_push(0xC0);
		else if (push_count)
			player.x += sides_push(4, player.x - ground_sns_ofs);
		return;
	}
	/* on a wall: the side it moves to, then the ground under it */
	ground_sns_ofs = coll_radius_y;
	if (quadrant == 0x40 ? (uint8_t)(player.angle - 0x40) > 0x80 : (uint8_t)(player.angle + 0x40) <= 0x80)
		ground_sns_ofs = -ground_sns_ofs;
	{
		uint16_t y = (uint16_t)(player.y + ground_sns_ofs);

		coll_near2((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
		if (coll_push == 0)
			coll_near1((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
		if (coll_push)
		{
			player.x += coll_push;
			player.x_frac = 0;
			player.angle = coll_angle;
			return;
		}
		if (quadrant == 0x40)
		{
			coll_near3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
			FIRST();
			coll_near3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
			if (first_push < coll_push)
				keep_first();
			if (coll_push == 0)
				return;
			player.y += coll_push;
			if (coll_angle == 0x80)
				player.gnd_speed = 0;
			else
				player.angle = coll_angle;
			return;
		}
		/* Plr_ChkFloorAt */
		coll_near4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
		FIRST();
		coll_near4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
		if (first_push > coll_push)
			keep_first();
		if (coll_push == 0)
			return;
		player.y += coll_push;
		player.angle = coll_angle;
	}
}

/* Plr_ProbeGround: the ground just past the feet, by the angle's quadrant; 1: none */
uint8_t probe_ground(void)
{
	uint8_t quadrant = player.angle + 0x20;
	uint16_t x, y;

	load_coll();
	if (quadrant <= 0x40)
	{
		y = (uint16_t)(player.y - coll_radius_y - 8);
		coll_near4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 8);
		FIRST();
		coll_near4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 8);
		if (coll_push <= first_push && (coll_push != first_push || coll_angle != player.angle))
			keep_first();
		if (coll_push == 0)
		{
			coll_near4((uint16_t)player.x, y, player.coll_plane, 8);
			if (coll_push == 0)
				return 1;
		}
		player.y += coll_push - 8;
		player.angle = coll_angle;
		return 0;
	}
	if (quadrant <= 0x80)
	{
		x = (uint16_t)(player.x + coll_radius_x + 8);
		coll_near1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
		FIRST();
		coll_near1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
		if (first_push < coll_push)
			keep_first();
		if (coll_push == 0)
			return 1;
		player.x += coll_push + 8;
		player.angle = coll_angle;
		return 0;
	}
	if (quadrant <= 0xC0)
	{
		y = (uint16_t)(player.y + coll_radius_y + 8);
		coll_near3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 8);
		FIRST();
		coll_near3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 8);
		if (first_push < coll_push)
			keep_first();
		if (coll_push == 0)
			return 1;
		player.y += coll_push + 8;
		player.angle = coll_angle;
		return 0;
	}
	x = (uint16_t)(player.x - coll_radius_x - 8);
	coll_near2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
	FIRST();
	coll_near2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
	if (coll_push < first_push)
		keep_first();
	if (coll_push == 0)
		return 1;
	player.x += coll_push - 8;
	player.angle = coll_angle;
	return 0;
}

/* ---- standing ---- */

/* Plr_StandWalls: a wall at the left, or else at the right, pushes a standing player out by up to 4 pixels */
void stand_walls(void)
{
	uint16_t x = (uint16_t)(player.x - coll_radius_x);

	coll_near2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 1);
	FIRST();
	coll_near2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 1);
	if (coll_push <= first_push)
		coll_push = first_push;
	if (coll_push)
	{
		if (coll_push <= 4)
			player.x += coll_push;
		return;
	}
	x = (uint16_t)(player.x + coll_radius_x);
	coll_near1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 1);
	FIRST();
	coll_near1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 1);
	if (first_push <= coll_push)
		coll_push = first_push;
	if (coll_push && coll_push >= -4)
		player.x += coll_push;
}

/* Plr_StandFloor: the ground under a standing player (taking its angle) and the ceiling over it */
void stand_floor(void)
{
	int16_t floor_push;
	uint8_t floor_angle;
	uint16_t y = (uint16_t)(player.y - coll_radius_y - 1);

	coll_near4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 8);
	FIRST();
	coll_near4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 8);
	if (coll_push <= first_push)
		keep_first();
	floor_push = coll_push;
	floor_angle = coll_angle;
	y = (uint16_t)(player.y + coll_radius_y);
	coll_near3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
	FIRST();
	coll_near3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
	if (first_push <= coll_push)
		coll_push = first_push;
	if (coll_push == 0)
	{
		if (floor_push > 1)
		{
			player.y += floor_push - 1;
			player.angle = floor_angle;
		}
		return;
	}
	if (floor_push == 0)
		player.y += coll_push;
}

/* Standing where he was a step ago, the ground is what it was: what is known of this place (STILL_...) is not worked out
   again, a third of a step's time as he waits, looks or charges the spin dash. Not with solid objects by him */
#define STILL_STAND 1
#define STILL_GROUND 2
#define STILL_BALANCE 4
uint8_t player_still;
static int16_t still_x, still_y;
static uint8_t still_angle, still_plane, still_radius, still_flags;

/* 1 when WHAT (STILL_...) is known of this place: he has the same X, Y, angle, plane and radius as in still_here() */
static uint8_t still(uint8_t what)
{
	return (player_still & what) && player.x == still_x && player.y == still_y && player.angle == still_angle
	       && player.coll_plane == still_plane && player.radius_y == still_radius;
}

/* This place is the one still() compares with from now on */
static void still_here(void)
{
	still_x = player.x;
	still_y = player.y;
	still_angle = player.angle;
	still_plane = player.coll_plane;
	still_radius = player.radius_y;
	player_still = 0xFF;                        /* (for still(); the caller says what is known) */
}

/* A standing player's collisions: he goes with what he stands on, then the walls, the ground and the objects under him. With no solid
   object by him, and where he was a step ago, there is nothing to look for */
void stand_coll(void)        /* Plr_StandColl: Plr_StandBGColl */
{
	move_with_obj();
	if (push_count)
		player_still = 0;
	else if (still(STILL_STAND))
	{
		player.stand_obj = 0;
		return;
	}
	else
		still_here();
	load_coll();
	stand_walls();
	stand_floor();
	chk_stand_obj();
	player_still = still(STILL_STAND) ? STILL_STAND : 0;
}

/* ---- the air ---- */

/* In the air: on no object, and his speeds move him (flags' 80h off: spa's OBJF_LOCKED) */
void set_in_air(void)        /* Plr_SetInAir */
{
	player.flags = (player.flags | 2) & 0x7F;
	player.stand_obj = 0;
}

/* Plr_RotateTo0: the angle back toward 0 by 4 a step */
void rotate_to_0(void)
{
	uint8_t back;

	if (player.angle == 0)
		return;
	back = -player.angle;
	if ((int8_t)back >= 0 || (back == 0x80 && !(player.spr_flags & 0x80)))
		player.angle += 4;
	else
		player.angle -= 4;
}

/* Plr_LandSpeed: the ground speed from the air speeds, by the ground's angle and the motion's */
void land_speed(void)
{
	uint8_t motion = coll_atan(player.speed_x, player.speed_y), difference;
	int16_t speed_y = magnitude(player.speed_y);
	uint8_t flip;

	player.gnd_speed = magnitude(player.speed_x);
	flip = (int8_t)(uint8_t)(player.angle - 0x40 - motion) >= 0;
	if ((uint8_t)(player.angle + 0x10) >= 0x20)
	{
		if ((uint16_t)player.gnd_speed < (uint16_t)speed_y)
			player.gnd_speed = speed_y;
		difference = (uint8_t)(player.angle - 0x40) - motion;
		if (difference == 0)
		{
			player.gnd_speed = 0;
			return;
		}
		if ((int8_t)difference < 0x20 && (int8_t)difference > -0x20)
			player.gnd_speed >>= 1;
	}
	if (flip)
		player.gnd_speed = -player.gnd_speed;
	if (player.spr_flags & 0x80)
		player.gnd_speed = -player.gnd_speed;
}

/* PlrAirDrag: left or right toward a top speed, and the drag of X unless rising fast */
void air_drag(void)
{
	int16_t top = in_water() ? 0x400 : 0x800, speed = player.speed_x, drag;

	if (player.ctrl_lock_tmr == 0)
	{
		if (pad_hold & PAD_RIGHT)
		{
			player.spr_flags &= 0x7F;
			speed += 0x40;
			if (top < speed)
			{
				speed -= 0x40;
				if (speed <= top)
					speed = top;
			}
			player.speed_x = speed;
		}
		else if (pad_hold & PAD_LEFT)
		{
			top = -top;
			player.spr_flags |= 0x80;
			speed -= 0x40;
			if (speed < top)
			{
				speed += 0x40;
				if (top <= speed)
					speed = top;
			}
			player.speed_x = speed;
		}
	}
	if (player.speed_y >= 0x400)
		return;
	speed = player.speed_x;
	drag = speed >> 5;
	if (drag == 0)
		return;
	speed -= drag;
	if (drag < 0 ? speed >= 0 : speed < 0)
		speed = 0;
	player.speed_x = speed;
}

/* AirCollFloor: the floor under both sides while falling; 1: landed */
uint8_t air_coll_floor(void)
{
	uint16_t y = (uint16_t)(player.y - coll_radius_y);

	coll_near4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, coll_reach_y);
	FIRST();
	coll_near4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, coll_reach_y);
	if (coll_push < first_push)
		keep_first();
	if (coll_push == 0)
		return 0;
	player.y += coll_push;
	player.angle = coll_angle;
	return 1;
}

/* AirCollCeil: the ceiling over both sides while rising, unless it would push into the floor */
void air_coll_ceiling(void)
{
	int16_t push;
	uint16_t y = (uint16_t)(player.y + coll_radius_y);

	coll_near3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
	FIRST();
	coll_near3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
	if (first_push < coll_push)
		coll_push = first_push;
	if (coll_push == 0)
		return;
	push = coll_push;
	player.y += push;
	floor_sens((uint8_t)-push);
	player.y -= push;
	if (coll_push)
		return;
	player.y += push;
	player.speed_y = 0;
}

/* AirCollWallR, AirCollWallL: the wall at the side it moves to stops X */
void air_coll_wall(void)
{
	uint16_t x;

	if (player.speed_x < 0)
	{
		x = (uint16_t)(player.x - coll_radius_x);
		coll_near2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
		FIRST();
		coll_near2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
		if (coll_push < first_push)
			coll_push = first_push;
		coll_reach_x = 1;
	}
	else
	{
		x = (uint16_t)(player.x + coll_radius_x);
		coll_near1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
		FIRST();
		coll_near1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
		if (first_push < coll_push)
			coll_push = first_push;
	}
	if (coll_push)
	{
		player.x += coll_push;
		player.speed_x = 0;
	}
}

/* Plr_HbCeiling, Plr_HbFloor, Plr_HbWallR, Plr_HbWallL: he is taken out of the solid objects */
static void out_of_boxes(void)
{
	int16_t y = player.y + coll_radius_y, one, two;

	one = box_push(2, player.x + coll_radius_x, y);
	two = box_push(2, player.x - coll_radius_x, y);
	player.y += one < two ? one : two;
	if (player.speed_y < 0)
	{
		y = player.y - coll_radius_y;
		one = box_push(1, player.x + coll_radius_x, y);
		two = box_push(1, player.x - coll_radius_x, y);
		player.y += two < one ? one : two;
	}
	player.x += sides_push(4, player.x + coll_radius_x);
	player.x += sides_push(8, player.x - coll_radius_x);
}

/* Plr_IsOnGround: the move in the air and its collision; 1: landed */
uint8_t is_on_ground(void)
{
	uint8_t landed = 0;

	load_coll();
	if (push_count)
		out_of_boxes();
	add_speed_xy();
	move_reach();
	if (player.speed_y < 0)
		landed = air_coll_floor();
	else
		air_coll_ceiling();
	air_coll_wall();
	return landed;
}

/* ---- checks after the move ---- */

/* DOWN held with neither LEFT nor RIGHT, at half a pixel a step or more and not on a ceiling: he rolls */
void check_roll(void)        /* Plr_CheckRoll */
{
	if (player.flags & 4)
		return;
	if (player.gnd_speed < 0x80)
		return;
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		return;
	if (!(pad_hold & PAD_DOWN))
		return;
	if ((uint8_t)(player.angle + 0x40) > 0x80)
		return;
	hbox_roll();
	player.state = ST_ROLLING;
}

/* 1 when he is to stop: at less than a pixel a step, with neither LEFT nor RIGHT held (rolled up, with them too) */
uint8_t check_stop(void)     /* Plr_CheckStop */
{
	if (!(player.flags & 4) && (pad_hold & (PAD_LEFT | PAD_RIGHT)))
		return 0;
	return (uint16_t)magnitude(player.gnd_speed) < 0x100;
}

/* He leaves the ground: there is none under him, or he is on a wall or a ceiling at less than a pixel a step */
void check_no_ground(void)   /* Plr_CheckNoGrnd, Plr_ChkSlowWall */
{
	if (probe_ground())
		player.state = ST_LEAVE_GROUND;
	if ((uint8_t)(player.angle - 0x40) <= 0x80 && (uint16_t)magnitude(player.gnd_speed) < 0x100)
		player.state = ST_LEAVE_GROUND;
}

/* A wall in his way (wall_push's flag, 10h): the pushing animation, Action 4, at a pixel a step; it ends with the flag */
void check_push(void)        /* Plr_CheckPush */
{
	if (!(player.flags & 0x10))
	{
		if (player.action != 4)
			return;
		player.ani_script |= 0xFFFF;
		player.action = 0;
		return;
	}
	player.flags &= ~0x10;
	hbox_unroll();
	player.gnd_speed = 0x100;
	if (player.action != 4)
		set_ani_script(ANI_PUSH);
}

/* A or B pressed in this step: the next one is the jump */
void check_jump(void)        /* Plr_CheckJump, SwitchPlrMove (which leaves him as he is while he dies: not looked at here) */
{
	if (pad_press & (PAD_A | PAD_B))
		player.state = ST_JUMPING;
}

static int16_t screen_x, screen_y;  /* the player's place on the Pocket's screen (y down), Plr_LockScrX's */

/* DoPlrMainAction's start: Plr_LockScrX (with Signal set, in the acts, the player stays 12 to 148 pixels from the
   screen's left edge), then CamFollowPlrX with the player's place on the screen */
void lock_scr_x(void)
{
	screen_x = (int16_t)(player.x - cam.pos_x);
	screen_y = (int16_t)(cam.pos_y + 0x97 - player.y);

	if (player.signal)
	{
		if (screen_x < 0x0C)
		{
			player.x = (int16_t)(cam.pos_x + 0x0C);
			player.gnd_speed = 0;
			player.speed_x = 0;
			screen_x = 0x0C;
		}
		else if (screen_x > 0x94)
		{
			player.x = (int16_t)(cam.pos_x + 0x94);
			player.gnd_speed = 0;
			player.speed_x = 0;
			screen_x = 0x94;
		}
	}
	cam_follow(&screen_x, &screen_y);
}

/* CheckWater: crossing the surface (the sign of water - (Y + 8) against that of water - (PrevY + 8)) halves the
   speeds going in and doubles them coming out (the colours, the splash and its sound: zone_aquatic_relix.c) */
void check_water(void)
{
	uint16_t now, before;
	int16_t speed;

	if (!water_level)
		return;
	now = (uint16_t)water_level - (uint16_t)(player.y + 8);
	before = (uint16_t)water_level - (uint16_t)(player.prev_y + 8);
	if (!((now ^ before) & 0x8000))
		return;
	if ((int16_t)(player.y + 8) <= water_level)
	{
		player.speed_x >>= 1;
		player.speed_y >>= 1;
		player.gnd_speed >>= 1;
		return;
	}
	player.speed_x = (int16_t)((uint16_t)player.speed_x << 1);
	player.speed_y = (int16_t)((uint16_t)player.speed_y << 1);
	speed = (int16_t)((uint16_t)player.gnd_speed << 1);
	if (speed > 0xF00)
		speed = 0xF00;
	if (speed < -0xF00)
		speed = -0xF00;
	player.gnd_speed = speed;
	if (player.speed_y > 0xF00)
		player.speed_y = 0xF00;
	if (player.speed_x > 0xF00)
		player.speed_x = 0xF00;
	if (player.speed_x < -0xF00)
		player.speed_x = -0xF00;
}

/* DoDeath: the player's next step is Death_Normal; the camera stays from now on (death_mode) */
void player_die(void)
{
	if (death_mode)
		return;
	death_mode = 1;
	PLAYER_SOUND(0x87);
	player.state = ST_DEATH;
	player.body_box = 0;
	player.atk_box = 0;
	player.flags &= ~0x60;                  /* the invincibility and the shield */
	player.invinc_tmr = 0xC8;
}

#ifndef SPA
/* the bigger push of a side's two points (BGCollChk1 to 4, a reach of 8) */
static int16_t crush_push(uint8_t side, int16_t x, int16_t y, int16_t other_x, int16_t other_y)
{
	int16_t first = 0;
	uint8_t second = 0;

	for (;;)
	{
		if (side == 1)
			coll_near1(x, y, player.coll_plane, 8);
		else if (side == 2)
			coll_near2(x, y, player.coll_plane, 8);
		else if (side == 3)
			coll_near3(x, y, player.coll_plane, 8);
		else
			coll_near4(x, y, player.coll_plane, 8);
		if (second)
			break;
		second = 1;
		first = coll_push;
		x = other_x;
		y = other_y;
	}
	return magnitude(first) > magnitude(coll_push) ? first : coll_push;
}

/* CheckBGDeath: pushed from both sides at once (CheckBG1), or from the feet and the head (CheckBG2), and not by a pixel each, which is
   only their touch. The level alone does not crush: it is looked at only beside a solid object's box, and across or upright as the
   box is */
static void check_crushed(void)
{
	const PushBox *box = push_boxes;
	const int16_t right = player.x + coll_radius_x - push_x, top = player.y + coll_radius_y - push_y;
	const int16_t left = right - 2 * coll_radius_x, bottom = top - 2 * coll_radius_y;
	uint8_t n = push_count, ways = 0, x_in, y_in;
	int16_t one, two;

	do
	{
		if ((int16_t)box->left <= right + 1 && (int16_t)box->right >= left - 1 && (int16_t)box->bottom <= top + 1 && (int16_t)box->top >= bottom - 1)
		{
			x_in = (int16_t)box->left <= right && (int16_t)box->right >= left;
			y_in = (int16_t)box->bottom <= top && (int16_t)box->top >= bottom;
			if (y_in)
				ways |= 1;
			if (x_in)
				ways |= 2;
		}
		box++;
	}
	while (--n);
	if (ways & 1)
	{
		one = crush_push(1, player.x + coll_radius_x + 1, player.y + coll_radius_y, player.x + coll_radius_x + 1, player.y - coll_radius_y);
		if (one)
		{
			two = crush_push(2, player.x - coll_radius_x - 1, player.y + coll_radius_y, player.x - coll_radius_x - 1, player.y - coll_radius_y);
			if (two && one + two)
				player_die();
		}
	}
	if (ways & 2)
	{
		one = crush_push(3, player.x + coll_radius_x, player.y + coll_radius_y + 1, player.x - coll_radius_x, player.y + coll_radius_y + 1);
		if (one)
		{
			two = crush_push(4, player.x + coll_radius_x, player.y - coll_radius_y - 1, player.x - coll_radius_x, player.y - coll_radius_y - 1);
			if (two && one + two)
				player_die();
		}
	}
}
#endif

/* Plr_FrameChecks: the timers, then what can kill him and the water's speeds (the song's return, Tails's tails and the rings in the tiles
   are game.c's) */
void frame_checks(void)
{
	player.flags &= ~8;
	plr_screen_x1 = 0;
	if (player.invinc_tmr)                  /* CheckInvinc */
	{
		if (--player.invinc_tmr)
		{
			if ((player.flags & 0x40) && player.atk_box == 0)
				player.atk_box = BOX_INVINC;
		}
		else if (player.flags & 0x40)
		{
			player.flags &= ~0x40;
			if (player.body_box != BOX_ROLL && player.body_box != BOX_SPDASH)
				player.atk_box = 0;
		}
	}
	if (player.ctrl_lock_tmr)               /* Plr_CtrlLockCnt */
		player.ctrl_lock_tmr--;
	if (player.blink_tmr)                   /* Plr_BlinkCnt */
		player.blink_tmr--;
	player.spr_flags = (player.spr_flags & ~2) | ((player.blink_tmr & 1) << 1);
	if (player.speed_up_tmr && !(player_timer & 0x0F))      /* SpeedUpTimeout */
		player.speed_up_tmr--;
#ifndef SPA
	if (push_count && !death_mode && player.state != ST_PATH && player.state != ST_PATH_MOVING)
	{
		load_coll();
		check_crushed();
	}
#endif
	if (player.y < 0x40 && !death_mode)     /* CheckDeathPit */
		player_die();
	if (player.state != ST_PATH_MOVING)     /* (nor does spa in a pipe) */
		check_water();
}

/* DoPlrMainAction: the camera follows the player, its script runs at its place on the screen (anim.c reads the
   record's X and Y as that place), then the frame checks; a script that moved the record's place moves the
   player by as much (Y the other way: the screen's goes down). 1 when the script has ended. */
uint8_t main_action(void)
{
	int16_t x, y, moved_x, moved_y;
	uint8_t ended;

	lock_scr_x();
	x = player.x;
	y = player.y;
	player.x = screen_x;
	player.y = screen_y;
	ended = do_anim_script();
	moved_x = screen_x - player.x;
	moved_y = screen_y - player.y;
	player.x = x - moved_x;
	player.y = y + moved_y;
	frame_checks();
	return ended;
}

/* DoPlrMainActSpr: as DoPlrMainAction, the given frame word shown instead of a script */
void main_act_spr(uint16_t sprite)
{
	int16_t x, y;
	uint8_t spr_flags;

	lock_scr_x();
	spr_flags = player.spr_flags;
	x = player.x;
	y = player.y;
	player.x = screen_x;
	player.y = screen_y;
	show_player_sprite(sprite, spr_flags);
	player.x = x;
	player.y = y;
	player.spr_flags = spr_flags;
	frame_checks();
}

/* SetupObjAni: the player's script, dropped once it has ended (AniScript's low word FFFFh); with none, the frame of
   its walk, run or roll for its speed */
void setup_obj_ani(void)
{
	if ((uint16_t)player.ani_script == 0xFFFF)
	{
		main_act_spr(angled_sprite());
		return;
	}
	if (main_action())
		player.ani_script |= 0xFFFF;
}

/* GetPlayerChr: Sonic's script or Tails' */
static uint32_t for_chr(uint32_t sonic, uint32_t tails)
{
	return cur_player_chr ? tails : sonic;
}

/* the waiting animation, unless it runs already (Action 1, which its script writes) */
static void idle_ani(void)
{
	if (player.action != 1)
		set_ani_script(for_chr(ANI_IDLE, ANI_IDLE_TAILS));
}

/* Plr_ChkBalance: standing still on flat ground, the waiting animation, or a balancing one when the ground under the
   player's middle (23 pixels up, 16 down) ends: facing the edge, with ground behind (BalFront, Action 2), or with
   its back to it (BalBack, Action 3); a running animation is not set again */
void chk_balance(void)
{
	uint16_t y = (uint16_t)(player.y - 0x17);
	int16_t side = (player.spr_flags & 0x80) ? -7 : 7;

	if (player.angle || (pad_hold & (PAD_LEFT | PAD_RIGHT)))
	{
		idle_ani();
		return;
	}
	if (still(STILL_BALANCE) && player.spr_flags == still_flags)      /* (flat ground under his middle) */
	{
		idle_ani();
		return;
	}
	coll_near4((uint16_t)player.x, y, player.coll_plane, 0x10);
	if (coll_push)
	{
		if (still(STILL_STAND))
		{
			player_still |= STILL_BALANCE;
			still_flags = player.spr_flags;
		}
		idle_ani();
		return;
	}
	coll_near4((uint16_t)(player.x + side), y, player.coll_plane, 0x10);
	if (!coll_push)
	{
		if (player.action != 2)
			set_ani_script(for_chr(ANI_BAL_FRONT, ANI_BAL_FRONT_TAILS));
		return;
	}
	coll_near4((uint16_t)(player.x - side), y, player.coll_plane, 0x10);
	if (coll_push)
	{
		idle_ani();
		return;
	}
	if (player.action != 3)
		set_ani_script(for_chr(ANI_BAL_BACK, ANI_BAL_BACK_TAILS));
}

/* ---- the states ---- */

/* Standing, with no ground under him any more: he falls. Where he was a step ago the ground is not looked for again (STILL_GROUND) */
void chk_fall_off(void)      /* Plr_ChkFallOff */
{
	if (still(STILL_GROUND))
		return;
	if (!probe_ground())
	{
		if (still(STILL_STAND))
			player_still |= STILL_GROUND;
		else
			player_still = 0;
		return;
	}
	player.ani_script |= 0xFFFF;
	player.state = ST_LEAVE_GROUND;
}

/* Plr_LookPan: counts 30 steps of looking in SpdshCharge's low byte; then the view moves 6 pixels a step */
void look_pan(int16_t delta)
{
	uint8_t count = (uint8_t)player.spdsh_charge;

	if (count != 0x1E)
		player.spdsh_charge = (player.spdsh_charge & 0xFF00) | (uint8_t)(++count);
	if (count == 0x1E)
		cam_move_scr_y(delta);
}

/* Standing: he waits or balances. LEFT and RIGHT walk, A and B jump, UP and DOWN look, but not as he balances (Actions 2 and 3) */
void idle_state(void)        /* Plr_IdleState */
{
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		player.state = ST_WALKING;
	stand_coll();
	chk_balance();
	chk_fall_off();
	setup_obj_ani();
	if (death_mode)                         /* (crushed in this step) */
		return;
	if ((pad_hold & PAD_DOWN) && player.action != 2 && player.action != 3)
		player.state = ST_LOOK_DOWN;
	if ((pad_hold & PAD_UP) && player.action != 2 && player.action != 3)
		player.state = ST_LOOK_UP;
	check_jump();
}

/* While UP is held the view goes up, after 30 steps (look_pan) */
void look_up_hold(void)      /* Plr_LookUpHold */
{
	look_pan(6);
	stand_coll();
	chk_fall_off();
	setup_obj_ani();
	if (death_mode)                         /* (crushed in this step) */
		return;
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		player.state = ST_WALKING;
	if (!(pad_hold & PAD_UP))
		player.state = ST_STOP;
	check_jump();
}

/* UP: the pose, look_pan's count from 0, and the first step of it */
void look_up(void)           /* Plr_LookUp */
{
	set_ani_script(for_chr(ANI_LOOK_UP, ANI_LOOK_UP_TAILS));
	player.spdsh_charge &= 0xFF00;
	player.state = ST_LOOK_UP_HOLD;
	look_up_hold();
}

/* While DOWN is held the view goes down, after 30 steps (look_pan); A or B begins the spin dash */
void crouch_state(void)      /* Plr_CrouchState */
{
	look_pan(-6);
	stand_coll();
	chk_fall_off();
	setup_obj_ani();
	if (death_mode)                         /* (crushed in this step) */
		return;
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		player.state = ST_WALKING;
	if (!(pad_hold & PAD_DOWN))
		player.state = ST_STOP;
	if (pad_press & (PAD_A | PAD_B))
		player.state = ST_SPINDASH;
}

/* DOWN: the crouch's box, which does not attack, the pose, look_pan's count from 0, and the first step of it */
void look_down(void)         /* Plr_LookDown */
{
	hbox_small(BOX_CROUCH, 0);
	set_ani_script(for_chr(ANI_CROUCH, ANI_CROUCH_TAILS));
	player.spdsh_charge &= 0xFF00;
	player.state = ST_CROUCH_STATE;
	crouch_state();
}

/* SpindashSpeed (3993BC): the roll's ground speed for each 0x100 of charge */
static const int16_t spindash_speed[9] = { 0xA00, 0xA80, 0xB00, 0xB80, 0xC00, 0xC80, 0xD00, 0xD80, 0xE00 };

/* The charge, 8.8, to 8: each press of A or B adds 2 and each step takes a 32nd of it away */
void spdsh_charge(void)      /* Plr_SpdshCharge */
{
	if (player.spdsh_charge)
	{
		uint16_t less = player.spdsh_charge >> 5, old = player.spdsh_charge;
		player.spdsh_charge = old < less ? 0 : old - less;
	}
	if (!(pad_press & (PAD_A | PAD_B)))
		return;
	player.spdsh_charge += 0x200;
	if (player.spdsh_charge > 0x800)
	{
		player.spdsh_charge = 0x800;
		return;
	}
	PLAYER_SOUND(0xA3);
}

/* He charges while DOWN is held; let go, he rolls off at the charge's speed (three quarters of it in the water) */
void spdsh_state(void)       /* Plr_SpdshState */
{
	spdsh_charge();
	stand_coll();
	chk_fall_off();
	setup_obj_ani();
	if (death_mode)                         /* (crushed in this step) */
		return;
	if (pad_hold & PAD_DOWN)
		return;
	PLAYER_SOUND(0xA2);
	player.gnd_speed = spindash_speed[player.spdsh_charge >> 8];
	player.state = ST_ROLLING;
	if (in_water())
	{
		int16_t quarter = player.gnd_speed >> 2;
		player.gnd_speed = (int16_t)((player.gnd_speed >> 1) + quarter);
	}
}

/* A or B in the crouch: no charge yet, the spin dash's boxes, and the first step of it */
void spindash(void)          /* Plr_Spindash */
{
	PLAYER_SOUND(0xA3);
	set_ani_script(ANI_SPINDASH);
	player.spdsh_charge = 0;
	hbox_small(BOX_SPDASH, BOX_SPDASH_ATK);
	player.state = ST_SPDSH_STATE;
	spdsh_state();
}

/* Rolling: the slopes pull more than on foot (90h, not 30h), the pad can only brake him, and a wall stops him */
void roll_state(void)        /* Plr_RollState */
{
	slope_speed(0x90);
	ground_accel(0x10, 0xF00, -0x10);
	calc_xy_speed();
	ground_coll();
	chk_stand_obj();
	if (player.flags & 0x10)
		player.gnd_speed = 0;
	if (check_stop())
		player.state = ST_STOP;
	check_no_ground();
	check_jump();
	setup_obj_ani();
}

/* He begins to roll: the box, the frames by his speed, and the first step of it */
void rolling(void)           /* Plr_Rolling */
{
	hbox_roll();
	default_ani();
	player.state = ST_ROLL_STATE;
	roll_state();
}

/* He stops: no speed, the standing box, the waiting animation, and the first step of it */
void stop(void)              /* Plr_Stop */
{
	player.speed_x = 0;
	player.speed_y = 0;
	player.gnd_speed = 0;
	player.flags &= ~2;
	hbox_unroll();
	set_ani_script(for_chr(ANI_IDLE, ANI_IDLE_TAILS));
	player.state = ST_IDLE_STATE;
	idle_state();
}

/* In the air: thrown up again by what he has hit (the rebound, flags' 8), the pad, the gravity (80h a step, 20h in the water) and the
   landing, walking or, with DOWN held, rolling. If he was hurt (Action 5) he lands with no speed and blinks for 60 steps at least */
void floating(void)          /* Plr_Floating, Plr_Rebound */
{
	if (player.flags & 8)
	{
		player.flags &= ~8;
		player.state = ST_FLOATING;
		player.speed_y = in_water() ? 0x370 : 0x6C0;
	}
	air_drag();
	player.speed_y -= in_water() ? 0x20 : 0x80;
	if (player.speed_y < -0xF00)
		player.speed_y = -0xF00;
	if (is_on_ground())
	{
		if (player.action == 5)
		{
			player.ctrl_lock_tmr = 0;
			player.action = 0;
			player.speed_x = 0;
			player.speed_y = 0;
			if (player.invinc_tmr < 0x3C)   /* SetInvulTimeMin */
				player.invinc_tmr = 0x3C;
			player.blink_tmr = (uint8_t)player.invinc_tmr;
		}
		land_speed();
		chk_stand_obj();
		player.state = (pad_hold & PAD_DOWN) && player.speed_x ? ST_ROLLING : ST_WALKING;
	}
	rotate_to_0();
	setup_obj_ani();
}

/* The jump while the button is held; let go, his speed up is at most 4 pixels a step (2.9 in the water), and he is only in the air */
void jump_state(void)        /* Plr_JumpState, Plr_Jump_Up */
{
	if (!(pad_hold & (PAD_A | PAD_B)))
	{
		int16_t most = in_water() ? 0x2E0 : 0x400;
		if (most < player.speed_y)
			player.speed_y = most;
		player.state = ST_FLOATING;
	}
	floating();
}

/* The jump: 9 pixels a step (4.6 in the water) at a right angle to the ground, on top of the speeds he had */
void jumping(void)           /* Plr_Jumping */
{
	int16_t cosine, sine;

	coll_sine(player.angle + 0x40, in_water() ? 0x490 : 0x900, &cosine, &sine);
	player.speed_x += cosine;
	player.speed_y += sine;
	PLAYER_SOUND(0x85);
	set_ani_script(ANI_JUMP);
	hbox_roll();
	set_in_air();
	player.state = ST_JUMP_STATE;
	jump_state();
}

/* The ground has gone: he is in the air, out of the pushing animation if he was in it */
void leave_ground(void)      /* Plr_LeaveGround */
{
	set_in_air();
	player.state = ST_FLOATING;
	if (player.action == 4)
	{
		player.action = 0;
		player.ani_script |= 0xFFFF;
	}
	floating();
}


/* ---- what the objects do to him ---- */

/* Thrown 2 pixels a step back from where he faces and 6 up (3 in the water); the pad is locked for 60 steps or until he lands */
void hurt(void)              /* Plr_Hurt */
{
	set_ani_script(ANI_HURT);
	player.action = 5;
	player.speed_x = player.spr_flags & 0x80 ? 0x200 : -0x200;
	player.speed_y = in_water() ? 0x300 : 0x600;
	hbox_unroll();
	player.ctrl_lock_tmr = 0x3C;
	leave_ground();
}

/* After player_spring, which gave him the speeds: the pose, and into the air */
void spring_jump(void)       /* Plr_SpringJump */
{
	set_ani_script(ANI_SPRING);
	hbox_unroll();
	set_in_air();
	player.state = ST_FLOATING;
	floating();
}

static uint16_t along;              /* how far he is in the corkscrew's turn: 0 to 239 pixels */
/* Plr_CScrewYPos: his height round the corkscrew by how far he is along it, 240 pixels a turn: half a sine wave of 48 pixels over the
   corkscrew's own height, and flat for the turn's first and last 16 */
static void cscrew_height(void)
{
	int16_t cosine, d = player.x - (int16_t)(uint16_t)player.lvl_data;

	player.y = (int16_t)(player.lvl_data >> 16);
	if (d < 0)
		d = -d;
	while (d >= 0xF0)
		d -= 0xF0;
	along = d;
	if (d < 0x10 || d >= 0xE0)
		return;
	coll_sine((uint8_t)((uint16_t)((uint8_t)(d - 0x10) * (uint16_t)0x9D) >> 8), 0x100, &cosine, &player.speed_y);
	player.y += (uint8_t)((uint16_t)player.speed_y * 0x30 >> 8);
}

/* CorkSprRight, CorkSprLeft: a frame each 16 pixels */
static const uint8_t cork_frames[2][16] = {
	{ 0x59, 0x5A, 0x5B, 0x5B, 0x5C, 0x5D, 0x5E, 0x5E, 0x5F, 0x5F, 0x60, 0x61, 0x62, 0x63, 0x64, 0x64 },
	{ 0x5F, 0x5F, 0x60, 0x61, 0x62, 0x63, 0x64, 0x64, 0x59, 0x59, 0x5A, 0x5B, 0x5C, 0x5C, 0x5D, 0x5E }
};

/* Plr_CScrewRLoop, Plr_CScrewLLoop (left 1): he slows down, and under 7 pixels a step, or jumping, he leaves it */
static void cscrew_loop(uint8_t left)
{
	const uint8_t ahead = left ? PAD_LEFT : PAD_RIGHT, back = left ? PAD_RIGHT : PAD_LEFT;
	int16_t slow = 0, y;
	uint16_t sprite;

	cscrew_height();
	if (player.flags & 4)
		slow = 0x10;
	else if (!(pad_hold & ahead))
	{
		slow = 0x20;
		if (pad_hold & back)
		{
			set_ani_script(ANI_SKID);
			player.speed_y = 0;
			player.coll_plane = 1;
			player.state = ST_LEAVE_GROUND;
		}
	}
	player.speed_x += left ? slow : -slow;
	if (pad_press & PAD_DOWN)
		hbox_roll();
	if (pad_press & (PAD_A | PAD_B))
	{
		player.coll_plane = 1;
		player.state = ST_JUMPING;
	}
	player.y += player.radius_y;
	y = player.speed_y;
	player.speed_y = 0;
	add_speed_xy();                         /* Obj_AddSpeedX */
	player.speed_y = y;
	if (player.flags & 4)
		sprite = angled_sprite();
	else
	{
		sprite = cork_frames[left][along >> 4];
		if (left)
			sprite |= 0xC000;
	}
	main_act_spr(sprite);
	if (left ? player.speed_x > -0x700 : player.speed_x < 0x700)
	{
		if (!(player.flags & 4))                /* Plr_CScrewAni: he keeps the pose of its point */
			set_ani_script((left ? ANI_CORK_LEFT : ANI_CORK_RIGHT) + (along >> 4) * 6);
		player.speed_y = 0;
		player.coll_plane = 1;
		if (!death_mode && player.state != ST_JUMPING)
			player.state = ST_LEAVE_GROUND;
	}
}

/* Into the corkscrew, level and with no script (the frame is by his place in it), and the first step of it */
static void cscrew_start(uint8_t left)      /* Plr_CScrewRight, Plr_CScrewLeft */
{
	default_ani();
	player.speed_y = 0;
	player.angle = 0;
	player.state = left ? ST_CSCREW_L_LOOP : ST_CSCREW_R_LOOP;
	cscrew_loop(left);
}

#if defined(__SDCC) && !defined(SPA)
/* ---- the ramps and pipes (PathMove_...): he goes from point to point of the act's paths; the way he goes them, param's 80h: back */
#include "acts.h"
#define SLOT2_BANK (*(volatile uint8_t *)0xFFFF)

static int16_t path_x, path_y;          /* to the next point */

/* GetPathData and CalcAngle: 0 at the path's end */
static uint8_t path_aim(void)
{
	const int16_t *at = (const int16_t *)(uint16_t)player.lvl_data;
	SLOT2_BANK = act_bank;
	if (player.param & 0x80)
		at -= 2;
	if (!at[0])
		return 0;
	path_x = at[0] - player.x;
	path_y = at[1] - player.y;
	player.angle = coll_atan(path_x, path_y);
	return 1;
}

/* PathMove_NextPt: he is at the point, and looks at the next one */
static uint8_t path_next(void)
{
	player.x += path_x;
	player.y += path_y;
	player.lvl_data += player.param & 0x80 ? -4L : 4L;
	return path_aim();
}

/* PathMove_Walk, PathMove_Roll, PathMove_Fixed (param's 2: its speed is its start's): 0 at the path's end */
static uint8_t path_go(void)
{
	const uint8_t rolls = player.param & 3;
	uint16_t near = 0xFFFF, reach = (uint16_t)(((uint32_t)(uint16_t)player.gnd_speed * (uint16_t)player.gnd_speed) >> 16);
	int16_t push;

	path_aim();
	if ((uint16_t)(path_x + 63) < 127 && (uint16_t)(path_y + 63) < 127)
		near = (uint16_t)(path_x * path_x) + (uint16_t)(path_y * path_y);
	push = reach;                       /* (spa's: with no pad, what the comparison left there) */
	if (near <= reach)
	{
		if (!path_next())
			return 0;
		push = path_y;
	}
	if (!rolls)
	{
		player.gnd_speed += 0x10;
		if (player.gnd_speed > 0xE00)
			player.gnd_speed = 0xE00;
	}
	else if (rolls == 1)
	{
		for (;;)
		{
			if (pad_hold & PAD_RIGHT)
				push = player.param & 0x80 ? -0x20 : 0x20;
			if (pad_hold & PAD_LEFT)
				push = player.param & 0x80 ? 0x20 : -0x20;
			player.gnd_speed += player.param & 0x80 ? push - 0x30 : push + 0x30;
			if (player.gnd_speed >= 0)
				break;
			player.gnd_speed = -player.gnd_speed;       /* PathMove_RevDir */
			player.param ^= 0x80;
			if (!path_aim())
				return 0;
			push = path_y;
		}
		if (player.gnd_speed > 0xF00)
			player.gnd_speed = 0xF00;
	}
	coll_sine(player.angle, player.gnd_speed, &player.speed_x, &player.speed_y);
	add_speed_xy();
	player.ani_speed = player.gnd_speed >= 0x7F0 ? 0x800 : player.gnd_speed + 0x10;
	if (!rolls)
		player.ani_speed >>= 2;
	return 1;
}

/* A step along the path; nothing hurts him in it. At its end he goes into the air, rolled up out of a pipe */
static void path_moving(void)           /* Plr_PathMoving */
{
	const uint8_t goes = path_go();
	if (player.invinc_tmr < 2)          /* SetInvulTimeMin */
		player.invinc_tmr = 2;
	if (!goes)
	{
		player.ani_speed = 0x100;
		if (!(player.param & 1))
			player.angle = 0;
		if ((player.param & 3) == 2)    /* thrown up out of it */
		{
			PLAYER_SOUND(0x97);
			player.gnd_speed = player.speed_y = 0xA00;
			player.speed_x = 0;
		}
	}
	main_action();
	if (goes)
		return;
	if (player.param & 3)
		hbox_roll();
	else
		hbox_unroll();
	player.ani_script |= 0xFFFF;
	player.state = ST_LEAVE_GROUND;
}

/* The path's beginning. Param's low bits: 0 a ramp, which he runs along; 1 a pipe, at the speed he brings; 2 a pipe at 14 pixels a step */
static void path_start(void)            /* PlrPathMovement: PathMove_InitWk, PathMove_InitRl, PathMove_InitFx */
{
	path_aim();
	if (player.param & 3)
	{
		player.gnd_speed = magnitude(player.speed_x);
		if (magnitude(player.speed_y) > player.gnd_speed)
			player.gnd_speed = magnitude(player.speed_y);
		if (player.param & 2)
		{
			player.x += path_x;
			player.y += path_y;
			player.gnd_speed = 0xE00;
		}
		PLAYER_SOUND(0xA3);
		set_ani_script(ANI_JUMP);       /* (spa's PlrAni_PipeRoll, the same frames, is out of the converted scripts) */
	}
	else
	{
		player.x += path_x;
		player.y += path_y;
		player.gnd_speed = magnitude(player.gnd_speed);
		set_ani_script(for_chr(ANI_WALK_UP, ANI_WALK_UP_TAILS));
	}
	player.state = ST_PATH_MOVING;
	path_moving();
}

/* o14_MoveChk (flags 1: a pipe, 2: one at a speed of its own), o14_MoveChkRun: he has to go that way (0 right, 1 up, 2 left, 3 down:
   CompareMoveDir), and for a ramp to run on the ground */
uint8_t player_path(uint16_t points, uint8_t flags, uint8_t way) __banked
{
	if (death_mode || way != (way & 1 ? (player.speed_y < 0 ? 3 : 1) : (player.speed_x < 0 ? 2 : 0)))
		return 0;
	if (!(flags & 3) && ((player.flags & 2) || (uint16_t)magnitude(player.gnd_speed) < 0x500))
		return 0;
	player.state = ST_PATH;
	player.param = flags;
	player.lvl_data = points;
	return 1;
}
#endif

/* Walking and running, to 8 pixels a step (15 with the speed shoes), and all that can end it: the roll, a stop, no ground, the jump */
void walk_state(void)        /* Plr_WalkState */
{
	slope_speed(0x30);
	if (player.speed_up_tmr)
		ground_accel(0x40, 0xF00, -0x120);
	else
		ground_accel(0x20, 0x800, -0x120);
	check_roll();
	calc_xy_speed();
	ground_coll();
	chk_stand_obj();
	if (check_stop())
		player.state = ST_STOP;
	check_no_ground();
	check_push();
	check_jump();
	setup_obj_ani();
}

/* He begins to walk: the standing box, the frames by his speed, and the first step of it */
void walking(void)           /* Plr_Walking */
{
	hbox_unroll();
	default_ani();
	player.state = ST_WALK_STATE;
	walk_state();
}

/* Death_FallState: he falls past the level; once he is under the screen, the wait (Death_ChkBelow; main.c takes the
   life and starts the act again) */
void death_fall(void)
{
	player.speed_y -= 0x80;
	if (player.speed_y < -0xF00)
		player.speed_y = -0xF00;
	add_speed_xy();
	main_action();
	if ((int16_t)(cam.pos_y + 0x97 - player.y) >= 0xB8)
		player.state = ST_DEATH_WAIT;
}

/* The step after player_die(): the pose and 8 pixels a step up (4 in the water); from here on he moves with no collisions */
void death(void)             /* Death_Normal: up he goes */
{
	set_in_air();
	set_ani_script(ANI_DYING);
	player.speed_x = 0;
	player.speed_y = in_water() ? 0x400 : 0x800;
	player.spr_flags = 0x18;
	player.state = ST_DEATH_FALL;
	death_fall();
}

/* player_die(), for what is in other banks */
void player_kill(void) __banked
{
	player_die();
}

/* The next step is Plr_Hurt's; nothing hurts him again for 150 steps at least */
void player_hurt(void) __banked
{
	player.state = ST_HURT;
	if (player.invinc_tmr < 0x96)           /* SetInvulTimeMin */
		player.invinc_tmr = 0x96;
}

/* A step: the game object's SavePlrPos, then the player's state, told by the low word of its address */
void player_step(void) __banked
{
	anim_draw_count = 0;                    /* the sprite list is made again each step */
	player.prev_x = player.x;
	player.prev_y = player.y;
	switch ((uint16_t)player.state)
	{
	case (uint16_t)ST_WALKING:
		walking();
		break;
	case (uint16_t)ST_WALK_STATE:
		walk_state();
		break;
	case (uint16_t)ST_STOP:
		stop();
		break;
	case (uint16_t)ST_IDLE_STATE:
		idle_state();
		break;
	case (uint16_t)ST_JUMPING:
		jumping();
		break;
	case (uint16_t)ST_JUMP_STATE:
		jump_state();
		break;
	case (uint16_t)ST_FLOATING:
		floating();
		break;
	case (uint16_t)ST_LEAVE_GROUND:
		leave_ground();
		break;
	case (uint16_t)ST_LOOK_UP:
		look_up();
		break;
	case (uint16_t)ST_LOOK_UP_HOLD:
		look_up_hold();
		break;
	case (uint16_t)ST_LOOK_DOWN:
		look_down();
		break;
	case (uint16_t)ST_CROUCH_STATE:
		crouch_state();
		break;
	case (uint16_t)ST_SPINDASH:
		spindash();
		break;
	case (uint16_t)ST_SPDSH_STATE:
		spdsh_state();
		break;
	case (uint16_t)ST_ROLLING:
		rolling();
		break;
	case (uint16_t)ST_ROLL_STATE:
		roll_state();
		break;
	case (uint16_t)ST_HURT:
		hurt();
		break;
	case (uint16_t)ST_SPRING_JUMP:
		spring_jump();
		break;
	case (uint16_t)ST_CSCREW_RIGHT:
		cscrew_start(0);
		break;
	case (uint16_t)ST_CSCREW_R_LOOP:
		cscrew_loop(0);
		break;
	case (uint16_t)ST_CSCREW_LEFT:
		cscrew_start(1);
		break;
	case (uint16_t)ST_CSCREW_L_LOOP:
		cscrew_loop(1);
		break;
#if defined(__SDCC) && !defined(SPA)
	case (uint16_t)ST_FAN_FLOAT:
		is_on_ground();
		main_action();
		break;
	case (uint16_t)ST_HELD:
		add_speed_xy();
		setup_obj_ani();
		break;
	case (uint16_t)ST_PATH:
		path_start();
		break;
	case (uint16_t)ST_PATH_MOVING:
		path_moving();
		break;
#endif
	case (uint16_t)ST_DEATH:
		death();
		break;
	case (uint16_t)ST_DEATH_FALL:
		death_fall();
		break;
	case (uint16_t)ST_DEATH_WAIT:               /* (and Plr_ActClrIdle: player_objects.c) */
		if ((uint16_t)player.ani_script == 0xFFFF)     /* (he runs: Plr_ScnRunRight) */
			setup_obj_ani();
		else
			main_action();
		break;
	}
	player_steps++;
}
#endif
