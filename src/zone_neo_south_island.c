/* spa-gg: Neo South Island's own objects, ported from spa's zone_neo_south_island.c and badniks.c (the names in the comments are spa's). zone_neo_south_island()
   is their step: objects.c's calls it after the common objects'. */
#include "object_code.h"
#include "boss.h"
#include "frames_neo_south_island.h"

enum
{
	PLATFORM = 0x18, WIDE_PLATFORM, PLATFORM_X, WIDE_PLATFORM_X, WALL, COCONUTS, CHOPPER = 0x20, BUZZER, CORKSCREW, FALLING = 0x27,
	NUT = ZONE_MADE, SHOT, DEBRIS
};

static const Box chopper_box = { -8, -8, 16, 24 }, monkey_box = { 1, -10, 11, 20 }, nut_box = { -3, -3, 6, 7 },
                 buzzer_box = { -12, -8, 24, 16 }, shot_box = { -4, -4, 8, 8 };

/* Obj_PltfrmMain: up and down, or left and right, between two places, three steps still at each end */
static const Box platform_box = { -15, -23, 32, 23 }, wide_box = { -23, -23, 48, 23 };

static void platform(Object *o)
{
	const uint8_t range = ARG(o, 4);
	const int16_t at = o->type >= PLATFORM_X ? o->x : o->y;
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
		if (o->type >= PLATFORM_X)
			move_x(o);
		else
			move_y(o);
	}
	if (is_far(o))
		return;
	if (o->type & 1)
	{
		show(o, FRAME_SIPlfrmWide);
		solid(o, &wide_box, 1);
	}
	else
	{
		show(o, FRAME_SIPlfrm);
		solid(o, &platform_box, 1);
	}
}

/* Obj27_Main: it falls, ever faster, from when the player stands on it (state 1); past its range (its argument 1, by 8) he is not
   held any more; out of the screen's reach it is back in its place (state 2), for when that is out of the screen too */
static void falling(Object *o)
{
	if (o->state == 2)
	{
		if (is_far(o))
			o->state = 0;
		return;
	}
	if (player.stand_obj && stand_at == &o->x)
		o->state = 1;
	if (o->state)
	{
		if (o->speed_y > -0xF00)
			o->speed_y -= ARG(o, 3) ? 0x40 : 0x80;
		move_y(o);
		if (is_far(o) || o->y < 0)
		{
			o->y = o->home;
			o->speed_y = 0;
			o->state = 2;
			return;
		}
		if (ARG(o, 4) && land(o, 8))
			o->speed_y = 0;
	}
	show(o, FRAME_SIPlfrmWide);
	if (ARG(o, 4))
		solid(o, &wide_box, 0x0F);
	else if ((int16_t)((ARG(o, 1) | ARG(o, 2) << 8) << 3) > o->home - o->y)
		solid(o, &wide_box, 1);
}

static void chopper(Object *o)
{
	if (o->state)                               /* Obj20_Jump */
	{
		o->state = 0;
		o->speed_y = 0x666;
	}
	move_y(o);
	o->speed_y -= 0x52;
	if (o->speed_y < 0 && o->y <= o->home)
		o->state = 1;
	if (is_far(o) || badnik_hits(o, &chopper_box, &chopper_box))
		return;
	show(o, FRAME_Obj20_Loop_f0 + three_and_three(o));
}

/* Obj1D: it climbs its tree up and down and throws nuts. a: ClimbLeft, b: ClimbIdx, c: ClimbStep, d bit 0: ClimbDir,
   bit 1: FaceRight; state: the steps left of its throw's animation; last_x: TurnTmr */
static void coconuts(Object *o)
{
	static const uint8_t climbs[18] = { 3, 3, 1, 1, 3, 3, 2, 2, 1, 1, 3, 3, 2, 2, 1, 1, 2, 2 };
	const uint8_t mode = ARG(o, 1), phase = ARG(o, 2) & 1, faces = player.x >= o->x ? 2 : 0;
	uint8_t six, pause;
	Object *nut;

	if (!o->a)                                  /* Obj1D_NextClimb */
	{
		o->a = climbs[o->b] * 12;
		o->d ^= 1;
		if (o->c != 6)
			o->c++;
		else
			o->c = 1;
		if (++o->b == 18)
			o->b = 0;
		six = o->c == 6;                        /* (step mod 6 == 0: spa's quotient) */
		if (mode == 1)
			pause = ((o->c & 1) == phase) && six + phase != 4;
		else if (mode == 2)
			pause = (o->c & 1) == phase;
		else
			pause = phase == six;
		if (pause)
			o->timer = 0x14;
	}
	if (o->last_x && !--o->last_x)
		o->flip = o->d & 2 ? 0x80 : 0;
	if (faces != (o->d & 2))
	{
		o->last_x = 0x1E;
		o->d ^= 2;
	}
	if (o->timer)
		o->timer--;
	else
	{
		o->y += o->d & 1 ? -1 : 1;
		o->a--;
	}
	if (is_far(o) || badnik_hits(o, &monkey_box, &monkey_box))
		return;
	if (o->timer == 0x0F && (uint16_t)(player.x - o->x + 0x5F) < 0xBF && (uint16_t)(player.y - o->y + 0x63) < 0xC7)
	{
		nut = make(NUT, o->x + (o->flip ? 4 : -4), o->y - 2);
		if (nut)
		{
			nut->speed_x = o->flip ? 0x180 : -0x180;
			nut->speed_y = 0x100;
		}
		o->state = 6;
	}
	if (o->state)
	{
		o->state--;
		show(o, FRAME_Coconuts_f2);
		return;
	}
	if (++o->ani == 12)
		o->ani = 0;
	show(o, FRAME_Coconuts_f0 + (o->ani >= 6));
}

/* the Coconuts' nuts and the Buzzers' shots, until they leave the screen */
static void shot(Object *o)
{
	const uint8_t nut = o->type == NUT;
	move_x(o);
	move_y(o);
	if (nut && o->speed_y > -0x700)
		o->speed_y -= 0x50;
	if ((uint16_t)(o->x - cam.pos_x + 0x10) >= 0xC0 || (uint16_t)(o->y - cam.pos_y + 0x10) >= 0xB8)
	{
		remove(o);
		return;
	}
	if (TOUCHED(o, nut ? &nut_box : &shot_box))
		objects_hurt();
	show(o, nut ? FRAME_Coconuts_nut : FRAME_Buzzer_shot);
}

/* Obj21: state 0 flies, 1 before its turn, 2 after it, 3 about to shoot, 4 has shot; b: ShotDone, c: ShotTmr */
static void buzzer(Object *o)
{
	uint8_t frame = FRAME_Obj21_FlyLp_f0;
	int16_t dx, dy, across = 0;
	Object *made;

	switch (o->state)
	{
	case 0:
		if (!o->b)
		{
			dx = player.x - o->x;
			dy = player.y + 10 - o->y;
			if ((uint16_t)(dx + 0x80) < 0x100 && dy < 0 && dy > -0xA0)
			{
				/* CalcAngle's within 8 of 0xAB (0xD5 to the right): 50 to 70 degrees down, on its side */
				if ((dx < 0) != (o->flip != 0))
				{
					across = dx < 0 ? -dx : dx;
					dy = -dy;
				}
				else
					dy = 0;
				if (dy >= across + (across >> 3) + (across >> 5) && dy <= across * 3 - (across >> 2) && dy)
				{
					o->b = 1;
					o->c = 10;
					o->state = 3;
					break;
				}
			}
		}
		move_x(o);
		if (!--o->timer)
		{
			o->timer = 10;
			o->state = 1;
		}
		break;
	case 1:
		if (!--o->timer)
		{
			o->b = 0;
			o->speed_x = -o->speed_x;
			o->flip ^= 0x80;
			o->timer = 10;
			o->state = 2;
		}
		break;
	case 2:
		if (!--o->timer)
		{
			o->timer = o->a;
			o->state = 0;
		}
		break;
	case 3:
		if (!--o->c)
		{
			made = make(SHOT, o->x + (o->flip ? -10 : 10), o->y - 10);
			if (made)
			{
				coll_sine(o->flip ? 0xE0 : 0xA0, 0x200, &made->speed_x, &made->speed_y);
				made->flip = o->flip;
			}
			o->c = 0x12;
			o->state = 4;
		}
		break;
	case 4:
		if (!--o->c)
			o->state = 0;
		break;
	}
	if (is_far(o) || badnik_hits(o, &buzzer_box, &buzzer_box))
		return;
	if (o->state >= 3)
		frame = FRAME_Obj21_TurnLp_f0;
	show(o, frame + three_and_three(o));
}

/* Obj22: a corkscrew's end. Crossed at 7 pixels a step or more, the player goes round it; crossed again, he is let out */
static void corkscrew(Object *o)
{
	const int16_t was = o->last_x;
	uint8_t into;

	o->last_x = player.x;
	if ((player.x < o->x) == (was < o->x) || player.y <= o->y || player.y > o->y + 15)
		return;
	if ((player.speed_x < 0) != ((player.spr_flags & 0x80) != 0))
		return;
	into = (player.x < o->x) == (ARG(o, 1) != 0);       /* to the corkscrew's side */
	if (into)
	{
		if (player.coll_plane & 1)
		{
			player_corkscrew(o->x, o->y);
			return;
		}
	}
	else if (player.coll_plane & 1)
		return;
	player.coll_plane ^= 1;
	player_corkscrew_end();
}

/* Obj1C: a wall of 32x32 blocks, one after another toward its argument 2; a rolled player breaks the first left */
static const Box wall_box = { -16, -16, 32, 32 };

static void next_block(Object *o)
{
	static const int8_t steps[8] = { 32, 0, 0, 32, -32, 0, 0, -32 };       /* obj1C_BlkStep */
	const uint8_t way = (ARG(o, 2) & 3) << 1;
	o->x += steps[way];
	o->y += steps[way + 1];
	o->b--;
}

static void wall(Object *o)
{
	const uint16_t y = LEVEL_HEIGHT * 32 - 1 - o->y;
	Object *piece;
	uint8_t n;

	if (!attacks)
	{
		solid(o, &wall_box, 0x0C);
		return;
	}
	if (!ATTACKED(o, &wall_box))
		return;
	OBJECT_SOUND(0x8F);
	level_take_wall(o->x, y);
	level_take_wall(o->x - 1, y);
	level_take_wall(o->x, y + 1);
	level_take_wall(o->x - 1, y + 1);
	for (n = 0; n < 4; n++)                     /* Obj1C_SetPiece */
	{
		piece = make(DEBRIS, n & 1 ? o->x + 8 : o->x - 8, n & 2 ? o->y + 8 : o->y - 8);
		if (!piece)
			break;
		piece->speed_x = (player.speed_x < 0 ? -0x128 : 0xD8) + (object_random() & 0x7F);
		piece->speed_y = 0x258 + (object_random() & 0x7F);
		piece->timer = 20;
	}
	if (o->b == 1)
	{
		destroy(o);
		o->type = 0;
		return;
	}
	gone[o->slot] += 4;
	next_block(o);
}

static void debris(Object *o)
{
	o->speed_x += 0x10;
	o->speed_y -= 0x50;
	move_x(o);
	move_y(o);
	if (!--o->timer)
		remove(o);
	else if (o->timer & 1)
		show(o, FRAME_Debris);
}

static void boss(Object *o)
{
	if (boss_touch(o->x, o->y))
	{
		destroy(o);
		o->type = 0;
	}
}

/* an object the list brought in: its first state */
static void start(Object *o)
{
	switch (o->type)
	{
	case PLATFORM_X:
	case WIDE_PLATFORM_X:
		o->home = o->x;
		/* fallthrough */
	case PLATFORM:
	case WIDE_PLATFORM:
		o->speed_y = ARG(o, 1) | ARG(o, 2) << 8;
		if (ARG(o, 3))
			o->speed_y = -o->speed_y;
		if (!ARG(o, 4))
			o->speed_y = 0;
		if (o->type >= PLATFORM_X)
		{
			o->speed_x = o->speed_y;
			o->speed_y = 0;
		}
		break;
	case WALL:
		o->b = ARG(o, 1) ? ARG(o, 1) : 1;       /* BlocksLeft */
		for (o->a = gone[o->slot] >> 2; o->a; o->a--)
			next_block(o);
		break;
	case COCONUTS:
		o->a = 12;                              /* ClimbLeft */
		o->timer = 0;                           /* PauseTmr */
		o->last_x = 0x1E;                       /* TurnTmr */
		break;
	case CHOPPER:
		o->speed_y = 0x666;
		break;
	case BUZZER:
		o->a = (uint8_t)(((uint16_t)ARG(o, 1) << 8) / 0x180);
		o->timer = o->a >> 1;
		o->speed_x = -0x180;
		break;
	case CORKSCREW:
	case FALLING:
	case BOSS:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

static void step_one(Object *o)
{
	if (o->state == FRESH)
	{
		o->state = 0;
		start(o);
	}
	switch (o->type)
	{
	case PLATFORM:
	case WIDE_PLATFORM:
	case PLATFORM_X:
	case WIDE_PLATFORM_X:
		platform(o);
		break;
	case WALL:
		wall(o);
		break;
	case COCONUTS:
		coconuts(o);
		break;
	case CHOPPER:
		chopper(o);
		break;
	case BUZZER:
		buzzer(o);
		break;
	case CORKSCREW:
		corkscrew(o);
		break;
	case FALLING:
		falling(o);
		break;
	case NUT:
	case SHOT:
		shot(o);
		break;
	case DEBRIS:
		debris(o);
		break;
	case BOSS:
		boss(o);
		break;
	}
}

#include "object_loop.h"

void zone_neo_south_island(void) __banked
{
	step_all();
}
