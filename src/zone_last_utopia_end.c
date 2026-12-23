/* spa-gg: Last Utopia's end without Chaotic Space, ported from spa's boss_last_utopia.c (Boss6_BadEndExp to Boss6_BadDrift, Boss6_BadEndDbr):
   the platform shakes, pieces and explosions fly, the player ducks, the screen flickers in red as the Earth rises behind him, and all goes white.
   zone_last_utopia.c calls it from the tally's end on; the bad ending comes after it (ending.c).

   Spa has the platform on plane 1, which stays, and the Earth on plane 2, which rises. Here the camera goes over the act's Earth and the player
   goes with it; the platform is laid over the act's cells through level.c's patch, in tiles that tools/convert_last_utopia_end.py has ready
   for each of its places: a place every 4 steps, two lines and a pixel from the last (spa's go by a line every 2 and a pixel every 4). */
#include "object.h"
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "anim.h"
#include "camera.h"
#include "collision.h"
#include "frames_last_utopia.h"
#include "last_utopia_end.h"
#include "level.h"
#include "level_data.h"
#include "player.h"
#include "sound.h"
#include "sprites.h"
#include "tally.h"

#define DEBRIS ZONE_MADE                        /* a = its frame; its x and y are the Pocket's screen's in 8.8, OUT pixels on */
#define EXPLOSION (ZONE_MADE + 1)
#define OUT 0x28                                /* a piece goes 20h off the screen */
#define ANI_DUCK 0x398762UL                     /* its first frame is PlrAni_BadDuck's (3A5953h), the only one with no speed */
#define CAMERA_Y (act.height * 32 - 0x94 - FALL_CAMERA_Y)       /* spa's, up (main.c's GG_CAMERA_Y) */
#define RAIL_X 72                               /* the platform's rail, on the Pocket's screen */
#define RAIL_Y 120
#define TILES_A_STEP 13

enum { FALL_NEW, FALL_WAIT, FALL_SHAKE, FALL_DEBRIS, FALL_DRIFT, FALL_WHITE, FALL_OVER };

typedef struct
{
	uint8_t intro, phase;                       /* zone_last_utopia.c's */
	uint8_t state, timer;
	uint8_t place, tick;                        /* the platform's; the step of it */
	uint8_t earth, sent, list;                  /* how many of the Earth's tiles have gone; and of the place whose tiles go */
	uint8_t patched;                            /* the platform is the patch's, its rail a sprite */
	uint8_t shake, spawn, level;                /* SetCameraShake's step, 16 none; the steps to the next debris; the colours' */
	uint8_t lift;                               /* the shake that the camera has */
	uint8_t held_rail, held[7];                 /* the debris's three and the explosions' four: each is every piece's */
} Fall;
#define fall (*(Fall *)zone_ram)

/* the patch for the place: its 3 rows, under the 2 that it leaves to the Earth */
static void lay_platform(void)
{
	const uint8_t *cells;
	const uint16_t *under;
	uint8_t *to = (uint8_t *)level_patch_cells;
	const uint8_t column = (uint8_t)((FALL_CAMERA_X + fall.place) >> 3) - FALL_MAP_X;
	const uint8_t row = (uint8_t)((FALL_TOP + 2 * fall.place) >> 3) - FALL_MAP_Y - 2;
	const uint8_t slots = FALL_SLOTS + FALL_EARTH + (fall.place & 1 ? FALL_PLACE_SLOTS : 0);
	uint8_t y, x, cell;

	SMS_mapROMBank(FALL_BANK);
	cells = ((const uint8_t **)FALL_PLACES_AT)[fall.place] + 2;
	cells += 1 + *cells;
	under = (const uint16_t *)FALL_UNDER_AT + (uint16_t)row * FALL_UNDER_WIDE + column;
	for (y = FALL_ROWS + 2; y; y--, under += FALL_UNDER_WIDE)
	{
		memcpy(to, under, FALL_ACROSS * 2);
		if (y > FALL_ROWS)
		{
			to += FALL_ACROSS * 2;
			continue;
		}
		for (x = FALL_ACROSS; x; x--)
		{
			cell = *cells++;
			if (cell == 0xFF)
			{
				to += 2;
				continue;
			}
			*to++ = slots + (cell & 0x3F);
			*to++ = cell >> 5 & 6;              /* its flips */
		}
	}
	level_patch_x = FALL_MAP_X + column;
	level_patch_y = FALL_MAP_Y + row;
	level_patch_columns = FALL_ACROSS;
	level_patch_rows = FALL_ROWS + 2;
	level_patch_on = 1;
	fall.patched = 1;
}

/* some of the tiles of the place `list`, in the slots the other place has not; first the Earth's own */
static void send_tiles(void)
{
	const uint8_t *place;
	const uint16_t *earth = (const uint16_t *)FALL_EARTH_AT + fall.earth;
	const unsigned int bank = (unsigned int)(FALL_BANK - act.tiles_bank) << 9;
	unsigned int first;
	uint8_t n = TILES_A_STEP;

	SMS_mapROMBank(FALL_BANK);
	for (; n && fall.earth < FALL_EARTH; n--, fall.earth++)
		level_queue_tile(bank + *earth++, FALL_SLOTS + fall.earth);
	if (fall.list == FALL_PLACES)
		return;
	place = ((const uint8_t **)FALL_PLACES_AT)[fall.list];
	first = bank + *(const uint16_t *)place;
	for (place += 2; n && fall.sent < *place; n--, fall.sent++)
		level_queue_tile(first + place[1 + fall.sent], FALL_SLOTS + FALL_EARTH + (fall.list & 1 ? FALL_PLACE_SLOTS : 0) + fall.sent);
}

/* The camera at the place, less the shake (step_place takes the player along: he stays on the screen but for the shake) */
static void set_camera(uint8_t shake)
{
	cam.pos_x = cam.min_x = cam.max_x = FALL_CAMERA_X + fall.place;
	cam.pos_y = cam.min_y = cam.max_y = CAMERA_Y - 2 * fall.place - shake;
	fall.lift = shake;
}

/* the platform's next place: the camera goes to it in a step, and the patch with that step's scroll in the next; then its tiles can go */
static void step_place(void)
{
	switch (fall.tick)
	{
	case 0:
		if (fall.list == fall.place + 1 && tile_queue_head == tile_queue_end && fall.place + 1 < FALL_PLACES)
		{
			fall.place++;
			player.x++;
			player.y -= 2;
			fall.tick = 1;
		}
		return;
	case 1:
		lay_platform();
		break;
	case 2:
		fall.list = fall.place + 1;
		fall.sent = 0;
		send_tiles();
		break;
	case 3:
		send_tiles();
		fall.tick = 0;
		return;
	}
	fall.tick++;
}

/* level_text_colours with so much more red (0 to 15), and of the other two */
static void add_colour(uint8_t red, uint8_t rest) __naked
{
	(void)red;
	(void)rest;
	__asm
		ld	d, a                    ; the red
		ld	e, l                    ; the blue
		ld	a, l
		rlca
		rlca
		rlca
		rlca
		ld	c, a                    ; the green, in its place
		ld	hl, #_level_text_colours
		ld	b, #32                  ; HL: a colour, B: how many are left
	00001$:
		push	bc
		ld	a, (hl)                 ; its red, the low half of its first byte; past 15, 15
		and	a, #0x0F
		add	a, d
		cp	a, #16
		jr	C, 00002$
		ld	a, #15
	00002$:
		ld	b, a                    ; B: the new red
		ld	a, (hl)                 ; its green, the high half, the same
		and	a, #0xF0
		add	a, c
		jr	NC, 00003$
		ld	a, #0xF0
	00003$:
		or	a, b                    ; both back
		ld	(hl), a
		inc	hl
		ld	a, (hl)                 ; its blue, the second byte
		add	a, e
		cp	a, #16
		jr	C, 00004$
		ld	a, #15
	00004$:
		ld	(hl), a
		inc	hl
		pop	bc
		djnz	00001$
		ret
	__endasm;
}

/* SetGlobalFade2: the act's colours with more red, or of the three */
static void tint(uint8_t red, uint8_t rest)
{
	while (level_text_on)                       /* the last step's */
		__asm__("halt");
	SMS_mapROMBank(act_bank);
	memcpy(level_text_colours, (const void *)PALETTE_AT, 32);
	memcpy(level_text_colours + 16, (const void *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32), 32);
	level_text_colours[13] = 0x000;             /* the boss's, which the platform has too */
	level_text_colours[14] = 0x080;
	add_colour(red, rest);
	level_patch_colours[0] = level_text_colours[13];
	level_patch_colours[1] = level_text_colours[14];
	level_text_count = 0;
	level_text_colours_on = 1;
	level_text_on = 1;
}

/* Boss6_Throw: from under the screen, up or leftwards */
static void throw(uint8_t type)
{
	int16_t cosine, sine;
	uint8_t shape;
	Object *o = objects;

	while (o->type)
		if (++o == objects + OBJECTS)
			return;
	o->type = type;
	o->x = 0x20 + OUT + (object_random() & 0x7F) << 8;
	o->y = (int16_t)(0xAAu + OUT << 8);
	o->ani = 0;
	coll_sine(0x40 + (object_random() & 0x1F), 0xA00, &cosine, &sine);
	o->speed_x = cosine;
	o->speed_y = -sine;
	shape = object_random() & 7;                /* SetDebrisShape */
	o->a = shape < 2 ? 0 : shape < 6 ? 1 : 2;
}

/* its x and y with their speeds */
static void fly(Object *o) __naked
{
	(void)o;
	__asm
		ld	de, #4                  ; x
		add	hl, de
		ld	e, l
		ld	d, h
		ld	bc, #6
		add	hl, bc                  ; speed_x
		ex	de, hl                  ; HL: x, then y; DE: the speed of each
		ld	b, #2
	00001$:
		ld	a, (de)                 ; the two bytes of the speed added
		add	a, (hl)
		ld	(hl), a
		inc	hl
		inc	de
		ld	a, (de)
		adc	a, (hl)
		ld	(hl), a
		inc	hl
		inc	de
		djnz	00001$
		ret
	__endasm;
}

/* Boss6_BadEndDbr: each 2 to 5 steps two more pieces and an explosion; and all of them a step on, and drawn until they are off the
   screen or the explosion is over */
static void step_debris(void)
{
	static const uint16_t frames[7] = { FRAME_LUDebris_0, FRAME_LUDebris_1, FRAME_LUDebris_2, FRAME_BossBoom_0, FRAME_BossBoom_1, FRAME_BossBoom_2, FRAME_BossBoom_3 };
	Object *o;
	uint8_t n, frame, x, y;

	if (!--fall.spawn)
	{
		throw(DEBRIS);
		throw(DEBRIS);
		throw(EXPLOSION);
		fall.spawn = (object_random() & 3) + 2;
	}
	for (o = objects, n = OBJECTS; n; n--, o++)
	{
		if (o->type != DEBRIS && o->type != EXPLOSION)
			continue;
		fly(o);
		x = ((const uint8_t *)&o->x)[1];
		y = ((const uint8_t *)&o->y)[1];
		if (y < OUT - 0x20 || x < OUT - 0x20 || o->type == EXPLOSION && o->ani == 8)
		{
			o->type = 0;
			continue;
		}
		frame = o->a;
		if (o->type == EXPLOSION)
			frame = 3 + (o->ani++ >> 1);
		sprites_draw(frames[frame] * 4, (int)x - OUT, (int)y - OUT, fall.held + frame);
	}
}

/* The end's step, by fall.state: a wait, in which the platform becomes the patch's; the shake; the debris; the Earth rising with the red
   flicker; and the fade to white, after which the tally is told that the act is over. The timers count steps */
void last_utopia_fall(void) __banked
{
	/* Boss6_Shake2, Boss6_Shake3: how many lines up */
	static const uint8_t shakes[2][16] = { { 3, 0, 2, 0, 5, 0, 2, 0, 4, 0, 3, 0, 2, 0, 6, 0 }, { 5, 0, 3, 0, 6, 1, 4, 0, 6, 0, 4, 0, 3, 0, 6, 0 } };
	uint8_t shake = 0;

	if (fall.state == FALL_NEW)
	{
		memset(&fall.state, 0, sizeof fall - 2);
		fall.shake = 16;
		memset(&fall.held_rail, SPRITE_NONE, 1 + sizeof fall.held);
		fall.timer = 0x2D;                      /* Boss6_BadEndExp */
		fall.state = FALL_WAIT;
	}
	if (fall.patched)
		sprites_draw(FRAME_LURail * 4, RAIL_X, RAIL_Y - fall.lift, &fall.held_rail);
	if (fall.state == FALL_OVER)
		return;
	if (fall.state >= FALL_DEBRIS)
		step_debris();
	fall.timer--;
	switch (fall.state)
	{
	case FALL_WAIT:
		if (fall.timer > 0x2D - 6)              /* the tiles of its first place, then it is the patch's */
			send_tiles();
		else if (!fall.patched && tile_queue_head == tile_queue_end)
			lay_platform();
		if (!fall.timer)
		{
			OBJECT_SOUND(0xAB);
			fall.timer = 0x1E;
			fall.state = FALL_SHAKE;
			fall.list = 1;
			fall.sent = 0;
		}
		return;
	case FALL_SHAKE:
		send_tiles();
		if (!fall.timer)
		{
			fall.timer = 0x11;
			fall.spawn = (object_random() & 3) + 2;
			fall.state = FALL_DEBRIS;
		}
		break;
	case FALL_DEBRIS:
		if (!fall.timer)
		{
			player_hold(ANI_DUCK);              /* Boss6_SonicDuck */
			player.ani_speed = 0;
			fall.timer = 0xB4;
			fall.state = FALL_DRIFT;
		}
		break;
	case FALL_DRIFT:
		step_place();
		fall.level = fall.level + 1 & 15;
		tint(fall.level, 0);
		if (!fall.timer)
		{
			fall.timer = 30;
			fall.state = FALL_WHITE;
		}
		break;
	case FALL_WHITE:
		if (fall.timer & 1)                     /* (the act's Earth ends there: the last places last twice as long) */
			step_place();
		fall.level = (31 - fall.timer) >> 1;
		tint(fall.level, fall.level);
		if (!fall.timer)
		{
			tally_then = TALLY_OVER;
			act_cleared = 2;
			fall.state = FALL_OVER;
		}
		break;
	}
	if (!(fall.timer & 15))
		fall.shake = 0;
	if (fall.shake < 16)
		shake = shakes[fall.state >= FALL_DRIFT][fall.shake++];
	set_camera(shake);
}
