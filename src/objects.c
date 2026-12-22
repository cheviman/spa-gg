/* spa-gg: the act's objects, ported from spa's objects.c, objects_common.c and player_status.c (the names in the comments
   are spa's): the list and the ones that more than one zone has. Each zone's are in its zone_*.c, stepped after these.

   tools/pack_objects.py gives the act's list by cells of 192x192 pixels: the 3x3 around the screen's centre are in play
   (spa's loader). An object is stepped and drawn in one pass, after the player; the solid ones leave their boxes in
   collision.c's push_boxes, which the player's next step runs into. */
#define TARGET_GG
#include "SMSlib.h"
#include "object_code.h"
#include "boss.h"
#include "game.h"
#include "goal.h"
#include "level_data.h"
#include "object_sprites.h"
#include <string.h>

/* the act's list, in its bank (acts.h): the first object of each 192x192 cell, by rows; an object's 10 bytes, spa's: the
   type, the parameter, X, Y (bottom-up), its 4 arguments */
extern uint8_t player_timer, player_skids;
#define object_cells ((const uint8_t *)OBJECT_CELLS_AT)
#define act_objects ((const uint8_t *)ACT_OBJECTS_AT)

Object objects[OBJECTS];
uint8_t gone[ACT_MAX_OBJECTS];
int8_t plr_bottom, plr_top, atk_bottom, atk_top;
uint8_t has_body, attacks;
int16_t near_x, near_y, far_x, far_y;
uint8_t zone_ram[ZONE_RAM];
static uint8_t block_x, block_y;                /* the screen centre's cell; block_x FFh: none yet */
static int16_t block_left, block_bottom;        /* and its corner */
static uint8_t recheck;                         /* an object found no room, or not yet its time: look again in so many steps */
static uint8_t random_state;
static uint8_t lamp_passed;                     /* the last lamppost's number and one more, 0 none (lampPostID) */
static Object power;                            /* state: 1 the shield, 2 the stars */
uint8_t act_cleared;

uint8_t object_random(void) __banked
{
	random_state = random_state * 5 + 0x35 + (uint8_t)player.x;
	return random_state ^ random_state >> 3;
}

/* ---- the list ---- */

/* spa's ObjDef flags without bit 1, a bit for each type from ZONE_FIRST: the badniks and a few more come only 64 pixels or more off the
   screen (after a lamppost, those around it wait until he has gone away) */
static const uint8_t comes_unseen[] = { 0xE0, 0x03, 0x60, 0x00, 0x1E, 0x0A, 0x00, 0xC0, 0x00, 0x7C, 0x0C, 0x20, 0x00 };

static void load(uint8_t slot)
{
	const uint8_t *def = act_objects + slot * 10;
	uint8_t type = def[0];
	Object *o;

	if (def[1] == 1 && option_easy)
		return;
	if (type == 0x13)
		return;                                 /* no handler is for it: the Duel's wall */
	if (type >= ZONE_FIRST && comes_unseen[(type >> 3) - (ZONE_FIRST >> 3)] >> (type & 7) & 1
	    && (uint16_t)((def[2] | def[3] << 8) - cam.pos_x + 0x40) < 0x120 && (uint16_t)((def[4] | def[5] << 8) - cam.pos_y + 0x40) < 0x118)
	{
		if (!recheck)
			recheck = 16;
		return;
	}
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
	if (IS_ZONE(type))
	{
		o->state = FRESH;
		return;
	}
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
		o->b = player.x >= o->x;
		break;
	case SPRING_D:
		o->flip = 0x40;
		break;
	case SPRING_R:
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
	}
}

/* the cell of the screen's centre; the ones around it are brought in, the objects out of them taken away */
static void bring(void)
{
	const int16_t x = cam.pos_x + 0x50, y = cam.pos_y + 0x4C;
	uint8_t column, row, first, last, n, moved = recheck == 1;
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
	{
		if (recheck)
			recheck--;
		return;
	}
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
	if (o->ani & 1 && !(o->b & 0x80))           /* FlickerTmr: every other step (80h: boss_code.h's boss_rings shows it) */
		show(o, FRAME_LostRing_f0 + (o->ani >> 2 & 3));
}

/* ---- the badniks' end ---- */

void object_explode(Object *o, uint8_t badnik) __banked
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
			flicky->a = object_random() & 3;
			flicky->speed_y = 0x480;
			flicky->timer = 40;
		}
	}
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

/* Obj03_Main: the player's collision plane changes as he crosses its X between its two Ys. b: 1 when he was to its right (there
   are up to 9 in play, and most steps he crosses none: that is looked at first) */
static void path_swap(Object *o)
{
	const uint8_t right = player.x >= o->x;
	int16_t low, high;
	uint8_t mode;

	if (right == o->b)
	{
		o->last_y = player.y;
		return;
	}
	o->b = right;
	low = o->home < o->y ? o->home : o->y;
	high = o->home < o->y ? o->y : o->home;
	mode = ARG(o, 3);
	if (player.y >= low && player.y <= high || o->last_y >= low && o->last_y <= high)
	{
		if (mode == 0)
			player.coll_plane ^= 1;
		else if (mode < 3)
			player.coll_plane = mode == 1 ? 0 : 1;
		else
			player.coll_plane = mode == 3 ? right : right ^ 1;
	}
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

	if (o->type == SPRING_L || o->type == SPRING_R)         /* (R: its mirror, to the left) */
		kind += 1;
	else if (o->type == SPRING_D)
		kind += 5;
	else if (o->type == SPRING_LU2)
		kind += 6;
	else if (o->type != SPRING_U)
		kind += o->type - (SPRING_RU - 2);
	if (TOUCHED(o, &kind->attack) && !death_mode && player_spring(o->type == SPRING_R ? 4 : kind->dir, red))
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
			object_explode(o, 0);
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
				game_lamp_post(o->x, o->y + 0x0D, ARG(o, 2));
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

/* ---- the step ---- */

void objects_start(void) __banked
{
	uint8_t n;
	for (n = 0; n < OBJECTS; n++)
		objects[n].type = 0;
	for (n = 0; n < ACT_MAX_OBJECTS; n++)
		gone[n] = 0;
	for (n = 0; n < ZONE_RAM; n++)
		zone_ram[n] = 0;
	block_x = 0xFF;
	recheck = 0;
	push_count = 0;
	act_cleared = special_due = 0;
	boss_on = 0;
	goal_state = 0;
	level_shake = 0;
	power.state = 0;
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

/* DoSkidDust, SkidDust_Anim; state: the steps DoSkidDust2 waits before (Gigantic Angel 2's opening), to come at the player's feet */
static void dust(Object *o)
{
	if (o->state)
	{
		if (--o->state)
			return;
		o->x = player.x + 8;
		o->y = player.y - 11;
	}
	if (o->ani == 8)
		remove(o);
	else
	{
		show(o, FRAME_SkidDust_f0 + (o->ani >> 1));
		o->ani++;
	}
}

/* Plr_AddSkidDust: clouds in two of each four steps of the skid, on the ground below him, while there is room for more than 6 objects */
static void skid_dust(void)
{
	const Object *o;
	uint8_t n, free = 0;

	if (!(player_timer & 2))
		return;
	for (o = objects, n = OBJECTS; n; n--, o++)
		if (!o->type)
			free++;
	if (free <= 6)
		return;
	coll_chk4(player.x, player.y - 19, player.coll_plane, 0x10);
	if (coll_push)
		make(DUST, player.x, player.y - 17 + coll_push);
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

/* Obj10: only its button is solid, on top (3 pixels to the right of its point in the list) */
static void capsule(Object *o)
{
	static const Box button = { -8, 0x35, 0x16, 5 };
	o->y -= goal_step(o->x + 3, o->y, player.stand_obj && stand_at == &o->x);
	solid(o, &button, 1);
}

/* Obj11: with 50 rings, once the act is cleared, 30 steps and 30 more flickering; touched, the special stage comes after the tally */
uint8_t special_due;
static void big_ring(Object *o)
{
	static const uint8_t frames[6] = { 0, 1, 2, 2, 1, 0 };
	static const uint8_t flicker[4] = { 0xE3, 0x99, 0x9A, 0xA4 };   /* FlickerBits: its bits after the first, 1: seen */
	static const Box body = { -13, -26, 26, 52 };
	uint8_t n;
	if (ring_count < 50 && o->state < 2 || !act_cleared)
	{
		o->state = 0;
		return;
	}
	if (!o->state)
	{
		o->state = 1;
		o->timer = 30;
	}
	if (o->ani && TOUCHED(o, &body))
	{
		special_due = 1;
		OBJECT_SOUND(0xA5);
		o->type = SPARKLE;
		o->ani = 0;
		return;
	}
	if (!--o->timer)
	{
		if (o->state == 2)
		{
			remove(o);
			return;
		}
		o->state = 2;
		o->timer = 30;
	}
	n = o->b;                                   /* its turn */
	if (++o->b == 18)
		o->b = 0;
	o->ani = 1;                                 /* (its body comes with its first frame) */
	o->flip = n >= 9 ? 0x80 : 0;
	if (o->state == 2)
	{
		const uint8_t at = 30 - o->timer;
		if (!(flicker[at >> 3] >> (7 - (at & 7)) & 1))
			return;
	}
	show(o, FRAME_BigRing_0 + frames[n / 3]);
}

/* by the type; 0: not ported (load leaves it out) */
static void (*const handlers[])(Object *) = {
	0, spikes, spikes, path_swap, spring, spring, spring, spring, spring, spring, spring, spring, item, puzzle, lamp_post, signpost,
	capsule, big_ring, 0, 0, path_entry, path_entry, path_entry, path_entry
};
static void (*const made_handlers[])(Object *) = { sparkle, lost_ring, boom, flicky, icon, shell, dust };

static void step_one(Object *o)
{
	const uint8_t type = o->type;
	if (type >= SPARKLE)
		made_handlers[type - SPARKLE](o);
	else if (type > LAMP_POST || type == PATH_SWAP || !is_far(o))       /* (the others only wait for the player) */
		handlers[type](o);
}

/* step_one of each object in play that is a common one (not IS_ZONE): in C the loop alone was 6,000 cycles */
static void step_all(void) __naked
{
	__asm
	ld	hl, #_objects
	ld	de, #32                 ; an object's size
	ld	b, #OBJECTS
1$:
	ld	a, (hl)
	or	a, a
	jr	Z, 3$
	cp	a, #ZONE_FIRST
	jr	C, 2$
	cp	a, #0x80                ; SPARKLE
	jr	C, 3$
	cp	a, #0x90                ; ZONE_MADE
	jr	NC, 3$
	jr	4$
2$:
	cp	a, #0x12                ; BOSS
	jr	Z, 3$
4$:
	push	hl
	push	bc
	call	_step_one
	pop	bc
	pop	hl
	ld	de, #32
3$:
	add	hl, de
	djnz	1$
	ret
	__endasm;
}

/* PowerUp_InvLoop: the shield round him; PowerUp_Invinc: the stars, three sets of three on a circle of 12 pixels round where he is, was two
   steps before and four. Each in one step of two, in front of him: their tiles are asked for after everyone's, and then their sprites go
   before his in the SAT */
#define FRONT_MOST 40                           /* the sprites the stars are at most */
static int16_t trail[10];                       /* his X and Y now and in the last four steps */
static void to_front(uint8_t count)
{
	static uint8_t kept[FRONT_MOST * 2];
	const uint8_t before = sat_count - HUD_SPRITES - count;
	uint8_t *at = place_ys - count - before;
	if (count > FRONT_MOST)
		return;
	memcpy(kept, at + before, count);
	memmove(at + count, at, before);
	memcpy(at, kept, count);
	at = place_xn - (count + before) * 2;
	memcpy(kept, at + before * 2, count * 2);
	memmove(at + count * 2, at, before * 2);
	memcpy(at, kept, count * 2);
}

static void power_up(void)
{
	static const int8_t sine[80] = {            /* 12 sin, 64 a turn, and a quarter more for the cosine */
		0, 1, 2, 3, 5, 6, 7, 8, 8, 9, 10, 11, 11, 11, 12, 12, 12, 12, 12, 11,
		11, 11, 10, 9, 8, 8, 7, 6, 5, 3, 2, 1, 0, -1, -2, -3, -5, -6, -7, -8,
		-8, -9, -10, -11, -11, -11, -12, -12, -12, -12, -12, -11, -11, -11, -10, -9, -8, -8, -7, -6,
		-5, -3, -2, -1, 0, 1, 2, 3, 5, 6, 7, 8, 8, 9, 10, 11, 11, 11, 12, 12
	};
	static const uint8_t frames[4] = { FRAME_Star_0, FRAME_Star_1, FRAME_Star_2, FRAME_Star_1 };
	const uint8_t has = player.flags & 0x40 ? 2 : player.flags & 0x20 ? 1 : 0;
	const int16_t *point;
	uint8_t set, star, angle, at, was;

	if (has != power.state)
	{
		power.state = has;
		power.timer = power.ani = power.a = power.b = power.flip = 0;
		power.held = SPRITE_NONE;
		if (has == 1)
			OBJECT_SOUND(0x8C);
		for (at = 0; at < 10; at += 2)
		{
			trail[at] = player.x;
			trail[at + 1] = player.y;
		}
	}
	if (!has || death_mode)
		return;
	power.timer ^= 1;
	was = sat_count;
	if (has == 1)
	{
		if (power.timer)
			return;
		power.x = player.x;
		power.y = player.y;
		if (sat_count < 40 && ++power.ani == 3)         /* (with many others about, one frame of it leaves them the room for theirs) */
			power.ani = 0;
		show(&power, FRAME_Shield_0 + power.ani);
		to_front(sat_count - was);
		return;
	}
	for (at = 9; at >= 2; at--)
		trail[at] = trail[at - 2];
	trail[0] = player.x;
	trail[1] = player.y;
	if (power.timer)
		return;
	power.a += 4;                               /* the angle */
	power.b++;                                  /* the frame */
	point = trail;
	for (set = 0; set < 3; set++, point += 4)
	{
		angle = power.a + set * 0x1C;
		for (star = 0; star < 3; star++, angle += 0x55)
		{
			at = angle >> 2;
			power.x = point[0] + sine[at + 16];
			power.y = point[1] + sine[at];
			show(&power, frames[(power.b + set + star) & 3]);
		}
	}
	to_front(sat_count - was);
}

void objects_step(void) __banked
{
	if (player_skids)                           /* (before the solid ones' boxes go) */
	{
		player_skids = 0;
		skid_dust();
	}
	push_count = 0;
	bring();
	player_boxes();
	step_all();
#ifdef ONLY_ZONE                                /* tools/build.py --zone */
	ONLY_ZONE();
#else
	switch (act.zone)
	{
	case 0:
		zone_neo_south_island();
		break;
	case 1:
		zone_secret_plant();
		break;
	case 2:
		zone_cosmic_casino();
		break;
	case 3:
		zone_aquatic_relix();
		break;
	case 4:
		zone_sky_chase();
		break;
	case 5:
		zone_aerobase();
		break;
	case 6:
		zone_gigantic_angel();
		break;
	case 7:
		zone_last_utopia();
		break;
	case 8:
		zone_chaotic_space();
		break;
	}
#endif
	power_up();
}
