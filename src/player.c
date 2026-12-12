/* spa-gg: the player, ported from spa's player.c, player_status.c and objects.c a routine at a time (the names in
   the comments are spa's). The record keeps spa's layout and spa's addresses in it (the state, the hit boxes), so
   that tools/host_test.py runs spa's routine and this one on the same state and compares them byte for byte.

   Not ported yet: the solid objects (ChkPushHb*, Plr_ChkStandObj finds none, Plr_MoveWithObj has none), water
   (IsPlayerInWater says dry), palettes, sounds, dust, rings in the tiles, Tails (his scripts are chosen, his frames
   and tails are not drawn), death and the debug free movement. The animation is anim.c's. */
#include "player.h"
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

#define BOX_STAND 0x39939EUL
#define BOX_ROLL 0x3993A4UL
#define BOX_SPDASH 0x3993AAUL
#define BOX_SPDASH_ATK 0x3993B0UL
#define BOX_CROUCH 0x3993B6UL
#define BOX_INVINC 0x39C206UL

uint8_t player_steps;
Player player;
uint8_t pad_hold, pad_press;
uint8_t player_timer;               /* GlobalTimerLo */

static int16_t ground_sns_ofs;      /* GroundSnsOfs, CollSensorOfs */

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

/* curWaterLevel: the act's (its level entry's Water, set by spa as the act starts; 0 without water). The host check
   takes spa's; the ROM has 0 until the converter writes it with the act's data */
int16_t water_level;

uint8_t in_water(void)       /* IsPlayerInWater, IsPosInWater: 8 pixels above the player at or under the water */
{
	return water_level && (int16_t)(player.y + 8) <= water_level;
}

int16_t magnitude(int16_t value)
{
	return value < 0 ? (int16_t)-value : value;
}

/* ---- hit boxes ---- */

void hbox_stand(void)        /* Plr_HBox_Stand */
{
	player.body_box = BOX_STAND;
	player.atk_box = 0;
	player.radius_x = 7;
	player.radius_y = 0x0D;
	player.y += 3;
	player.flags &= ~4;
}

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

/* Plr_ChkSkid: a turn against a fast speed on nearly flat ground starts the skid and its animation (its dust and
   sound are not ported) */
uint8_t chk_skid(int16_t speed)
{
	if ((player.flags & 4) || (speed < 0x400 && speed > -0x300))
		return 0;
	if ((uint8_t)(player.angle + 0x20) > 0x40)
		return 0;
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

/* Plr_CalcXYSpeed: the ground speed along the angle, then the move (Plr_MoveWithObj: no objects yet) */
void calc_xy_speed(void)
{
	uint8_t angle = player.angle;

	if (player.spr_flags & 0x80)
		angle -= 0x80;
	coll_sine(angle, player.gnd_speed, &player.speed_x, &player.speed_y);
	if (!(player.flags & 0x80))
		add_speed_xy();
}

/* ---- the ground ---- */

void load_coll(void)         /* Obj_LoadCollRad */
{
	coll_radius_x = player.radius_x;
	coll_radius_y = player.radius_y;
}

void move_reach(void)        /* CalcPlrMoveSpd */
{
	coll_reach_x = (uint8_t)(magnitude((int16_t)(player.x - player.prev_x)) + 1);
	coll_reach_y = (uint8_t)(magnitude((int16_t)(player.y - player.prev_y)) + 1);
}

/* Two probes and the one kept: coll_push and coll_angle are the second's, first_* the first's */
static int16_t first_push;
static uint8_t first_angle;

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

	coll_chk4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, reach);
	FIRST();
	coll_chk4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, reach);
	if (first_push > coll_push)
		keep_first();
}

/* Plr_ChkCeilSens: the ceiling over both sides, the larger push (down) */
void ceil_sens(uint8_t reach)
{
	uint16_t y = (uint16_t)(player.y + coll_radius_y);

	coll_chk3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, reach);
	FIRST();
	coll_chk3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, reach);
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
		coll_chk1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, coll_reach_x);
		FIRST();
		coll_chk1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, coll_reach_x);
		if (first_push < coll_push)
			keep_first();
		if (coll_push)
			wall_push(0x40);
		return;                             /* ChkPushHbRight: no objects */
	}
	if (quadrant == 0x80)
	{
		ground_sns_ofs = coll_radius_x;
		if (player.angle == 0 || (int8_t)player.angle < 0)
			ground_sns_ofs = -ground_sns_ofs;
		if (floor_or_ceiling())
			return;
		x = (uint16_t)(player.x + ground_sns_ofs);
		coll_chk2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, coll_reach_x);
		FIRST();
		coll_chk2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, coll_reach_x);
		if (coll_push < first_push)
			keep_first();
		if (coll_push)
			wall_push(0xC0);
		return;                             /* ChkPushHbLeft: no objects */
	}
	/* on a wall: the side it moves to, then the ground under it */
	ground_sns_ofs = coll_radius_y;
	if (quadrant == 0x40 ? (uint8_t)(player.angle - 0x40) > 0x80 : (uint8_t)(player.angle + 0x40) <= 0x80)
		ground_sns_ofs = -ground_sns_ofs;
	{
		uint16_t y = (uint16_t)(player.y + ground_sns_ofs);

		coll_chk2((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
		if (coll_push == 0)
			coll_chk1((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
		if (coll_push)
		{
			player.x += coll_push;
			player.x_frac = 0;
			player.angle = coll_angle;
			return;
		}
		if (quadrant == 0x40)
		{
			coll_chk3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
			FIRST();
			coll_chk3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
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
		coll_chk4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
		FIRST();
		coll_chk4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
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
		coll_chk4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 8);
		FIRST();
		coll_chk4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 8);
		if (coll_push <= first_push && (coll_push != first_push || coll_angle != player.angle))
			keep_first();
		if (coll_push == 0)
		{
			coll_chk4((uint16_t)player.x, y, player.coll_plane, 8);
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
		coll_chk1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
		FIRST();
		coll_chk1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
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
		coll_chk3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 8);
		FIRST();
		coll_chk3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 8);
		if (first_push < coll_push)
			keep_first();
		if (coll_push == 0)
			return 1;
		player.y += coll_push + 8;
		player.angle = coll_angle;
		return 0;
	}
	x = (uint16_t)(player.x - coll_radius_x - 8);
	coll_chk2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
	FIRST();
	coll_chk2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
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

	coll_chk2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 1);
	FIRST();
	coll_chk2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 1);
	if (coll_push <= first_push)
		coll_push = first_push;
	if (coll_push)
	{
		if (coll_push <= 4)
			player.x += coll_push;
		return;
	}
	x = (uint16_t)(player.x + coll_radius_x);
	coll_chk1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 1);
	FIRST();
	coll_chk1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 1);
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

	coll_chk4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 8);
	FIRST();
	coll_chk4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 8);
	if (coll_push <= first_push)
		keep_first();
	floor_push = coll_push;
	floor_angle = coll_angle;
	y = (uint16_t)(player.y + coll_radius_y);
	coll_chk3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
	FIRST();
	coll_chk3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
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

void stand_coll(void)        /* Plr_StandColl: Plr_StandBGColl (no objects to move with or stand on) */
{
	load_coll();
	stand_walls();
	stand_floor();
	player.stand_obj = 0;
}

/* ---- the air ---- */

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

	coll_chk4((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, coll_reach_y);
	FIRST();
	coll_chk4((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, coll_reach_y);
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

	coll_chk3((uint16_t)(player.x + coll_radius_x), y, player.coll_plane, 0x10);
	FIRST();
	coll_chk3((uint16_t)(player.x - coll_radius_x), y, player.coll_plane, 0x10);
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
		coll_chk2(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
		FIRST();
		coll_chk2(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
		if (coll_push < first_push)
			coll_push = first_push;
		coll_reach_x = 1;
	}
	else
	{
		x = (uint16_t)(player.x + coll_radius_x);
		coll_chk1(x, (uint16_t)(player.y + coll_radius_y), player.coll_plane, 0x10);
		FIRST();
		coll_chk1(x, (uint16_t)(player.y - coll_radius_y), player.coll_plane, 0x10);
		if (first_push < coll_push)
			coll_push = first_push;
	}
	if (coll_push)
	{
		player.x += coll_push;
		player.speed_x = 0;
	}
}

/* Plr_IsOnGround: the move in the air and its collision (Plr_Hb*: no objects); 1: landed */
uint8_t is_on_ground(void)
{
	uint8_t landed = 0;

	load_coll();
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

uint8_t check_stop(void)     /* Plr_CheckStop */
{
	if (!(player.flags & 4) && (pad_hold & (PAD_LEFT | PAD_RIGHT)))
		return 0;
	return (uint16_t)magnitude(player.gnd_speed) < 0x100;
}

void check_no_ground(void)   /* Plr_CheckNoGrnd, Plr_ChkSlowWall */
{
	if (probe_ground())
		player.state = ST_LEAVE_GROUND;
	if ((uint8_t)(player.angle - 0x40) <= 0x80 && (uint16_t)magnitude(player.gnd_speed) < 0x100)
		player.state = ST_LEAVE_GROUND;
}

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

void check_jump(void)        /* Plr_CheckJump, SwitchPlrMove (no death yet) */
{
	if (pad_press & (PAD_A | PAD_B))
		player.state = ST_JUMPING;
}

/* the player's facing and its rolled-up shape, for camera.c */
uint8_t cam_player_facing_left(void)
{
	return player.spr_flags & 0x80;
}

uint8_t cam_player_rolled(void)
{
	return player.flags & 4;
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
   speeds going in and doubles them coming out (the palette, the splash and its sound are not ported) */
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

/* Plr_FrameChecks: the timers (the camera's, death, water's and the rings in the tiles are not ported) */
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
	check_water();                          /* after CheckBGDeath and CheckDeathPit, not ported */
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
	coll_chk4((uint16_t)player.x, y, player.coll_plane, 0x10);
	if (coll_push)
	{
		idle_ani();
		return;
	}
	coll_chk4((uint16_t)(player.x + side), y, player.coll_plane, 0x10);
	if (!coll_push)
	{
		if (player.action != 2)
			set_ani_script(for_chr(ANI_BAL_FRONT, ANI_BAL_FRONT_TAILS));
		return;
	}
	coll_chk4((uint16_t)(player.x - side), y, player.coll_plane, 0x10);
	if (coll_push)
	{
		idle_ani();
		return;
	}
	if (player.action != 3)
		set_ani_script(for_chr(ANI_BAL_BACK, ANI_BAL_BACK_TAILS));
}

/* ---- the states ---- */

void chk_fall_off(void)      /* Plr_ChkFallOff */
{
	if (!probe_ground())
		return;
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

void idle_state(void)        /* Plr_IdleState */
{
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		player.state = ST_WALKING;
	stand_coll();
	chk_balance();
	chk_fall_off();
	setup_obj_ani();
	if ((pad_hold & PAD_DOWN) && player.action != 2 && player.action != 3)
		player.state = ST_LOOK_DOWN;
	if ((pad_hold & PAD_UP) && player.action != 2 && player.action != 3)
		player.state = ST_LOOK_UP;
	check_jump();
}

void look_up_hold(void)      /* Plr_LookUpHold */
{
	look_pan(6);
	stand_coll();
	chk_fall_off();
	setup_obj_ani();
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		player.state = ST_WALKING;
	if (!(pad_hold & PAD_UP))
		player.state = ST_STOP;
	check_jump();
}

void look_up(void)           /* Plr_LookUp */
{
	set_ani_script(for_chr(ANI_LOOK_UP, ANI_LOOK_UP_TAILS));
	player.spdsh_charge &= 0xFF00;
	player.state = ST_LOOK_UP_HOLD;
	look_up_hold();
}

void crouch_state(void)      /* Plr_CrouchState */
{
	look_pan(-6);
	stand_coll();
	chk_fall_off();
	setup_obj_ani();
	if (pad_hold & (PAD_LEFT | PAD_RIGHT))
		player.state = ST_WALKING;
	if (!(pad_hold & PAD_DOWN))
		player.state = ST_STOP;
	if (pad_press & (PAD_A | PAD_B))
		player.state = ST_SPINDASH;
}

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

void spdsh_charge(void)      /* Plr_SpdshCharge (PlaySound: the sound's) */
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
		player.spdsh_charge = 0x800;
}

void spdsh_state(void)       /* Plr_SpdshState */
{
	spdsh_charge();
	stand_coll();
	chk_fall_off();
	setup_obj_ani();
	if (pad_hold & PAD_DOWN)
		return;
	player.gnd_speed = spindash_speed[player.spdsh_charge >> 8];
	player.state = ST_ROLLING;
	if (in_water())
	{
		int16_t quarter = player.gnd_speed >> 2;
		player.gnd_speed = (int16_t)((player.gnd_speed >> 1) + quarter);
	}
}

void spindash(void)          /* Plr_Spindash (the sound is not ported) */
{
	set_ani_script(ANI_SPINDASH);
	player.spdsh_charge = 0;
	hbox_small(BOX_SPDASH, BOX_SPDASH_ATK);
	player.state = ST_SPDSH_STATE;
	spdsh_state();
}

void roll_state(void)        /* Plr_RollState */
{
	slope_speed(0x90);
	ground_accel(0x10, 0xF00, -0x10);
	calc_xy_speed();
	ground_coll();
	player.stand_obj = 0;                   /* Plr_ChkStandObj: no objects */
	if (player.flags & 0x10)
		player.gnd_speed = 0;
	if (check_stop())
		player.state = ST_STOP;
	check_no_ground();
	check_jump();
	setup_obj_ani();
}

void rolling(void)           /* Plr_Rolling */
{
	hbox_roll();
	default_ani();
	player.state = ST_ROLL_STATE;
	roll_state();
}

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
		player.stand_obj = 0;
		player.state = (pad_hold & PAD_DOWN) && player.speed_x ? ST_ROLLING : ST_WALKING;
	}
	rotate_to_0();
	setup_obj_ani();
}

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

void jumping(void)           /* Plr_Jumping */
{
	int16_t cosine, sine;

	coll_sine(player.angle + 0x40, in_water() ? 0x490 : 0x900, &cosine, &sine);
	player.speed_x += cosine;
	player.speed_y += sine;
	set_ani_script(ANI_JUMP);
	hbox_roll();
	set_in_air();
	player.state = ST_JUMP_STATE;
	jump_state();
}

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
	player.stand_obj = 0;                   /* Plr_ChkStandObj: no objects */
	if (check_stop())
		player.state = ST_STOP;
	check_no_ground();
	check_push();
	check_jump();
	setup_obj_ani();
}

void walking(void)           /* Plr_Walking */
{
	hbox_unroll();
	default_ani();
	player.state = ST_WALK_STATE;
	walk_state();
}

/* A step: the game object's SavePlrPos, then the player's state */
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
	}
	player_steps++;
}
