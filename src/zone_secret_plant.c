/* spa-gg: Secret Plant's own objects, ported from spa's zone_secret_plant.c and badniks.c (the names in the comments are spa's). zone_secret_plant()
   is their step: objects.c's calls it after the common objects'. */
#include "object_code.h"
#include "frames_secret_plant.h"
#include "object_2b.h"
#include "boss_code.h"

enum
{
	SPINY = 0x1E, WALL_SPINY, PLATFORM = 0x23, PLATFORM_X, CIRCLING, BLOCKS, SINKING = 0x28, VANISHING, BOOSTER, STREAM = 0x2D, ARCH,
	PIPE_COVER = 0x37, PIPE_MOUTH, SWINGING = 0x6E, SWINGING_X,
	SPINY_SHOT = ZONE_MADE, BLOCK_2, SINKING_2, COVER_HALVES, BOSS_PLATE, BOSS_SHOT
};

#define VANISH_KINDS 5                          /* and as many again for the rows in the water */

/* over zone_ram */
typedef struct
{
	uint8_t steps;                  /* GlobalTimer's low byte: the swinging platforms' */
	uint8_t cycle;                  /* LvlCycle1: the blocks' way round, F8h steps */
	uint8_t sink;                   /* the sinking blocks' step: 0 until he stands on one */
	uint8_t born;                   /* the last pair or row of blocks' number (their c) */
	uint8_t vanish_held[VANISH_KINDS * 2];      /* the vanishing platforms' frames' places in VRAM */
} ZoneRam;
#define zone (*(ZoneRam *)zone_ram)

extern int16_t water_level;

static const Box spiny_box = { -7, 0, 15, 17 }, wall_spiny_box = { -8, -7, 17, 15 }, spiny_shot_box = { -2, -2, 6, 6 },
                 platform_box = { -15, -7, 32, 16 };

/* as is_far, of the place it goes round */
static uint8_t is_place_far(int16_t x, int16_t y)
{
	return (uint16_t)(x - far_x) >= 288 || (uint16_t)(y - far_y) >= 280;
}

/* one of the second and later blocks of a pair or a row: b is their first one's place in objects, c its number */
static Object *make_second(Object *first, uint8_t type)
{
	Object *o = make(type, first->x, first->y);
	if (o)
	{
		o->b = first - objects;
		o->c = first->c;
		o->home = first->home;
		o->last_x = first->last_x;
	}
	return o;
}

/* 1 when a second block's first one (of that type) is gone: its place in objects is free, or another's, which has another number */
static uint8_t first_gone(const Object *o, uint8_t type)
{
	const Object *first = objects + o->b;
	return first->type != type || first->c != o->c;
}

/* a pair's or row's first block takes its number, 1 to 255 by turns: what its second ones know it by */
static void number_first(Object *o)
{
	if (!++zone.born)
		zone.born = 1;
	o->c = zone.born;
}

/* ---- the badniks ---- */

/* its shot, to the player's side: straight off a wall, up in an arc from the floor, down from the ceiling. The shot's home is its gravity */
static void spiny_shoot(Object *o, uint8_t right)
{
	Object *made;

	if (o->type == WALL_SPINY)
	{
		made = make(SPINY_SHOT, o->x, o->y);
		if (made)
		{
			made->speed_x = right ? 0x400 : -0x400;
			made->home = -0x30;
		}
	}
	else if (o->flip)                           /* 300h at 28h or 58h, down */
	{
		made = make(SPINY_SHOT, o->x, o->y - 0x0F);
		if (made)
		{
			made->speed_x = right ? 427 : -427;
			made->speed_y = -639;
			made->home = 0;
		}
	}
	else
	{
		made = make(SPINY_SHOT, o->x, o->y + 0x0F);
		if (made)
		{
			made->speed_x = right ? 0x180 : -0x180;
			made->speed_y = 0x500;
			made->home = -0x50;
		}
	}
}

/* Obj1E on the floor or the ceiling (its argument 3), Obj1F on a wall: it crawls its range each way; with the player near for a
   while it throws a shot. home: where from, timer: PauseTmr, a: ShotTmr, b: MoveRight, MoveDir, c: the steps left of its throw's frame */
static void spiny(Object *o)
{
	const uint8_t wall = o->type == WALL_SPINY;
	const Box *box = wall ? &wall_spiny_box : &spiny_box;
	int16_t d;
	int8_t gone_by;                             /* (it goes 48 pixels at most) */
	uint8_t right, near;

	if (o->timer)
		o->timer--;
	if (!o->timer)
	{
		gone_by = (wall ? (uint8_t)o->y : (uint8_t)o->x) - (uint8_t)o->home;
		if (!o->b)
			gone_by = -gone_by;
		if (gone_by > (int8_t)ARG(o, 1))
			o->b ^= 1;
		else if (wall)
		{
			o->speed_y = o->b ? 0x80 : -0x80;
			move_y(o);
		}
		else
		{
			o->speed_x = o->b ? 0x80 : -0x80;
			move_x(o);
		}
	}
	if (is_far(o) || badnik_hits(o, box, box))
		return;
	d = player.x - o->x;
	right = d >= 0;
	near = wall ? d > -0x40 && d < 0x40 : d > -0x30 && d < 0x30;
	if (near && !--o->a && (!wall || right == (o->flip != 0)))
	{
		spiny_shoot(o, right);
		o->timer = 0x1E;
		o->a = 0x50;
		o->c = 12;
		o->ani = 0;
	}
	if (o->c)
	{
		o->c--;
		show(o, wall ? FRAME_SpinyV_f2 : FRAME_SpinyH_f2);
		return;
	}
	if (++o->ani == 20)
		o->ani = 0;
	show(o, (wall ? FRAME_SpinyV_f0 : FRAME_SpinyH_f0) + (o->ani >= 10));
}

/* until it leaves the screen; home: its gravity */
static void spiny_shot(Object *o)
{
	o->speed_y += o->home;
	if (o->speed_y < -0x700)
		o->speed_y = -0x700;
	move_x(o);
	move_y(o);
	if ((uint16_t)(o->x - cam.pos_x + 0x10) >= 0xC0 || (uint16_t)(o->y - cam.pos_y + 0x10) >= 0xB8)
	{
		remove(o);
		return;
	}
	if (TOUCHED(o, &spiny_shot_box))
		objects_hurt();
	o->ani++;
	show(o, FRAME_Spiny_shot0 + (o->ani >> 2 & 1));
}

/* ---- the platforms ---- */

/* Obj_PltfrmMain: up and down, or left and right, between two places, three steps still at each end */
static void platform(Object *o)
{
	const uint8_t range = ARG(o, 4);            /* (16 or 32: a byte holds its way) */
	uint8_t at = o->type == PLATFORM_X ? (uint8_t)o->x : (uint8_t)o->y;
	at -= (uint8_t)o->home - range;
	if (o->timer)
		o->timer--;
	else if (range && (uint8_t)(at - 1) >= (uint8_t)(range * 2 - 1))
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
	show(o, FRAME_SPPlfrm);
	solid(o, &platform_box, 1);
}

/* CircPlat_Main: round its centre (last_x, home), its argument 2 away; a: its angle */
static void circling(Object *o)
{
	int16_t x, y;

	if (ARG(o, 1))
		o->a++;
	else
		o->a--;
	if (is_place_far(o->last_x, o->home))
		return;
	coll_sine(o->a, ARG(o, 2), &x, &y);
	o->x = o->last_x + x;
	o->y = o->home + y;
	show(o, FRAME_SPPlfrm);
	solid(o, &platform_box, 1);
}

/* Obj_OscMove: 32 pixels to each side of its place, a pixel a step, all of them by one timer */
static void swinging(Object *o)
{
	uint8_t at = zone.steps & 127;
	int16_t to;

	if (at >= 64)
		at = 127 - at;
	to = o->home;
	if (ARG(o, 1))
		to += 32 - at;
	else
		to += at - 32;
	if (o->type == SWINGING_X)
		o->x = to;
	else
		o->y = to;
	if (is_far(o))
		return;
	show(o, FRAME_SPPlfrm);
	solid(o, &platform_box, 1);
}

static const Box vanishing_box = { -7, 0, 24, 8 };

/* Obj29: a row of its argument 1 of platforms, 24 pixels apart, each 5 steps behind the one before; it holds in the first 30 of
   the 78 steps, then its tiles turn over. a: CycleFrame, b: VANISH_KINDS in the water, where its colours are others. The Game Gear shows
   8 sprites a line and each platform is 3: the row is drawn from one end and the other in turn, so that the ones left out are not always
   the same */
static void vanishing(Object *o)
{
	static const uint8_t frames[78] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3,
		4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 2, 2, 2, 1, 1, 1 };
	const int16_t x = o->x;
	uint8_t n = ARG(o, 1), phase, kind, back;

	if (++o->a == 78)
		o->a = 0;
	if (is_far(o) && is_place_far(x + 96, o->y))
		return;
	phase = o->a;
	back = zone.steps & 1;
	if (back)
	{
		o->x += (uint8_t)(n - 1) * 24;
		phase += 78 - (uint8_t)(n - 1) * 5;
		if (phase >= 78)
			phase -= 78;
	}
	do
	{
		kind = frames[phase] + o->b;
		o->held = zone.vanish_held[kind];
		show(o, o->b ? FRAME_AniFrmWet_f0 - VANISH_KINDS + kind : FRAME_AniFrm_f0 + kind);
		zone.vanish_held[kind] = o->held;
		if (phase < 30)
			solid(o, &vanishing_box, 0x0F);
		if (back)
		{
			o->x -= 24;
			phase += 5;
			if (phase >= 78)
				phase -= 78;
		}
		else
		{
			o->x += 24;
			if (phase < 5)
				phase += 78;
			phase -= 5;
		}
	} while (--n);
	o->x = x;
}

/* ---- the blocks ---- */

static const Box block_box = { -11, -13, 24, 28 };

/* Obj26: two blocks go round a square of 48x56, one opposite the other, about their centre (last_x, home); a: PathPhase. The first
   one steps both (d: the second's place in objects, OBJECTS without one) */
static void blocks(Object *o)
{
	uint8_t at;
	int8_t x, y;
	int16_t to_x, to_y;

	if (is_place_far(o->last_x, o->home))
		return;
	at = zone.cycle + o->a;
	if (at < o->a || at >= 0xF8)                /* (the sum is a byte: F8h more is 8 less) */
		at += 8;
	if (o->arg[0])
		at = 247 - at;
	/* Obj26_Stages; the second's are the first's turned over, a pixel off where spa rounds down */
	if (at < 124)
	{
		x = 24;
		y = -28;
		if (at < 10)
			y = 28;
		else if (at < 66)
			y = 36 - at;
		else if (at >= 76)
			x = 98 - at;
	}
	else
	{
		x = -24;
		y = -28;
		if (at >= 190)
		{
			y = 28;
			if (at >= 200)
				x = at - 224;
		}
		else if (at >= 134)
			y = at - 162;
	}
	o->x = o->last_x + x;
	o->y = o->home + y;
	show(o, FRAME_SPBlockL);
	solid(o, &block_box, 0x0F);
	if (o->d == OBJECTS)
		return;
	x = -x;
	if (at >= 76 && at < 200)
		x--;
	y = -y;
	if (at >= 10 && at < 134)
		y--;
	at = o->d;
	to_x = o->last_x + x;
	to_y = o->home + y;
	o = objects + at;
	o->x = to_x;
	o->y = to_y;
	show(o, FRAME_SPBlockL);
	solid(o, &block_box, 0x0F);
}

static const Box small_box = { -7, -7, 16, 16 };

/* Obj28: four blocks in a row; 10 steps after he stands on one they sink for 53, each its place in the row (a) deeper than the one
   before: steps down. All of them go by zone.sink, which zone_secret_plant counts */
static void sinking(Object *o)
{
	if (o->type == SINKING_2 && first_gone(o, SINKING))
	{
		remove(o);
		return;
	}
	if (is_far(o))
		return;
	if (!zone.sink)
	{
		if (player.stand_obj && stand_at == &o->x)
			zone.sink = 1;
	}
	else if (zone.sink >= 12)
	{
		if (zone.sink < 64)
			move_y(o);
		else
			o->y = o->home - 16 - (o->a << 4);
	}
	show(o, FRAME_SPBlockS);
	solid(o, &small_box, zone.sink > (o->a ? 11 : 0) ? 9 : 0x0F);
}

/* ---- the bullets ---- */

static const Box bullet_box = { 1, -7, 8, 8 };

/* Obj2D: a stream of bullets 6 pixels apart, up to 6, that goes 96 pixels down (up with its argument 3) and in again. state 0:
   it grows, 1: it is pulled in; a: BulletCnt, timer: DelayTmr, last_x: SegDist, last_y: EndY */
static void stream(Object *o)
{
	const uint8_t up = ARG(o, 3);
	uint8_t n, pulls = o->state, ends;
	int8_t step, dy;
	Box box;

	if (is_far(o))
		return;
	if (!pulls && o->timer)
	{
		o->timer--;
		return;
	}
	o->last_x -= ARG(o, 1) | ARG(o, 2) << 8;
	if (o->last_x <= 0)
	{
		o->last_x += 0x600;
		if (!pulls)
		{
			if (o->a != 6)
				o->a++;
		}
		else if (o->a)
			o->a--;
		else
			pulls = 0;                          /* (Obj2D_Pull goes to Obj2D_Shoot) */
	}
	step = (up != 0) != (pulls != 0) ? -6 : 6;
	ends = up ? o->y >= o->last_y : o->y <= o->last_y;
	if (o->a)
	{
		for (n = o->a, dy = 0; n; n--)
		{
			dy += step;
			show_at(o, FRAME_SPBullet, dy, &o->held);
		}
		box.x = 1;
		box.w = 8;
		box.h = 2 + 6 * o->a;
		box.y = step > 0 ? -1 : -5 - box.h;
		if (TOUCHED(o, &box))
			objects_hurt();
	}
	if (ends)
	{
		if (!pulls)
		{
			o->y += up ? -0x2A : 0x2A;
			o->state = 1;
		}
		else
		{
			o->y = o->home;
			o->state = 0;
			o->timer = 0x3C;
		}
	}
	move_y(o);
}

/* Obj2E: 6 bullets a pixel apart along an arch of 48 pixels, 60 steps (two seconds) from one time to the next. timer: WaitTmr,
   last_x: HomeX. Where they are nearly level most are hidden by the others: only the ones 4 lines apart are drawn, and the first */
static void arch(Object *o)
{
	static const uint8_t heights[49] = {        /* Obj2E_ArchY */
		0, 9, 18, 27, 36, 45, 52, 57, 62, 64, 67, 70, 73, 75, 77, 79, 81, 82, 83, 84, 84, 85, 85, 85, 85,
		85, 85, 85, 84, 84, 83, 82, 81, 79, 77, 75, 73, 70, 67, 64, 62, 57, 52, 45, 36, 27, 18, 9, 0 };
	const uint8_t right = ARG(o, 3);
	int16_t at;
	uint8_t n, along, height, last = 0xF0;

	if (is_far(o))
		return;
	if (o->timer && --o->timer)
		return;
	move_x(o);
	along = right ? o->x - o->last_x : o->last_x - o->x;
	if (along >= 48 + 6)
	{
		o->x = o->last_x;
		o->timer = 0x3C;
		return;
	}
	at = o->x;
	for (n = 6; n; n--)
	{
		if (along <= 48)
		{
			height = heights[along];
			if ((uint8_t)(height - last + 3) >= 7)
			{
				last = height;
				o->x = right ? o->last_x + along : o->last_x - along;
				o->y = o->home + height;
				if (TOUCHED(o, &bullet_box))
					objects_hurt();
				show(o, FRAME_SPBullet);
			}
		}
		if (!along)
			break;
		along--;
	}
	o->x = at;
	o->y = o->home;
}

/* ---- the booster and the pipes ---- */

/* Obj2A: touched on the ground, it sends him off at full speed, to the left with its argument 1; its two frames by turns, a step each */
static void booster(Object *o)
{
	static const Box box = { -12, -8, 24, 4 };
	if (is_far(o))
		return;
	if (!(player.flags & 2) && TOUCHED(o, &box))
	{
		OBJECT_SOUND(0x97);
		player_boost(ARG(o, 1));
	}
	o->ani ^= 1;
	show(o, FRAME_Obj2A_Loop_f0 + o->ani);
}

/* Obj37: a pipe's cover, solid but for a player that rolls onto it from the air: he breaks it and goes in (state 1: Obj14's path
   entry) */
static void pipe_cover(Object *o)
{
	static const Box body = { -10, 0, 22, 12 }, entry = { -11, -16, 24, 20 };
	Object *halves;

	if (is_far(o))
		return;
	if (!o->state)
	{
		if (!ATTACKED(o, &body))
		{
			show_at(o, FRAME_SPPipe_f0, 0, &o->held);
			show_at(o, FRAME_SPPipe_f1, 0, &o->held2);
			if (!attacks || player.atk_box == 0x39C206UL || !(player.flags & 2))    /* (39C206h: the invincible one's box, no attack) */
				solid(o, &body, 0x0D);
			return;
		}
		player.flags |= 8;                      /* PlrSetRebound */
		OBJECT_SOUND(0x98);
		halves = make(COVER_HALVES, o->x, o->y);
		if (halves)
		{
			halves->home = o->x;
			halves->speed_x = 0x280;
			halves->speed_y = 0x400;
			halves->held = o->held;
			halves->held2 = o->held2;
		}
		o->y -= 0x10;
		o->state = 1;
		o->timer = 0;
	}
	if (o->timer)
		o->timer--;
	else if (TOUCHED(o, &entry) && player_path((ARG(o, 1) | ARG(o, 2) << 8) * 4 + PATHS_AT, 2, ARG(o, 4)))
		o->timer = 0x3C;
}

/* Obj37_DebrisFly: a cover's two halves, one object: x is the right one's, and the left one is as far on the other side of home (CenterX).
   Until they are under the screen */
static void cover_halves(Object *o)
{
	int16_t at;
	if ((uint16_t)(o->y - cam.pos_y + 0x10) >= 0xB8)
	{
		remove(o);
		return;
	}
	move_x(o);
	move_y(o);
	o->speed_y -= 0x80;
	show_at(o, FRAME_SPPipe_f1, 0, &o->held2);
	at = o->x;
	o->x = (o->home << 1) - at;
	show_at(o, FRAME_SPPipe_f0, 0, &o->held);
	o->x = at;
}

/* Obj38: a pipe's end: its lid opens as he comes out; with its argument 1 it is a spring too. state: TouchState (1 the lid, 2 the
   spring) */
static void pipe_mouth(Object *o)
{
	static const Box lid = { -10, -28, 22, 16 }, body = { -10, -1, 22, 9 }, top = { -7, 10, 16, 9 };
	const uint8_t springs = ARG(o, 1);
	uint8_t frame;

	if (is_far(o))
		return;
	if (!o->state)
	{
		if (springs && TOUCHED(o, &top) && !death_mode && player_spring(2, 1))
		{
			o->state = 2;
			o->ani = 0;
			OBJECT_SOUND(0x95);
		}
		if (TOUCHED(o, &lid))
		{
			o->state = 1;
			o->ani = 0;
		}
		solid(o, &body, springs ? 0x0C : 0x0D);
	}
	frame = springs ? FRAME_SPPipeEnd_f3 : FRAME_SPPipeEnd_f0;
	if (o->state)
	{
		if (o->state == 1)
		{
			frame += o->ani >= 2 && o->ani < 17 ? 2 : 1;
			if (o->ani == 18)
				o->state = 0;
		}
		else
		{
			if (o->ani < 2)
				frame = FRAME_SPPipeEnd_f6;
			else if (o->ani >= 4)
				frame = FRAME_SPPipeEnd_f7;
			if (o->ani == 13)
				o->state = 0;
		}
		o->ani++;
	}
	show(o, frame);
}

/* ---- act 2's boss (Obj12, then spa's Boss1_*): Eggman's round machine stays in the air in the arena's middle, two spiked
   platforms go round it like a pendulum under the player's weight, and it throws bursts of three shots at him ---- */

enum { TOUCH, WAIT, FLY_IN, WAIT_LAUGH, START, FIGHT, FALL, BEATEN, STILL, HOLD, RISE, FLEE, GONE };    /* the trigger's state */
enum { NO_FACE, LAUGH, HURT, LOST };
#define SWAY_STEPS 5
#define RADIUS 0x40

/* over zone_ram, after the zone's; boss_code.h's are at the end */
typedef struct
{
	Object *at, *plate[2];          /* the boss's and its platforms' (0: not there) */
	int16_t was_max_y;              /* the camera's limit, back at the end */
	int16_t stop_y;                 /* StopY: it sways around it */
	uint8_t sway, sway_timer;
	uint8_t mode;                   /* BossMode: 3, 0Bh (5 hits left or fewer), 0Ch (2, or a minute later: its shots are fast) */
	uint8_t shots, shot_delay;      /* ShotsLeft, ShotDelay */
	uint16_t age;                   /* the fight's steps */
	uint8_t out;                    /* how far out the platforms are, to RADIUS: then they swing, and can hurt from the fight's start */
	uint16_t angle;                 /* the first platform's; the second one is opposite */
	int16_t speed;                  /* SwingSpeed */
	uint8_t face, face_step;
} BossRam;
#define fight (*(BossRam *)(zone_ram + sizeof(ZoneRam)))

static const Box boss_body = { -13, 10, 28, 14 }, boss_whole = { -17, -14, 36, 34 },
                 plate_box = { -16, -5, 32, 14 }, plate_spikes = { -13, -7, 26, 8 }, boss_shot_box = { -2, -3, 6, 6 };

/* Eggman's face from this step on (NO_FACE to LOST), from its first frame */
static void face(uint8_t to)
{
	fight.face = to;
	fight.face_step = 0;
}

/* what hurts him makes Eggman laugh */
static void boss_hurts(void)
{
	if (objects_hurt())
		face(LAUGH);
}

/* Boss1_Load, Boss1_Init */
static void boss_start(Object *o)
{
	destroy(o);                                 /* (off the list: no distance takes it away) */
	boss_begin(o->x - 0x78, o->x - 0x28);
	plr_screen_y1 = 0x6E;
	fight.was_max_y = cam.max_y;
	fight.at = o;
	fight.plate[0] = fight.plate[1] = 0;
	o->home = o->x;
	o->x += 0xA0;
	o->y += 0x47;
	fight.stop_y = o->y;
	fight.sway = 0;
	fight.sway_timer = SWAY_STEPS;
	fight.mode = 1;
	fight.age = fight.angle = 0;
	fight.speed = 0;
	fight.out = 0;
	fight.face = NO_FACE;
	o->timer = 0x3C;
	o->state = WAIT;
}

/* Boss1_PltfmLoad, Boss1_Pltfm2Ld */
static void make_plates(const Object *o)
{
	uint8_t n;
	for (n = 0; n < 2; n++)
		fight.plate[n] = make(BOSS_PLATE, o->home, fight.stop_y);
	OBJECT_SOUND(0xB0);
}

/* Boss1_PltfmSwng and Boss1_PltfmOpp: a pendulum under the weight on it; with nobody on them they come back to the sides */
static void swing(const Object *o)
{
	const int16_t *on = player.stand_obj ? stand_at : 0;
	uint8_t old = fight.angle >> 8, to, bias = 0;
	int16_t x, y;

	if (on == &fight.plate[1]->x)
	{
		old += 0x80;
		bias = 0x40;
	}
	else if (on == &fight.plate[0]->x)
		bias = 0x40;
	to = bias ? old + 0x40 : old ^ (uint8_t)(old + 0x40) & 0x80;
	fight.speed += (int8_t)-to >> 1;
	if (fight.speed < -0x600)
		fight.speed = -0x600;
	else if (fight.speed > 0x600)
		fight.speed = 0x600;
	to = fight.angle >> 8;
	fight.angle += fight.speed;
	if (((uint8_t)(to + bias) ^ (uint8_t)((fight.angle >> 8) + bias)) & 0x80)      /* past the middle: a quarter slower */
	{
		x = fight.speed >> 1;
		fight.speed = x + (x >> 1);
	}
	if ((uint8_t)(fight.angle >> 8) == to)      /* (at rest) */
		return;
	coll_sine(fight.angle >> 8, RADIUS, &x, &y);
	fight.plate[0]->x = o->home + x;
	fight.plate[0]->y = fight.stop_y + y;
	fight.plate[1]->x = o->home - x;
	fight.plate[1]->y = fight.stop_y - y;
}

/* the platforms' step (o: the boss): they come out of the arena's middle a pixel a step, to RADIUS, then swing; their spikes hurt only
   in the fight. Once it is beaten they fall, each until it is 64 pixels under the screen */
static void step_plates(const Object *o)
{
	uint8_t n;
	Object *p;

	if (o->state >= FALL)                       /* Boss1_PltfmFall */
	{
		for (n = 0; n < 2; n++)
		{
			p = fight.plate[n];
			if (!p)
				continue;
			move_y(p);
			p->speed_y -= 0x40;
			if ((uint16_t)(p->y - cam.pos_y + 0x40) >= 0x118)
			{
				p->type = 0;
				fight.plate[n] = 0;
			}
		}
		return;
	}
	if (!fight.plate[0] || !fight.plate[1])
		return;
	if (fight.out < RADIUS)                     /* Boss1_PltfmOut */
	{
		fight.out++;
		fight.plate[0]->x++;
		fight.plate[1]->x--;
		return;
	}
	swing(o);
	for (n = 0; n < 2; n++)
	{
		p = fight.plate[n];
		if (o->state == FIGHT && TOUCHED(p, &plate_spikes))
			boss_hurts();
		solid(p, &plate_box, 0x0D);
	}
}

/* ShotInitAngle, ShotMove */
static void boss_shoot(const Object *o)
{
	Object *made = make(BOSS_SHOT, o->x, o->y);
	if (made)
		coll_sine(coll_atan(player.x - o->x, player.y - o->y), fight.mode == 0x0C ? 0x200 : 0x100, &made->speed_x, &made->speed_y);
	OBJECT_SOUND(0xBD);
}

/* a shot of the boss's, straight on until it is 64 pixels off the screen */
static void boss_shot(Object *o)
{
	move_x(o);
	move_y(o);
	if ((uint16_t)(o->x - cam.pos_x + 0x40) >= 0x120 || (uint16_t)(o->y - cam.pos_y + 0x40) >= 0x118)
	{
		o->type = 0;
		return;
	}
	if (TOUCHED(o, &boss_shot_box))
		boss_hurts();
	if (o->ani++ & 2)                           /* (each frame's place kept: looking for it is 3,000 cycles) */
		show_at(o, FRAME_SPBossShot_1, 0, &o->held2);
	else
		show_at(o, FRAME_SPBossShot_0, 0, &o->held);
}

/* Boss1_Main: 1 when it is beaten */
static uint8_t boss_fight(Object *o)
{
	const uint8_t hit = boss_hit(o, &boss_body);
	int16_t speed_x, speed_y;

	if (hit == 2)
	{
		OBJECT_SOUND(0x8A);
		return 1;
	}
	if (hit)
	{
		face(HURT);
		if (fight.mode < 0x0C && keep->hits <= 5)
			fight.mode = keep->hits <= 2 && fight.shots == 3 ? 0x0C : 0x0B;
	}
	else if (!attacks && TOUCHED(o, &boss_body))
		boss_hurts();
	else if (TOUCHED(o, &boss_whole))           /* it throws him off */
	{
		coll_sine(coll_atan(player.x - o->x, player.y - o->y), 0x600, &speed_x, &speed_y);
		player.speed_x = speed_x;
		player.speed_y = speed_y;
	}
	if (!--fight.shot_delay)
	{
		if (--fight.shots)
			fight.shot_delay = 0x0A;
		else
		{
			fight.shots = 3;
			if (keep->hits <= 2)
				fight.mode = 0x0C;
			fight.shot_delay = fight.mode < 0x0B ? 0x96 : 0x5A;
		}
		boss_shoot(o);
	}
	if (fight.age < 0x708)
		fight.age++;
	else
		fight.mode = 0x0C;
	return 0;
}

/* Boss1_Update's sway */
static void boss_sway(Object *o)
{
	static const int8_t sway[8] = { 0, 1, 2, 1, 0, -1, -2, -1 };
	if (!--fight.sway_timer)
	{
		fight.sway_timer = SWAY_STEPS;
		fight.sway = (fight.sway + 1) & 7;
	}
	o->y = fight.stop_y + sway[fight.sway];
}

/* the BOSS object's step, by its state: the trigger (TOUCH) until he touches it, then the boss from its entry to its escape (GONE).
   home: the X of the arena's middle, timer: the steps left of the state */
static void boss(Object *o)
{
	int16_t dx, dy;

	if (o->state == TOUCH)
	{
		dx = player.x - o->x;
		dy = player.y - o->y;
		if (death_mode || dx < -17 || dx > 17 || dy < -15 || dy > 163)      /* Obj12_WallBox */
			return;
		boss_start(o);
	}
	boss_limits();
	cam.max_y = cam.pos_y - 4 > fight.stop_y - 0x2F ? cam.pos_y - 4 : fight.stop_y - 0x2F;     /* DoBossCam_Y: the arena's top */
	switch (o->state)
	{
	case WAIT:
		if (--o->timer)
			return;
		OBJECT_SOUND(0xAD);
		o->state = FLY_IN;
		/* fallthrough */
	case FLY_IN:
		o->x -= 3;
		if (o->x <= o->home)
		{
			o->x = o->home;
			make_plates(o);
			o->timer = 0x14;
			o->state = WAIT_LAUGH;
		}
		break;
	case WAIT_LAUGH:
		if (!--o->timer)
		{
			face(LAUGH);
			o->timer = 0x2E;
			o->state = START;
		}
		break;
	case START:
		if (--o->timer)
			break;
		fight.mode = 3;
		fight.shots = 3;
		fight.shot_delay = 0x1E;
		o->state = FIGHT;
		/* fallthrough */
	case FIGHT:
		if (!boss_fight(o))
			break;
		if (player.invinc_tmr < 0x78)           /* Boss1_Defeated */
			player.invinc_tmr = 0x78;
		sound_song = SOUND_NO_SONG;
		face(LOST);
		keep->invulnerable = 0;                 /* (no blinking: the last frame stays until this one is in VRAM) */
		o->speed_y = 0x200;
		fight.stop_y -= 0x36;
		o->timer = 0x3C;
		o->state = FALL;
		/* fallthrough */
	case FALL:
		o->timer--;
		move_y(o);
		o->speed_y -= 0x80;
		if (o->y <= fight.stop_y)
		{
			o->timer = 0x4B;
			o->state = BEATEN;
		}
		goto booms;
	case BEATEN:
		if (!--o->timer)
		{
			o->timer = 0x19;
			o->state = STILL;
		}
booms:
		if (!(o->timer & 3))
			boss_boom(o->x, o->y);
		break;
	case STILL:                                 /* then the escape */
		if (--o->timer)
			break;
		o->y -= 0x10;
		o->flip = 0x80;
		o->timer = 0x14;
		o->state = HOLD;
		break;
	case HOLD:                                  /* BossEscapeHold to BossEscapeEnd */
		if (--o->timer)
			break;
		OBJECT_SOUND(0xB9);
		o->timer = 0x1E;
		o->state = RISE;
		break;
	case RISE:
		o->y += 2;
		if (!--o->timer)
			o->state = FLEE;
		break;
	case FLEE:
		o->x += 5;
		o->y += (uint8_t)o->x & 1;
		if ((uint16_t)(o->x - cam.pos_x + 0x40) >= 0x120)
		{
			o->timer = 0x14;
			o->state = GONE;
		}
		break;
	case GONE:
		if (!--o->timer)
		{
			cam.max_y = fight.was_max_y;
			boss_end();
			cam_two_way_x = 0;              /* Boss1_EndCamX */
			o->type = 0;
		}
		return;
	}
	if (o->state < FALL)
		boss_sway(o);
	step_plates(o);
}

/* the boss and its platforms, after all the others: spa's explosions and shots go over the body, which it has on a plane. The body
   is 5 sprites wide and a platform 4: at its sides they are more than the 8 of a line, and each one is the first in its turn */
static void show_boss(void)
{
	Object *o = fight.at;
	const uint8_t body_first = zone.steps >> (keep->invulnerable != 0) & 1;    /* (in twos while it flashes, every other step) */
	uint8_t n, frame = FRAME_SPBoss_0;

	if (o->state >= HOLD)
	{
		if (o->state != GONE)
			show(o, FRAME_SPEscape);
		return;
	}
	if (o->state == WAIT)
		return;
	switch (fight.face)
	{
	case LAUGH:
		frame = fight.face_step & 4 ? FRAME_SPBoss_2 : FRAME_SPBoss_1;
		if ((++fight.face_step & 3) == 3)       /* three steps each, 12 times */
			fight.face_step++;
		if (fight.face_step == 12 * 4)
			fight.face = NO_FACE;
		break;
	case HURT:
		frame = FRAME_SPBoss_3;
		if (++fight.face_step == 15)
			fight.face = NO_FACE;
		break;
	case LOST:
		frame = FRAME_SPBoss_4;
		break;
	}
	frame = boss_flash(frame, fight.face == HURT ? FRAME_SPBossHit_1 : FRAME_SPBossHit_0, 0);
	if (body_first)
		show(o, frame);
	for (n = 0; n < 2; n++)
		if (fight.plate[n ^ body_first])
			show(fight.plate[n ^ body_first], FRAME_SPBossPlate_0 + (n ^ body_first));
	if (!body_first)
		show(o, frame);
}

/* ---- the step ---- */

/* an object the list brought in: its first state */
static void start(Object *o)
{
	Object *made;
	uint8_t n;

	switch (o->type)
	{
	case SPINY:
		o->home = o->x;
		o->timer = 0x1E;
		o->a = 0x50;
		if (ARG(o, 3) & 1)
			o->flip = 0x40;
		break;
	case WALL_SPINY:
		o->a = 0x0A;
		if (ARG(o, 3) & 1)
			o->flip = 0x80;
		break;
	case PLATFORM_X:
		o->home = o->x;
		/* fallthrough */
	case PLATFORM:
		o->speed_y = ARG(o, 1) | ARG(o, 2) << 8;
		if (ARG(o, 3))
			o->speed_y = -o->speed_y;
		if (!ARG(o, 4))
			o->speed_y = 0;
		if (o->type == PLATFORM_X)
		{
			o->speed_x = o->speed_y;
			o->speed_y = 0;
		}
		break;
	case CIRCLING:
		o->last_x = o->x;
		o->a = ARG(o, 3);
		break;
	case SWINGING_X:
		o->home = o->x;
		/* fallthrough */
	case SWINGING:
		break;
	case VANISHING:
		if (water_level && o->y <= water_level)
			o->b = VANISH_KINDS;
		for (n = 0; n < VANISH_KINDS * 2; n++)
			zone.vanish_held[n] = SPRITE_NONE;
		break;
	case BLOCKS:
		number_first(o);
		o->last_x = o->x - 4;
		o->a = ARG(o, 3) * 0x3E;
		made = make_second(o, BLOCK_2);
		o->d = made ? made - objects : OBJECTS;
		break;
	case SINKING:
		number_first(o);
		zone.sink = 0;
		o->speed_y = -0x4C;
		for (n = 1; n < 4; n++)
		{
			made = make_second(o, SINKING_2);
			if (!made)
				break;
			made->a = n;
			made->x += ARG(o, 1) ? -(n << 4) : n << 4;
			made->speed_y = -0x4C - 0x4C * n;
		}
		break;
	case TIMED_DOOR:
		timed_door_start(o);
		break;
	case STREAM:
		o->speed_y = ARG(o, 1) | ARG(o, 2) << 8;
		o->last_y = o->y + 0x60;
		if (!ARG(o, 3))
		{
			o->speed_y = -o->speed_y;
			o->last_y = o->y - 0x60;
		}
		o->last_x = 0x600;
		o->timer = ARG(o, 4);
		break;
	case ARCH:
		o->last_x = o->x;
		o->speed_x = ARG(o, 1) | ARG(o, 2) << 8;
		if (!ARG(o, 3))
			o->speed_x = -o->speed_x;
		o->timer = 0x3C;
		break;
	case ONE_WAY_DOOR:
	case BOOSTER:
	case PIPE_COVER:
	case PIPE_MOUTH:
	case BOSS:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

/* a step of one of the zone's objects, started first if the list has just brought it in: step_all calls it. (The boss's platforms have
   none here: step_plates moves them) */
static void step_one(Object *o)
{
	if (o->state == FRESH)
	{
		o->state = 0;
		start(o);
	}
	switch (o->type)
	{
	case SPINY:
	case WALL_SPINY:
		spiny(o);
		break;
	case PLATFORM:
	case PLATFORM_X:
		platform(o);
		break;
	case CIRCLING:
		circling(o);
		break;
	case BLOCKS:
		blocks(o);
		break;
	case BLOCK_2:
		if (first_gone(o, BLOCKS))
			remove(o);
		break;
	case SINKING:
	case SINKING_2:
		sinking(o);
		break;
	case VANISHING:
		vanishing(o);
		break;
	case BOOSTER:
		booster(o);
		break;
	case TIMED_DOOR:
		timed_door(o);
		break;
	case ONE_WAY_DOOR:
		one_way_door(o);
		break;
	case STREAM:
		stream(o);
		break;
	case ARCH:
		arch(o);
		break;
	case PIPE_COVER:
		pipe_cover(o);
		break;
	case PIPE_MOUTH:
		pipe_mouth(o);
		break;
	case SWINGING:
	case SWINGING_X:
		swinging(o);
		break;
	case SPINY_SHOT:
		spiny_shot(o);
		break;
	case COVER_HALVES:
		cover_halves(o);
		break;
	case BOSS:
		boss(o);
		break;
	case BOSS_SHOT:
		boss_shot(o);
		break;
	case BOSS_BOOM:
		boss_boom_step(o);
		break;
	}
}

/* step_one of each object in play that is a zone's (IS_ZONE): in C the loop alone was 6,000 cycles */
static void step_all(void) __naked
{
	__asm
	ld	hl, #_objects           ; HL: the object
	ld	b, #OBJECTS             ; B: the ones left
1$:
	ld	a, (hl)                 ; its type: is it one of the zone?
	cp	a, #ZONE_FIRST
	jr	C, 3$
	cp	a, #0x80                ; SPARKLE: from here they are the common ones made in play
	jr	C, 2$
	cp	a, #0x90                ; ZONE_MADE: and from here the ones the zone makes
	jr	NC, 2$
3$:
	cp	a, #0x12                ; BOSS: under ZONE_FIRST, but the zone has it too
	jr	NZ, 4$
2$:
	push	hl                      ; its step, with the object in HL
	push	bc
	call	_step_one
	pop	bc
	pop	hl
4$:
	ld	de, #32                 ; the next one: an object has 32 bytes
	add	hl, de
	djnz	1$
	ret
	__endasm;
}

/* the zone's step: its counters, its objects, and the boss's sprites after all the others' */
void zone_secret_plant(void) __banked
{
	zone.steps++;
	if (++zone.cycle == 0xF8)                   /* SP_StepCounters */
		zone.cycle = 0;
	if (zone.sink && zone.sink < 64)
		zone.sink++;
	step_all();
	if (boss_on)
	{
		show_boss();
		boss_rings();
	}
}
