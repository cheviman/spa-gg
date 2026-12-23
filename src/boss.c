/* spa-gg: Neo South Island's boss, from spa's bosses.c (Boss0_..., Boss_Eggface, BossEscape...): Eggman's tank with a
   hammer. It falls into the arena, goes from side to side out of the screen hammering, and when few hits are left it stops
   for a blow that shakes the ground, which hurts whoever stands on it.

   Its body is in the name table (tools/convert_boss.py): each step level.c's patch has the cells of the body's place and of
   the one before, the act's own where the body has none; the hammer, the faces that are not the still one, the
   explosions and the escape are sprites. At each blow spa's body bounces 1 or 2 pixels every other step, and from 8 down in the great one (BobY):
   here the hammer does, and the body and its faces, by whole cells, only at the great one's start. */
#include "boss.h"
#include "sound.h"
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "acts.h"
#include "anim.h"
#include "boss_data.h"
#include "camera.h"
#include "game.h"
#include "goal.h"
#include "level.h"
#include "frames_neo_south_island.h"
#include "objects.h"
#include "player.h"
#include "sprites.h"

uint8_t boss_on;

enum { WAIT, FALL, SHAKE, LAUGH, FIGHT, BEATEN, STILL, RISE, FLEE, GONE };     /* Boss0_WaitDrop ... BossEscapeEnd */
/* the hammer's blows (BossMode): 0Bh going right, 0Ch going left, 0Dh and 0Eh the great one, standing still */
enum { BLOW_RIGHT, BLOW_LEFT, GREAT };
enum { FACE_STILL, FACE_LAUGH, FACE_HURT, FACE_BEATEN };

typedef struct { int8_t x, y; uint8_t w, h; } Box;
static const Box body_box = { -17, 2, 40, 36 };                                /* Boss0_MoveBox */
static const Box hammer_boxes[3] = { { -19, 18, 28, 13 }, { -32, 4, 24, 24 }, { -29, -14, 13, 27 } };

static uint8_t phase, timer;
static int16_t x, y, base_y;                    /* PosX, PosY, BaseY */
static uint8_t x_frac;
static int16_t speed_x, speed_y;
static uint8_t flip;                            /* 80h facing right */
static uint8_t hits, invulnerable;
static uint8_t blow, blow_step, pose, swings, weak;
static uint8_t bob, lift;                       /* the hammer's bounce and the body's */
static uint8_t face, face_step, laugh_step;
static uint8_t tracks_step;
static uint8_t tiles_sent;
static int16_t left_limit, right_limit;         /* the camera's in the arena */
static int16_t was_min_x, was_max_x, was_screen_y;
static uint16_t was_colours[2];
static const int8_t *shake;                     /* CamShakePtr */
static uint8_t random_state;

static int16_t hammer_x, hammer_y, hammer_speed_y;       /* once it flies */
static uint8_t hammer_step;
static int16_t wreck_x, wreck_y, wreck_speed_y;
static uint8_t wreck_on, hammer_flies;
static uint8_t held_hammer, held_face, held_wreck, held_escape;

#define BOOMS 3
typedef struct { int16_t x, y; uint8_t step, held; } Boom;
static Boom booms[BOOMS];

/* the body in the name table: its place in the step before */
static int16_t shown_column, shown_row;
static uint8_t shown_rows;

static const int8_t shake_big[] = { 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 2, 1,
                                    0, 1, 2, 1, 0, 1, -1 };        /* BossShakeBig */

#define POINT_Y (LEVEL_ROWS * 8 - 1)
#define LEVEL_ROWS (act.height * 4)

/* 1 when the box of the point (at_x, at_y), turned as the boss is, is over the player's low to high */
static uint8_t over(int16_t at_x, int16_t at_y, const Box *box, int8_t low, int8_t high)
{
	int16_t d = at_x - player.x;
	d += flip ? -box->x - (int16_t)box->w : box->x;
	if (d > 7 || d + box->w < -7)
		return 0;
	d = at_y - player.y + box->y;
	return d <= high && d + box->h >= low;
}

/* Coll_AtkPlrHurt's look: 1 when the box of the point is over the player's body, 13 pixels up and down from his point with the body box
   39939Eh, 10 with the others */
static uint8_t touched(int16_t at_x, int16_t at_y, const Box *box)
{
	const uint8_t half = player.body_box == 0x39939EUL ? 13 : 10;
	return player.body_box && !death_mode && over(at_x, at_y, box, -(int8_t)half, half);
}

/* It hurts him, and laughs */
static void hurt(void)
{
	if (objects_hurt())
	{
		face = FACE_LAUGH;
		face_step = 0;
	}
}

/* A random byte, moved on by the player's place too: for the explosions */
static uint8_t random_byte(void)
{
	random_state = random_state * 5 + 0x35 + (uint8_t)player.x;
	return random_state ^ random_state >> 3;
}

/* A frame of object_sprites.h at a point of the level (Y bottom-up), if it is near the screen; turn: 80h mirrored, 40h upside down */
static void draw(uint16_t frame, uint8_t turn, int16_t at_x, int16_t at_y, uint8_t *held)
{
	const int16_t sx = at_x - cam.pos_x, sy = cam.pos_y + 0x97 - at_y;
	if ((uint16_t)(sx + 40) < 240 && (uint16_t)(sy + 40) < 232)
		sprites_draw(frame * 4 + (turn >> 6), sx, sy, held);
}

/* The trigger's step, Obj12 at (at_x, at_y) (zone_neo_south_island.c's): 1 when the player is within 17 pixels to its sides, from 15 under it to
   163 over it. The fight is then set up: the camera's limits, the song, plane 1's cells in the arena away, the boss's two colours */
uint8_t boss_touch(int16_t at_x, int16_t at_y) __banked
{
	const int16_t dx = player.x - at_x, dy = player.y - at_y;
	uint8_t n, k;
	if (boss_on || death_mode || dx < -17 || dx > 17 || dy < -15 || dy > 163)
		return 0;
	/* Boss0_Load, Boss0_Init */
	boss_on = 1;
	goal_state = 0;
	phase = WAIT;
	timer = 0x3C;
	hits = option_easy ? 6 : 8;
	was_min_x = cam.min_x;
	was_max_x = cam.max_x;
	was_screen_y = plr_screen_y1;
	plr_screen_y1 = 0x6E;
	cam_two_way_y = 0;
	left_limit = right_limit = at_x - 0x40;
	x = at_x + 0x40;
	base_y = at_y - 1;
	y = base_y + 0x98;
	x_frac = 0;
	speed_x = -0x180;
	flip = 0;
	invulnerable = 0;
	blow = BLOW_LEFT;
	blow_step = pose = swings = weak = bob = lift = 0;
	face = FACE_STILL;
	tracks_step = tiles_sent = 0;
	shake = 0;
	hammer_flies = wreck_on = 0;
	held_hammer = held_face = held_wreck = held_escape = SPRITE_NONE;
	for (n = 0; n < BOOMS; n++)
		booms[n].step = 0;
	shown_rows = 0;
	sound_fast = 0;
	sound_song = 0x3E;
	for (k = 0; k < BOSS_PLANE1_HIGH; k++)      /* InitBossPlane */
		for (n = 0; n < BOSS_PLANE1_WIDE; n++)
			level_take_wall((BOSS_PLANE1_X + n) * 16, (BOSS_PLANE1_Y + k) * 16);
	SMS_mapROMBank(act_bank);
	memcpy(was_colours, (const uint8_t *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32) + BOSS_SKIN * 2, 4);
	level_patch_rows = 0;
	level_patch_colours[0] = BOSS_SKIN_COLOUR;
	level_patch_colours[1] = 0;
	level_patch_on = 1;
	return 1;
}

/* The camera's limits come to the arena's 4 pixels a step (he may have come facing left) */
static void limits(void)
{
	cam.min_x = cam.pos_x + 4 < left_limit ? cam.pos_x + 4 : left_limit;
	cam.max_x = cam.pos_x - 4 > right_limit ? cam.pos_x - 4 : right_limit;
}

/* A row of the body over the act's cells, run_on or run_back by its side: ~80 cycles a cell (in C the body took ~50,000 a step) */
static uint8_t run_cells;                       /* how many cells of it */

/* The body facing left: its entries from the one at map on, over the cells at to; where the body has none the act's stays */
static void run_on(const uint8_t *map, uint16_t *to) __naked
{
	(void)map;
	(void)to;
	__asm
		; at the entry HL: the body map, at an entry of its row; DE: the patch cell it goes to
		ld	a, (_run_cells)
		ld	b, a                        ; B: the cells left
	00001$:
		ld	c, (hl)                     ; the entry of the body, low byte in C, high in A
		inc	hl
		ld	a, (hl)
		inc	hl
		or	a, a                        ; a high byte of 0: the body has nothing in this cell
		jr	Z, 00002$
		ex	de, hl                      ; the entry over the one of the act
		ld	(hl), c
		inc	hl
		ld	(hl), a
		inc	hl
		ex	de, hl
		djnz	00001$
		ret
	00002$:
		inc	de                          ; the cell of the act stays
		inc	de
		djnz	00001$
		ret
	__endasm;
}

/* The same for the body facing right: map is at an entry's high byte, the entries are taken from there back, and each tile is flipped */
static void run_back(const uint8_t *map, uint16_t *to) __naked
{
	(void)map;
	(void)to;
	__asm
		; at the entry HL: the high byte of an entry of the body map; DE: the patch cell it goes to
		ld	a, (_run_cells)
		ld	b, a                        ; B: the cells left
	00011$:
		ld	a, (hl)                     ; the entry, backwards: high byte in A, low in C
		dec	hl
		ld	c, (hl)
		dec	hl
		or	a, a                        ; 0: nothing of the body here
		jr	Z, 00012$
		xor	a, #0x02                    ; the bit that flips a tile left to right
		ex	de, hl                      ; the entry over the one of the act
		ld	(hl), c
		inc	hl
		ld	(hl), a
		inc	hl
		ex	de, hl
		djnz	00011$
		ret
	00012$:
		inc	de                          ; the cell of the act stays
		inc	de
		djnz	00011$
		ret
	__endasm;
}

/* The body's cells for the step: rows of them from its top (0: it is gone), at x, y */
static void draw_body(uint8_t rows)
{
	const int16_t even = x & ~1;
	const uint16_t *map, *under, *row_map;
	uint16_t *to = level_patch_cells;
	int16_t column, row = 0, from, end, top, bottom, from_window;
	int8_t k;
	uint8_t n, wide, first;

	if (!rows && !shown_rows)
		return;
	column = (flip ? even + 31 - BOSS_COLUMNS * 8 + 8 : even - 32) >> 3;
	row = (LEVEL_ROWS * 8 - 1 - 39 - y - lift) >> 3;
	from = top = 0;
	end = bottom = 0;
	if (rows)
	{
		from = column;
		end = column + BOSS_COLUMNS;
		top = row;
		bottom = row + rows;
	}
	if (shown_rows)
	{
		if (!rows)
		{
			from = shown_column;
			end = shown_column + BOSS_COLUMNS;
			top = shown_row;
			bottom = shown_row + shown_rows;
		}
		else
		{
			if (shown_column < from) from = shown_column;
			if (shown_column + BOSS_COLUMNS > end) end = shown_column + BOSS_COLUMNS;
			if (shown_row < top) top = shown_row;
			if (shown_row + shown_rows > bottom) bottom = shown_row + shown_rows;
		}
	}
	shown_column = column;
	shown_row = row;
	shown_rows = rows;
	/* only the cells the window has, and the arena's */
	from_window = level_window_x;
	if (from < from_window) from = from_window;
	if (end > from_window + 28) end = from_window + 28;
	if (from < BOSS_UNDER_X) from = BOSS_UNDER_X;
	if (end > BOSS_UNDER_X + BOSS_UNDER_WIDE) end = BOSS_UNDER_X + BOSS_UNDER_WIDE;
	if (top < BOSS_UNDER_Y) top = BOSS_UNDER_Y;
	if (bottom > BOSS_UNDER_Y + BOSS_UNDER_HIGH) bottom = BOSS_UNDER_Y + BOSS_UNDER_HIGH;
	if (from >= end || top >= bottom)
		return;
	if (end - from > PATCH_COLUMNS) end = from + PATCH_COLUMNS;
	if (bottom - top > PATCH_ROWS) bottom = top + PATCH_ROWS;
	wide = end - from;
	level_patch_x = from;
	level_patch_y = top;
	level_patch_columns = wide;
	level_patch_rows = bottom - top;

	SMS_mapROMBank(BOSS_BANK);
	n = flip ? (uint8_t)-even & 7 : (uint8_t)even & 7;                          /* where it is in its first cell */
	map = (const uint16_t *)BOSS_MAPS_AT + (n | (tracks_step >= 6)) * (BOSS_ROWS * BOSS_COLUMNS);
	under = (const uint16_t *)BOSS_UNDER_AT + (top - BOSS_UNDER_Y) * BOSS_UNDER_WIDE + (from - BOSS_UNDER_X);
	/* its cells among the patch's: the first one, how many */
	first = 0;
	k = flip ? column + BOSS_COLUMNS - 1 - from : from - column;
	if (!flip && k < 0)
	{
		first = -k;
		k = 0;
	}
	else if (flip && k >= BOSS_COLUMNS)
	{
		first = k - (BOSS_COLUMNS - 1);
		k = BOSS_COLUMNS - 1;
	}
	run_cells = k < 0 || k >= BOSS_COLUMNS ? 0 : flip ? k + 1 : BOSS_COLUMNS - k;
	if (first >= wide)
		run_cells = 0;
	else if (run_cells > (uint8_t)(wide - first))
		run_cells = wide - first;
	map += k;
	for (; top < bottom; top++, under += BOSS_UNDER_WIDE, to += wide)
	{
		memcpy(to, under, wide * 2);
		if (run_cells && top >= row && top < row + rows)
		{
			row_map = map + (uint8_t)(top - row) * BOSS_COLUMNS;
			if (flip)
				run_back((const uint8_t *)row_map + 1, to + first);
			else
				run_on((const uint8_t *)row_map, to + first);
		}
	}
}

/* ---- the hammer ---- */

/* A blow's step (Boss0_HmrSmash1 to 3): raised, halfway, on the ground, halfway; 1 at its end */
static uint8_t swing(void)
{
	static const uint8_t raised[3] = { 13, 20, 44 }, halfway[3] = { 2, 2, 1 }, ground[3] = { 11, 19, 41 };
	static const uint8_t bounces[3] = { 5, 9, 25 }, great[13] = { 8, 6, 4, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1 };
	uint8_t at = blow_step++;

	pose = bob = lift = 0;
	if (at < raised[blow])
		return 0;
	at -= raised[blow];
	pose = 1;
	if (at < halfway[blow])
		return 0;
	at -= halfway[blow];
	if (at < ground[blow])
	{
		pose = 2;
		if (at & 1 && at <= bounces[blow])
		{
			bob = blow == GREAT ? great[at >> 1] : at == 1 ? 2 : 1;
			if (bob >= 4)
				lift = 8;
		}
		if (!at)
		{
			OBJECT_SOUND(blow == GREAT ? 0xBA : 0xBB);
			if (blow == GREAT)
			{
				shake = shake_big;
				if (!(player.flags & 2))        /* IsPlayerInAir */
					hurt();
			}
		}
		return 0;
	}
	if (at - ground[blow] < 3)
		return 0;
	blow_step = 0;
	return 1;
}

/* The hammer's step, on the boss or, once he is beaten, flying off up and forward, 3 pixels a step each way, until it is off the screen */
static void hammer(void)
{
	/* HmrFly: the pose and the turn */
	static const uint8_t flight[8] = { 0, 1, 2, 0x41, 0x40, 0xC1, 0x82, 0x81 };
	const int16_t at_x = (x & ~1) + (flip ? 0x18 : -0x18), at_y = y + 0x0F + bob;
	uint8_t n;

	if (phase == FIGHT && touched(at_x, at_y, hammer_boxes + pose))
		hurt();
	if (!hammer_flies)
	{
		for (n = 0; n < 3; n++)                 /* its 3 poses stay in VRAM */
			sprites_keep((FRAME_BossHammer_0 + n) * 4 + (flip >> 6));
		draw(FRAME_BossHammer_0 + pose, flip, at_x, at_y, &held_hammer);
		return;
	}
	hammer_x += flip ? 3 : -3;
	hammer_y += 3;
	if ((uint16_t)(hammer_x - cam.pos_x + 0x40) >= 0x120 || (uint16_t)(hammer_y - cam.pos_y + 0x40) >= 0x118)
	{
		hammer_flies = 0;
		held_hammer = SPRITE_NONE;
		return;
	}
	n = flight[hammer_step++ & 7];
	draw(FRAME_BossHammer_0 + (n & 3), (n & 0xC0) ^ flip, hammer_x, hammer_y, &held_hammer);
}

/* ---- the face and the explosions ---- */

/* Eggman's face over the body: a sprite but for the still one; the laugh lasts 36 steps, the hurt one 15 */
static void draw_face(void)
{
	uint8_t frame = 0;
	switch (face)
	{
	case FACE_STILL:                            /* the body has it */
		held_face = SPRITE_NONE;
		return;
	case FACE_LAUGH:
		if (++laugh_step == 6)                  /* 3 steps each */
			laugh_step = 0;
		frame = laugh_step >= 3;
		if (++face_step == 36)
			face = FACE_STILL;
		break;
	case FACE_HURT:
		frame = 2;
		if (++face_step == 15)
			face = FACE_STILL;
		break;
	case FACE_BEATEN:
		frame = 3;
		break;
	}
	draw(FRAME_BossFace_0 + frame, flip, x & ~1, y + lift, &held_face);
}

/* The explosions' step: 4 frames of 2 steps each */
static void explosions(void)
{
	Boom *boom = booms;
	uint8_t n, k;
	for (n = 0; n < BOOMS; n++, boom++)
		if (boom->step)
		{
			k = boom->step - 1 >> 1;
			if (k == 4)
				boom->step = 0;
			else
			{
				boom->step++;
				draw(FRAME_BossBoom_0 + k, 0, boom->x, boom->y, &boom->held);
			}
		}
}

/* BossExplodeLd: a new explosion around the boss, up to 16 pixels each way, if one of the BOOMS is free; not all of them sound */
static void explosion(void)
{
	Boom *boom = booms;
	uint8_t n;
	for (n = BOOMS; n && boom->step; n--)
		boom++;
	if (!n)
		return;
	boom->x = x + (random_byte() & 0x1F) - 0x10;
	boom->y = y + 0x10 + (random_byte() & 0x1F) - 0x10;
	boom->step = 1;
	boom->held = SPRITE_NONE;
	if (!(random_byte() & 0x22))
		OBJECT_SOUND(0x8A);
}

/* ---- the fight ---- */

/* The last hit: the hammer flies off, the tracks fall, and explosions for 75 steps */
static void beaten(void)
{
	sound_song = SOUND_NO_SONG;
	OBJECT_SOUND(0x8A);
	face = FACE_BEATEN;
	bob = lift = 0;
	hammer_flies = 1;                           /* Boss0_HmrFly */
	hammer_x = (x & ~1) + (flip ? 0x18 : -0x18);
	hammer_y = y + 0x0F;
	hammer_step = 0;
	wreck_on = 1;                               /* Boss0_WreckLoad: the tracks fall */
	wreck_x = x & ~1;
	wreck_y = y;
	wreck_speed_y = 0;
	timer = 0x4B;
	phase = BEATEN;
}

/* It turns at 48h past the camera's left and E8h past its right limit */
static void go(void)
{
	const uint8_t low = (uint8_t)speed_x, frac = x_frac + low;
	if (x <= left_limit - 0x48 && speed_x < 0 || x >= right_limit + 0xE8 && speed_x > 0)
	{
		speed_x = -speed_x;
		flip ^= 0x80;
		swings = 0;
		blow = blow == BLOW_LEFT ? BLOW_RIGHT : BLOW_LEFT;
		blow_step = 0;
		if (hits <= 4)
			weak = 1;
	}
	x += (int8_t)(speed_x >> 8) + (uint8_t)(x_frac = frac, frac < low);
	if (++tracks_step == 12)
		tracks_step = 0;
}

/* boss0_main: a step of the fight: the player's hits, the body's on him, the hammer's blow and the way on, which stops for the great blow */
static void fight(void)
{
	const uint8_t attacks = player.atk_box != 0 && !death_mode;

	if (attacks && !invulnerable && over(x, y, &body_box, player.atk_box == 0x3993B0UL ? -7 : -10, 10))
	{
		player.flags |= 8;                      /* PlrSetRebound */
		invulnerable = 0x1E;
		if (!--hits)
		{
			game_score(4, 1);                   /* AddScore1000 */
			beaten();
			return;
		}
		OBJECT_SOUND(0x8B);
		face = FACE_HURT;
		face_step = 0;
	}
	else if (!attacks && touched(x, y, &body_box))
		hurt();
	if (swing())
	{
		if (blow == GREAT)                      /* on again */
			blow = flip ? BLOW_RIGHT : BLOW_LEFT;
		else if (++swings == (flip ? 3 : 2) && weak)
		{
			blow = GREAT;
			return;
		}
	}
	if (blow != GREAT)
		go();
}

/* BossEscapeEnd, BossFreeCamera, Boss0_EndCamX: it is over: the act's camera limits, colours and song again */
static void leave(void)
{
	boss_on = 0;
	cam.min_x = was_min_x;
	cam.max_x = was_max_x;
	plr_screen_y1 = was_screen_y;
	cam_two_way_x = cam_two_way_y = 0;
	level_patch_colours[0] = was_colours[0];
	level_patch_colours[1] = was_colours[1];
	level_patch_rows = 0;
	game_song_back();
}

/* The boss's step (main.c's, with boss_on 1): the arena's limits, the shake and the flash, the phase's work and last what is shown: the
   sprites, and the body into level.c's patch. Its hits are looked for in it, after the player's step */
void boss_step(void) __banked
{
	uint8_t n;

	limits();
	level_shake = 0;
	if (shake)
	{
		level_shake = *shake++;
		if (*shake < 0)
			shake = 0;
	}
	level_patch_colours[1] = 0;
	if (invulnerable && --invulnerable & 1)
		level_patch_colours[1] = 0x0FFF;
	switch (phase)
	{
	case WAIT:                                  /* its tiles go to VRAM meanwhile */
		SMS_mapROMBank(BOSS_BANK);
		for (n = 4; n && tiles_sent < BOSS_TILES; n--, tiles_sent++)
			level_queue_tile(((unsigned int)(BOSS_BANK - act.tiles_bank) << 9) + tiles_sent + (cur_player_chr ? BOSS_TILES : 0),
			                 ((const uint8_t *)BOSS_SLOTS_AT)[tiles_sent]);
		level_patch_rows = 0;
		if (timer)
			timer--;
		if (!timer && tiles_sent == BOSS_TILES)
		{
			OBJECT_SOUND(0xBC);
			phase = FALL;
		}
		return;
	case FALL:
		y -= 4;
		if (y <= base_y)
		{
			y = base_y;
			shake = shake_big;
			OBJECT_SOUND(0xBA);
			timer = 0x23;
			phase = SHAKE;
		}
		break;
	case SHAKE:
		if (!--timer)
		{
			face = FACE_LAUGH;
			face_step = 0;
			timer = 0x2E;
			phase = LAUGH;
		}
		break;
	case LAUGH:
		if (!--timer)
		{
			left_limit -= 0x28;
			phase = FIGHT;
		}
		break;
	case FIGHT:
		fight();
		break;
	case BEATEN:                                /* Boss0_Defeated */
		if (!(--timer & 3) && timer)
			explosion();
		if (timer == 0x40)
			y -= 8;                             /* down on the ground without its tracks */
		if (!timer)
		{
			timer = 0x14;
			phase = STILL;
		}
		break;
	case STILL:
		if (!--timer)
		{
			OBJECT_SOUND(0xB9);
			timer = 0x1E;
			phase = RISE;
		}
		break;
	case RISE:
		y += 2;
		if (!--timer)
		{
			flip = 0x80;
			phase = FLEE;
		}
		break;
	case FLEE:
		x += 5;
		y += (uint8_t)x & 1;
		if ((uint16_t)(x - cam.pos_x + 0x40) >= 0x120)
		{
			timer = 0x14;
			phase = GONE;
		}
		break;
	case GONE:
		if (!--timer)
		{
			leave();
			return;
		}
		break;
	}
	level_patch_rows = 0;
	explosions();
	if (phase < STILL)
	{
		if (phase < BEATEN || hammer_flies)
			hammer();
		draw_face();
		draw_body(phase == BEATEN ? BOSS_ROWS - 1 : BOSS_ROWS);
	}
	else
	{
		draw_body(0);
		if (phase != GONE)
			draw(FRAME_BossEscape, flip, x, y, &held_escape);
	}
	if (wreck_on)                               /* Boss0_WreckFall */
	{
		wreck_y += wreck_speed_y >> 8;
		wreck_speed_y -= 0x80;
		if ((uint16_t)(wreck_y - cam.pos_y + 0x40) >= 0x118)
			wreck_on = 0;
		else
			draw(FRAME_BossWreck, flip, wreck_x, wreck_y, &held_wreck);
	}
}
