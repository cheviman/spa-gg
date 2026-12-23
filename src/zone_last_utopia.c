/* spa-gg: Last Utopia, ported from spa's player_scenes.c (Plr_LU...), zone_chaotic_space.c (LUIntro_...) and
   boss_last_utopia.c (the names in the comments are spa's). zone_last_utopia() is its step: objects.c calls it after the
   common objects'.

   The act: Eggman runs away, the player runs in after him to the boss, a machine with an arm. It dashes across the
   screen, shoots its fist, spins with its arms out, or catches the player and throws him. Beaten, Eggman flies off to the
   platform's end. With the six Chaos Emeralds and the one knocked out of the boss (to_space) he gets away, the act ends at a wall there, and
   after the tally the player turns Super and flies away, to Chaotic Space (super_step); without them touching Eggman ends the act,
   and after the tally all falls (zone_last_utopia_end.c) and the bad ending comes (ending.c).

   The body is in the name table (tools/convert_boss_last_utopia.py) by 4 pixels, through level.c's patch, as boss.c's;
   the rest are sprites. The tiles of its edge have behind them what the act has there, the sky or a cloud (look_behind). As it waits
   it bobs by 4 lines (spa's goes 4 up and 4 down by 1); its spin has spa's 8 turns, at spa's speeds. The shake of a line
   before it shoots its fist is only its sprites'. */
#include "object_code.h"
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "anim.h"
#include "boss.h"
#include "boss6_data.h"
#include "frames_last_utopia.h"
#include "game.h"
#include "save.h"
#include "tally.h"

#define ST_LU_WAIT_START 0x399964UL
#define ST_WALKING 0x399EE5UL
#define ANI_GRABBED 0x398D4AUL                  /* PlrAni_Grab0, and one each 6 bytes (PlrAni_Grabbed) */

#define BASE_Y 0xF8                             /* the floor */
#define STOP_X 0x220
#define LEFT_LIMIT (STOP_X - 0x78)              /* the camera's in the fight */
#define RIGHT_LIMIT (STOP_X - 0x28)
#define LAST_LIMIT 0x370                        /* and its right one after it */
#define EGGMAN_STOP 0x3E4
#define AWAY_STOP (EGGMAN_STOP + 0x50)          /* where he is gone, when he gets away */
#define WALL_X 0x3A0                            /* Boss6_Wall's, less half the player */

enum { INTRO_NEW, INTRO_EGGMAN, INTRO_RUN, INTRO_SLOW, INTRO_DONE };
enum { OFF, LOCK, APPEAR, RISE, PART_ON, GEM_COMES, DROP, RISE_MORE, START, PICK,
       DASH_PREP, DASH, DASH_BACK,              /* off the screen and back in */
       SHAKE, RECOIL, RETURN,                   /* it shoots its fist, is pushed back by it, comes back */
       SPIN_UP, SPIN, SPIN_MOVE, SPIN_DOWN, SPIN_END,       /* it turns faster, across the screen, slower */
       GRAB_PREP, GRAB_WAIT, GRAB_LUNGE, GRAB_TRY, GRAB_MISS, GRAB_HOLD, GRAB_THROW, GRAB_DASH, GRAB_BACK,
       BEATEN, BEATEN_WAIT, BEATEN_STILL,
       EGGMAN_UP, EGGMAN_FLY, EGGMAN_LEAD, EGGMAN_WAIT, EGGMAN_HIT, OVER, EGGMAN_AWAY,
       FALLING };                               /* (zone_last_utopia_end.c's: it asks phase, and begins with timer 0) */
enum { FACE_STILL, FACE_LAUGH, FACE_HURT, FACE_BEATEN, FACE_DASH, FACE_GEM, FACE_NONE };
enum { FIST_HELD, FIST_FLIES, FIST_WAITS, FIST_BACK };
enum { GEM_NONE, GEM_WAIT, GEM_UP, GEM_RIGHT, GEM_DOWN, GEM_SET, GEM_HELD, GEM_LOOSE };
enum { FREE, HELD, THROWN };                    /* the player */
/* the body's pictures: its side at 0 and at 4 pixels of a cell, the two a row lower (over the clouds), the two 4 lines lower,
   the spin's (spa's 1 to 6: SPUN + 1 is the front) */
enum { SIDE, SIDE_HALF, SIDE_LOW, HALF_LOW, SIDE_DOWN, HALF_DOWN, SPUN = 5, NO_BODY = 12 };
/* the lists of its tiles (tools/convert_boss_last_utopia.py): the side's; the side's at 4 pixels, after a spin; the bob's; the
   spin's; its last picture's */
enum { LIST_COMING, LIST_HALF, LIST_DOWN, LIST_HALF_DOWN, LIST_SPIN, LIST_TURNING };

typedef struct { int16_t x, y; uint8_t step, held; } Boom;
#define BOOMS 3

typedef struct
{
	uint8_t intro, phase, timer;
	int16_t x, y;                               /* spa's PosX, PosY; Eggman's before and after the fight */
	uint8_t x_frac, y_frac;
	int16_t speed_x, speed_y;
	int16_t show_x, show_y;                     /* where the body is drawn: by 4 pixels, down by 8 but for its bob */
	uint8_t flip;                               /* 80h facing right */
	uint8_t hits, invulnerable, harmful;
	uint8_t face, face_step, ani;
	const uint8_t *script;                      /* the arm's (Boss6_Scr...) */
	uint8_t script_timer, told;
	uint8_t arm, fist;                          /* their angles; NO_ARM */
	uint8_t fist_state, fist_harmful, fist_timer;
	int16_t fist_x, fist_y, fist_from;
	uint8_t grab, player;                       /* how he is held, his frame */
	uint8_t turn;                               /* the spin's: spin_turns' one, from 1 */
	uint8_t angle;                              /* the bob's */
	uint8_t flash;                              /* BossPalFlash's */
	uint8_t list, sent, there, send_wait;       /* the tiles that go to VRAM; how many are in it */
	union
	{
		int16_t piece_speed;                    /* the arm falls off */
		struct { uint8_t turn_timer, turn_speed; };     /* spa's AniTimer, AniSpeed: a turn each 256 */
	};
	uint8_t gem, gem_timer, gem_hits, gem_invulnerable, gem_lost;       /* (gem_lost: 1 out of the boss, 2 the player's) */
	int16_t gem_x, gem_y, gem_speed_x, gem_speed_y;
	uint8_t gem_x_frac, gem_y_frac;
	uint8_t held_arm, held_fist, held_face, held_gem, held_fire;
	uint8_t super;
	Boom booms[BOOMS];
	uint8_t shown_column, shown_row, shown_pose, shown_flip, shown_window_x, shown_window_y;     /* the body on the screen */
	uint8_t looked;                             /* its holes are as what is behind it */
} LastUtopia;
#define lu (*(LastUtopia *)zone_ram)
typedef char it_fits[sizeof(LastUtopia) <= ZONE_RAM ? 1 : -1];
#define NO_ARM 0xFF

/* ---- the arm's scripts: the steps, the arm's angle, the fist's; 0 steps: for good ---- */

#define GRABBED 0xF6                            /* sb6_Write4A: the player's frame */
#define TOLD 0xF5
#define SOUND 0xF4
#define FIST_OFF 0xFD
static const uint8_t script_appear[] = { 0, 5, 4 };
static const uint8_t script_drop[] = { 4, 5, 4, 5, 5, 3 };                  /* (runs on into the next) */
static const uint8_t script_rest[] = { 0, 6, 3 };
static const uint8_t script_dash[] = { 2, 5, 3, 0, 4, 3 };
static const uint8_t script_lunge[] = { 3, 5, 3, 3, 4, 3, 0, 3, 3 };
static const uint8_t script_recoil[] = { 3, 4, 3, 3, 5, 3, 0, 6, 3 };
static const uint8_t script_before_grab[] = { 3, 5, 3, 3, 4, 3, 3, 3, 2, 3, 2, 1, 3, 1, 1, 0, 0, 1 };
static const uint8_t script_grab[] = { 2, 1, 1, 2, 2, 2, FIST_OFF, 0, 3, 3 };
static const uint8_t script_miss[] = { 3, 4, 4, 0, 5, 4 };
static const uint8_t script_caught[] = { GRABBED, 0, 3, 3, 3, 0, 3, 2 };
#define SWUNG GRABBED, 1, 2, 3, 2, GRABBED, 2, 2, 2, 1, GRABBED, 3, 2, 1, 0, 2, 2, 1, GRABBED, 4, 2, 3, 2, GRABBED, 5, 2, 3, 3, \
	SOUND, 0xBA, GRABBED, 6, 2, 3, 4, GRABBED, 0, 2, 3, 3
static const uint8_t script_hold[] = { SWUNG, SWUNG, SWUNG, GRABBED, 1, 2, 2, 2, GRABBED, 2, 2, 1, 1, TOLD, 0, 1, 0 };

static const int8_t fist_places[7][2] = { { 11, 11 }, { 0, 16 }, { -11, 11 }, { -16, 0 }, { -11, -11 }, { 0, -16 }, { 11, -11 } };
static const int8_t hold_places[5][2] = { { 20, 20 }, { 1, 29 }, { -20, 20 }, { -28, 0 }, { -20, -20 } };

/* its attacks (Boss6_AtkTable): 8 a row, by the player in the air (2) and 40h away (1) */
static const uint8_t attack_table[4][8] = { { 1, 3, 1, 2, 1, 4, 3, 4 }, { 2, 1, 3, 2, 3, 2, 1, 2 },
                                            { 4, 4, 2, 1, 4, 2, 4, 1 }, { 3, 2, 4, 3, 2, 2, 1, 2 } };

typedef struct { int16_t x; int8_t y; uint8_t w, h; } WideBox;
static const WideBox body_box = { -18, 8, 36, 12 }, attack_box = { -31, -19, 62, 32 }, grab_box = { -64, -26, 52, 48 },
	gem_box = { -8, -10, 16, 15 }, eggman_box = { -23, -17, 40, 27 };
/* the spin's (Boss6s_Box1 to 5; the first is 8 pixels shorter each side, as its picture) */
static const WideBox spin_boxes[5] = { { -70, -14, 141, 26 }, { -45, -14, 103, 26 }, { -30, -14, 56, 26 }, { -28, -14, 56, 26 }, { -57, -14, 103, 26 } };
static const WideBox fist_boxes[5] = { { 0, 0, 25, 27 }, { -7, 5, 17, 30 }, { -25, 0, 25, 27 }, { -32, -8, 30, 17 }, { -25, -27, 25, 27 } };

/* 1 when the box of the point (x, y) is over the player's lines low to high */
static uint8_t meets(int16_t x, int16_t y, const WideBox *box, uint8_t turned, int8_t low, int8_t high)
{
	int16_t d = x - player.x;
	d += turned ? -box->x - (int16_t)box->w : box->x;
	if (d > 7 || d + box->w < -7)
		return 0;
	d = y - player.y + box->y;
	return d <= high && d + box->h >= low;
}
#define TOUCHES(x, y, box, turned) (has_body && !death_mode && meets(x, y, box, turned, plr_bottom, plr_top))
#define ATTACKS(x, y, box, turned) (attacks && !death_mode && meets(x, y, box, turned, atk_bottom, atk_top))

/* A sprite frame at the act's point x, y, unless it is off the screen. turn: 80h mirrored, 40h upside down; held: the caller's, the place
   its tiles have in VRAM (sprites.h) */
static void draw(uint16_t frame, uint8_t turn, int16_t x, int16_t y, uint8_t *held)
{
	const int16_t sx = x - cam.pos_x, sy = cam.pos_y + 0x97 - y;
	if ((uint16_t)(sx + 48) < 256 && (uint16_t)(sy + 40) < 232)
		sprites_draw(frame * 4 + (turn >> 6), sx, sy, held);
}

/* its x by its speed for a step, a pixel each 100h */
static void go_x(void)
{
	const uint8_t low = (uint8_t)lu.speed_x, frac = lu.x_frac + low;
	lu.x += (int8_t)(lu.speed_x >> 8) + (frac < low);
	lu.x_frac = frac;
}

/* the same up and down */
static void go_y(void)
{
	const uint8_t low = (uint8_t)lu.speed_y, frac = lu.y_frac + low;
	lu.y += (int8_t)(lu.speed_y >> 8) + (frac < low);
	lu.y_frac = frac;
}

/* its X speed: forward is the way it faces */
static void forward(int16_t speed)
{
	lu.speed_x = lu.flip ? speed : -speed;
}

/* ChkObjInCamX: 1 when the X is outside of the fight's place, less margin at each side */
static uint8_t outside(int16_t x, int16_t margin)
{
	return x < LEFT_LIMIT + margin || x > RIGHT_LIMIT + 0x9F - margin;
}

/* ---- the body in the name table ---- */

static uint8_t run_cells;
/* a row of its map over the act's cells at `to`, run_cells of them: on, or from its last entry's high byte back, each
   flipped (boss.c's; the 80h of an entry is only to tell it from none) */
static void run_on(const uint8_t *map, uint16_t *to) __naked
{
	(void)map;
	(void)to;
	__asm
		ld	a, (_run_cells)         ; HL: the map, DE: the patch, B: the cells left
		ld	b, a
	00001$:
		ld	c, (hl)                 ; its entry: C the tile, A the rest
		inc	hl
		ld	a, (hl)
		inc	hl
		or	a, a
		jr	Z, 00002$               ; (no 80h: none here)
		ex	de, hl
		ld	(hl), c                 ; over the act cell that was there
		inc	hl
		ld	(hl), a
		inc	hl
		ex	de, hl
		djnz	00001$
		ret
	00002$:
		inc	de                      ; the act cell stays
		inc	de
		djnz	00001$
		ret
	__endasm;
}

/* The same for a turned body: map is at the high byte of the row's last entry, and goes back */
static void run_back(const uint8_t *map, uint16_t *to) __naked
{
	(void)map;
	(void)to;
	__asm
		ld	a, (_run_cells)         ; HL: the map, DE: the patch, B: the cells left
		ld	b, a
	00011$:
		ld	a, (hl)                 ; its entry, from its end: A the high byte, C the tile
		dec	hl
		ld	c, (hl)
		dec	hl
		or	a, a
		jr	Z, 00012$
		xor	a, #0x02                ; mirrored, as the body is
		ex	de, hl
		ld	(hl), c
		inc	hl
		ld	(hl), a
		inc	hl
		ex	de, hl
		djnz	00011$
		ret
	00012$:
		inc	de                      ; none here: the act cell stays
		inc	de
		djnz	00011$
		ret
	__endasm;
}

static const uint8_t pose_first[] = { BOSS6_FIRST }, pose_wide[] = { BOSS6_WIDE }, pose_high[] = { BOSS6_HIGH };
static const uint16_t pose_map[] = { BOSS6_MAP };

/* a pose's tiles with holes: the cell of each, from the pose's first one (as it is, and mirrored), its slot, its number in behind,
   and its tile with a cloud behind it (the next one: with the sky) */
typedef struct { uint16_t at[2]; uint8_t slot, hole; uint16_t tile; } Edge;
static const uint8_t pose_edges[] = { BOSS6_EDGES };
static const uint16_t pose_edges_at[] = { BOSS6_EDGES_AT };
#define IS_SKY(cell) ((cell) == 1 || (cell) >= BOSS6_MIXED_SKY && (cell) != 254)     /* (254, 255: one of both that is not there any more) */
#define MADE 7                                  /* the tiles it can make a step */
extern uint8_t goal_parts[MADE][32];
#if BOSS6_HOLES > 120                          /* (376 bytes left: this act's goes down to DF7F, the game's to DED7) */
#error "behind would take the stack's bytes (tools/build.py's STACK_ROOM)"
#endif
__at(0xDE00) uint8_t behind[BOSS6_HOLES];       /* what each hole has in VRAM: a cell's number (0 a cloud, 1 the sky, or one of both).
                                                   After collision.c's cells, over the stack's room */
static const uint8_t *make_tile, *make_cell;
static uint8_t *make_to;

/* make_tile with make_cell in its holes (~2,500 cycles). A hole: where its two versions, 32 bytes apart, are different */
static void fill_holes(void) __naked
{
	__asm
		ld	iy, (_make_tile)        ; IY: the tile with a cloud in its holes (0 there); 32 bytes on, with the sky
		ld	hl, (_make_cell)        ; HL: the act cell that is behind
		ld	de, (_make_to)          ; DE: where the made one goes
		ld	b, #8                   ; B: the lines left, of 4 bytes, one a plane
	01701$:
		ld	a, BOSS6_HOLE_PLANE (iy)
		xor	a, BOSS6_HOLE_PLANE + 32 (iy)
		ld	c, a                    ; C: the line has a hole where the two are different
		ld	a, (hl)                 ; the first plane: the cell in the holes, the tile in the rest
		inc	hl
		and	a, c
		or	a, 0 (iy)
		ld	(de), a
		inc	de
		ld	a, (hl)                 ; the second
		inc	hl
		and	a, c
		or	a, 1 (iy)
		ld	(de), a
		inc	de
		ld	a, (hl)                 ; the third
		inc	hl
		and	a, c
		or	a, 2 (iy)
		ld	(de), a
		inc	de
		ld	a, (hl)                 ; the fourth
		inc	hl
		and	a, c
		or	a, 3 (iy)
		ld	(de), a
		inc	de
		push	de                  ; the next line of the tile
		ld	de, #4
		add	iy, de
		pop	de
		djnz	01701$
		ret
	__endasm;
}

#define TILE_OF_BANK ((unsigned int)(BOSS6_BANK - act.tiles_bank) << 9)
#define QUEUE_ROOM ((uint16_t)(tile_queue_end - tile_queue_head) < 24 * 4)

static const uint8_t *scan_edge, *scan_cells;    /* (scan_cells: what is behind the pose's first cell) */
static uint16_t scan_to_hole, scan_to_next;     /* from the at's second byte to the edge's hole; from there to the next one's at */
static uint8_t scan_left, scan_now;
/* From the edge scan_edge points at (its `at`, or the mirrored one) on, the next whose cell is not what its hole holds: 1, and
   what it is in scan_now; 0 when there are no more. About 170 cycles an edge */
static uint8_t next_edge(void) __naked
{
	__asm
	ld	a, (_scan_left)
	or	a, a
	ret	Z
	ld	b, a                    ; B: the edges left
	ld	hl, (_scan_edge)        ; HL: the edge
01711$:
	ld	e, (hl)                 ; DE: how far its cell is from the first one
	inc	hl
	ld	d, (hl)
	push	hl
	ld	hl, (_scan_cells)       ; C: what the act has in that cell
	add	hl, de
	ld	c, (hl)
	pop	hl
	ld	de, (_scan_to_hole)     ; HL: the number of its hole
	add	hl, de
	ld	e, (hl)
	ld	d, #0xDE                ; A: what the hole holds (behind is at DE00)
	ld	a, (de)
	ld	de, (_scan_to_next)     ; HL: the next edge
	add	hl, de
	cp	a, c
	jr	NZ, 01712$
	djnz	01711$
	xor	a, a                    ; none is left: 0
	ld	(_scan_left), a
	ret
01712$:
	dec	b                       ; this one: the next call goes on after it
	ld	a, b
	ld	(_scan_left), a
	ld	(_scan_edge), hl
	ld	a, c
	ld	(_scan_now), a          ; what the hole is to have
	ld	a, #1
	ret
	__endasm;
}

extern volatile uint8_t step_ready;             /* main.c's */
/* What the act has behind the pose's holes with its first cell at column, row: the tiles that change go to VRAM, the ones over a cell
   of both colours made (until then, the version of the one it has more of). With there 0 none of its tiles are in VRAM yet: only
   behind changes. 0 when some are left for the next step */
static uint8_t look_behind(uint8_t pose, uint8_t turned, uint8_t column, uint8_t row, uint8_t there)
{
	const uint8_t *const cells = (const uint8_t *)BOSS6_BEHIND_AT + (int16_t)((int8_t)(row - BOSS6_BEHIND_Y) * BOSS6_BEHIND_WIDE + (int8_t)(column - BOSS6_BEHIND_X));
	const Edge *e;
	uint8_t now, *had, all = 1, used = 0;
	const uint8_t *q;

	for (q = tile_queue_head; q != tile_queue_end; q += 4)      /* (the ones made before have to be sent first) */
		if (q[1] & LEVEL_MADE >> 8)
		{
			if (step_ready)                 /* (they go when the last step is shown) */
			{
				while (step_ready)
					__asm__("halt");
				q = tile_queue_head - 4;
				continue;
			}
			used = MADE;
			break;
		}

	SMS_mapROMBank(BOSS6_BANK);
	scan_edge = (const uint8_t *)pose_edges_at[pose] + (turned ? 2 : 0);
	scan_cells = cells;
	scan_to_hole = turned ? 2 : 4;
	scan_to_next = turned ? 5 : 3;
	scan_left = pose_edges[pose];
	while (next_edge())
	{
		e = (const Edge *)(scan_edge - (turned ? 10 : 8));
		now = scan_now;
		had = behind + e->hole;
		if (there)
		{
			if (!QUEUE_ROOM)
				return 0;
			if (now > 1 && used != MADE)
			{
				make_tile = (const uint8_t *)0x8000 + ((e->tile & 511) << 5);
				make_cell = (const uint8_t *)BOSS6_MIXED_AT + ((uint16_t)(now - 2) << 6) + (turned ? 32 : 0);
				make_to = goal_parts[used];
				SMS_mapROMBank(BOSS6_BANK + 1);
				fill_holes();
				SMS_mapROMBank(BOSS6_BANK);
				level_queue_tile(LEVEL_MADE | used++, e->slot);
				*had = now;
				continue;
			}
			if (now > 1)
			{
				all = 0;
				if (IS_SKY(*had) == IS_SKY(now))
					continue;
			}
			now = IS_SKY(now);
			level_queue_tile(TILE_OF_BANK + e->tile + now, e->slot);
		}
		*had = IS_SKY(now);
	}
	return all;
}

/* the act's column that the pose's first one is at, by show_x; the pictures at 4 pixels begin 4 pixels further out */
static uint8_t column_of(uint8_t pose, uint8_t turned)
{
	const uint8_t n = pose <= HALF_DOWN && pose & 1 ? 4 : 0;
	return turned ? (uint8_t)((uint16_t)(lu.show_x + 76 + n) >> 3) - pose_first[pose] - pose_wide[pose]
	              : (uint8_t)((uint16_t)(lu.show_x - 76 - n) >> 3) + pose_first[pose];
}

/* The step's cells: the body's in the pose, turned, at show_x, show_y, and the act's own where the last step's was */
static void draw_body(uint8_t pose, uint8_t turned)
{
	uint16_t *to = level_patch_cells;
	const uint16_t *map, *under;
	uint8_t column = 0, row = 0, wide = 0, tall = 0, from, end, top, bottom, k, first, n, across;
	const uint8_t was_wide = lu.shown_pose < NO_BODY ? pose_wide[lu.shown_pose] : 0, was_tall = was_wide ? pose_high[lu.shown_pose] : 0;

	level_patch_rows = 0;
	if (pose < NO_BODY)
	{
		wide = pose_wide[pose];
		tall = pose_high[pose];
		column = column_of(pose, turned);
		row = (uint8_t)((uint16_t)(415 - lu.show_y) >> 3);
	}
	else if (!was_wide)
		return;
	if (turned != lu.shown_flip)                /* (the cells in them are mirrored now) */
		for (n = 0; n != BOSS6_HOLES; n++)
			if (behind[n] > 1)
				behind[n] = 254 + IS_SKY(behind[n]);
	if (wide && !(lu.looked && pose == lu.shown_pose && column == lu.shown_column && row == lu.shown_row && turned == lu.shown_flip))
		lu.looked = look_behind(pose, turned, column, row, 1);
	if (pose == lu.shown_pose && column == lu.shown_column && row == lu.shown_row && turned == lu.shown_flip
	    && (uint8_t)level_window_x == lu.shown_window_x && (uint8_t)level_window_y == lu.shown_window_y)
		return;
	from = column;
	end = column + wide;
	top = row;
	bottom = row + tall;
	if (!wide)
	{
		from = lu.shown_column;
		end = from + was_wide;
		top = lu.shown_row;
		bottom = top + was_tall;
	}
	else if (was_wide)
	{
		if (lu.shown_column < from) from = lu.shown_column;
		if (lu.shown_column + was_wide > end) end = lu.shown_column + was_wide;
		if (lu.shown_row < top) top = lu.shown_row;
		if (lu.shown_row + was_tall > bottom) bottom = lu.shown_row + was_tall;
	}
	lu.shown_pose = pose;
	lu.shown_column = column;
	lu.shown_row = row;
	lu.shown_flip = turned;
	lu.shown_window_x = (uint8_t)level_window_x;
	lu.shown_window_y = (uint8_t)level_window_y;
	/* only the cells the window has, and over the ground */
	n = (uint8_t)level_window_x;
	if (from < n) from = n;
	if (end > n + 27) end = n + 27;
	if (from < BOSS6_UNDER_X) from = BOSS6_UNDER_X;
	if (end > BOSS6_UNDER_X + BOSS6_UNDER_WIDE) end = BOSS6_UNDER_X + BOSS6_UNDER_WIDE;
	if (top < BOSS6_UNDER_Y) top = BOSS6_UNDER_Y;
	if (bottom > BOSS6_UNDER_Y + BOSS6_UNDER_HIGH) bottom = BOSS6_UNDER_Y + BOSS6_UNDER_HIGH;
	if (from >= end || top >= bottom)
		return;
	across = end - from;
	n = PATCH_CELLS / (uint8_t)(bottom - top);
	if (across > n)
		across = n;
	end = from + across;
	level_patch_x = from;
	level_patch_y = top;
	level_patch_columns = across;
	level_patch_rows = bottom - top;

	SMS_mapROMBank(BOSS6_BANK);
	n = from - BOSS6_UNDER_X;                   /* (in one expression SDCC swaps its two bytes) */
	under = (const uint16_t *)BOSS6_UNDER_AT + n;
	n = top - BOSS6_UNDER_Y;
	under += (uint16_t)n * BOSS6_UNDER_WIDE;
	map = 0;
	run_cells = first = 0;
	if (wide && column < end && column + wide > from)
	{
		k = 0;                                  /* the body's columns before the first shown */
		if (column < from)
			k = from - column;
		else
			first = column - from;
		run_cells = wide - k;
		if (run_cells > (uint8_t)(across - first))
			run_cells = across - first;
		map = (const uint16_t *)pose_map[pose] + (turned ? wide - 1 - k : k);
		if (top > row)
			map += (uint8_t)(top - row) * wide;
	}
	for (; top < bottom; top++, under += BOSS6_UNDER_WIDE, to += across)
	{
		memcpy(to, under, across * 2);
		if (run_cells && top >= row && top < row + tall)
		{
			if (turned)
				run_back((const uint8_t *)map + 1, to + first);
			else
				run_on((const uint8_t *)map, to + first);
			map += wide;
		}
	}
}

/* a list of its tiles goes to VRAM, some a step: their numbers, then their slots, then their holes' numbers */
typedef struct { uint16_t at; uint8_t count; } List;
static const List lists[] = { BOSS6_COMING, BOSS6_HALF, BOSS6_DOWN, BOSS6_HALF_DOWN, BOSS6_SPIN, BOSS6_TURNING };

/* The list's tiles are to go to VRAM, from the next step but one on (send_tiles) */
static void send(uint8_t list)
{
	lu.list = list;
	lu.sent = lu.there = 0;
	lu.send_wait = 1;
}

/* The step's tiles of the list, up to 8, to the level's queue; the ones with a hole over the sky, in their version with it, which is the
   next tile. lu.there: how many are in VRAM for sure, counted when the queue is empty */
static void send_tiles(void)
{
	const List *const list = &lists[lu.list];
	const uint16_t *tile;
	const uint8_t *slot;
	uint8_t n, hole, end = list->count;
	if (lu.send_wait)                           /* (the screen shows the old ones until the step before is on it) */
	{
		lu.send_wait--;
		return;
	}
	if (tile_queue_head == tile_queue_end)
		lu.there = lu.sent;
	if (lu.list == LIST_SPIN && lu.turn < 2)    /* the rest go over the first picture's own */
		end = BOSS6_SPIN_FIRST;
	if (lu.sent == end)
		return;
	SMS_mapROMBank(BOSS6_BANK);
	tile = (const uint16_t *)list->at + lu.sent;
	slot = (const uint8_t *)((const uint16_t *)list->at + list->count) + lu.sent;
	for (n = 8; n && lu.sent != end && QUEUE_ROOM; n--, lu.sent++)
	{
		hole = slot[list->count];
		if (hole != NO_HOLE)
		{
			hole = behind[hole] = IS_SKY(behind[hole]);
			lu.looked = 0;
		}
		level_queue_tile(TILE_OF_BANK + *tile++ + (hole == 1), *slot++);
	}
}

/* 1 when the whole list is in VRAM */
static uint8_t all_sent(void)
{
	return lu.there == lists[lu.list].count;
}

/* ---- the arm ---- */

/* the arm goes on with this script, from the next step_script on */
static void load_script(const uint8_t *script)
{
	lu.script = script;
	lu.script_timer = 1;
}

/* The arm's script: when the steps of its entry are over, the commands (80h on) up to the next one, and that one */
static void step_script(void)                   /* DoBoss6Script */
{
	uint8_t byte;
	if (!lu.script_timer || --lu.script_timer)
		return;
	while ((byte = *lu.script++) >= 0x80)
		switch (byte)
		{
		case GRABBED:
			lu.grab = *lu.script++;
			break;
		case TOLD:
			lu.told = 1;
			break;
		case SOUND:
			OBJECT_SOUND(*lu.script++);
			break;
		case FIST_OFF:
			lu.fist_harmful = 0;
			break;
		}
	lu.script_timer = byte;
	lu.arm = *lu.script++;
	lu.fist = *lu.script++;
}

/* an X from the boss's point, given as it faces left, by the way it faces */
static int16_t turned_x(int8_t x)
{
	return lu.flip ? -(int16_t)x : x;
}

/* it hurts the player; if that took, Eggman laughs */
static void hurt(void)
{
	if (objects_hurt())
	{
		lu.face = FACE_LAUGH;
		lu.face_step = 0;
	}
}

/* The arm and its fist: where they are, the fist's way out and back, its hit on the player, and both on the screen. Once the boss is
   beaten they fall off together */
static void step_arm(void)
{
	/* the arm's frame and its turn, by its angle */
	static const uint8_t arm_frames[7] = { 0, 1, 0, 2, 0, 1, 0 }, arm_turns[7] = { 0x80, 0, 0, 0, 0x40, 0x40, 0xC0 };
	static const uint8_t fist_frames[5] = { 0, 1, 0, 2, 3 };
	int16_t x = lu.show_x + turned_x(-9), y = lu.show_y - 5;

	if (lu.phase >= BEATEN)                     /* Boss6_PieceFall */
	{
		if (lu.arm == NO_ARM)
			return;
		lu.fist_y += lu.piece_speed >> 8;
		lu.piece_speed -= 0x40;
		if (lu.fist_y < cam.pos_y - 0x20)
		{
			lu.arm = NO_ARM;
			return;
		}
		x = lu.fist_x - turned_x(fist_places[lu.arm][0]);
		y = lu.fist_y - fist_places[lu.arm][1];
	}
	else
	{
		if (lu.arm == NO_ARM)
			return;
		switch (lu.fist_state)
		{
		case FIST_HELD:
			lu.fist_x = x + turned_x(fist_places[lu.arm][0]);
			lu.fist_y = y + fist_places[lu.arm][1];
			break;
		case FIST_FLIES:
			lu.fist_x += lu.flip ? 12 : -12;
			if (outside(lu.fist_x, -0x50))
			{
				lu.fist_state = FIST_WAITS;
				lu.fist_timer = object_random() & 0x10 ? 0x1E : 2;
			}
			break;
		case FIST_WAITS:
			if (!--lu.fist_timer)
				lu.fist_state = FIST_BACK;
			break;
		case FIST_BACK:
			lu.fist_x += lu.flip ? -6 : 6;
			if (lu.flip ? lu.fist_x <= lu.fist_from : lu.fist_x >= lu.fist_from)
			{
				lu.fist_state = FIST_HELD;
				lu.told = 1;
			}
			break;
		}
		if (lu.harmful && lu.fist_harmful && !lu.player && TOUCHES(lu.fist_x, lu.fist_y, &fist_boxes[lu.fist], lu.flip))
			hurt();
		if (lu.show_y < BASE_Y + 0x10)          /* (it comes up through the floor) */
			return;
	}
	draw(FRAME_LUFist_0 + fist_frames[lu.fist], lu.fist ? lu.flip : lu.flip ^ 0x80, lu.fist_x, lu.fist_y, &lu.held_fist);
	draw(FRAME_LUArm_0 + arm_frames[lu.arm], lu.flip ^ arm_turns[lu.arm], x, y, &lu.held_arm);
	if (lu.fist_state == FIST_FLIES || lu.fist_state == FIST_WAITS)
		draw(FRAME_LUFire_0 + (lu.ani & 1), lu.flip, lu.fist_x, lu.fist_y, &lu.held_fire);
}

/* ---- the player in its hand (Boss6_GrabPlr, Boss6_HoldPlr, Boss6_ThrowPlr) ---- */

/* The player in its hand: where the fist has him, in the script's frame. Thrown, he flies until he is near a side of the screen or the
   floor, and that hurts him */
static void step_held(void)
{
	if (!lu.player)
		return;
	if (death_mode || (uint16_t)player.state != (uint16_t)ST_HELD)
	{
		lu.player = FREE;
		return;
	}
	if (lu.player == HELD)
	{
		player.x = lu.fist_x + turned_x(hold_places[lu.fist][0]);
		player.y = lu.fist_y + hold_places[lu.fist][1];
		player.speed_x = player.speed_y = 0;
		player.spr_flags = player.spr_flags & 0x7F | lu.flip;
		set_ani_script(ANI_GRABBED + lu.grab * 6);
		return;
	}
	player.speed_y -= 0x80;                     /* Plr_ThrownFly: until he is stopped */
	if (player.x > cam.pos_x + 12 && player.x < cam.pos_x + 148 && player.y > BASE_Y + 16)
		return;
	if (player.y < BASE_Y + 13)
		player.y = BASE_Y + 13;
	lu.player = FREE;
	player_let_go(0);
	player.speed_x = 0;
	player.invinc_tmr = 0;
	hurt();
}

/* thrown off behind it, turned to it: 8 pixels a step across, 6 up */
static void throw(void)
{
	lu.player = THROWN;
	player.spr_flags ^= 0x80;
	player.speed_x = player.spr_flags & 0x80 ? 0x800 : -0x800;
	player.speed_y = 0x600;
}

/* PlrKnockAway: off from the point, at that speed (8 ways are enough) */
static void knock_away(void)
{
	const int16_t dx = player.x - lu.x, dy = player.y - lu.y, across = dx < 0 ? -dx : dx, up = dy < 0 ? -dy : dy;
	int16_t speed_x = 0x440, speed_y = 0x440;
	if (up > across * 2)
	{
		speed_x = 0;
		speed_y = 0x600;
	}
	else if (across > up * 2)
	{
		speed_x = 0x600;
		speed_y = 0;
	}
	player.speed_x = dx < 0 ? -speed_x : speed_x;
	player.speed_y = dy < 0 ? -speed_y : speed_y;
}

/* ---- its Chaos Emerald (Boss6_Emr...) ---- */

/* the emerald by its speeds for a step */
static void move_gem(void)
{
	uint8_t low = (uint8_t)lu.gem_speed_x, frac = lu.gem_x_frac + low;
	lu.gem_x += (int8_t)(lu.gem_speed_x >> 8) + (frac < low);
	lu.gem_x_frac = frac;
	low = (uint8_t)lu.gem_speed_y;
	frac = lu.gem_y_frac + low;
	lu.gem_y += (int8_t)(lu.gem_speed_y >> 8) + (frac < low);
	lu.gem_y_frac = frac;
}

/* 1 when the emerald's timer ends: it goes on to its next state, with those speeds and that timer */
static uint8_t gem_waits(uint8_t next, int16_t speed_x, int16_t speed_y, uint8_t timer)
{
	if (--lu.gem_timer)
		return 0;
	lu.gem = next;
	lu.gem_timer = timer;
	lu.gem_speed_x = speed_x;
	lu.gem_speed_y = speed_y;
	return 1;
}

/* Its emerald, by lu.gem: it comes down onto the boss, which wears it by its picture (pose, turned) and can be hit there; hit enough
   times it comes loose, and once it has bounced the player can take it (to_space) */
static void step_gem(uint8_t pose, uint8_t turned)
{
	static const int8_t gem_places[7] = { 35, 0, 27, 35, 27, -1, 27 };      /* Boss6_EmrOfs, by the body's picture; all 20 up */
	int16_t speed;
	uint8_t frame = 0;

	if (!lu.gem)
		return;
	if (lu.gem < GEM_HELD)
		move_gem();
	switch (lu.gem)
	{
	case GEM_WAIT:
		gem_waits(GEM_UP, 0, 0x80, 0x18);
		break;
	case GEM_UP:
		gem_waits(GEM_RIGHT, 0x100, 0, 0x25);
		break;
	case GEM_RIGHT:
		gem_waits(GEM_DOWN, 0, -0x100, 0x1D);
		break;
	case GEM_DOWN:
		if (gem_waits(GEM_SET, 0, 0, 3))
			OBJECT_SOUND(0xB7);
		break;
	case GEM_SET:
		if (gem_waits(GEM_HELD, 0, 0, 0))
			lu.told = 1;
		break;
	case GEM_HELD:
		if (lu.phase >= BEATEN)                 /* Boss6_EmrGone */
		{
			lu.gem = GEM_NONE;
			return;
		}
		lu.gem_y = lu.show_y + 20;
		speed = gem_places[pose > SPUN ? pose - SPUN : 0];
		lu.gem_x = lu.show_x + (turned ? -speed : speed);
		frame = lu.ani >> 2 & 3;
		if (lu.gem_invulnerable)
		{
			lu.gem_invulnerable--;
			frame = lu.gem_invulnerable & 1;
		}
		else if (lu.phase >= PICK && (lu.phase < SPIN_UP || lu.phase > SPIN_END) && !lu.player && ATTACKS(lu.gem_x, lu.gem_y, &gem_box, 0))
		{
			lu.gem_invulnerable = 0x1E;
			OBJECT_SOUND(0x94);
			player.flags |= 8;                  /* PlrSetRebound */
			if (!--lu.gem_hits)                 /* it comes loose, and the boss is at its last hit */
			{
				lu.gem = GEM_LOOSE;
				lu.gem_lost = 1;
				lu.gem_timer = 0;
				lu.gem_speed_x = lu.flip ? -0x100 : 0x100;
				lu.gem_speed_y = 0x540;
				lu.hits = 1;
				lu.invulnerable = lu.flash = 0x1E;
				OBJECT_SOUND(0xB7);
			}
		}
		break;
	case GEM_LOOSE:                             /* Boss6_EmrBounce */
		if (lu.phase >= BEATEN)
		{
			lu.gem = GEM_NONE;
			return;
		}
		if (lu.gem_timer && TOUCHES(lu.gem_x, lu.gem_y, &gem_box, 0))
		{
			OBJECT_SOUND(0xB7);
			objects_sparkle(lu.gem_x, lu.gem_y);
			lu.gem_lost = 2;
			lu.gem = GEM_NONE;
			return;
		}
		lu.gem_speed_y -= 0x40;
		move_gem();
		if (outside(lu.gem_x, 8))
		{
			speed = lu.gem_speed_x < 0 ? -lu.gem_speed_x : lu.gem_speed_x;
			lu.gem_speed_x = lu.gem_x < STOP_X ? speed : -speed;
		}
		if (lu.gem_speed_y < 0 && lu.gem_y <= BASE_Y + 8)
		{
			lu.gem_y = BASE_Y + 8;
			lu.gem_timer = 1;
			speed = -lu.gem_speed_y >> 1;
			lu.gem_speed_y = speed + (speed >> 1);
			speed = lu.gem_speed_x >> 1;
			lu.gem_speed_x = speed + (speed >> 1);
		}
		break;
	}
	draw(FRAME_LUEmerald_0 + frame, 0, lu.gem_x, lu.gem_y, &lu.held_gem);
}

/* ---- Eggman, the explosions ---- */

/* Eggman in it, by lu.face or by the spin's picture; not while it is still under the floor */
static void draw_face(uint8_t pose, uint8_t turned)
{
	/* the spin's (Boss6_SpinScr), by the body's picture: 1 to 6, the 5th is its back */
	static const uint8_t spin_faces[6] = { FRAME_LUFront, FRAME_LUTurn_0, FRAME_LUFace_0, FRAME_LUTurn_1, 0, FRAME_LUTurn_1 };
	uint8_t frame = FRAME_LUFace_0;
	if (lu.show_y < BASE_Y)
		return;
	if (pose > SPUN)
	{
		if (pose != SPUN + 5)
			draw(spin_faces[pose - SPUN - 1], turned, lu.show_x, lu.show_y, &lu.held_face);
		return;
	}
	switch (lu.face)
	{
	case FACE_LAUGH:                            /* 3 steps each */
		if (++lu.face_step == 36)
			lu.face = FACE_STILL;
		frame = FRAME_LUFace_1 + (lu.face_step % 6 >= 3);
		break;
	case FACE_HURT:
		if (++lu.face_step == 15)
			lu.face = FACE_STILL;
		frame = FRAME_LUFace_3;
		break;
	case FACE_BEATEN:
		frame = FRAME_LUFace_4;
		break;
	case FACE_DASH:
		frame = FRAME_LUPart_0;
		draw(FRAME_LUExhaust_0 + (lu.ani & 1), turned, lu.show_x, lu.show_y, &lu.held_fire);
		break;
	case FACE_GEM:
		frame = FRAME_LUPart_1 + (lu.ani >> 2 & 1);
		break;
	}
	draw(frame, turned, lu.show_x, lu.show_y, &lu.held_face);
}

/* the explosions there are: 8 steps each, a frame each two */
static void explosions(void)
{
	Boom *boom = lu.booms;
	uint8_t n;
	for (n = BOOMS; n; n--, boom++)
		if (boom->step)
		{
			if (boom->step == 9)
			{
				boom->step = 0;
				continue;
			}
			draw(FRAME_BossBoom_0 + (boom->step - 1 >> 1), 0, boom->x, boom->y, &boom->held);
			boom->step++;
		}
}

/* one more, within 16 pixels of the boss's point, if there is a place for it; one in four has its sound */
static void explode(void)                       /* BossExplodeLd */
{
	Boom *boom = lu.booms;
	uint8_t n;
	for (n = BOOMS; n && boom->step; n--)
		boom++;
	if (!n)
		return;
	boom->x = lu.x + (object_random() & 0x1F) - 0x10;
	boom->y = lu.y + (object_random() & 0x1F) - 0x10;
	boom->step = 1;
	boom->held = SPRITE_NONE;
	if (!(object_random() & 0x22))
		OBJECT_SOUND(0x8A);
}

/* ---- the fight ---- */

/* it stays where it is for 45 steps, and then attacks (PICK) */
static void pause(void)                         /* Boss6_Pause */
{
	lu.speed_x = lu.speed_y = 0;
	lu.timer = 0x2D;
	lu.phase = PICK;
}

/* the player's hits, and its own (Boss6_ChkHits) */
static void check_hits(void)
{
	static const uint8_t turn_boxes[11] = { 1, 0, 1, 3, 4, 0, 1, 2, 4, 0, 1 };
	const WideBox *box = &attack_box;
	if (lu.invulnerable)
		lu.invulnerable--;
	else if (!lu.player && ATTACKS(lu.x, lu.y, &body_box, lu.flip))
	{
		knock_away();
		lu.invulnerable = lu.flash = 0x1E;
		lu.face_step = 0;
		if (lu.face < FACE_DASH)
			lu.face = FACE_HURT;
		OBJECT_SOUND(0x8B);
		if (!--lu.hits)                         /* Boss6_Defeated */
		{
			lu.face = FACE_BEATEN;
			lu.turn = 0;
			lu.fist_state = FIST_HELD;
			lu.harmful = lu.piece_speed = 0;
			if (lu.arm != NO_ARM)
			{
				lu.fist_x = lu.show_x + turned_x(-9 + fist_places[lu.arm][0]);
				lu.fist_y = lu.show_y - 5 + fist_places[lu.arm][1];
			}
			if (player.invinc_tmr < 0x78)
				player.invinc_tmr = 0x78;
			game_score(4, 1);                   /* AddScore1000 */
			OBJECT_SOUND(0x8A);
			sound_song = SOUND_NO_SONG;
			lu.speed_x = 0;
			lu.speed_y = 0x200;
			lu.timer = 0x5A;
			lu.phase = BEATEN;
			return;
		}
	}
	if (lu.turn)
		box = &spin_boxes[turn_boxes[lu.turn - 1]];
	if (lu.harmful && !lu.player && TOUCHES(lu.x, lu.y, box, lu.flip))
		hurt();
}

/* 1 when the phase's timer ends */
static uint8_t waited(void)
{
	return !--lu.timer;
}

/* It begins one of its four attacks, by where the player is (attack_table); once the emerald is out of it, always the dash */
static void attack(void)                        /* Boss6_PickAtk's choice */
{
	const int16_t dx = player.x - lu.x;
	uint8_t row = player.flags & 2, which = 1;
	if ((uint16_t)(dx + 0x3F) >= 0x7F)
		row++;
	if (!lu.gem_lost)
		which = attack_table[row][object_random() & 7];
	switch (which)
	{
	case 1:                                     /* Boss6_DashPrep */
		lu.face = FACE_DASH;
		load_script(script_rest);
		forward(0x80);
		lu.timer = 0xF;
		lu.phase = DASH_PREP;
		break;
	case 2:                                     /* Boss6_ShakePrep */
		load_script(script_lunge);
		lu.timer = 0x14;
		lu.phase = SHAKE;
		break;
	case 3:                                     /* Boss6_SpinPrep: its tiles come over all but the side's at 0 pixels */
		lu.x = lu.x & ~7 | 4;
		lu.y = BASE_Y + 0x24;
		send(LIST_SPIN);
		lu.timer = 0x1E;
		lu.turn_timer = lu.turn_speed = 0;
		lu.phase = SPIN_UP;
		break;
	case 4:                                     /* Boss6_GrabPrep */
		load_script(script_before_grab);
		forward(-0x80);
		lu.timer = 0x14;
		lu.phase = GRAB_PREP;
		break;
	}
}

/* off the screen: it turns, and comes back in at 2 pixels a step */
static void turn_round(void)
{
	lu.flip ^= 0x80;
	load_script(script_rest);
	forward(0x200);
}

/* Boss6sScript: the body's picture, 80h mirrored; the 2nd to the 9th go round, the last two are its end */
static const uint8_t spin_turns[11] = { 6, 5, 0x84, 0x83, 0x82, 1, 2, 3, 4, 5, 0x86 };

/* DoBoss6sScript, the speed faster (4) or slower (-4); 1 as it ends. A picture waits for its tiles the first time, and the
   last one */
static uint8_t step_turn(int8_t faster)
{
	static const uint8_t needs[6] = { BOSS6_SPIN_NEEDS };
	uint8_t next = lu.turn + 1;
	const uint8_t timer = lu.turn_timer + lu.turn_speed;

	if (faster > 0 && lu.turn_speed < 0x80 || faster < 0 && lu.turn_speed > 0x10)
		lu.turn_speed += faster;
	if (timer >= lu.turn_timer)
	{
		lu.turn_timer = timer;
		return 0;
	}
	if (lu.list == LIST_SPIN ? next <= 6 && lu.there < needs[next - 1] : next == 11 && !all_sent())
		return 0;
	lu.turn_timer = timer;
	if (next == 10)
	{
		if (lu.phase == SPIN_END)
			send(LIST_TURNING);
		else
			next = 2;
	}
	if (next == 12)
	{
		lu.turn = 0;
		return 1;
	}
	lu.turn = next;
	if (next == 2)
		OBJECT_SOUND(0xD3);
	return 0;
}

/* its bob as it waits (Boss6_PickAtk): 4 up, 4 down */
static void bob(void)
{
	int16_t cosine, sine;
	const uint8_t list = LIST_DOWN + (lu.x >> 2 & 1 ^ 1);
	lu.angle += 6;
	coll_sine(lu.angle, 4, &cosine, &sine);
	lu.y = BASE_Y + 0x24 + sine;
	if (lu.list != list && all_sent())          /* its middle's tiles, at 0 or at 4 pixels */
	{
		lu.show_x = lu.x & ~3;
		look_behind(SIDE_DOWN - LIST_DOWN + list, lu.flip, column_of(SIDE_DOWN - LIST_DOWN + list, lu.flip), (uint8_t)((415 - BASE_Y - 0x23) >> 3), 0);
		send(list);
	}
}

/* the camera's limits come to left and right, 4 pixels a step */
static void hold_camera(int16_t left, int16_t right)
{
	cam.min_x = cam.pos_x + 4 < left ? cam.pos_x + 4 : left;
	cam.max_x = cam.pos_x - 4 > right ? cam.pos_x - 4 : right;
}

/* A step of the fight, by its phase (PICK to GRAB_BACK), and then the hits */
static void fight(void)
{
	if (lu.phase == GRAB_HOLD || lu.phase == GRAB_THROW)
		cam.min_x = cam.max_x = cam.pos_x;
	else
		hold_camera(LEFT_LIMIT, RIGHT_LIMIT);
	switch (lu.phase)
	{
	case PICK:
		if (lu.timer > 1)
			lu.timer--;
		else if ((lu.list != LIST_HALF || all_sent()) && !lu.player && !death_mode)
		{
			attack();
			break;
		}
		bob();
		break;
	case DASH_PREP:
		go_x();
		if (waited())
		{
			load_script(script_dash);
			forward(0x800);
			OBJECT_SOUND(0xD2);
			lu.phase = DASH;
		}
		break;
	case DASH:
		go_x();
		if (outside(lu.x, -0x40))
		{
			lu.face = FACE_STILL;
			turn_round();
			lu.phase = DASH_BACK;
		}
		break;
	case GRAB_DASH:
		go_x();
		if (outside(lu.x, -0x40))
		{
			turn_round();
			lu.fist_harmful = 1;
			lu.phase = GRAB_BACK;
		}
		break;
	case DASH_BACK:
	case RETURN:
	case GRAB_BACK:
		go_x();
		if (!outside(lu.x, 0x30))
			pause();
		break;
	case SHAKE:                                 /* (its line up and down: step_boss) */
		lu.y = BASE_Y + 0x22 + (lu.timer & 1);
		if (waited())
		{
			lu.fist_state = FIST_FLIES;
			lu.fist_from = lu.fist_x;
			lu.told = 0;
			OBJECT_SOUND(0xCF);
			forward(-0x800);
			lu.phase = RECOIL;
		}
		break;
	case RECOIL:
		if (lu.speed_x)
		{
			go_x();
			lu.speed_x += lu.speed_x < 0 ? 0x100 : -0x100;
		}
		if (lu.told)
		{
			lu.told = 0;
			load_script(script_recoil);
			forward(0x200);
			lu.phase = RETURN;
		}
		break;
	case SPIN_UP:
		step_turn(4);
		if (lu.turn)
		{
			lu.arm = NO_ARM;
			lu.script_timer = 0;
			lu.phase = SPIN;
		}
		break;
	case SPIN:
		step_turn(4);
		if (waited())
		{
			forward(0x200);
			lu.phase = SPIN_MOVE;
		}
		break;
	case SPIN_MOVE:
		step_turn(0);
		go_x();
		if (lu.speed_x < 0 ? lu.x < LEFT_LIMIT + 0x30 : lu.x > RIGHT_LIMIT + 0x6F)
		{
			lu.timer = 0x1E;
			lu.phase = SPIN_DOWN;
		}
		break;
	case SPIN_DOWN:
		step_turn(-4);
		if (waited())
			lu.phase = SPIN_END;
		break;
	case SPIN_END:
		if (step_turn(0))
		{
			lu.x = lu.x & ~7 | 4;
			lu.flip ^= 0x80;
			load_script(script_rest);
			lu.arm = 6;
			lu.fist = 3;
			send(LIST_HALF);
			pause();
		}
		break;
	case GRAB_PREP:
		go_x();
		if (waited())
		{
			lu.timer = object_random() & 4 ? 0xF : 0x1E;
			lu.phase = GRAB_WAIT;
		}
		break;
	case GRAB_WAIT:
		if (waited())
		{
			load_script(script_grab);
			forward(0x600);
			lu.timer = 5;
			lu.phase = GRAB_LUNGE;
		}
		break;
	case GRAB_LUNGE:
		go_x();
		if (waited())
			lu.phase = GRAB_TRY;
		break;
	case GRAB_TRY:
		if (TOUCHES(lu.x, lu.y, &grab_box, lu.flip) && !act_cleared)
		{
			player_let_go(0);                   /* Boss6_GrabPlr */
			player.gnd_speed = 0;
			player.stand_obj = 0;
			player.flags |= 2;
			player.state = ST_HELD;
			lu.player = HELD;
			lu.harmful = 0;
			lu.invulnerable = 0x78;
			load_script(script_caught);
			OBJECT_SOUND(0xB4);
			lu.timer = 0x1E;
			lu.phase = GRAB_HOLD;
			break;
		}
		go_x();
		if (outside(lu.x, 0x40))
		{
			load_script(script_miss);
			lu.timer = 0x3C;
			lu.phase = GRAB_MISS;
		}
		break;
	case GRAB_MISS:
		if (waited())
		{
			forward(0x400);
			lu.phase = GRAB_DASH;
		}
		break;
	case GRAB_HOLD:
		if (waited())
		{
			load_script(script_hold);
			lu.told = 0;
			lu.phase = GRAB_THROW;
		}
		break;
	case GRAB_THROW:
		if (lu.told)
		{
			lu.told = 0;
			if (lu.player)
				throw();
			lu.harmful = 1;
			lu.invulnerable = 0;
			lu.face = FACE_LAUGH;
			lu.face_step = 0;
			forward(0x600);
			lu.phase = GRAB_DASH;
		}
		break;
	}
	check_hits();
}

/* the boss begins: under the floor at the right of its place, with its tiles on their way to VRAM */
static void begin(void)                         /* Boss6_Load, Boss6_Init */
{
	uint8_t n;
	boss_on = 2;
	level_tiles_wait = 1;
	plr_screen_y1 = 0x7E;
	cam_two_way_y = 0;
	lu.x = STOP_X + 0x48;
	lu.y = BASE_Y - 0x28;
	lu.x_frac = lu.y_frac = 0;
	lu.flip = 0;
	lu.hits = lu.gem_hits = option_easy ? 6 : 8;
	lu.arm = NO_ARM;
	lu.shown_pose = NO_BODY;
	lu.held_arm = lu.held_fist = lu.held_face = lu.held_gem = lu.held_fire = SPRITE_NONE;
	for (n = 0; n < BOOMS; n++)
		lu.booms[n].step = 0;
	memset(behind, 0, sizeof behind);
	send(LIST_COMING);
	level_patch_colours[0] = 0;
	level_patch_colours[1] = 0x080;
	level_patch_rows = 0;
	level_patch_on = 1;
	lu.timer = 7;
	lu.phase = LOCK;
}

/* where it is drawn, and its picture. In the fight it is at one of three heights, 4 lines from one to the next: the middle one
   has tiles of its own, which are in VRAM only as it bobs, so as it moves it keeps the one of the other two it had */
static void place_body(uint8_t *pose, uint8_t *turned)
{
	uint8_t shown = SIDE;
	*turned = lu.flip;
	lu.show_y = 415 - ((415 - lu.y) & ~7);
	if (lu.turn)
	{
		shown = spin_turns[lu.turn - 1];
		*turned ^= shown & 0x80;
		*pose = SPUN + (shown & 7);
		lu.show_x = lu.x & ~7 | 4;
		return;
	}
	lu.show_x = lu.x & ~3;
	if (lu.phase >= PICK && lu.phase < BEATEN)
	{
		lu.show_y = BASE_Y + 0x27;
		if ((lu.list != LIST_HALF || all_sent()) && lu.phase != SPIN_UP)
		{
			if (lu.y < BASE_Y + 0x22)
				shown = SIDE_LOW;
			else if (lu.y < BASE_Y + 0x27)
			{
				if (lu.phase == PICK && lu.list >= LIST_DOWN && all_sent())
					shown = SIDE_DOWN;
				else if (lu.shown_pose == SIDE_LOW || lu.shown_pose == HALF_LOW)
					shown = SIDE_LOW;
			}
		}
	}
	else if (lu.phase >= RISE_MORE && lu.phase < BEATEN && lu.show_y == BASE_Y + 0x1F)
		shown = SIDE_LOW;
	if (shown == SIDE_LOW)
		lu.show_y = BASE_Y + 0x1F;
	else if (shown == SIDE_DOWN)
		lu.show_y = BASE_Y + 0x23;
	if (!(lu.show_x & 4))
		shown++;
	*pose = shown;
}

/* The boss's step, from LOCK to BEATEN_STILL: the phases before and after the fight are here, up out of the floor with the emerald put on
   it, and down again when it is beaten; then its script, and all of it on the screen */
static void step_boss(void)
{
	static const int8_t shake[8] = { 1, 0, 2, 0, 3, 0, 2, 0 };
	uint8_t pose, turned, shaken;

	lu.ani++;
	level_shake = 0;
	level_patch_colours[0] = lu.flash & 1 ? 0xFFF : 0;      /* BossPalFlash: its black is white every other step */
	if (lu.flash)
		lu.flash--;
	send_tiles();
	switch (lu.phase)
	{
	case LOCK:
		hold_camera(STOP_X - 0x40, RIGHT_LIMIT);
		if (waited())
		{
			lu.timer = 0x35;
			lu.phase = APPEAR;
		}
		break;
	case APPEAR:
		hold_camera(RIGHT_LIMIT, RIGHT_LIMIT);
		if (waited())
		{
			lu.arm = 6;
			lu.fist = 3;
			load_script(script_appear);
			OBJECT_SOUND(0xD1);
			lu.phase = RISE;
		}
		break;
	case RISE:
		level_shake = shake[lu.ani & 7];
		if (++lu.y >= BASE_Y + 0x15)
		{
			lu.timer = 0x1E;
			lu.phase = PART_ON;
		}
		break;
	case PART_ON:
		if (waited())
		{
			lu.face = FACE_GEM;
			lu.gem = GEM_WAIT;
			lu.gem_timer = 0x3C;
			lu.gem_x = lu.x - 2;
			lu.gem_y = BASE_Y + 0x15 + 0x24;
			lu.told = 0;
			lu.phase = GEM_COMES;
		}
		break;
	case GEM_COMES:
		if (lu.told)
		{
			lu.told = 0;
			lu.face = FACE_STILL;
			load_script(script_drop);
			lu.timer = 0x1E;
			lu.phase = DROP;
		}
		break;
	case DROP:
		if (waited())
		{
			lu.phase = RISE_MORE;
		}
		break;
	case RISE_MORE:
		if (++lu.y >= BASE_Y + 0x24)
		{
			lu.timer = 0xF;
			lu.phase = START;
		}
		break;
	case START:
		if (waited())
		{
			lu.harmful = lu.fist_harmful = 1;
			lu.angle = 0xC0;
			pause();
		}
		break;
	case BEATEN:                                /* Boss6_DefFall */
		lu.timer--;
		go_y();
		lu.speed_y -= 0x40;
		if (lu.y <= BASE_Y + 0x15)
		{
			lu.timer = 0x4B;
			lu.phase = BEATEN_WAIT;
		}
		break;
	case BEATEN_WAIT:
		if (waited())
		{
			lu.timer = 0x19;
			lu.phase = BEATEN_STILL;
		}
		break;
	case BEATEN_STILL:
		if (waited())                           /* Boss6_EggRise */
		{
			lu.y = BASE_Y + 0x10;
			lu.ani = 0;
			lu.held_face = SPRITE_NONE;
			sound_song = 0x41;
			lu.phase = EGGMAN_UP;
		}
		break;
	default:
		fight();
		break;
	}
	if (lu.phase == BEATEN || lu.phase == BEATEN_WAIT)
	{
		hold_camera(LEFT_LIMIT, RIGHT_LIMIT);
		if (!(lu.timer & 3))
			explode();
	}
	step_script();
	place_body(&pose, &turned);
	if (lu.phase == EGGMAN_UP)
	{
		draw_body(NO_BODY, 0);
		return;
	}
	if (lu.phase < RISE)
		return;
	explosions();
	shaken = lu.phase == SHAKE ? lu.timer & 1 : 0;
	lu.show_y += shaken;
	step_arm();
	step_held();
	step_gem(pose, turned);
	draw_face(pose, turned);
	lu.show_y -= shaken;
	draw_body(pose, turned);
}

/* Boss6Flags' bit 7: the way to Chaotic Space */
static uint8_t to_space(void)
{
	return lu.gem_lost == 2 && (save_emeralds & 0x3F) == 0x3F;
}

/* he stands as he is, in the scenes after the fight (SetPlrWait2) */
static void stand(void)
{
	player_hold(cur_player_chr ? ANI_STAND_TAILS : ANI_STAND);
	player.speed_x = 0;
}

/* Boss6_Wall, Boss6_WaitPlrX, Boss6_WaitLand: the act ends there, on the ground, and its tally begins once Eggman is away */
static void wall(void)
{
	if (death_mode || player.x < WALL_X)
		return;
	player.x = WALL_X;
	if (player.speed_x > 0)
		player.speed_x = player.gnd_speed = 0;
	if (!act_cleared && !(player.flags & 2))
	{
		stand();
		act_cleared = 1;
		player.flags &= ~0x60;
	}
	if (act_cleared == 1 && lu.phase == EGGMAN_AWAY)
		act_cleared = 2;
}

/* Boss6_Egg...: Eggman's way out */
static void step_eggman(void)
{
	static const uint8_t look[6] = { 0, 1, 0, 1, 2, 2 };
	int16_t cosine, sine = 0;
	uint8_t frame;
	const uint8_t away = to_space();
	const int16_t stop = away ? AWAY_STOP : EGGMAN_STOP;

	level_patch_rows = 0;
	level_tiles_wait = 0;
	level_shake = 0;
	level_patch_colours[0] = 0;
	if (++lu.ani == 36)
		lu.ani = 0;
	frame = FRAME_LULook_0 + look[lu.ani / 6];
	if (lu.phase > EGGMAN_UP && lu.phase < EGGMAN_HIT)
	{
		lu.angle += 8;                          /* Boss6_EggBob */
		coll_sine(lu.angle, 5, &cosine, &sine);
	}
	if (lu.phase == EGGMAN_LEAD || lu.phase == EGGMAN_WAIT || lu.phase == EGGMAN_AWAY)
	{
		cam.max_x = cam.pos_x + 12 < LAST_LIMIT ? cam.pos_x + 12 : LAST_LIMIT;  /* the camera goes after him, no faster than its columns come */
		if (away)
			wall();
	}
	switch (lu.phase)
	{
	case EGGMAN_UP:
		lu.y += 2;
		if (lu.y >= 0x140)
		{
			lu.angle = 0;
			lu.phase = EGGMAN_FLY;
		}
		break;
	case EGGMAN_FLY:
		lu.x += 3;
		if (lu.x > RIGHT_LIMIT + 0xBF)          /* Boss6_AfterDef: the way on is open */
		{
			cam_two_way_x = 0;
			cam.min_x = cam.pos_x > LEFT_LIMIT ? cam.pos_x : LEFT_LIMIT;
			boss_on = 0;
			lu.phase = EGGMAN_LEAD;
		}
		break;
	case EGGMAN_LEAD:
		lu.x += 3;
		if (lu.x < player.x + 0x20)
			lu.x = player.x + 0x20;
		if (lu.x >= stop - 0xC0)                /* Boss6_EggFade (once it fades, asking again changes nothing) */
			sound_song = SOUND_FADE;
		if (lu.x < stop)
			break;
		if (away)                               /* Boss6_EggDone */
		{
			lu.phase = EGGMAN_AWAY;
			return;
		}
		lu.x = stop;
		OBJECT_SOUND(0xD9);
		lu.phase = EGGMAN_WAIT;
		break;
	case EGGMAN_WAIT:
		if (TOUCHES(lu.x, lu.y, &eggman_box, 0))
		{
			player.speed_x = -0x500;            /* PlrKnockAway, from the right */
			player.speed_y = 0x100;
			lu.speed_x = 0x96;
			lu.speed_y = -0xB4;
			act_cleared = 1;
			player.flags &= ~0x60;
			cam.max_x = LAST_LIMIT;
			lu.phase = EGGMAN_HIT;
		}
		break;
	case EGGMAN_HIT:                            /* Boss6_EggShake */
		go_x();
		go_y();
		if (lu.y < cam.pos_y - 0x20 || lu.x > cam.pos_x + 160 + 0x20)     /* Obj_ChkOffScrn: the tally waits for him to be off */
		{
			if (!(player.flags & 2) && !death_mode)
			{
				act_cleared = 2;
				lu.phase = OVER;
			}
			return;
		}
		if (!(lu.ani & 3))
			explode();
		frame = FRAME_LUHit_0 + (lu.ani >> 2 & 1);
		draw(frame, 0, lu.x + (object_random() & 3) - 1, lu.y + (object_random() & 3) - 1, &lu.held_face);
		explosions();
		return;
	case OVER:
	case EGGMAN_AWAY:
		return;
	}
	draw(frame, 0, lu.x, lu.y + sine, &lu.held_face);
	explosions();
}

/* ---- the act's start (Plr_LUWaitStart, Plr_LURunIn, Plr_LUSlowDown, LUIntro_EggAway) ---- */

/* A step of it: Eggman runs off, 5 pixels a step; then the player runs in at 8, slower from 1A0h on, and has the pad back when he
   gets to the boss's place */
static void intro(void)
{
	switch (lu.intro)
	{
	case INTRO_NEW:
		lu.intro = INTRO_DONE;
		if ((uint16_t)player.state != (uint16_t)ST_LU_WAIT_START)
			return;
		if (player.x >= 0x1A0)                  /* (a test's place) */
		{
			player_let_go(0);
			return;
		}
		player.state = ST_HELD;
		set_ani_script(ANI_STAND);
		lu.x = player.x;
		lu.y = player.y - 0x0D;
		lu.held_face = SPRITE_NONE;
		lu.intro = INTRO_EGGMAN;
		/* fallthrough */
	case INTRO_EGGMAN:
		lu.x += 5;
		if (++lu.ani == 12)
			lu.ani = 0;
		if (lu.x - cam.pos_x >= 0xB0)
		{
			player.state = ST_WALKING;
			player.gnd_speed = 0x800;
			lu.speed_x = 0x800;
			lu.intro = INTRO_RUN;
			return;
		}
		draw(FRAME_LURun_0 + lu.ani / 3, 0, lu.x, lu.y, &lu.held_face);
		return;
	case INTRO_SLOW:
		lu.speed_x -= 0x38;
		break;
	}
	if (player.x >= 0x1A0)
		lu.intro = INTRO_SLOW;
	if (player.x >= STOP_X + 8 || lu.speed_x < 0x100 || death_mode || (player.flags & 2))
	{
		lu.intro = INTRO_DONE;
		player.signal = 1;                      /* from here the screen's sides stop him */
		return;
	}
	player.gnd_speed = lu.speed_x;
	player.ctrl_lock_tmr = 2;
}

/* the boss's place: it begins as the player comes by */
static void wait_boss(void)
{
	Object *o;
	int16_t dx, dy;
	uint8_t n;

	for (o = objects, n = OBJECTS; n; n--, o++)
	{
		if (!IS_ZONE(o->type))
			continue;
		if (o->type == BOSS)                    /* (the act has no other of its own) */
		{
			dx = player.x - o->x;
			dy = player.y - o->y;
			if (death_mode || dx < -17 || dx > 17 || dy < -15 || dy > 163)
				continue;
			begin();
		}
		destroy(o);
		o->type = 0;
	}
}

/* ---- after the tally (Boss6_ClearEnd, Boss6_AfterRslt); to Chaotic Space (SonicTurnSuper, Boss6_Sup...) ---- */

enum { SUPER_NONE, SUPER_TALLY, SUPER_WAIT, SUPER_RISE, SUPER_HOVER, SUPER_READY, SUPER_DASH, SUPER_GONE };
enum { NORMAL, YELLOW, WHITE };

/* Boss6_SupSetPal: Super Sonic's frames are in Sonic's six entries, whoever plays */
static void super_colours(uint8_t which)
{
	static const uint16_t bodies[] = { 0xF55, 0x0DF, 0xFFF };
	uint16_t *const line = level_text_colours + 16;
	line[10] = 0xFFF;
	line[11] = bodies[which];
	line[12] = 0x000;
	line[13] = which ? 0x4AF : 0x2CF;
	line[14] = which ? 0x04F : 0x00F;
	line[15] = 0x080;
	level_text_count = 0;
	level_text_colours_on = 1;
	level_text_on = 1;
}

/* Boss6_SupBob; lu.speed_x is not used until the dash: the height he hovers at */
static void super_bob(void)
{
	int16_t cosine, sine;
	lu.angle += 8;
	coll_sine(lu.angle, 8, &cosine, &sine);
	lu.y = lu.speed_x + sine;
}

/* The steps after the act is cleared, by lu.super. Without the emeralds the act goes on to its fall (FALLING) once the tally is over; with
   them the player turns Super, rises, hovers and dashes off the screen, and then the act ends */
static void super_step(void)
{
	/* Boss6_SupBits: SupRisePals, SupFlashPals1, SupFlashPals2; 3 the end */
	static const uint8_t bits[8] = { 0x00, 0x40, 0x02, 0x09, 0x09, 0x49, 0x92, 0xE4 };
	uint8_t which;

	if (lu.super == SUPER_TALLY)
	{
		if (tally_phase == TALLY_CLEAR)
			hud_gone();
		if (tally_then != TALLY_GONE)
			return;
		stand();
		player.spr_flags &= 0x7F;
		cam.min_x = cam.max_x = cam.pos_x;
		if (!to_space())
		{
			lu.timer = 0;
			lu.phase = FALLING;
			return;
		}
		lu.timer = 0x2D;                        /* Boss6_PreSuper */
		lu.super = SUPER_WAIT;
		return;
	}
	if (lu.super == SUPER_GONE)
		return;
	if (lu.super == SUPER_WAIT)
	{
		if (--lu.timer)
			return;
		lu.x = player.x;
		lu.y = player.y;
		lu.x_frac = lu.y_frac = 0;
		player.signal = 0;
		player.x = cam.pos_x - 200;             /* Plr_SetFixedSpr: he is not seen */
		lu.speed_x = 0;
		lu.speed_y = 0x800;
		lu.held_face = SPRITE_NONE;
		OBJECT_SOUND(0xAC);
		lu.super = SUPER_RISE;
	}
	while (level_text_on)                       /* the last step's colours */
		__asm__("halt");
	switch (lu.super)
	{
	case SUPER_RISE:
		go_y();
		lu.speed_y -= 0x180;
		if (lu.speed_y < 0xC0)
			lu.speed_y = 0xC0;
		which = bits[lu.timer >> 2] >> ((lu.timer & 3) << 1) & 3;
		if (which == 3)
		{
			lu.angle = 0;
			lu.speed_x = lu.y;
			lu.timer = 0x2D;
			lu.super = SUPER_HOVER;
			which = YELLOW;
		}
		else
			lu.timer++;
		super_colours(which);
		break;
	case SUPER_HOVER:
		super_bob();
		super_colours(lu.timer & 1 ? WHITE : YELLOW);
		if (!--lu.timer)
		{
			lu.timer = 5;
			lu.super = SUPER_READY;
		}
		break;
	case SUPER_READY:
		super_bob();
		super_colours(lu.timer & 1 ? WHITE : YELLOW);   /* Boss6_SupFlash */
		if (!--lu.timer)
		{
			lu.speed_x = 0x1000;
			OBJECT_SOUND(0xA2);
			lu.super = SUPER_DASH;
		}
		break;
	case SUPER_DASH:
		go_x();
		lu.timer--;
		super_colours(lu.timer & 1 ? WHITE : YELLOW);
		if (lu.x - cam.pos_x > 160 + 0x20)
		{
			tally_then = TALLY_END;             /* Boss6_EndAct */
			act_cleared = 2;
			lu.super = SUPER_GONE;
			return;
		}
		break;
	}
	draw(lu.super < SUPER_READY ? FRAME_LUSuper_0 : FRAME_LUSuper_1 + (lu.timer & 1), 0, lu.x, lu.y, &lu.held_face);
}

/* The act's step: its start, the wait for the boss, the boss, Eggman's way out, and what comes after the tally */
void zone_last_utopia(void) __banked
{
	if (lu.phase == FALLING)
	{
		last_utopia_fall();
		return;
	}
	if (!lu.super && act_cleared == 2)
	{
		tally_then = TALLY_THEN;
		lu.super = SUPER_TALLY;
	}
	if (lu.super)
	{
		super_step();
		if (lu.super > SUPER_TALLY || lu.phase == FALLING)
			return;
	}
	if (lu.intro != INTRO_DONE)
		intro();
	else if (!lu.phase)
		wait_boss();
	else if (lu.phase <= BEATEN_STILL)
		step_boss();
	else
		step_eggman();
}
