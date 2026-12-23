/* spa-gg: Aerobase's own objects, ported from spa's zone_aerobase.c and badniks.c (the names in the comments are spa's). zone_aerobase()
   is their step: objects.c's calls it after the common objects'.
   The fans and the speed booster have the player: his state is then ST_FAN_FLOAT (player.c moves him by his speeds, with the
   level's collisions) or player_hold()'s (it only draws him), and what spa's states do with the pad and the speeds is done here, after his
   step, for the next one. */
#include "object_code.h"
#include "anim.h"
#include "frames_aerobase.h"
#include "object_68.h"
#include "tally.h"
#include "boss_code.h"

enum
{
	PROP_PLATFORM = 0x69, PLATFORM, PLATFORM_X, SWINGING, SWINGING_X,
	BOOSTER = 0x71, FAN, WIND, BOXES, TURRET, RUN_PLATFORM, PROPELLER, ROCKET, EXTENDING,
	TURRET_SHOT = ZONE_MADE, FLYING_BOX, SILVER_SHOT, PANEL, DEBRIS
};

enum { NO_WIND, BLOWN, HOLDS_BOX };

typedef struct
{
	uint16_t steps;                             /* GlobalTimer */
	uint8_t cycle_1, cycle_2;                   /* LvlCycle1, LvlCycle2: 0 to 9Fh, 0 to 97h */
	uint8_t prop_delay;                         /* ABPropSndDelay */
	uint8_t wind;                               /* he is blown by the wind (Plr_WindBlown), or has a box in it (Plr_HoldBox) */
	uint8_t in_wind;                            /* a wind touched him in this step (CtrlLockTmr there) */
	int16_t box_y;                              /* PlrHolderObj's */
} Zone;
#define zone (*(Zone *)zone_ram)

#define ST_LEAVE_GROUND 0x39AAC6UL
#define ST_JUMPING 0x39AA86UL
#define FLOATS ((uint16_t)player.state == (uint16_t)ST_FAN_FLOAT)
#define ANI_FAN 0x398BE8UL
#define ANI_GRAB_BOX 0x398C0DUL
#define IDLE (cur_player_chr ? ANI_IDLE_TAILS : ANI_IDLE)

/* 1 when his body is in the area, in pixels from the object: for the ones wider than over()'s 128 */
static uint8_t in_area(const Object *o, int16_t left, int16_t bottom, int16_t width, int16_t height)
{
	const int16_t dx = player.x - o->x - left;
	int16_t dy;
	if (!has_body || death_mode || dx < -7 || dx > width + 7)
		return 0;
	dy = player.y - o->y - bottom;
	return dy + plr_top >= 0 && dy + plr_bottom <= height;
}

/* Obj_ChkOffScrn: 1 when it is on the screen, or so near */
static uint8_t near_screen(const Object *o, uint8_t half_width, uint8_t half_height)
{
	return (uint16_t)(o->x - cam.pos_x + half_width) < 160 + (half_width << 1)
	       && (uint16_t)(o->y - cam.pos_y + half_height) < 152 + (half_height << 1);
}

/* ---- the platforms ---- */

static const Box prop_box = { -20, -1, 40, 4 }, platform_box = { -32, -7, 64, 8 }, run_box = { -12, 2, 24, 7 }, extending_box = { -24, 4, 48, 8 };

/* Obj69: it turns by the global timer, flat and solid for half of each 256 steps, by its kind (argument 1) */
static void prop_platform(Object *o)
{
	const uint8_t kind = ARG(o, 1);
	uint8_t at = (uint8_t)zone.steps;
	if (kind & 1)
		at += 0x40;
	if (kind == 1 || kind == 2)
		at += 0x80;                             /* flat from 0 to 7Fh */
	if ((at & 0x7F) >= 0x7C)
		show(o, FRAME_ABPropPlfrm_f2);
	else if (at & 0x80)
		show(o, FRAME_ABPropPlfrm_f1);
	else
	{
		show(o, FRAME_ABPropPlfrm_f0);
		solid(o, &prop_box, 1);
	}
}

/* Obj_PltfrmMain: up and down, or left and right, between two places, two steps still at each end */
static void platform(Object *o)
{
	const uint8_t range = ARG(o, 4);
	const int16_t at = o->type == PLATFORM_X ? o->x : o->y;
	if (o->timer)
		o->timer--;
	else if (range && (at <= o->home - range || o->home + range <= at))
	{
		o->speed_x = -o->speed_x;
		o->speed_y = -o->speed_y;
		o->timer = 2;
	}
	if (!o->timer)
	{
		if (o->type == PLATFORM_X)
			move_x(o);
		else
			move_y(o);
	}
	if (is_far(o))
		return;
	show(o, FRAME_ABPlfrm);
	solid(o, &platform_box, 1);
}

/* Obj_OscMove: to each side of its place, all of them by the global timer; its argument 2: how far and how fast (Obj_OscSizes) */
static void swinging(Object *o)
{
	static const uint8_t swings[4] = { 0x40, 0x80, 0x20, 0x40 }, fast[4] = { 0, 0, 1, 1 };
	const uint8_t size = ARG(o, 2) & 3, swing = swings[size];
	uint8_t at = (uint8_t)zone.steps & (uint8_t)((swing << 1) - 1);
	int16_t to;

	if (at >= swing)
		at = (uint8_t)((swing << 1) - 1) - at;
	to = (int16_t)at - (swing >> 1);
	if (fast[size])
		to <<= 1;
	if (ARG(o, 1))
		to = -to;
	to += o->home;
	if (o->type == SWINGING_X)
		o->x = to;
	else
		o->y = to;
	if (is_far(o))
		return;
	show(o, FRAME_ABPlfrm);
	solid(o, &platform_box, 1);
}

/* Obj76: from its place it goes up (argument 2) or down so many pixels (argument 1), and starts again; for three steps at each end it is
   in other colours */
enum { HIDDEN, APPEARS, RUNS, VANISHES };

/* Its step: timer has the steps left of the state */
static void run_platform(Object *o)
{
	uint8_t frame = FRAME_ABPlfrmV_dim;

	o->timer--;
	switch (o->state)
	{
	case HIDDEN:
		if (o->timer)
			return;
		o->y = o->home;
		o->state = APPEARS;
		o->timer = 3;
		return;
	case APPEARS:
		if (!o->timer)
		{
			o->state = RUNS;
			o->timer = ARG(o, 1);
		}
		break;
	case RUNS:
		frame = FRAME_ABPlfrmV;
		if (ARG(o, 2))
			o->y++;
		else
			o->y--;
		if (!o->timer)
		{
			o->state = VANISHES;
			o->timer = 3;
		}
		break;
	case VANISHES:
		if (!o->timer)
		{
			o->state = HIDDEN;
			o->timer = 2;
		}
		break;
	}
	if (is_far(o))
		return;
	show(o, frame);
	solid(o, &run_box, 1);
}

/* Obj79: in and out of the wall by the level's second cycle; a: its place in it */
static void extending(Object *o)
{
	uint8_t at = zone.cycle_2 + o->a, frame = FRAME_Extending_0;
	if (at >= 0x98 || at < o->a)
		at -= 0x98;
	if (at >= 0x17 && at < 0x95)
		frame = at < 0x1A || at >= 0x92 ? FRAME_Extending_1 : FRAME_Extending_2;
	show_at(o, frame, at < 0x14 ? -3 : 0, &o->held);
	if (at >= 0x1A && at < 0x95)
		solid(o, &extending_box, 1);
}

/* ---- what has the player ---- */

/* Obj71: with him on it, standing, it speeds up to the right for 64 pixels and throws him; state 1: it goes, 2: it is there */
static void booster(Object *o)
{
	static const Box box = { 0, 1, 4, 1 };

	show(o, FRAME_ABSpeedBst);
	if (o->state == 1)
	{
		o->speed_x += 0x400;
		move_x(o);
		if (PLAYER_HELD && !death_mode)         /* Plr_BoosterRide */
		{
			player.x = o->x + 4;
			player.y = o->y + 0x11;
			player.speed_x = o->speed_x;
			if (pad_press & (PAD_A | PAD_B))
				player.state = ST_JUMPING;
		}
		if (o->x - o->home < 0x40)
			return;
		o->state = 2;
		if (PLAYER_HELD && !death_mode)         /* Plr_BoosterShot */
		{
			PLAYER_SOUND(0x97);
			player.speed_y = 0x500;
			player.ctrl_lock_tmr = 0x14;
			player.state = ST_LEAVE_GROUND;
		}
	}
	else if (!o->state && !(player.flags & 2) && !death_mode && TOUCHED(o, &box))
	{
		player_hold(IDLE);                      /* PlacePlrAtObj, Plr_BoosterGrab */
		player.x = o->x + 4;
		player.y = o->y + 0x11;
		player.spr_flags &= 0x7F;
		player.speed_y = 0;
		o->state = 1;
	}
}

/* Obj72: he floats over it; state 1: it has him */
static void fan(Object *o)
{
	int16_t across, up;

	if (!o->state)
	{
		if (FLOATS || !in_area(o, -58, -64, 116, 128))
			return;
		OBJECT_SOUND(0xCC);                     /* Plr_FanStart */
		if (player.action != 0x0A)
			player.param = 0;
		player_hold(player.action != 0x0A ? ANI_FAN : 0);
		player.flags |= 2;
		player.state = ST_FAN_FLOAT;
		o->state = 1;
	}
	else if (!FLOATS || !in_area(o, -58, -64, 116, 144))
	{
		if (FLOATS)
			player.state = ST_LEAVE_GROUND;
		o->state = 0;
		return;
	}
	player.param += 8;                          /* Plr_FanFloat */
	coll_sine(player.param, 0x80, &across, &up);
	if (player.y < o->y + 0x48)
		up += 0x300;
	player.speed_y = up;
	across = player.speed_x;
	if (pad_hold & PAD_RIGHT)
		across += 0x40;
	if (pad_hold & PAD_LEFT)
		across -= 0x40;
	across += across < 0 ? 0x10 : -0x10;
	if (across > 0x300)
		across = 0x300;
	if (across < -0x300)
		across = -0x300;
	player.speed_x = across;
}

/* Plr_WindStart: the wind takes him, off what he stood on; from then on blow() gives him his speeds */
static void wind_start(void)
{
	OBJECT_SOUND(0xCC);
	set_ani_script(ANI_FAN);
	player.flags |= 2;
	player.stand_obj = 0;
	player.state = ST_FAN_FLOAT;
	zone.wind = BLOWN;
}

/* what the wind does with him, after all of them looked for him: Plr_WindBlown, Plr_HoldBox */
static void blow(void)
{
	int16_t up = 0;

	if (death_mode || zone.wind == BLOWN && !FLOATS || zone.wind == HOLDS_BOX && !PLAYER_HELD)
	{
		zone.wind = NO_WIND;                    /* (something else has him) */
		return;
	}
	if (pad_hold & PAD_UP)
		up = 1;
	if (pad_hold & PAD_DOWN)
		up = -1;
	if (zone.wind == HOLDS_BOX)
	{
		up += player.y;
		if (up < zone.box_y - 8)
			up = zone.box_y - 8;
		if (up > zone.box_y + 8)
			up = zone.box_y + 8;
		player.y = up;
		if (pad_press & (PAD_A | PAD_B))
			wind_start();
		return;
	}
	if (!zone.in_wind)
	{
		player.state = ST_LEAVE_GROUND;
		zone.wind = NO_WIND;
		return;
	}
	player.speed_x = -0x800;
	player.speed_y = up << 8;
}

/* Obj74: four boxes he can hold on to in the wind (state 1), for 60 steps or until he lets go; then they go off to the left one by one */
static void boxes(Object *o)
{
	static const Box box = { -24, -16, 8, 32 };
	static const uint8_t delays[4] = { 1, 4, 7, 10 };
	Object *one;
	uint8_t n;

	if (o->state)
	{
		if (zone.wind == HOLDS_BOX && --o->timer)
			goto draw;
		if (zone.wind == HOLDS_BOX)
			wind_start();
		OBJECT_SOUND(0x8D);
		for (n = 0; n < 4; n++)
		{
			one = make(FLYING_BOX, o->x + (n & 2 ? -24 : -8), o->y + (n & 1 ? 8 : -8));
			if (one)
				one->timer = delays[n];
		}
		remove(o);
		return;
	}
	if (is_far(o))
		return;
	if (zone.wind == BLOWN && TOUCHED(o, &box))
	{
		OBJECT_SOUND(0xB4);                     /* Plr_GrabBox */
		set_ani_script(ANI_GRAB_BOX);
		player.spr_flags |= 0x80;
		player.x = o->x - 0x12;
		player.speed_x = player.speed_y = 0;
		player.state = ST_DEATH_WAIT;
		zone.wind = HOLDS_BOX;
		zone.box_y = o->y;
		o->state = 1;
		o->timer = 60;
	}
draw:
	if (near_screen(o, 32, 16))
		show(o, FRAME_AB2x2Boxes);
}

/* ABBox_Delay, ABBox_FlyAway: one of the four boxes: it waits its delay (timer), then goes off to the left, faster each step and turning,
   until it is off the screen */
static void flying_box(Object *o)
{
	static const uint8_t frames[14] = {
		FRAME_AB2x2Box, FRAME_ABBox_0, FRAME_ABBox_1, FRAME_ABBox_2, FRAME_ABBox_3, FRAME_ABBox_4, FRAME_ABBox_5, FRAME_ABBox_6,
		FRAME_ABBox_5, FRAME_ABBox_4, FRAME_ABBox_3, FRAME_ABBox_2, FRAME_ABBox_1, FRAME_ABBox_0
	};
	if (!o->state)
	{
		if (!--o->timer)
		{
			o->state = 1;
			o->speed_x = -0xA00;
		}
		show(o, FRAME_AB2x2Box);
		return;
	}
	o->speed_x -= 0x80;
	move_x(o);
	if (o->x - cam.pos_x < -16)
	{
		remove(o);
		return;
	}
	show(o, frames[o->ani >> 1]);
	if (++o->ani == 28)
		o->ani = 0;
}

/* ---- what hurts ---- */

static const Box turret_opens = { -8, -5, 17, 18 }, turret_box = { -8, 0, 17, 18 }, shot_box = { -3, -3, 6, 6 };

/* Obj75: hidden in the floor until it is on the screen (state 0), it comes out (1; ani: its steps) and shoots every 60 steps (2) */
static void turret(Object *o)
{
	Object *shot;

	if (is_far(o))
		return;
	switch (o->state)
	{
	case 0:
		if ((uint16_t)(o->x - cam.pos_x) < 0xA0 && (uint16_t)(o->y - cam.pos_y) < 0x98)
			o->state = 1;
		show_at(o, FRAME_HideChkl_f0, -4, &o->held);
		return;
	case 1:
		if (++o->ani < 9)
		{
			show(o, o->ani < 4 ? FRAME_HideChkl_f0 : FRAME_HideChkl_f1);
			return;
		}
		if (o->ani < 14)
		{
			if (badnik_hits(o, &turret_opens, &turret_opens))
				return;
			show(o, FRAME_HideChkl_f2);
			show_at(o, FRAME_HidePart, -5, &o->held2);
			return;
		}
		o->state = 2;
		o->timer = 1;
		break;
	}
	if (!--o->timer)
	{
		o->timer = 60;
		shot = make(TURRET_SHOT, o->x + (o->flip ? -12 : 12), o->y - 4);
		if (shot)
			shot->speed_x = o->flip ? -0x380 : 0x380;
	}
	if (!badnik_hits(o, &turret_box, &turret_box))
		show(o, FRAME_HideOpen);
}

/* Its shot: straight on at the speed the turret gave it, until it is off the screen */
static void turret_shot(Object *o)
{
	move_x(o);
	if ((uint16_t)(o->x - cam.pos_x + 16) >= 192 || (uint16_t)(o->y - cam.pos_y + 16) >= 184)
	{
		remove(o);
		return;
	}
	if (TOUCHED(o, &shot_box))
		objects_hurt();
	o->ani ^= 1;
	show(o, FRAME_HideShot_0 + o->ani);
}

/* Obj77: it hurts on its 112 pixels of height; it is drawn upright and upside down in turns, and one sound each 60 steps is for all of them */
static void propeller(Object *o)
{
	static const Box box = { -4, -56, 8, 112 };

	if (is_far(o))
		return;
	if (!zone.prop_delay && near_screen(o, 0x18, 0x30))
	{
		zone.prop_delay = 60;
		OBJECT_SOUND(0xCB);
	}
	o->flip ^= 0x40;
	show_at(o, FRAME_ABPropeller, 0, o->flip ? &o->held2 : &o->held);
	if (TOUCHED(o, &box))
		objects_hurt();
}

/* AB_CycleTimer's palettes (ABTimerPals' 3 as they burn, then two in turn as they are out) for the rockets' flames: the two
   entries tools/convert.py leaves them (FLAMES), through the patch a boss uses */
static void flames_colours(void)
{
	static const uint16_t colours[5][2] = {
		{0x0CF, 0x00F}, {0xFFF, 0x0CF}, {0xFFF, 0xFFF}, {0x0CF, 0xF40}, {0xF40, 0xF40}
	};
	uint8_t phase;

	if (zone.cycle_1 < 0x60)
	{
		phase = zone.cycle_1;
		while (phase >= 24)
			phase -= 24;
		while (phase >= 3)
			phase -= 3;
	}
	else
		phase = zone.cycle_1 & 1 ? 3 : 4;
	level_patch_colours[0] = colours[phase][0];
	level_patch_colours[1] = colours[phase][1];
	level_patch_rows = 0;
	level_patch_on = 1;
}

/* Obj78: the flames under a rocket, which are the level's tiles: their colours change with the level's first cycle; a: half their
   width */
static void rocket(Object *o)
{
	if (!boss_on)
		flames_colours();
	if (zone.cycle_1 >= 0x60 || !near_screen(o, o->a + 0x10, 0x20))
		return;
	if (!zone.cycle_1)
		OBJECT_SOUND(0xB8);
	if (in_area(o, -1 - o->a, -20, (int16_t)o->a << 1, 40))
		objects_hurt();
}

/* an object the list brought in: its first state */
static void start(Object *o)
{
	o->home = o->y;
	switch (o->type)
	{
	case MOVING_SPIKES:
		moving_spikes_start(o);
		break;
	case PLATFORM_X:
	case PLATFORM:
		o->speed_x = o->speed_y = 0;
		if (ARG(o, 4))
		{
			o->speed_y = ARG(o, 1) | ARG(o, 2) << 8;
			if (ARG(o, 3))
				o->speed_y = -o->speed_y;
		}
		if (o->type == PLATFORM)
			break;
		o->speed_x = o->speed_y;
		o->speed_y = 0;
		/* fallthrough */
	case SWINGING_X:
	case BOOSTER:
		o->home = o->x;
		break;
	case RUN_PLATFORM:
		o->timer = 2;
		break;
	case EXTENDING:
		o->a = ARG(o, 1) * 0x26;
		break;
	case TURRET:
		o->flip = o->x >= player.x ? 0x80 : 0;
		break;
	case ROCKET:
		o->a = ARG(o, 1) << 4;
		o->x += o->a - 0x0F;
		o->y -= 0x14;
		break;
	case PROP_PLATFORM:
	case SWINGING:
	case FAN:
	case WIND:
	case BOXES:
	case PROPELLER:
	case BOSS:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

/* ---- the act's boss, Silver Sonic (boss_silver_sonic.c): all of it is sprites. After his fall comes the tally; then he gets up and
   flees through the wall, and the player runs after him ---- */

#define PLACE_X 0x1110                          /* the trigger's */
#define FLOOR 0x4A0

typedef struct
{
	uint8_t jet;                                /* (Boss4_FxMain) his flame: 0 none, 1, 2 turned round; 3 the sparks once beaten */
	uint8_t speed, part;                        /* AniSpeed (0: the whole), and what it has added up to */
	uint8_t back;                               /* the dash's way back */
	uint8_t eyes;                               /* 0 off, 1 turning red, 2 in the fight: red and white */
	uint8_t steps;
} Silver;
#define silver (*(Silver *)(zone_ram + 16))     /* (after Zone; boss_code.h's are at the end) */

enum
{
	TOUCH, DELAY, RISES, WAKES, READY, PAUSE, NEXT_MOVE, CHARGE, CHARGE_UP, FIRST_DASH, IN_AIR, LANDED, ROLL, CHARGE_DOWN, MOVE_END,
	PREPARE, DASH, BRAKE, STOP, SKID, SKIDDED, BEATEN, STILL, OVER,
	FLEE, FLEE_BACK, FLEE_BRAKE, FLEE_TURN, FLEE_OUT, BURST, RUNS_AFTER, GONE
};
enum { M_CHARGE, M_DASH, M_CHARGED_JUMP, M_JUMP, M_TURN, M_SHOT_JUMP };     /* Boss4_MoveList */
static const uint8_t moves[] = { M_CHARGE, M_CHARGE, M_DASH, M_CHARGED_JUMP,                    /* Boss4_Moves1, and 2 for ever */
                                 M_JUMP, M_SHOT_JUMP, M_TURN, M_CHARGE, M_DASH, M_CHARGE, M_CHARGED_JUMP, M_SHOT_JUMP };

/* his animations: a step's frame, for how many steps of the game (0: for good), the step after it, its boxes; 80h, turned round */
enum { NO_BOX, STOP_BOX, MOVE_BOX, SPIN_BOX };
typedef struct { uint8_t frame, ticks, next, box; } AniStep;
enum { A_APPEAR = 0, A_STAND = 3, A_CHARGE = 6, A_PREPARE = 10, A_BRAKE, A_SKID = 15, A_SLOW, A_BEATEN, A_KNEEL, A_UP };
#define F(name) (FRAME_SS##name - FRAME_SSAppear)
static const AniStep ani_steps[] = {
	{ F(Appear), 30, 1, NO_BOX }, { F(Rise), 4, 2, NO_BOX }, { F(Stand_0), 30, 3, NO_BOX },
	{ F(Stand_0), 2, 4, STOP_BOX }, { F(Stand_1), 2, 5, STOP_BOX }, { F(Stand_2), 2, 3, STOP_BOX },
	{ F(Charge), 5, 7, MOVE_BOX }, { F(Spin_0), 1, 8, SPIN_BOX }, { F(Spin_1), 1, 9, SPIN_BOX }, { F(Spin_2), 1, 7, SPIN_BOX },
	{ F(Prepare), 0, 10, MOVE_BOX },
	{ F(Brake_0), 3, 12, MOVE_BOX }, { F(Brake_1), 3, 13, MOVE_BOX }, { F(Brake_0) | 0x80, 3, 14, MOVE_BOX }, { F(Prepare) | 0x80, 1, 10, MOVE_BOX },
	{ F(Skid), 0, 15, MOVE_BOX }, { F(Charge), 5, 3, MOVE_BOX }, { F(Rise), 6, 18, NO_BOX }, { F(Kneel), 0, 18, NO_BOX }, { F(Up), 0, 19, NO_BOX }
};
static const Box bodies[] = { { -10, 0, 19, 35 }, { -13, 0, 19, 32 } },             /* STOP_BOX, MOVE_BOX; rolled up he has none */
                 blades[] = { { 3, 7, 9, 30 }, { -1, 8, 8, 26 }, { -14, 2, 27, 27 } },
                 shot_boxes[] = { { -4, -2, 5, 5 }, { -3, -3, 7, 7 }, { -2, -3, 5, 8 } };

static const int8_t shake[] = { 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 2, 1, 0, 1, 2, 1, 0, 1 };

/* One of his animations from its first step (A_...), at its whole speed. ani: the step in ani_steps, c: how long it has left */
static void silver_animate(Object *o, uint8_t step)
{
	o->ani = step;
	o->c = ani_steps[step].ticks;
	silver.speed = silver.part = 0;
}

/* his frame and his flame's or his sparks', then the animation's next step */
static void silver_show(Object *o)
{
	const AniStep *step = ani_steps + o->ani;
	const uint8_t flip = o->flip;
	int16_t x, y;

	silver.steps++;
	if (silver.jet)
	{
		x = o->x - cam.pos_x;
		y = cam.pos_y + 0x97 - o->y;
		if (silver.jet == 1)                    /* Boss4_AniFx1 */
			sprites_draw((FRAME_SSJet_0 + (silver.steps & 1)) * 4 + (flip >> 6), x, y, &o->held2);
		else if (silver.jet == 2)
			sprites_draw((FRAME_SSJet_0 + (silver.steps & 1)) * 4 + ((flip ^ 0x80) >> 6), flip ? x + 4 : x - 4, y, &o->held2);
		else if (silver.steps & 1)              /* Boss4_AniFx2 */
			sprites_draw(FRAME_SSSparks * 4 + (flip >> 6), x, y, &o->held2);
	}
	if (step->frame & 0x80)
		o->flip ^= 0x80;
	show(o, FRAME_SSAppear + (step->frame & 0x7F));
	o->flip = flip;
	/* his eyes, and his black, white as he is hit */
	level_patch_colours[0] = !silver.eyes ? 0 : silver.eyes == 2 && silver.steps & 1 ? 0xFFF : silver.eyes == 1 && o->timer > 30 ? (60 - o->timer) >> 1 : 0x00F;
	level_patch_colours[1] = !(silver.steps & 1) && keep->invulnerable && keep->hits ? 0xFFF : 0;
	if (silver.speed)                           /* the slower animation of his ball */
	{
		silver.part += silver.speed;
		if (silver.part >= silver.speed)
			return;
	}
	if (o->c && !--o->c)
	{
		o->ani = step->next;
		o->c = ani_steps[step->next].ticks;
	}
}

/* Boss4_ChkHits: 1 when that was the last one */
static uint8_t silver_hits(Object *o)
{
	const uint8_t box = ani_steps[o->ani].box;
	uint8_t hit;

	if (box == NO_BOX)
		return 0;
	if (box != SPIN_BOX && (hit = boss_hit(o, bodies + (box - 1))) != 0)
	{
		player.flags &= ~8;                     /* (not the usual rebound: in the air he goes the way he is from the boss) */
		if (player.flags & 2)
			coll_sine(coll_atan(player.x - o->x, player.y - o->y), 0x400, &player.speed_x, &player.speed_y);
		return hit == 2;
	}
	if (TOUCHED(o, blades + (box - 1)))
		objects_hurt();
	return 0;
}

static void silver_go(Object *o, int16_t speed)         /* forward */
{
	o->speed_x = o->flip ? speed : -speed;
}

/* silver_shots's eight, from the right on: each one's frame (across, slanted, upright) and flip */
static const uint8_t shots[8] = { 0x80, 0x81, 0x02, 0x01, 0x00, 0x41, 0x42, 0xC1 };

/* Boss4_ShotRing: eight shots all around, from 10 pixels off his middle, 4 pixels a step outwards */
static void silver_shots(Object *o)
{
	int16_t cosine, sine;
	uint8_t angle = 0;
	Object *shot;

	OBJECT_SOUND(0xC0);
	do
	{
		coll_sine(angle, 10, &cosine, &sine);
		shot = make(SILVER_SHOT, o->x + cosine, o->y + 15 + sine);
		if (!shot)
			return;
		coll_sine(angle, 0x400, &shot->speed_x, &shot->speed_y);
		shot->a = shots[angle >> 5] & 3;
		shot->flip = shots[angle >> 5] & 0xC0;
		angle += 0x20;
	} while (angle);
}

/* Boss4_Shot: straight on until it is off the screen; once he is beaten it hurts no more. a: its shape, in the frames and in shot_boxes */
static void silver_shot(Object *o)
{
	move_x(o);
	move_y(o);
	if (!near_screen(o, 16, 16))
	{
		remove(o);
		return;
	}
	if (keep->hits && TOUCHED(o, shot_boxes + o->a))
		objects_hurt();
	show(o, FRAME_SSShot_0 + o->a);
}

/* Boss4_PanelInit to Boss4_PanelBrk: the panel he comes in, out of the floor (which is over it); it explodes and breaks */
static void panel(Object *o)
{
	static const int16_t speeds[] = { 0x80, -0x200, -0x400, -0x580, -0x700 };       /* PanelBreakSpd */
	const uint8_t t = ++o->timer;
	Object *piece;

	if (t < 30)
		return;
	if (t == 30)
		OBJECT_SOUND(0xC1);
	if (t < 54)
		o->y++;
	if (t < 89)
		show(o, FRAME_SSPanel);
	else if (t < 94)
	{
		o->a = 1;                               /* (he is out) */
		piece = make(DEBRIS, o->x, o->y);
		if (piece)
		{
			const uint8_t shape = object_random() & 7;
			piece->speed_x = speeds[t - 89];
			piece->last_y = (object_random() | (object_random() & 7) << 8) + 0x600;
			piece->speed_y = piece->last_y;
			piece->home = o->y;
			piece->b = shape < 2 ? 0 : shape < 6 ? 1 : 2;
		}
	}
	if (t >= 74 && !((uint8_t)(t - 74) % 5))
		boss_boom(o->x, o->y);
	if (t >= 109)
		remove(o);
}

static void debris(Object *o)                   /* Boss4_Debris: it bounces once, and blinks away */
{
	o->speed_y -= 0x80;
	o->speed_x += o->speed_x < 0 ? 8 : -8;
	move_x(o);
	move_y(o);
	if (o->y <= o->home)
	{
		o->y = o->home;
		o->speed_y = o->last_y - 0x100;
		if (!o->a)
			o->a = 20;
	}
	if (o->a && !--o->a)
		remove(o);
	else if (!(o->a & 1))
		show(o, FRAME_SSDebris_0 + o->b);
}

/* his moves: each state's step as spa's; the states that end go on to the next in the same step. 1: he is beaten */
static uint8_t silver_move(Object *o)
{
	for (;;)
	{
		if (o->state != ROLL && o->state != IN_AIR && o->state != BRAKE && o->state != STOP && o->state != SKID && o->state != PAUSE
		    && --o->timer)
		{
			if (o->state == CHARGE_UP)
				silver.speed = -(o->timer << 2);
			else if (o->state == CHARGE_DOWN)
				silver.speed = 0x4C + (o->timer << 2);
			else if (o->state == DASH || o->state == FIRST_DASH)
				move_x(o);
			break;
		}
		switch (o->state)
		{
		case PAUSE:
			o->speed_x = o->speed_y = 0;
			o->timer = 45;
			o->state = NEXT_MOVE;
			continue;
		case NEXT_MOVE:
			o->a = moves[o->b];
			if (++o->b == sizeof moves)
				o->b = 4;
			if (o->a == M_DASH || o->a == M_TURN)
			{
				silver_animate(o, A_PREPARE);
				silver.jet = 1;
				silver.back = 0;
				o->timer = 15;
				o->state = PREPARE;
			}
			else
			{
				silver_animate(o, A_CHARGE);
				o->timer = 7;
				o->state = CHARGE;
			}
			continue;

		case CHARGE:                            /* Boss4_ChargeSnd, Boss4_SJumpSnd, Boss4_JumpUp */
			OBJECT_SOUND(0xC2);
			if (o->a == M_JUMP)
				goto leap;
			o->timer = 45;
			o->state = CHARGE_UP;
			continue;
		case CHARGE_UP:
			silver.speed = 0;
			silver_go(o, 0x600);
			o->state = ROLL;
			if (o->a != M_CHARGE)
			{
				o->timer = 5;
				o->state = FIRST_DASH;
			}
			continue;
		case FIRST_DASH:
			move_x(o);
		leap:
			silver_go(o, 0x240);
			o->speed_y = 0x880;
			o->state = IN_AIR;
			continue;
		case IN_AIR:
			move_x(o);
			move_y(o);
			o->speed_y -= 0x80;
			if (o->a == M_SHOT_JUMP)
			{
				if (o->speed_y > 0)             /* their eight frames, to be in VRAM by then */
				{
					const uint8_t shot = shots[silver.steps & 7];
					sprites_keep((FRAME_SSShot_0 + (shot & 3)) * 4 + (shot >> 6));
				}
				else if (!o->speed_y)
					silver_shots(o);
			}
			if (o->y > FLOOR)
				break;
			o->y = FLOOR;
			o->speed_x = o->speed_y = 0;
			o->timer = 45;
			o->state = LANDED;
			if (o->a == M_JUMP)
				continue;
			/* fallthrough */
		case LANDED:
			silver_go(o, 0x600);
			o->state = ROLL;
			continue;
		case ROLL:                              /* to the arena's side */
			move_x(o);
			if (o->x >= PLACE_X - 0x40 && o->x <= PLACE_X + 0x4F)
				break;
			o->speed_x = 0;
			o->timer = 45;
			o->state = CHARGE_DOWN;
			continue;
		case CHARGE_DOWN:
			silver_animate(o, A_SLOW);
			o->flip ^= 0x80;
			o->timer = 5;
			o->state = MOVE_END;
			continue;
		case MOVE_END:
			o->state = PAUSE;
			break;

		case PREPARE:
			OBJECT_SOUND(0xA9);
			silver_go(o, 0x600);
			o->timer = 12;
			o->state = DASH;
			continue;
		case DASH:                              /* (spa's look for the side is always true: the margins cross) */
			move_x(o);
			move_x(o);
			if (o->a == M_TURN)
			{
				o->timer = 12;
				o->state = SKID;
				continue;
			}
			silver_animate(o, A_BRAKE);
			o->state = BRAKE;
			continue;
		case BRAKE:
			o->speed_x += o->speed_x < 0 ? 0x40 : -0x40;
			move_x(o);
			if (o->ani != A_PREPARE)
				break;
			o->flip ^= 0x80;
			silver.jet = 0;
			o->state = STOP;
			continue;
		case STOP:
			if (o->speed_x)
				o->speed_x += o->speed_x < 0 ? 0x40 : -0x40;
			move_x(o);
			if (o->speed_x)
				break;
			o->timer = 15;
			o->state = PREPARE;
			if (!silver.back)
			{
				silver.back = 1;
				silver.jet = 1;
				continue;
			}
		stand:
			silver_animate(o, A_STAND);
			o->timer = 3;
			o->state = MOVE_END;
			continue;
		case SKID:                              /* Boss4_TurnSkid, Boss4_TurnStop */
			if (o->timer && !--o->timer)
				silver.jet = 0;
			o->speed_x += o->speed_x < 0 ? 0x40 : -0x40;
			move_x(o);
			if (o->speed_x)
				break;
			silver.jet = 0;
			if (silver.back)
				goto stand;
			silver.back = 1;
			silver_animate(o, A_SKID);
			silver.jet = 2;
			o->timer = 15;
			o->state = SKIDDED;
			continue;
		case SKIDDED:                           /* back, as he is */
			OBJECT_SOUND(0xA9);
			silver_go(o, -0x600);
			o->timer = 12;
			o->state = DASH;
			continue;
		}
		break;
	}
	return silver_hits(o);
}

/* Boss4_Flee to Boss4_End. 1 while he is to be seen */
static uint8_t silver_flees(Object *o)
{
	Object *made;

	switch (o->state)
	{
	case FLEE:
		if (--o->timer)
			break;
		OBJECT_SOUND(0xA7);
		o->flip = 0;
		o->state = FLEE_OUT;
		o->speed_x = 0x600;
		if (o->x > PLACE_X)                     /* (HomeX) first the other way */
		{
			o->speed_x = -0x500;
			o->timer = 14;
			o->state = FLEE_BACK;
			break;
		}
		o->flip = 0x80;
		break;
	case FLEE_BACK:
		move_x(o);
		if (--o->timer)
			break;
		silver_animate(o, A_BRAKE);
		o->state = FLEE_BRAKE;
		break;
	case FLEE_BRAKE:
	case FLEE_TURN:
		move_x(o);
		o->speed_x += 0x40;
		if (o->state == FLEE_BRAKE)
		{
			if (o->ani < A_BRAKE + 3)
				break;
			silver_animate(o, A_UP);
			o->flip = 0x80;
			o->state = FLEE_TURN;
		}
		if (o->speed_x < 0)
			break;
		o->speed_x = 0x600;
		o->state = FLEE_OUT;
		break;
	case FLEE_OUT:
		move_x(o);
		if (o->x < cam.pos_x + 0xA0 + 0x18)
			break;
		OBJECT_SOUND(0x8A);
		o->timer = 90;
		o->state = BURST;
		/* fallthrough */
	case BURST:                                 /* Boss4_FleeBurst, Boss4_FleeDbr; Boss4_EndWait */
		if (o->timer > 82)
		{
			made = make(DEBRIS, o->x, o->y + 0x10);
			if (made)
			{
				const uint8_t shape = object_random() & 7;
				made->speed_x = -(int16_t)((object_random() | (object_random() & 7) << 8) + 0x200);
				made->last_y = (object_random() | (object_random() & 7) << 8) + 0x600;
				made->speed_y = made->last_y;
				made->home = o->y;
				made->b = shape < 2 ? 3 : shape < 6 ? 4 : 5;
			}
		}
		if (o->timer <= 90 - 3 && o->timer >= 90 - 24 && !(o->timer % 3))       /* Boss4_ExplSpawn */
			boss_boom(o->x, o->y + 0x10);
		level_shake = o->timer > 54 ? shake[90 - o->timer] : 0;
		if (--o->timer)
			return 0;
		keep->right = keep->was_max_x;          /* BossFreeCamera, SetPlrRunRight */
		boss_run_right();
		o->timer = 120;
		o->state = RUNS_AFTER;
		return 0;
	case RUNS_AFTER:
		boss_runs_right();
		if (--o->timer)
			return 0;
		act_cleared = 2;
		tally_then = TALLY_END;
		o->state = GONE;
		/* fallthrough */
	default:
		level_patch_on = 0;
		return 0;
	}
	return 1;
}

/* The boss's step, by its state: the trigger waits for the player, he comes out of the floor in his panel, wakes and fights (silver_move);
   beaten, he kneels through the tally and flees (silver_flees). timer: the state's steps left; a: the move he is in, b: the next one's
   place in moves; last_x: the panel (a pointer) as he comes in */
static void silver_sonic(Object *o)
{
	Object *made;

	if (o->state != TOUCH)
	{
		boss_limits();
		level_patch_rows = 0;
		level_patch_on = 1;
	}
	switch (o->state)
	{
	case TOUCH:                                 /* BossObj_Wait, Boss4_Load */
		if (!in_area(o, -10, -2, 20, 152))
			return;
		destroy(o);                             /* (off the list: no distance takes it away) */
		boss_begin(PLACE_X - 0x40, PLACE_X - 0x40);
		sound_song = 0x2B;
		plr_screen_y1 = 0x70;
		cam_two_way_y = 0;
		level_patch_colours[0] = level_patch_colours[1] = 0;
		o->x = PLACE_X + 0x4C;
		o->y = FLOOR;
		o->flip = o->b = 0;
		silver.jet = silver.eyes = 0;
		silver_animate(o, A_APPEAR);
		o->timer = 60;
		o->state = DELAY;
		return;
	case DELAY:
		if (--o->timer)
			return;
		made = make(PANEL, o->x, o->y - 0x18);
		o->last_x = (int16_t)made;
		o->state = RISES;
		return;
	case RISES:
		made = (Object *)o->last_x;
		if (made && !made->a)
			return;
		o->timer = 39;
		o->state = WAKES;
		/* fallthrough */
	case WAKES:                                 /* Boss4_PalFade */
		if (!--o->timer)
		{
			silver.eyes = 1;
			o->timer = 60;
			o->state = READY;
		}
		break;
	case READY:                                 /* Boss4_StartAtk */
		if (--o->timer)
			break;
		keep->left = PLACE_X - 0x50;
		silver.eyes = 2;
		o->state = PAUSE;
		/* fallthrough */
	default:
		if (!silver_move(o))
			break;
		sound_song = SOUND_NO_SONG;             /* Boss4_Defeated */
		OBJECT_SOUND(0x8A);
		act_cleared = 1;                        /* DoActClear: the time stops */
		player.flags &= ~0x60;
		keep->left = keep->right;
		silver.jet = silver.eyes = 0;
		silver_animate(o, A_BEATEN);
		o->timer = 75;
		o->state = BEATEN;
		break;
	case BEATEN:
		if (o->ani == A_KNEEL)
			silver.jet = 3;
		if (!(--o->timer & 3))
			boss_boom(o->x, o->y + 0x10);
		if (!o->timer)
		{
			o->timer = 90;
			o->state = STILL;
		}
		break;
	case STILL:
		if (--o->timer)
			break;
		act_cleared = 2;
		o->state = OVER;
		/* fallthrough */
	case OVER:
		if (tally_then == TALLY_GONE)
		{
			hud_gone();                         /* (RemoveHUD) */
			player_hold(cur_player_chr ? ANI_STAND_TAILS : ANI_STAND);      /* SetPlrWait */
			player.spr_flags &= 0x7F;
			player.speed_x = 0;
			silver_animate(o, A_UP);
			silver.jet = 0;
			o->timer = 30;
			o->state = FLEE;
			break;
		}
		tally_then = TALLY_THEN;
		if (level_text_colours_on)              /* the tally's colours: his too, and no more from here */
		{
			level_text_colours[16 + 8] = level_text_colours[16 + 9] = 0;
			o->timer = 1;
		}
		if (o->timer)
			level_patch_on = 0;
		break;
	case FLEE:
	case FLEE_BACK:
	case FLEE_BRAKE:
	case FLEE_TURN:
	case FLEE_OUT:
	case BURST:
	case RUNS_AFTER:
	case GONE:
		if (!silver_flees(o))
			return;
		break;
	}
	silver_show(o);
}

/* An object's step, by its type (object_loop.h's step_all calls it); one just brought in by the list starts first */
static void step_one(Object *o)
{
	uint8_t type = o->type;

	if (o->state == FRESH)
	{
		o->state = 0;
		start(o);
		type = o->type;
	}
	switch (type)
	{
	case MOVING_SPIKES:
		moving_spikes(o);
		break;
	case PROP_PLATFORM:
		if (!is_far(o))
			prop_platform(o);
		break;
	case PLATFORM:
	case PLATFORM_X:
		platform(o);
		break;
	case SWINGING:
	case SWINGING_X:
		swinging(o);
		break;
	case BOOSTER:
		if (o->state == 1 || !is_far(o))
			booster(o);
		break;
	case FAN:
		fan(o);
		break;
	case WIND:                              /* Obj73, Plr_FanPush */
		if (in_area(o, -128, -128, 255, 255))
		{
			zone.in_wind = 1;
			if (zone.wind == NO_WIND)
				wind_start();
		}
		break;
	case BOXES:
		boxes(o);
		break;
	case TURRET:
		turret(o);
		break;
	case RUN_PLATFORM:
		run_platform(o);
		break;
	case PROPELLER:
		propeller(o);
		break;
	case ROCKET:
		rocket(o);
		break;
	case EXTENDING:
		if (!is_far(o))
			extending(o);
		break;
	case TURRET_SHOT:
		turret_shot(o);
		break;
	case FLYING_BOX:
		flying_box(o);
		break;
	case BOSS:
		silver_sonic(o);
		break;
	case SILVER_SHOT:
		silver_shot(o);
		break;
	case PANEL:
		panel(o);
		break;
	case DEBRIS:
		debris(o);
		break;
	case BOSS_BOOM:
		boss_boom_step(o);
		break;
	}
}

#include "object_loop.h"

/* The zone's step: the level's cycles (by which its things go together), its objects and, once all the winds have looked for him, what
   the wind does with the player */
void zone_aerobase(void) __banked
{
	zone.steps++;
	if (++zone.cycle_1 == 0xA0)
		zone.cycle_1 = 0;
	if (++zone.cycle_2 == 0x98)
		zone.cycle_2 = 0;
	if (zone.prop_delay)
		zone.prop_delay--;
	zone.in_wind = 0;
	step_all();
	if (boss_on)
		boss_rings();
	if (zone.wind)
		blow();
}
