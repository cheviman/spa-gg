/* spa-gg: the act's objects, ported from spa's objects.c, objects_common.c, badniks.c, neo_south_island.c and
   player_status.c (the names in the comments are spa's). They are in a code bank of their own with their tables.

   tools/pack_objects.py gives the act's list by cells of 192x192 pixels: the 3x3 around the screen's centre are in play
   (spa's loader). An object is stepped and drawn in one pass, after the player; the solid ones leave their boxes in
   collision.c's push_boxes, which the player's next step runs into. Points are the level's, Y bottom-up; a hit box is
   (x, y, width, height) from the object's point, turned over by its flips. */
#include "objects.h"
#include "sound.h"
#define TARGET_GG
#include "SMSlib.h"
#include "boss.h"
#include "camera.h"
#include "collision.h"
#include "game.h"
#include "goal.h"
#include "level.h"
#include "level_data.h"
#include "object_sprites.h"
#include "player.h"
#include "sprites.h"

#define OBJECTS 20                  /* in play at once */
#define NO_SLOT 0xFF                /* made in play: not in the act's list */

/* what the act's list has by its type, spa's numbers; the ones made in play after them */
enum
{
	SPIKES_BTM = 0x01, SPIKES_TOP, PATH_SWAP, SPRING_U, SPRING_D, SPRING_L, SPRING_LU2 = 0x08, SPRING_RU, SPRING_LU, SPRING_RU2,
	ITEM, PUZZLE, LAMP_POST, SIGNPOST, CAPSULE, BOSS = 0x12,
	RAMP = 0x14, RAMP_END, PIPE, PIPE_END, PLATFORM, WIDE_PLATFORM, PLATFORM_X, WIDE_PLATFORM_X, WALL, COCONUTS = 0x1D, CHOPPER = 0x20, BUZZER, CORKSCREW, FALLING = 0x27,
	SPARKLE, LOST_RING, BOOM, FLICKY, ICON, SHELL, NUT, SHOT, DEBRIS
};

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

static Object objects[OBJECTS];
static uint8_t gone[ACT_MAX_OBJECTS];           /* 1: in play, 2: destroyed for the act; 4 for each block gone of a wall */
static uint8_t block_x, block_y;                /* the screen centre's cell; block_x FFh: none yet */
static int16_t block_left, block_bottom;        /* and its corner */
static uint8_t recheck;                         /* an object found no room: look again next step */
static uint8_t random_state;
static uint8_t lamp_passed;                     /* the last lamppost's number and one more, 0 none (lampPostID) */
uint8_t act_cleared;

static int8_t plr_bottom, plr_top;              /* the player's body box from its point: its X is -7 to 7 */
static int8_t atk_bottom, atk_top;              /* its attack box's (attacks set) */
static uint8_t has_body, attacks;
static int16_t near_x, near_y;                  /* the player's place, less 64 */
static int16_t far_x, far_y;                    /* the camera's, less 64 */

static uint8_t random_byte(void)
{
	random_state = random_state * 5 + 0x35 + (uint8_t)player.x;
	return random_state ^ random_state >> 3;
}

/* ---- the list ---- */

static Object *make(uint8_t type, int16_t x, int16_t y)
{
	Object *o = objects;
	uint8_t n;
	for (n = OBJECTS; n; n--, o++)
		if (!o->type)
		{
			o->type = type;
			o->slot = NO_SLOT;
			o->state = o->timer = o->ani = o->flip = 0;
			o->x = x;
			o->y = y;
			o->x_frac = o->y_frac = 0;
			o->speed_x = o->speed_y = 0;
			o->a = o->b = o->c = o->d = 0;
			o->held = o->held2 = SPRITE_NONE;
			return o;
		}
	return 0;
}

static void remove(Object *o)
{
	if (o->slot != NO_SLOT)
		gone[o->slot] &= ~1;
	o->type = 0;
}

/* SomeObjDestruct: it does not come back */
static void destroy(Object *o)
{
	if (o->slot != NO_SLOT)
	{
		gone[o->slot] = 2;
		o->slot = NO_SLOT;
	}
}

static uint8_t is_ported(uint8_t type);
static void next_block(Object *o);

static void load(uint8_t slot)
{
	const uint8_t *def = act_objects + slot * 10;
	uint8_t type = def[0];
	Object *o;

	if (def[1] == 1 && option_easy)
		return;
	if (type > FALLING || !is_ported(type))
		return;                                 /* not ported yet */
	o = make(type, def[2] | def[3] << 8, def[4] | def[5] << 8);
	if (!o)
	{
		recheck = 1;
		return;
	}
	gone[slot] |= 1;
	o->slot = slot;
	o->arg[0] = def[6];
	o->arg[1] = def[7];
	o->arg[2] = def[8];
	o->arg[3] = def[9];
	o->home = o->y;
	o->last_x = player.x;
	o->last_y = player.y;
	switch (type)
	{
	case SPIKES_TOP:
		o->flip = 0x40;
		/* fallthrough */
	case SPIKES_BTM:
		o->a = ARG(o, 1);
		if ((uint8_t)(o->a - 1) >= 8)
			o->a = 1;
		o->b = ARG(o, 2);                       /* its solid sides */
		if (o->b)
			o->b = o->b == 1 ? 0x0C : o->b == 2 ? 4 : 8;
		break;
	case PATH_SWAP:
		o->home = ARG(o, 1) | ARG(o, 2) << 8;   /* its other Y */
		break;
	case SPRING_D:
		o->flip = 0x40;
		break;
	case SPRING_RU:
	case SPRING_RU2:
		o->flip = 0x80;
		break;
	case ITEM:
		o->a = ARG(o, 1);
		break;
	case LAMP_POST:
		o->state = ARG(o, 1) < lamp_passed ? 2 : 0;
		break;
	case RAMP_END:
	case PIPE_END:
		o->flip = 0x40;
		o->a = 0x80;                            /* the path from its end */
		/* fallthrough */
	case RAMP:
	case PIPE:
		o->a |= type >= PIPE;                   /* 0: he runs, 1: he rolls */
		break;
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
		if (type >= PLATFORM_X)
		{
			o->speed_x = o->speed_y;
			o->speed_y = 0;
		}
		break;
	case WALL:
		o->b = ARG(o, 1) ? ARG(o, 1) : 1;       /* BlocksLeft */
		for (o->a = gone[slot] >> 2; o->a; o->a--)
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
	}
}

/* the cell of the screen's centre; the ones around it are brought in, the objects out of them taken away */
static void bring(void)
{
	const int16_t x = cam.pos_x + 0x50, y = cam.pos_y + 0x4C;
	uint8_t column, row, first, last, n, moved = recheck;
	Object *o;

	if (block_x == 0xFF)
	{
		block_x = block_y = 0;
		block_left = block_bottom = 0;
		moved = 1;
	}
	while (x < block_left) { block_left -= 192; block_x--; moved = 1; }
	while (x >= block_left + 192) { block_left += 192; block_x++; moved = 1; }
	while (y < block_bottom) { block_bottom -= 192; block_y--; moved = 1; }
	while (y >= block_bottom + 192) { block_bottom += 192; block_y++; moved = 1; }
	if (!moved)
		return;
	recheck = 0;
	SMS_mapROMBank(act_bank);
	for (o = objects, n = OBJECTS; n; n--, o++)
		if (o->type && o->slot != NO_SLOT
		    && ((uint16_t)(o->x - block_left + 192) >= 576 || (uint16_t)(o->y - block_bottom + 192) >= 576))
			remove(o);
	for (row = block_y ? block_y - 1 : 0; row <= block_y + 1 && row < act.cells_high; row++)
		for (column = block_x ? block_x - 1 : 0; column <= block_x + 1 && column < act.cells_wide; column++)
		{
			first = object_cells[(uint16_t)row * act.cells_wide + column];
			last = object_cells[(uint16_t)row * act.cells_wide + column + 1];
			for (; first < last; first++)
				if (!(gone[first] & 3))
					load(first);
		}
}

/* ---- moving, hitting, showing ---- */

static void move_x(Object *o)
{
	const uint8_t low = (uint8_t)o->speed_x, frac = o->x_frac + low;
	o->x += (int8_t)(o->speed_x >> 8) + (frac < low);
	o->x_frac = frac;
}

static void move_y(Object *o)
{
	const uint8_t low = (uint8_t)o->speed_y, frac = o->y_frac + low;
	o->y += (int8_t)(o->speed_y >> 8) + (frac < low);
	o->y_frac = frac;
}

/* 1 when the object's box is over the player's lines low to high (from his point), 7 pixels at each side */
static uint8_t over(const Object *o, const Box *box, int8_t low, int8_t high)
{
	uint16_t d = o->x - near_x;
	int8_t from, y;
	uint8_t dy;

	if (d >= 128)
		return 0;
	from = (uint8_t)d - 64;
	d = o->y - near_y;
	if (d >= 128)
		return 0;
	dy = (uint8_t)d - 64;
	from += o->flip & 0x80 ? -box->x - (int8_t)box->w : box->x;
	if (from > 7 || (int8_t)(from + box->w) < -7)
		return 0;
	y = (int8_t)dy + (o->flip & 0x40 ? -box->y - (int8_t)box->h : box->y);
	return y <= high && (int8_t)(y + box->h) >= low;
}

#define TOUCHED(o, box) (has_body && over(o, box, plr_bottom, plr_top))         /* Coll_TouchPlr, Coll_AtkPlr */
#define ATTACKED(o, box) (attacks && over(o, box, atk_bottom, atk_top))         /* Coll_AtkByPlr */

/* PushPlrOutOfBox: the box is solid for the player's next step, by its sides (SIDE_*). push_boxes has its edges from
   push_x, push_y, which is 128 pixels left of and under the player */
static void solid(Object *o, const Box *box, uint8_t sides)
{
	PushBox *push;
	uint16_t d;
	uint8_t x, y, left, right, top, bottom;

	d = o->x - push_x;
	if (d >= 256)
		return;
	x = (uint8_t)d;
	d = o->y - push_y;
	if (d >= 256)
		return;
	y = (uint8_t)d;
	/* spa keeps those within 64 pixels of the player; his points are within 13 of him, a step takes him 15 and a push
	   looks 16 further: 44 */
	if (o->flip & 0x40)
	{
		top = y - box->y;
		bottom = top - box->h;
		sides = sides & 0x0C | (sides & 1) << 1 | (sides & 2) >> 1;
	}
	else
	{
		bottom = y + box->y;
		top = bottom + box->h;
	}
	if ((uint8_t)(top - 84) >= 140 || bottom > 172 && bottom < 224)     /* top 84 to 223, bottom to 172 */
		return;
	if (o->flip & 0x80)
	{
		right = x - box->x;
		left = right - box->w;
		sides = sides & 3 | (sides & 4) << 1 | (sides & 8) >> 1;
	}
	else
	{
		left = x + box->x;
		right = left + box->w;
	}
	if (left > right)                           /* (wide spikes, past the 256 pixels) */
	{
		if (x & 0x80)
			right = 255;
		else
			left = 0;
	}
	if (right < 84 || left > 172 || push_count == PUSH_BOXES)
		return;
	push = push_boxes + push_count;
	push_count++;
	push->owner = &o->x;
	push->sides = sides;
	push->left = left;
	push->right = right;
	push->top = top;
	push->bottom = bottom;
}

/* a frame of the object, its point dy pixels higher */
static void show_at(Object *o, uint16_t frame, int16_t dy, uint8_t *held)
{
	const int16_t x = o->x - cam.pos_x, y = cam.pos_y + 0x97 - dy - o->y;
	if ((uint16_t)(x + 40) < 240 && (uint16_t)(y + 40) < 232)
		sprites_draw(frame * 4 + (o->flip >> 6), x, y, held);
}

#define show(o, frame) show_at(o, frame, 0, &(o)->held)

/* 1 when it is far enough off the screen to do nothing (the ones that only wait for the player) */
static uint8_t is_far(const Object *o)
{
	return (uint16_t)(o->x - far_x) >= 288 || (uint16_t)(o->y - far_y) >= 280;
}

/* ---- the player hurt ---- */

static const Box ring_box = { -7, -7, 16, 16 };
/* the 8 lost rings' speeds: 300h at LostRingAngles' 50h 30h 70h 10h 90h B0h D0h F0h, 40h less in X */
static const int16_t ring_x[8] = { -358, 230, -775, 647, -775, -358, 230, 647 }, ring_y[8] = { 711, 711, 294, 294, -294, -711, -711, -294 };

/* ScatterRings: half of them, at most 8 */
static void scatter_rings(void)
{
	uint8_t n = ring_count > 15 ? 8 : (uint8_t)(ring_count + 1) >> 1;
	Object *o;
	while (n--)
	{
		o = make(LOST_RING, player.x, player.y);
		if (!o)
			return;
		o->speed_x = player.spr_flags & 0x80 ? -ring_x[n] : ring_x[n];
		o->speed_y = ring_y[n];
		o->timer = 0x96;
		o->a = 0x2D;                            /* BounceWait: not taken before */
		o->ani = o->b = n;
	}
}

/* Plr_TakeHit */
static void hurt_player(void)
{
	if (player.invinc_tmr || (player.flags & 0x40) || death_mode || act_cleared)
		return;
	has_body = 0;                               /* once a step */
	if (player.flags & 0x20)
	{
		player.flags &= ~0x20;
		OBJECT_SOUND(0x87);
	}
	else
	{
		if (!ring_count)
		{
			player_kill();
			return;
		}
		scatter_rings();
		OBJECT_SOUND(0x88);
		game_add_rings(-(int16_t)ring_count);
	}
	player_hurt();
}

uint8_t objects_hurt(void) __banked
{
	has_body = 1;
	hurt_player();
	return !has_body;
}

/* Obj_LandOnFloor: 1 when it falls into the floor, and it is put on it */
static uint8_t land(Object *o, uint8_t radius)
{
	if (o->speed_y > 0)
		return 0;
	coll_chk4(o->x, o->y - radius, 1, 0x10);
	if (coll_push <= 0)
		return 0;
	o->y += coll_push;
	return 1;
}

static void lost_ring(Object *o)
{
	if (!--o->timer || (uint16_t)(o->x - cam.pos_x + 0x28) >= 0xF0 || (uint16_t)(o->y - cam.pos_y + 0x28) >= 0xE8)
	{
		remove(o);
		return;
	}
	if (o->a)
		o->a--;
	else if (TOUCHED(o, &ring_box))
	{
		OBJECT_SOUND(0x9A);
		game_add_rings(1);
		o->type = SPARKLE;
		o->ani = 0;
		return;
	}
	if (!((o->timer + o->b) & 3) && land(o, 8))         /* (spa looks each step: a probe is ~2,000 cycles) */
	{
		o->speed_y = -o->speed_y >> 1;
		o->speed_y += o->speed_y >> 1;
	}
	o->speed_y -= 0x18;
	move_x(o);
	move_y(o);
	o->ani++;
	if (o->ani & 1)                             /* FlickerTmr: every other step */
		show(o, FRAME_LostRing_f0 + (o->ani >> 2 & 3));
}

/* ---- the badniks' end ---- */

/* BadnikDestroy: the player in the air over it bounces; a badnik frees its Flicky */
static void explode(Object *o, uint8_t badnik)
{
	Object *flicky;
	if ((player.flags & 2) && o->y <= player.y)
		player.flags |= 8;                      /* PlrSetRebound */
	destroy(o);
	OBJECT_SOUND(0x99);
	o->type = BOOM;
	o->flip = 0;
	o->ani = 0;
	if (badnik)
	{
		game_score(5, 1);
		flicky = make(FLICKY, o->x, o->y);
		if (flicky)
		{
			flicky->a = random_byte() & 3;
			flicky->speed_y = 0x480;
			flicky->timer = 40;
		}
	}
}

/* DoBadnikFrame's hits: 1 when the player destroyed it */
static uint8_t badnik_hits(Object *o, const Box *body, const Box *attack)
{
	if (ATTACKED(o, body))
	{
		explode(o, 1);
		return 1;
	}
	if (TOUCHED(o, attack))
		hurt_player();
	return 0;
}

/* ---- the act's ---- */

static void spikes(Object *o)
{
	Box box;
	const uint8_t half = (uint8_t)(o->a << 3);
	int16_t d;

	d = player.x - o->x;
	if (has_body && d >= -(half + 5) && d <= half + 5)      /* up to 130 pixels wide: not over()'s */
	{
		d = player.y - o->y;                    /* their points are 15 to 25 pixels from the base */
		if (o->flip)
			d = -d;
		if (d + plr_top >= 15 && d + plr_bottom <= 25)
			hurt_player();
	}
	if (o->b)
	{
		box.x = -half;
		box.y = 0;
		box.w = half << 1;
		box.h = 22;
		solid(o, &box, o->b);
	}
}

/* Obj03_Main: the player's collision plane changes as he crosses its X between its two Ys */
static void path_swap(Object *o)
{
	const int16_t low = o->home < o->y ? o->home : o->y, high = o->home < o->y ? o->y : o->home;
	const uint8_t mode = ARG(o, 3);
	uint8_t right;

	if ((player.y >= low && player.y <= high || o->last_y >= low && o->last_y <= high)
	    && (player.x < o->x) != (o->last_x < o->x))
	{
		right = player.x >= o->x;
		if (mode == 0)
			player.coll_plane ^= 1;
		else if (mode < 3)
			player.coll_plane = mode == 1 ? 0 : 1;
		else
			player.coll_plane = mode == 3 ? right : right ^ 1;
	}
	o->last_x = player.x;
	o->last_y = player.y;
}

/* where each spring is hit, where it is solid, its solid sides, its direction, its first frame */
typedef struct { Box attack, body; uint8_t sides, dir, frame; } Spring;
static const Spring spring_kinds[] = {
	{ { -6, 2, 14, 11 }, { -8, -1, 18, 8 }, 0x0C, 2, 0 },                                           /* up */
	{ { 3, 3, 10, 15 }, { -1, 0, 11, 21 }, 0x0D, 0, FRAME_SpringLY_f0 - FRAME_SpringUY_f0 },        /* right */
	{ { 1, -2, 10, 12 }, { -5, -2, 9, 13 }, 0x05, 3, FRAME_SpringLUY_f0 - FRAME_SpringUY_f0 },      /* 09 */
	{ { 6, 6, 13, 13 }, { -2, 0, 10, 21 }, 0x0D, 1, FRAME_SpringLUY_f3 - FRAME_SpringUY_f0 },       /* 0A */
	{ { 6, 6, 13, 13 }, { -2, 0, 10, 21 }, 0x0D, 3, FRAME_SpringLUY_f3 - FRAME_SpringUY_f0 },       /* 0B */
	{ { -6, 2, 14, 11 }, { -8, -1, 18, 8 }, 0x0C, 6, 0 },                                           /* down */
	{ { 1, -2, 10, 12 }, { -5, -2, 9, 13 }, 0x05, 1, FRAME_SpringLUY_f0 - FRAME_SpringUY_f0 }       /* 08 */
};

static void spring(Object *o)
{
	const Spring *kind = spring_kinds;
	const uint8_t red = ARG(o, 1);
	uint8_t sprung = 0, frame = 0;

	if (o->type == SPRING_L)
		kind += 1;
	else if (o->type == SPRING_D)
		kind += 5;
	else if (o->type == SPRING_LU2)
		kind += 6;
	else if (o->type != SPRING_U)
		kind += o->type - (SPRING_RU - 2);
	if (TOUCHED(o, &kind->attack) && !death_mode && player_spring(kind->dir, red))
	{
		sprung = 1;
		OBJECT_SOUND(0x95);
		o->ani = 17;
	}
	if (o->ani)
	{
		o->ani--;
		frame = o->ani >= 13 ? 1 : o->ani >= 10 ? 0 : 2;
	}
	/* the frames: U yellow 3, red 3; L the same; LU yellow 6, red 6 */
	frame += kind->frame;
	if (red)
		frame += kind->frame >= FRAME_SpringLUY_f0 - FRAME_SpringUY_f0 ? 6 : 3;
	show(o, FRAME_SpringUY_f0 + frame);
	if (ARG(o, 2) && !sprung)
		solid(o, &kind->body, kind->sides);
}

static const Box item_body = { -8, -11, 17, 20 }, item_attack = { -8, -9, 17, 18 };

/* Obj0C_Main: state 1, it was hit from below and falls */
static void item(Object *o)
{
	uint8_t sides = 0x0F, phase;
	Object *made;

	if (ATTACKED(o, &item_body))
	{
		if (!((player.flags & 2) && player.speed_y >= 0 && player.y < o->y))
		{
			make(SHELL, o->x, o->y);
			made = make(ICON, o->x, o->y);
			if (made)
			{
				made->home = o->y;
				made->a = o->a;
			}
			explode(o, 0);
			return;
		}
		o->state = 1;
		o->y = player.y + 0x0A + 11;
		o->speed_y = 0x200;
	}
	if (o->state)
	{
		o->speed_y -= 0x40;
		move_y(o);
		if (land(o, 9))
		{
			o->state = 0;
			o->speed_y = 0;
		}
	}
	if (attacks && player.atk_box != 0x39C206UL)        /* IsPlrAttacking: a player that will break it goes in */
	{
		if (!(player.flags & 2))
			sides = 3;
		else
			sides = player.speed_y >= 0 ? 0x0E : 0;
	}
	if (sides)
		solid(o, &item_attack, sides);
	if (++o->ani == 5)                          /* the item three steps, the snow two */
		o->ani = 0;
	phase = o->ani;
	show(o, phase >= 3 || (uint8_t)(o->a - 1) > 4 ? FRAME_Item_static : FRAME_Item_0 + o->a - 1);
}

/* Obj0C_Icon: it goes up 24 pixels, gives the item (ExecMonitorItem) and stays a second */
static void icon(Object *o)
{
	if (o->y - o->home < 0x18)
	{
		if (o->y - o->home == 0x10)
		{
			if (o->a == 2)
				OBJECT_SOUND(0x9A);
			else if (o->a == 5)
				OBJECT_SOUND(0x89);
		}
		o->y++;
	}
	else
	{
		if (!o->state)
		{
			o->state = 1;
			o->timer = 0x1E;
			switch (o->a)
			{
			case 1:
				player.flags |= 0x20;
				break;
			case 2:
				game_add_rings(10);
				break;
			case 3:
				if (!death_mode)
				{
					player.invinc_tmr = 0x258;
					player.flags |= 0x40;
				}
				break;
			case 4:
				game_add_life();
				break;
			case 5:
				player.speed_up_tmr = 0x28;
				break;
			}
		}
		if (!--o->timer)
		{
			remove(o);
			return;
		}
	}
	show(o, FRAME_Icon_0 + o->a - 1);
}

static void shell(Object *o)
{
	if ((uint16_t)(o->x - player.x + 0x60) >= 0xC0)
		remove(o);
	else
		show(o, FRAME_Item_shell);
}

static const Box puzzle_box = { -6, 0, 12, 24 }, lamp_box = { -4, 0, 8, 40 };

static void puzzle(Object *o)
{
	static const uint8_t frames[6] = { FRAME_Puzzle_0, FRAME_Puzzle_1, FRAME_Puzzle_2, FRAME_Puzzle_3, FRAME_Puzzle_2,
	                                   FRAME_Puzzle_1 };
	if (TOUCHED(o, &puzzle_box))
	{
		OBJECT_SOUND(0xA4);
		destroy(o);
		o->type = SPARKLE;
		o->ani = 0;
		return;
	}
	if (++o->ani == 3)                          /* three steps a frame */
	{
		o->ani = 0;
		if (++o->a == 6)
			o->a = 0;
	}
	show(o, frames[o->a]);
}

/* Obj0E: touched, its top goes round once and the act starts again from it (game.c's lamp_...) */
static void lamp_post(Object *o)
{
	if (!o->state)
	{
		if (TOUCHED(o, &lamp_box) && !death_mode)
		{
			o->state = 1;
			o->ani = 0;
			OBJECT_SOUND(0x84);
			if (ARG(o, 1) >= lamp_passed)
			{
				lamp_passed = ARG(o, 1) + 1;
				game_lamp_post(o->x, o->y + 0x0D);
			}
		}
	}
	else if (o->state == 1 && ++o->ani == 8)
		o->state = 2;
	show_at(o, FRAME_LampPost, 0, &o->held);
	{
		int16_t cosine = 0, sine = 8, x = o->x, y = o->y;
		if (o->state == 1)
			coll_sine((uint8_t)(0x40 + (o->ani << 5)), 8, &cosine, &sine);
		o->x += cosine;
		o->y += 0x1E + sine;
		if (o->state && ++o->b == 6)            /* obj0D_Blink: red, and once touched yellow every other 3 steps */
			o->b = 0;
		show_at(o, o->state && o->b < 3 ? FRAME_LampTop_0 : FRAME_LampTop_1, 0, &o->held2);
		o->x = x;
		o->y = y;
	}
}

/* Obj0F: touched, it spins as it falls from over the screen, and the act is over */
static void signpost(Object *o)
{
	static const uint8_t frames[8] = { FRAME_Signpost, FRAME_SignSpin_0, FRAME_SignSpin_1, FRAME_SignSpin_2,
	                                   FRAME_SignSpin_3, FRAME_SignSpin_2, FRAME_SignSpin_1, FRAME_SignSpin_0 };
	if (is_far(o) && !o->state)
		return;
	switch (o->state)
	{
	case 0:
		if (!has_body || death_mode || player.x + 7 < o->x - 7 || player.x - 7 > o->x + 25 || player.y < o->y - 24)
			return;
		act_cleared = 1;
		OBJECT_SOUND(0xAA);
		player.flags &= ~0x60;
		o->y = cam.pos_y + 0x98;
		o->state = 1;
		break;
	case 1:
		o->y -= 5;
		if (o->y <= o->home)
		{
			o->y = o->home;
			o->state = 2;
			o->timer = 0x1E;
		}
		break;
	case 2:
		if (o->timer)
			o->timer--;
		else if (!(o->ani & 7))
		{
			o->state = 3;
			act_cleared = 2;
		}
		break;
	}
	if (o->state != 3)
		o->ani++;
	show(o, frames[o->ani & 7]);
}

/* Obj14_Main: the ways in of a ramp or a pipe; its arguments: the point of the act's paths it starts from, 0, the way he has to go */
static const Box path_box = { -7, -7, 16, 16 };

static void path_entry(Object *o)
{
	if (o->timer)
		o->timer--;
	else if (TOUCHED(o, &path_box) && player_path((ARG(o, 1) | ARG(o, 2) << 8) * 4 + PATHS_AT, o->a, ARG(o, 4)))
		o->timer = 0x3C;
}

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

static const Box chopper_box = { -8, -8, 16, 24 }, monkey_box = { 1, -10, 11, 20 }, nut_box = { -3, -3, 6, 7 },
                 buzzer_box = { -12, -8, 24, 16 }, shot_box = { -4, -4, 8, 8 };

/* its two frames, three steps each */
static uint8_t three_and_three(Object *o)
{
	if (++o->ani >= 6)
		o->ani = 0;
	return o->ani >= 3;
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
		hurt_player();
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

/* ---- the step ---- */

void objects_start(void) __banked
{
	uint8_t n;
	for (n = 0; n < OBJECTS; n++)
		objects[n].type = 0;
	for (n = 0; n < ACT_MAX_OBJECTS; n++)
		gone[n] = 0;
	block_x = 0xFF;
	recheck = 0;
	push_count = 0;
	act_cleared = 0;
	boss_on = 0;
	goal_state = 0;
	level_shake = 0;
	lamp_passed = game_lamp_passed ? lamp_passed : 0;
}

void objects_sparkle(int16_t x, int16_t y) __banked
{
	make(SPARKLE, x, y);
}

/* the player's boxes from his point: Plr_StandBox 26 high, Plr_RollBox 20, Plr_SpdashAtk 17, Plr_InvincBox 18 */
static void player_boxes(void)
{
	has_body = player.body_box != 0;
	plr_bottom = plr_top = 13;
	if (player.body_box != 0x39939EUL)
		plr_bottom = plr_top = 10;
	plr_bottom = -plr_bottom;
	attacks = player.atk_box != 0;
	atk_bottom = -10;
	atk_top = 10;
	if (player.atk_box == 0x39C206UL)
	{
		atk_bottom = -9;
		atk_top = 9;
	}
	else if (player.atk_box == 0x3993B0UL)
		atk_bottom = -7;
	near_x = player.x - 64;
	near_y = player.y - 64;
	push_x = player.x - 128;
	push_y = player.y - 128;
	far_x = cam.pos_x - 64;
	far_y = cam.pos_y - 64;
}

static void sparkle(Object *o)
{
	if (o->ani == 12)
		remove(o);
	else
	{
		show(o, FRAME_RingSparkle_f0 + (o->ani >> 1));
		o->ani++;
	}
}

static void boom(Object *o)                     /* Badnik_BoomAni: two steps, then three a frame */
{
	static const uint8_t frames[14] = { 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4 };
	if (o->ani == 14)
		remove(o);
	else
	{
		show(o, FRAME_BadnikDestroy_f0 + frames[o->ani]);
		o->ani++;
	}
}

static void flicky(Object *o)
{
	o->speed_y -= 0x40;
	move_y(o);
	if (!--o->timer)
		remove(o);
	else
		show(o, FRAME_Flicky_0 + o->a);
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
		piece->speed_x = (player.speed_x < 0 ? -0x128 : 0xD8) + (random_byte() & 0x7F);
		piece->speed_y = 0x258 + (random_byte() & 0x7F);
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

/* Obj10: only its button is solid, on top (3 pixels to the right of its point in the list) */
static void capsule(Object *o)
{
	static const Box button = { -8, 0x35, 0x16, 5 };
	o->y -= goal_step(o->x + 3, o->y, player.stand_obj && stand_at == &o->x);
	solid(o, &button, 1);
}

/* by the type; 0: not ported (load leaves it out) */
static void (*const handlers[])(Object *) = {
	0, spikes, spikes, path_swap, spring, spring, spring, 0, spring, spring, spring, spring, item, puzzle, lamp_post, signpost,
	capsule, 0, boss, 0, path_entry, path_entry, path_entry, path_entry, platform, platform, platform, platform, wall, coconuts, 0, 0, chopper, buzzer, corkscrew,
	0, 0, 0, 0, falling,
	sparkle, lost_ring, boom, flicky, icon, shell, shot, shot, debris
};

static uint8_t is_ported(uint8_t type)
{
	return handlers[type] != 0;
}

void objects_step(void) __banked
{
	Object *o;
	uint8_t n, type;

	push_count = 0;
	bring();
	player_boxes();
	for (o = objects, n = OBJECTS; n; n--, o++)
	{
		type = o->type;
		if (!type)
			continue;
		if (type <= LAMP_POST && type != PATH_SWAP && is_far(o))
			continue;                           /* these only wait for the player */
		handlers[type](o);
	}
}
