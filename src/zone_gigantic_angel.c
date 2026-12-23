/* spa-gg: Gigantic Angel's own objects, ported from spa's zone_gigantic_angel.c and badniks.c (the names in the comments are spa's).
   zone_gigantic_angel() is their step: objects.c's calls it after the common objects'. The badniks and act 2's
   scene are in zone_gigantic_angel_badniks.c. */
#include "object_code.h"
#include "anim.h"
#include "frames_gigantic_angel.h"
#include "zone_gigantic_angel.h"
#include "object_2b.h"
#include "object_4d.h"
#include "object_68.h"
#include "boss.h"

/* the player's body touches the box, for those over()'s 128 pixels are too few for */
static uint8_t touches(const Object *o, int16_t left, int16_t right, int16_t bottom, int16_t top)
{
	int16_t d;
	if (!has_body)
		return 0;
	d = player.x - o->x;
	if (d < left - 7 || d > right + 7)
		return 0;
	d = player.y - o->y;
	return d >= bottom - plr_top && d <= top - plr_bottom;
}

/* the frame, so many pixels to the right of the object */
static void show_beside(Object *o, uint16_t frame, int16_t dx, uint8_t *held)
{
	o->x += dx;
	show_at(o, frame, 0, held);
	o->x -= dx;
}

/* ---- the platforms ---- */

/* Obj54_Body */
static const Box platform_box = { -16, 0, 32, 16 };

/* 58h, 59h, Obj_PltfrmMain: up and down, or left and right, between two places, two steps still at each end. b: the steps from one
   to the other (0: it never moves), a: the ones left */
static void platform(Object *o)
{
	if (o->timer)
		o->timer--;
	else if (o->b && !o->a)
	{
		o->speed_x = -o->speed_x;
		o->speed_y = -o->speed_y;
		o->a = o->b;
		o->timer = 2;
	}
	if (!o->timer && o->b)
	{
		o->a--;
		if (o->type == PLATFORM_X)
			move_x(o);
		else
			move_y(o);
	}
	if (is_far(o))
		return;
	show(o, FRAME_GAPlfrm);
	solid(o, &platform_box, 1);
}

/* Obj54: 36 pixels aside and back, 9 steps each way and 20 still at each end. a: where it is; the player on it is not
   carried */
static void slider(Object *o)
{
	Box box;
	const int8_t was = o->a;
	if (o->ani < 9)
		o->a -= 4;
	else if (o->ani >= 29 && o->ani < 38)
		o->a += 4;
	if (++o->ani == 58)
		o->ani = 0;
	if (is_far(o))
		return;
	show_beside(o, FRAME_GAPlfrm, ARG(o, 1) ? -was : was, &o->held);
	box.x = -16 + (ARG(o, 1) ? -(int8_t)o->a : (int8_t)o->a);
	box.y = 0;
	box.w = 32;
	box.h = 16;
	solid(o, &box, 0x0F);
}

/* Obj55: two halves, together while the player is over them. a: GapStage */
static void two_halves(Object *o)
{
	static const Box boxes[6] = {
		{ 32, 0, 32, 16 }, { -64, 0, 32, 16 }, { 16, 0, 32, 16 }, { -48, 0, 32, 16 }, { 0, 0, 32, 16 }, { -32, 0, 32, 16 }
	};
	uint8_t n = o->a < 5 ? 0 : o->a == 5 ? 2 : 4;       /* Obj55_Slide: 48 pixels away, 32, 16 */
	if (is_far(o))
		return;
	show_beside(o, FRAME_GAPlfrm, 48 - (n << 3), &o->held);
	show_beside(o, FRAME_GAPlfrm, (n << 3) - 48, &o->held);
	if ((uint16_t)(player.y - 0x10) < (uint16_t)o->y)
	{
		if (o->a)
			o->a--;
	}
	else if (o->a < 6)
		o->a++;
	n = o->a < 5 ? 0 : o->a == 5 ? 2 : 4;
	solid(o, boxes + n, 0x0F);
	solid(o, boxes + n + 1, 0x0F);
}

/* Obj56 (up), Obj57 (down): 2 pixels a step, its first argument by 8 of them, from when the player stands on it; the one that
   goes down lets him go past its second argument, and is gone a second later. timer: FlickerTmr */
static void lift(Object *o)
{
	uint16_t range, gone_by;

	if (!o->state)
	{
		if (!STANDS_ON(&o->x))
		{
			if (is_far(o))
				return;
			show(o, FRAME_GAPlfrm);
			solid(o, &platform_box, 1);
			return;
		}
		o->state = 1;
	}
	range = (ARG(o, 1) | ARG(o, 2) << 8) << 3;
	gone_by = o->type == RISER ? o->y - o->home : o->home - o->y;
	if (o->state == 1)
	{
		if (gone_by >= range)
			o->state = 2;
		else
			o->y += o->type == RISER ? 2 : -2;
	}
	if (!(o->timer & 1))
		show(o, FRAME_GAPlfrm);
	if (o->type == SINKER && gone_by >= (uint16_t)(ARG(o, 3) | ARG(o, 4) << 8))
	{
		if (!o->timer)
			o->timer = 0x1F;
		if (!--o->timer)
			remove(o);
	}
	else
		solid(o, &platform_box, 1);
}

/* Obj5C: a bar that goes round its centre (last_x, home), with a ball at each end. a: OrbitAngle, b: TurnSpd */
static void bar(Object *o)
{
	static const Box box = { -56, -4, 112, 8 };
	int16_t cosine, sine;

	if (!is_far(o))
	{
		coll_sine(o->a - 0x60, 0xE00, &cosine, &sine);
		o->x = o->last_x - 0x34 + (cosine >> 8);
		o->y = o->home + (sine >> 8);
		show(o, FRAME_GABall);
		o->x += 0x68;
		show(o, FRAME_GABall);
		coll_sine(o->a, 0x1400, &cosine, &sine);
		o->x = o->last_x + (cosine >> 8);
		o->y = o->home + (sine >> 8);
		solid(o, &box, 1);
		show_at(o, FRAME_GABar, 0, &o->held2);
	}
	o->a += o->b;
}

/* Obj5D: a loop of two straights and two half circles that several platforms go round, a pixel a step (a few steps shorter a turn
   in spa). spa has an object for each; here one has them all, and is where the platform nearest to the player is, the only one he can
   step on. last_x, home: the centre; timer: HalfLen; last_y: the loop's length; speed_x: how far the first one is; speed_y: Spacing;
   c: the one it is */
static const int8_t wave[160] = {               /* 24 sin(2 pi n / 128) */
	0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 16, 17, 18, 19,
	19, 20, 21, 21, 22, 22, 22, 23, 23, 23, 23, 23, 24, 23, 23, 23, 23, 23, 22, 22,
	22, 21, 21, 20, 19, 19, 18, 17, 16, 16, 15, 14, 13, 12, 11, 10, 9, 8, 6, 5,
	4, 3, 2, 1, 0, -2, -3, -4, -5, -6, -7, -9, -10, -11, -12, -13, -14, -15, -16, -17,
	-17, -18, -19, -20, -20, -21, -22, -22, -23, -23, -23, -24, -24, -24, -24, -24, -24, -24, -24, -24,
	-24, -24, -23, -23, -23, -22, -22, -21, -20, -20, -19, -18, -17, -17, -16, -15, -14, -13, -12, -11,
	-10, -9, -7, -6, -5, -4, -3, -2, 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12,
	13, 14, 15, 16, 16, 17, 18, 19, 19, 20, 21, 21, 22, 22, 22, 23, 23, 23, 23, 23,
};

static void wheel_place(uint16_t at)            /* wheel_x, wheel_y: a place of the loop, from its centre */
{
	if (at < zone.wheel_half)
	{
		zone.wheel_x = 0x18;
		zone.wheel_y = (uint8_t)at;
		return;
	}
	at -= zone.wheel_half;
	if (at < 0x40)
	{
		zone.wheel_x = wave[(uint8_t)((uint8_t)at + 32)];
		zone.wheel_y = zone.wheel_half + wave[(uint8_t)at];
		return;
	}
	at -= 0x40;
	if (at < (uint8_t)(zone.wheel_half << 1))
	{
		zone.wheel_x = -0x18;
		zone.wheel_y = zone.wheel_half - (uint8_t)at;
		return;
	}
	at -= (uint8_t)(zone.wheel_half << 1);
	if (at < 0x40)
	{
		zone.wheel_x = wave[(uint8_t)((uint8_t)at + 96)];
		zone.wheel_y = wave[(uint8_t)((uint8_t)at + 64)] - zone.wheel_half;
		return;
	}
	zone.wheel_x = 0x18;
	zone.wheel_y = (uint8_t)at - 0x40 - zone.wheel_half;
}

/* the platform nearest to the player of those his feet are near of */
static void wheel_nearest(void)
{
	uint8_t d = zone.wheel_x - zone.wheel_player_x, high;
	if (d & 0x80)
		d = -d;
	if (d >= 32)
		return;
	high = zone.wheel_y - zone.wheel_player_y;
	if (zone.wheel_y < zone.wheel_player_y)
		high = -high;
	if (high >= 64 || (d += high) >= zone.wheel_near)
		return;
	zone.wheel_near = d;
	zone.wheel_near_x = zone.wheel_x;
	zone.wheel_near_y = zone.wheel_y;
	zone.wheel_which = zone.wheel_n;
}

/* Its step: the first platform goes a pixel on, and from it each one is found, drawn and, with the player near, compared with the nearest so
   far. Only that one is solid; while he stands on one, it is that one */
static void wheel(Object *o)
{
	static const Box box = { -11, 0, 24, 8 };
	int16_t x, y;
	uint16_t d;
	uint8_t stands;

	if (ARG(o, 4))
	{
		if (++o->speed_x == o->last_y)
			o->speed_x = 0;
	}
	else if (--o->speed_x < 0)
		o->speed_x += o->last_y;
	x = o->last_x;
	y = o->home;
	if ((uint16_t)(x - far_x - 24) >= 240 || (uint16_t)(y - far_y + 64) >= 408)
		return;
	stands = STANDS_ON(&o->x);
	o->x = x;                                   /* with none near him, the object is at the centre */
	o->y = y;
	zone.wheel_half = o->timer;
	zone.wheel_length = o->last_y;
	zone.wheel_gap = o->speed_y;
	zone.wheel_at = o->speed_x;
	zone.wheel_screen_x = x - cam.pos_x;
	zone.wheel_screen_y = cam.pos_y + 0x97 - y;
	zone.wheel_which = o->c;
	zone.wheel_near = 0xFF;                     /* (none yet) */
	/* the player from the centre, his feet at Y */
	d = player.x - x + 64;
	zone.wheel_player_x = (uint8_t)d - 64;
	zone.wheel_player = d < 128;
	d = player.y - 21 - y + 127;
	zone.wheel_player_y = (uint8_t)d - 127;
	if (d >= 255 || stands)
		zone.wheel_player = 0;
	for (zone.wheel_n = ARG(o, 3); zone.wheel_n; zone.wheel_n--)
	{
		wheel_place(zone.wheel_at);
		d = zone.wheel_screen_y - zone.wheel_y + 40;
		if (d < 232)
			sprites_draw(FRAME_GARotPlfrm * 4, zone.wheel_screen_x + zone.wheel_x, d - 40, &o->held);
		if (zone.wheel_player)
			wheel_nearest();
		else if (stands && zone.wheel_n == zone.wheel_which)
		{
			zone.wheel_near = 0;
			zone.wheel_near_x = zone.wheel_x;
			zone.wheel_near_y = zone.wheel_y;
		}
		zone.wheel_at += zone.wheel_gap;
		if (zone.wheel_at >= zone.wheel_length)
			zone.wheel_at -= zone.wheel_length;
	}
	o->c = zone.wheel_which;
	if (zone.wheel_near != 0xFF)
	{
		o->x += zone.wheel_near_x;
		o->y += zone.wheel_near_y;
		solid(o, &box, 1);
	}
}

/* Obj5A: a switch (last_x, last_y) and the platform it sends out and back. The object is the platform; the 5Ah one slides aside and does
   not carry the player (a: how far), the 5Bh one does. state: 0 waits, 1 about to go, 2 goes out, 3 holds, 4 comes back; c: the switch is
   down; b: MoveFrames */
static void switched(Object *o)
{
	static const Box up_box = { -10, 0, 20, 10 }, down_box = { -10, 0, 20, 3 }, wide_box = { -24, 0, 48, 16 };
	Box box;
	const uint8_t far = o->type == SWITCH_FAR, wide = far || ARG(o, 4);
	int16_t x, y;

	switch (o->state)
	{
	case 0:
		if (STANDS_ON(&o->last_x))
		{
			OBJECT_SOUND(0x96);
			o->c = 1;
			o->state = far ? 1 : 2;
			o->timer = far ? 10 : o->b;
		}
		break;
	case 1:
		if (!--o->timer)
		{
			o->state = 2;
			o->timer = o->b;
		}
		break;
	case 2:
	case 4:
		if (far)
			o->x += (o->state == 4) != (o->d != 0) ? 2 : -2;
		else
			o->a += (o->state == 4) != (o->d != 0) ? 4 : -4;
		if (!--o->timer)
		{
			if (o->state == 4)
				o->state = o->c = 0;
			else
			{
				o->state = 3;
				o->timer = far ? 0x2D : 0x5A;
			}
		}
		break;
	case 3:
		if (!--o->timer)
		{
			o->state = 4;
			o->timer = o->b;
		}
		break;
	}
	if (!is_far(o))
	{
		show_beside(o, wide ? FRAME_GASwPlfrmWide : FRAME_GASwPlfrm, (int8_t)o->a, &o->held);
		if (!o->a)
			solid(o, wide ? &wide_box : &platform_box, 0x0F);
		else
		{
			box.x = (int8_t)o->a - (wide ? 24 : 16);
			box.y = 0;
			box.w = wide ? 48 : 32;
			box.h = 16;
			solid(o, &box, 0x0F);
		}
	}
	x = o->x;
	y = o->y;
	o->x = o->last_x;
	o->y = o->last_y;
	if (!is_far(o))
	{
		const uint8_t before = push_count;
		show_at(o, o->c ? FRAME_GASwitch_f0 : FRAME_GASwitch_f1, 0, &o->held2);
		solid(o, o->c ? &down_box : &up_box, 1);
		if (push_count != before)
			push_boxes[before].owner = &o->last_x;      /* (he stands on the switch, not on the platform) */
	}
	o->x = x;
	o->y = y;
}

/* ---- what throws him, hurts him or carries him ---- */

/* Obj4F: its head is 12 pixels down for 45 steps and then comes up in two, which throws the player on it; up there, its sparks fly to both
   sides. ani: the step of its 73 */
static void piston(Object *o)
{
	static const Box head = { -12, 0, 24, 24 };
	Box sparks;
	uint8_t k, frame = FRAME_Obj4F_Loop_f2;
	const uint8_t stands = STANDS_ON(&o->x);

	if (++o->ani == 73)
		o->ani = 0;
	if (is_far(o))
		return;
	o->y = o->home;
	if (o->ani < 45)
		o->y -= 12;
	else if (o->ani == 45 || o->ani == 72)
		o->y -= 6;
	if (o->ani == 0 || o->ani == 46)
		frame = FRAME_Obj4F_Loop_f0;
	else if (o->ani < 46)
		frame = FRAME_Obj4F_Loop_f1;
	show(o, frame);
	if ((o->ani == 46 || o->ani == 47) && stands)
	{
		player_launch(0, 0xF00, 0);
		OBJECT_SOUND(0x97);
	}
	if (o->ani >= 52)
	{
		k = (uint8_t)(o->ani - 52) / 3;
		show_at(o, FRAME_PistonSpark_0 + k, 0, &o->held2);
		if (k < 6)                              /* Obj4F_Atk38 to Atk78: 38 pixels wide, then 8 more each */
		{
			sparks.x = -19 - (k << 2);
			sparks.y = 5;
			sparks.w = 38 + (k << 3);
			sparks.h = 8;
			if (TOUCHED(o, &sparks))
				objects_hurt();
		}
	}
	solid(o, &head, stands ? 1 : 0x0D);
}

/* Obj50: a side of a shaft that throws the player up and to the other; its argument 2 by 24 pixels high */
static void side_spring(Object *o)
{
	if ((uint16_t)(player.x - o->x + 7) >= 23)
		return;
	if (death_mode || !touches(o, 0, 8, -8, ARG(o, 2) * 24 - 8))
		return;
	OBJECT_SOUND(0x95);
	player_launch(ARG(o, 1) ? -0x800 : 0x800, 0x800, 1);
}

/* Obj51, Obj52: one or two heads side by side that go up and down their argument 1 of pixels in its argument 2 of steps, still for its
   argument 3 at each end. home: MoveSpd, last_x: MovedDist; state 0 is still, 1 moves */
static void crusher(Object *o)
{
	const uint8_t up = o->type == CRUSHER_UP;
	Box box;

	if (!o->state)
	{
		if (!--o->timer)
		{
			o->speed_y = -o->speed_y;
			o->last_x = 0;
			o->state = 1;
		}
	}
	else
	{
		move_y(o);
		o->last_x += o->home;
		if ((uint8_t)((uint16_t)o->last_x >> 8) >= ARG(o, 1))
		{
			o->timer = ARG(o, 3) + 1;
			o->state = 0;
			if (up == (o->speed_y >= 0) && !is_far(o))
				OBJECT_SOUND(0x8F);
		}
	}
	if (is_far(o))
		return;
	show(o, up ? FRAME_CrusherUp : FRAME_CrusherDown);
	if (ARG(o, 4) > 1)
		show_beside(o, up ? FRAME_CrusherUp : FRAME_CrusherDown, 24, &o->held);
	box.x = -12;
	box.y = up ? -8 : 0;
	box.w = ARG(o, 4) * 24;
	box.h = 8;
	solid(o, &box, 0x0F);
}

/* Obj53: out of the wall 24 pixels in 4 steps, 19 still, and in, once in each 68 steps, each time the next of four ways; all of them at
   once (zone.reach). last_x, home: its place in the wall */
static void arrow(Object *o)
{
	static const Box across = { -12, -4, 24, 8 }, upright = { -3, -11, 8, 24 };
	const uint8_t way = zone.turn + ARG(o, 1) & 3;

	if (is_far(o))
		return;
	o->x = o->last_x;
	o->y = o->home;
	switch (way)                                /* Obj53_Ways */
	{
	case 0:
		o->y += zone.reach;
		break;
	case 1:
		o->x += zone.reach;
		break;
	case 2:
		o->y -= zone.reach;
		break;
	default:
		o->x -= zone.reach;
		break;
	}
	if (TOUCHED(o, way & 1 ? &across : &upright))
		objects_hurt();
	o->flip = way == 2 ? 0x40 : way == 3 ? 0x80 : 0;
	show(o, way & 1 ? FRAME_GAArrow_f1 : FRAME_GAArrow_f0);
	o->flip = 0;
}

/* LvlCycle1 (GA_CycleTimer), and how far out the arrows are in this step */
static void arrows_step(void)
{
	uint8_t since;
	if (++zone.step == 68)
	{
		zone.step = 0;
		zone.turn = zone.turn + 1 & 3;
	}
	since = zone.step - 30;
	zone.reach = since < 3 ? (since + 1) * 6 : since < 22 ? 24 : since < 25 ? (25 - since) * 6 : 0;
}

/* Obj60: its argument 1 by 8 pixels wide */
static void lava(Object *o)
{
	const uint8_t half = ARG(o, 1) << 2;
	if (touches(o, -(int16_t)half, half, -6, 2))
		objects_hurt();
}

/* Obj61: a nut round a screw. The player who crosses its middle on it is held there and turns it, up or down, as he runs. last_x: TwistPos;
   state 1: it carries him */
static void nut(Object *o)
{
	static const Box flat = { -16, 1, 32, 16 }, sides = { -16, -9, 32, 26 };
	const int16_t highest = ARG(o, 1) | ARG(o, 2) << 8, lowest = ARG(o, 3) | ARG(o, 4) << 8;
	const uint8_t stands = STANDS_ON(&o->x);
	int16_t speed;

	if (o->state)
	{
		if (!stands || death_mode)
			o->state = 0;
		else
		{
			speed = player.speed_x;
			if (speed > 0x140)
				speed = 0x140;
			else if (speed < -0x140)
				speed = -0x140;
			o->speed_y = speed;
			o->last_x += speed >> 1;
			move_y(o);
			if (speed && !(player_steps & 7))
				OBJECT_SOUND(0xCD);
			if (o->y > highest)
			{
				o->y = highest;
				o->state = 0;
			}
			else if (o->y < lowest)
			{
				o->y = lowest;
				o->state = 0;
			}
		}
		if (!o->state)
			player.flags &= 0x7F;               /* UnlockPlayerX */
	}
	else if (stands && !death_mode && ((int16_t)player.prev_x < o->x) != (player.x < o->x)
	         && (o->y > lowest || player.x >= o->x))
	{
		player.x = o->x;                        /* LockPlayerX */
		player.flags |= 0x80;
		o->state = 1;
	}
	if (is_far(o))
		return;
	show(o, FRAME_Nut_0 + ((uint16_t)o->last_x >> 8 & 3));
	solid(o, &flat, 3);
	solid(o, &sides, 0x0C);
}

#define SLOT2_BANK (*(volatile uint8_t *)0xFFFF)        /* the bank at 8000h, where the act's points are */

/* Obj5E, Obj5F: a tube. The player who goes in is held for 45 steps, taken along the act's points at 15 pixels a step, and let go: standing,
   or thrown to the right, rolled (5Fh). Meanwhile his state is ST_HELD: it moves him by his speeds. last_x: the point he goes to, state
   1: held, 2: on his way */
static void tube(Object *o)
{
	static const Box mouth = { -5, -7, 12, 16 };
	const uint8_t way = ARG(o, 4);
	const int16_t *at;
	int16_t dx, dy;

	if (!o->state)
	{
		if (o->timer)
			o->timer--;
		else if ((uint16_t)(player.x - o->x + 16) < 32 && !death_mode && TOUCHED(o, &mouth)
		         && way == (way & 1 ? (player.speed_y < 0 ? 3 : 1) : (player.speed_x < 0 ? 2 : 0)))
		{
			o->state = 1;
			o->timer = 0x2D;
			o->last_x = (ARG(o, 1) | ARG(o, 2) << 8) * 4 + PATHS_AT;
			SLOT2_BANK = act_bank;
			at = (const int16_t *)o->last_x;
			player.x = at[0];
			player.y = at[1];
			player.speed_x = player.speed_y = 0;
			player.stand_obj = 0;
			player.state = ST_HELD;
			set_ani_script(ANI_JUMP);
			player.ani_speed = 0x200;             /* a frame a step, as PlrAni_PipeRoll at spa's 800h */
			OBJECT_SOUND(0xA3);
		}
		return;
	}
	if (death_mode || (uint16_t)player.state != (uint16_t)ST_HELD)
	{
		o->state = 0;
		o->timer = 0x3C;
		return;
	}
	if (player.invinc_tmr < 2)
		player.invinc_tmr = 2;
	if (o->state == 1)
	{
		if (--o->timer)
		{
			if (o->timer & 1)
				sprites_draw(FRAME_TubeLight * 4, player.x - cam.pos_x, cam.pos_y + 0x97 - player.y, &o->held);
			return;
		}
		o->state = 2;
	}
	SLOT2_BANK = act_bank;
	at = (const int16_t *)o->last_x;
	dx = at[0] - player.x;
	dy = at[1] - player.y;
	if ((uint16_t)(dx + 15) < 31 && (uint16_t)(dy + 15) < 31 && dx * dx + dy * dy <= 225)
	{
		player.x = at[0];
		player.y = at[1];
		at += 2;
		o->last_x = (int16_t)at;
		if (!at[0])                             /* the way's end */
		{
			player_let_go(o->type == TUBE_OPEN);
			o->state = 0;
			o->timer = 0x3C;
			return;
		}
		player.angle = coll_atan(at[0] - player.x, at[1] - player.y);
		coll_sine(player.angle, 0xF00, &player.speed_x, &player.speed_y);
	}
}

/* an object the list brought in: its first state */
static void start(Object *o)
{
	const uint16_t word = ARG(o, 1) | ARG(o, 2) << 8;

	switch (o->type)
	{
	case PLATFORM_X:
	case PLATFORM_Y:
		if (word)
			o->a = (uint16_t)((ARG(o, 4) << 8) + word - 1) / word;          /* half the way first */
		o->b = o->a << 1;
		o->speed_y = ARG(o, 3) ? -(int16_t)word : (int16_t)word;
		if (o->type == PLATFORM_X)
		{
			o->speed_x = o->speed_y;
			o->speed_y = 0;
		}
		break;
	case BAR:
		o->last_x = o->x;
		o->b = ARG(o, 2) ? ARG(o, 1) : -ARG(o, 1);
		o->a = 0xC0;
		break;
	case WHEEL:
		o->last_x = o->x;
		o->timer = word >> 1;
		o->last_y = (uint16_t)(o->timer << 2) + 0x80;
		o->speed_y = (uint8_t)((uint16_t)o->last_y / ARG(o, 3)) + 1;
		break;
	case SWITCH_SLIDE:
		o->last_x = o->x;
		o->last_y = o->y;
		o->x += (int8_t)ARG(o, 1) << 3;
		o->y += (int8_t)ARG(o, 2) << 3;
		o->d = ARG(o, 3) != 0;                  /* it goes to the right */
		o->b = ARG(o, 4) ? 12 : 6;
		break;
	case SWITCH_FAR:
		o->last_x = o->x;
		o->last_y = o->y;
		o->x += (int8_t)ARG(o, 3) << 3;
		o->y += (int8_t)ARG(o, 4) << 3;
		o->d = (int16_t)word >= 0;
		o->b = ((int16_t)word < 0 ? -word : word) >> 1;
		break;
	case CRUSHER_DOWN:
	case CRUSHER_UP:
		o->home = (uint16_t)(ARG(o, 1) << 8) / ARG(o, 2);
		o->speed_y = -o->home;
		o->timer = ARG(o, 3) + 1;
		break;
	case ARROW:
		o->last_x = o->x;
		break;
	case NUT:
		o->last_x = 0;
		break;
	case TIMED_DOOR:
		timed_door_start(o);
		break;
	case CONVEYOR:
		conveyor_start(o);
		break;
	case MOVING_SPIKES:
		moving_spikes_start(o);
		break;
	case ONE_WAY_DOOR:
	case PISTON:
	case SIDE_SPRING:
	case SLIDER:
	case TWO_HALVES:
	case RISER:
	case SINKER:
	case TUBE:
	case TUBE_OPEN:
	case LAVA:
	case BOSS:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

/* an arrow in the wall does nothing */
static void arrow_step(Object *o)
{
	if (zone.reach)
		arrow(o);
}

/* CONVEYOR to NUT, by their type (4Eh is not in the zone) */
static void (*const steps[])(Object *o) = {
	conveyor, 0, piston, side_spring, crusher, crusher, arrow_step, slider, two_halves, lift, lift, platform, platform, switched, switched,
	bar, wheel, tube, tube, lava, nut
};

void gigantic_angel_object(Object *o)           /* a new one, or one of a type that steps has not */
{
	const uint8_t type = o->type;

	if (!IS_ZONE(type))
		return;
	if (o->state == FRESH)
	{
		o->state = 0;
		if (type >= CRAB && type <= STAR)
			gigantic_angel_badnik_start(o);
		else
			start(o);
		if (type >= CONVEYOR && type <= NUT)    /* (its first step is the next one) */
			return;
	}
	if (type >= CRAB && type <= STAR || type >= ZONE_MADE || type == BOSS)
		gigantic_angel_badnik(o);
	else if (type == TIMED_DOOR)
		timed_door(o);
	else if (type == ONE_WAY_DOOR)
		one_way_door(o);
	else if (type == MOVING_SPIKES)
		moving_spikes(o);
}

typedef char asm_has_them[sizeof(Object) == 32 && OBJECTS == 28 && ZONE_FIRST == 0x18 && FRESH == 0xFF && CONVEYOR == 0x4D && NUT == 0x61 ? 1 : -1];

/* The zone's objects, each its step: in assembler, as it passes over all the places in each step */
static void each_object(void) __naked
{
	__asm
		ld	hl, #_objects
		ld	b, #28                  ; OBJECTS
	1$:
		ld	a, (hl)                 ; HL: an object, B: how many are left; A: its type
		cp	a, #0x18                ; ZONE_FIRST
		jr	NC, 3$
		cp	a, #0x12                ; BOSS
		jr	Z, 3$
	2$:
		ld	de, #32                 ; an Object
		add	hl, de
		djnz	1$
		ret
	3$:
		push	bc                  ; one of the zone (gigantic_angel_object leaves the rest alone)
		push	hl
		sub	a, #0x4D                ; CONVEYOR
		jr	C, 4$
		cp	a, #0x61 - 0x4D + 1     ; NUT
		jr	NC, 4$
		ld	e, a                    ; E: which one of steps
		inc	hl
		inc	hl
		ld	a, (hl)                 ; its state
		dec	hl
		dec	hl
		inc	a
		jr	Z, 4$                   ; FRESH
		ld	bc, #5$
		push	bc                      ; (the handler returns there)
		ld	d, #0
		ex	de, hl                  ; DE: the object, HL: its place in steps
		add	hl, hl
		ld	bc, #_steps
		add	hl, bc
		ld	c, (hl)                 ; BC: its step
		inc	hl
		ld	b, (hl)
		ex	de, hl                  ; HL: the object, what the step takes
		push	bc                  ; (ret goes to the step)
		ret
	4$:                             ; a new one, or one that steps has not
		call	_gigantic_angel_object
	5$:                             ; the next one
		pop	hl
		pop	bc
		jr	2$
	__endasm;
}

/* The zone's step: act 2's scene until it is over, the arrows' cycle, the objects, and the boss while it is on */
void zone_gigantic_angel(void) __banked
{
	if (zone.scene != SCENE_OVER)
		gigantic_angel_scene();
	arrows_step();
	each_object();
	if (boss_on)
		gigantic_angel_boss();
}
