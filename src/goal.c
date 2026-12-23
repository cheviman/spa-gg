/* spa-gg: an act 2's capsule (Obj10), ported from spa's objects_common.c. The capsule itself is the act's cells
   (tools/convert.py's capsule_pictures); what it shows once open is in the breakable walls' list, taken a row a step.
   The pieces that fly off and the animals are sprites. In the boss's code bank. */
#include "goal.h"
#include "sound.h"
#define TARGET_GG
#include "SMSlib.h"
#include "acts.h"
#include "boss.h"
#include "boss_data.h"
#include "anim.h"
#include "camera.h"
#include "game.h"
#include "level.h"
#include "level_data.h"
#include "object_sprites.h"
#include "objects.h"
#include "player.h"
#include "sprites.h"

#define PLACES_WIDE 4               /* its 16x16 cells (convert.py's capsule_places) */
static uint8_t place_y, places_high;
static uint16_t place_x;            /* the first one's X in pixels */

#define YELLOW 0x0EE                /* line 1's entry 9 here (convert.py's CAPSULE_ENTRY), the boss's outline before */

enum { UNSEEN, CLOSED, PRESSED, FREE, DONE };
uint8_t goal_state;
static uint8_t timer, animal_timer, row, random_state;
static int16_t ground;

enum { LOCK, DOOR_MIDDLE, DOOR_LEFT, DOOR_RIGHT, ANIMAL };
enum { GONE, WAIT, RISE, FALL, HOP, FADE };
#define PARTS 16
#define HOP_SPEED 0x500
typedef struct
{
	uint8_t state, kind, timer, ani, held;
	int16_t x, y;
	uint8_t x_frac, y_frac;
	int16_t speed_x, speed_y;
} Part;
Part goal_parts[PARTS];             /* (Last Utopia, which has no goal, makes tiles in them: level.h's LEVEL_MADE) */
#define parts goal_parts

/* A random byte, moved on by the player's place and the steps */
static uint8_t random_byte(void)
{
	random_state = random_state * 5 + 0x35 + (uint8_t)player.x + player_steps;
	return random_state ^ random_state >> 3;
}

/* A piece (it goes up at once) or an animal (it waits 15 steps) from the point; speeds in 256ths of a pixel, Y up. 0: no place is free */
static Part *add(uint8_t kind, int16_t x, int16_t y, int16_t speed_x, int16_t speed_y)
{
	Part *p = parts;
	uint8_t n;
	for (n = PARTS; n; n--, p++)
		if (!p->state)
		{
			p->state = kind < ANIMAL ? RISE : WAIT;
			p->kind = kind;
			p->timer = 15;
			p->ani = 0;
			p->held = SPRITE_NONE;
			p->x = x;
			p->y = y;
			p->x_frac = p->y_frac = 0;
			p->speed_x = speed_x;
			p->speed_y = speed_y;
			return p;
		}
	return 0;
}

/* Obj10_AddAnimal: from the left, the middle or the right, one of two kinds */
static void add_animal(int16_t x, uint8_t from)
{
	const uint8_t bits = random_byte();
	int16_t speed = 0x100;
	OBJECT_SOUND(0x99);
	if (!from || from == 1 && bits & 4)
		speed = -speed;
	if (from != 1)
		x += from ? 10 : -10;
	add(ANIMAL + (bits >> 1 & 1), x, ground + 0x0F, speed, HOP_SPEED);
}

/* Obj10_PartMove: on by its speeds, and the pull: 40h a step for the lock, 80h for the rest */
static void move(Part *p)
{
	uint8_t low = (uint8_t)p->speed_x, frac = p->x_frac + low;
	p->x += (int8_t)(p->speed_x >> 8) + (frac < low);
	p->x_frac = frac;
	low = (uint8_t)p->speed_y;
	frac = p->y_frac + low;
	p->y += (int8_t)(p->speed_y >> 8) + (frac < low);
	p->y_frac = frac;
	p->speed_y -= p->kind == LOCK ? 0x40 : 0x80;
}

/* A piece's or an animal's step, Obj10_PartWait to Obj10_PartFade, and its sprite: a piece flickers out as soon as it falls; an animal falls
   to the capsule's height, hops and flickers out in the air */
static void step_part(Part *p)
{
	int16_t sx, sy;
	uint16_t frame;
	switch (p->state)
	{
	case WAIT:
		if (--p->timer)
			break;
		p->state = RISE;
		/* fallthrough */
	case RISE:
		move(p);
		if (p->speed_y >= 0)
			break;
		if (p->kind < ANIMAL)
		{
			p->timer = 10;
			p->state = FADE;
			goto fade;
		}
		p->state = FALL;
		/* fallthrough */
	case FALL:
		move(p);
		if (p->y <= ground)
		{
			p->speed_y = HOP_SPEED;
			p->timer = 4;
			p->state = HOP;
		}
		break;
	case HOP:
		move(p);
		if (!--p->timer)
		{
			p->timer = 10;
			p->state = FADE;
		}
		break;
	case FADE:
	fade:
		move(p);
		if (!--p->timer)
			p->state = GONE;
		if (!(p->timer & 1))
			return;
		break;
	}
	if (p->kind < ANIMAL)
		frame = FRAME_CapsuleLock + p->kind;
	else
	{
		frame = p->kind == ANIMAL ? FRAME_Animal_0 : FRAME_Animal_2;
		if (p->state > RISE && !(++p->ani & 4))
			frame++;
	}
	sx = p->x - cam.pos_x;
	sy = cam.pos_y + 0x97 - p->y;
	if ((uint16_t)(sx + 40) < 240 && (uint16_t)(sy + 40) < 232)
		sprites_draw(frame * 4, sx, sy, &p->held);
}

/* A 16x16 cell of the capsule gone, by its column and row from the top left one: what is under it is then seen */
static void take(uint8_t column, uint8_t at_row)
{
	level_take_wall(place_x + column * 16, (unsigned int)(place_y + at_row) << 4);
}

/* Obj10_Main to Obj10_Done, by goal_state: closed until he stands on the button; 18 steps later it bursts; for 90 more animals come out and
   its rows go; then act_cleared is 2 and the tally begins (tally.c) */
uint8_t goal_step(int16_t x, int16_t y, uint8_t standing) __banked
{
	Part *p;
	uint8_t n, down = 0;
	switch (goal_state)
	{
	case UNSEEN:
		if (boss_on)
			return 0;
		goal_state = CLOSED;
		if (act.zone)                           /* (the first one's boss had two colours changed) */
			return 0;
		SMS_mapROMBank(act_bank);
		level_patch_colours[0] = ((const uint16_t *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32))[BOSS_SKIN];
		level_patch_colours[1] = YELLOW;
		level_patch_rows = 0;
		level_patch_on = 1;
		return 0;
	case CLOSED:
		if (!standing || death_mode)
			return 0;
		/* Obj10_Open */
		goal_state = PRESSED;
		act_cleared = 1;
		player.flags &= ~0x60;
		OBJECT_SOUND(0x99);
		ground = y;
		place_x = (x & 0xFFF0) - 32;
		y = LEVEL_HEIGHT * 32 - 1 - y;
		place_y = (uint8_t)((uint16_t)(y - 63) >> 4);
		places_high = (uint8_t)((uint16_t)y >> 4) + 1 - place_y;
		y = ground;
		timer = 0x12;
		down = 7;
		for (p = parts, n = PARTS; n; n--, p++)
			p->state = GONE;
		add(LOCK, x, y, 0x140, 0x400);
		for (n = 0; n < PLACES_WIDE; n++)       /* the button's row (the lock's place is the doors', which stay a while) */
			take(n, 0);
		break;
	case PRESSED:
		for (n = DOOR_MIDDLE; n <= DOOR_RIGHT; n++)     /* their tiles come before they are shown */
			sprites_keep((FRAME_CapsuleLock + n) * 4);
		if (--timer)
			break;
		/* Obj10_Burst */
		goal_state = FREE;
		OBJECT_SOUND(0x8F);
		add(DOOR_MIDDLE, x, ground, 0x80, 0x600);
		add(DOOR_LEFT, x, ground, -0x1C0, 0x600);
		add(DOOR_RIGHT, x, ground, 0x1C0, 0x600);
		for (n = 0; n < 3; n++)
			add_animal(x, n);
		animal_timer = (random_byte() & 7) + 3;
		timer = 0x5A;
		row = 1;
		break;
	case FREE:
		if (row < places_high)
		{
			for (n = 0; n < PLACES_WIDE; n++)
				take(n, row);
			row++;
		}
		if (!--animal_timer)
		{
			n = random_byte() & 3;
			add_animal(x, n == 3 ? 1 : n);
			animal_timer = (random_byte() & 7) + 3;
		}
		if (!--timer)
		{
			goal_state = DONE;
			act_cleared = 2;
		}
		break;
	}
	for (p = parts, n = PARTS; n; n--, p++)
		if (p->state)
			step_part(p);
	return down;
}
