/* spa-gg: Chaotic Space (spa's level 0D), ported from spa's zone_chaotic_space.c, boss_chaotic_space.c and player_scenes.c (Plr_CS...;
   the names in the comments are spa's). zone_chaotic_space() is its step.

   The act has no level: Super Sonic flies over a sea with 50 rings, one less each second and a half, against a machine that shoots
   three rockets in turn and aimed shots. A dash (1 or 2) into a rocket sends it back; one that hits the machine takes a hit off
   it, and it goes a screen ahead. With no hits left it falls apart, Super Sonic goes through it, and Eggman falls.

   What the main loop has for an act stands still: the player's record does nothing (state 0) and Super Sonic is an Object here,
   as the machine. The machine's body is the only thing of the act's level (tools/convert_chaotic_space.py), and cam is
   where that level is for the body to be at its place; what is drawn here goes by the view of its own (view_x, view_y). The
   sky is chaotic_sky.c's. Points are spa's, Y bottom-up. */
#include "object_code.h"
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "chaotic_sky.h"
#include "frames_chaotic_space.h"
#include "anim.h"
#include "game.h"
#include "tally.h"
#include "ending.h"

#define FADING 6                                /* tally.c's FADE */

enum { RING = ZONE_MADE, TWINKLE, SHOT, ROCKET, BANG, BLAST };         /* the objects made in play */

/* Super Sonic's states, then the ones of the end (PlayerAction 1 to 5) */
enum { WAIT_BOSS, FLY_IN, FLY, DASH, HURT, KNOCKED, TO_SPOT, AT_SPOT, PAUSE, THROUGH, DRIFT, REST, OUT };
/* the machine's */
enum { COMING, APPEAR, MOVE_IN, WAIT_START, ADVANCE, FIGHT, FLY_AHEAD, BEATEN, WHITE, END_WAIT, BODY_FALL, EGGMAN_WAIT, EGGMAN_FALL, OVER };

typedef struct
{
	Object hero, boss;
	int16_t view_x, view_y;                     /* CSViewPosX, Plane2_PosY */
	int16_t limit_left, limit_right, goal;      /* CSLimitLeft, CSLimitRight, ScrollGoal */
	int16_t body_x, body_y;                     /* the body's place, which falls first at the end */
	uint8_t steps;                              /* counts them: what flickers or changes every other step */
	uint8_t begun, dead, invulnerable;
	uint8_t flash, open;                        /* FlashTmr; NoFlash: it shoots */
	uint8_t hits;
	uint8_t aim, gun, launcher;                 /* the gun's aim; the steps of its script and of the launcher's */
	uint8_t ring_timer, ring_row, ring_wait;    /* the countdown's; the script of the rows */
	uint8_t held_gun, held_craft;
	uint8_t sent;                               /* the stars' tiles are in VRAM */
	uint8_t drift;                              /* how far the picture has gone by itself, a pixel every other step (Plr_CSCamFollow) */
} Space;
_Static_assert(sizeof(Space) <= ZONE_RAM, "Space");
#define OBJECT_BYTES 32
_Static_assert(sizeof(Object) == OBJECT_BYTES, "Object");
_Static_assert(sizeof(Sky) <= sizeof gone, "Sky");
#define space (*(Space *)zone_ram)
#define hero space.hero
#define boss space.boss
#define follows hero.b                          /* the view goes with him (RadiusX) */
#define flame hero.c                            /* the jet's colours */

#define BODY_X 288                              /* the body in the act's level: its left side and its top, from the top */
#define BODY_Y 256
#define BOSS_Y 0xCC

static const Box hero_body = { -8, -8, 16, 16 }, body_box = { -20, 0, 58, 44 }, shot_box = { -3, -3, 6, 6 }, ring_box = { -8, -8, 16, 16 };
/* b7_RktBoxH, V and D (the last three): the rocket across, upright and at an eighth of a turn (rocket_over) */
static const Box rocket_boxes[] = { { -15, -3, 32, 7 }, { -4, -15, 7, 30 }, { -14, 5, 8, 8 }, { -6, -3, 8, 8 }, { 2, -11, 8, 8 } };

/* the horizon's lines, from under the stars down (tools/convert_chaotic_space.py --sky, from its fourth) */
static const uint16_t horizon[SKY_LINES] = {
	0x900, 0x900, 0x900, 0xD30, 0xD30, 0xFA0, 0xDDC, 0xDDC, 0xFA0, 0xFA0, 0xF90, 0xF90, 0xF70, 0xF70, 0xF70, 0xF70, 0xF60, 0xF40, 0xF50,
	0xF50, 0xF40, 0xF50, 0xF50, 0xF40, 0xF30, 0xD20, 0xC10, 0xC10, 0xB00
};
/* line 0: the sky, the body's (Boss7_PalLst) and its flames' three */
static const uint16_t line_0[SKY_COLOURS] = { 0x400, 0xFFF, 0xAAA, 0x00F, 0x000, 0x0FF, 0x0FF, 0x0AF, 0x30D };
#define BODY_BLACK 4                            /* white as it is hit (Boss7_PalHit) */
#define FLAMES 6
static const uint16_t flames[3][3] = { { 0x0FF, 0x0AF, 0x30D }, { 0xFFF, 0x0FF, 0x0AF }, { 0xFFF, 0xFFF, 0xFFF } };     /* D4, D5, D6 */

/* ---- the screen ---- */

/* A sprite frame at the point x, y, by the view of its own: 1 when it is on the screen. flip: 80h mirrored, 40h upside down; held: the
   caller's, the place its tiles have in VRAM (sprites.h) */
static uint8_t draw(uint16_t frame, uint8_t flip, int16_t x, int16_t y, uint8_t *held)
{
	x -= space.view_x;
	y = space.view_y + 0x97 - y;
	if ((uint16_t)(x + 40) >= 240 || (uint16_t)(y + 40) >= 232)
		return 0;
	sprites_draw(frame * 4 + (flip >> 6), x, y, held);
	return 1;
}

/* where the assembly here has the view's place and an object's fields */
#define VIEW_X 64
#define VIEW_Y 66
_Static_assert(__builtin_offsetof(Space, view_x) == VIEW_X && __builtin_offsetof(Space, view_y) == VIEW_Y, "Space");
_Static_assert(__builtin_offsetof(Object, x) == 4 && __builtin_offsetof(Object, y) == 6 && __builtin_offsetof(Object, flip) == 20
               && __builtin_offsetof(Object, held) == 30, "Object");
/* draw() for an object, by its x, y, flip and held: ~350 cycles instead of ~1,100, as many as ten times a step */
static void draw_object(Object *o, uint16_t frame) __naked
{
	(void)o;
	(void)frame;
	__asm
		push	de              ; the frame, kept; HL: the object
		ld	bc, #4
		add	hl, bc
		ld	e, (hl)             ; DE: its x
		inc	hl
		ld	d, (hl)
		inc	hl
		push	hl              ; where its y is, kept
		ld	hl, (_zone_ram + VIEW_X)
		ex	de, hl
		or	a, a
		sbc	hl, de
		ex	de, hl              ; DE: X on the screen
		ld	hl, #40             ; from 40 pixels out at the left to 40 at the right, or nothing
		add	hl, de
		ld	a, h
		or	a, a
		jr	NZ, 1$
		ld	a, l
		cp	a, #240
		jr	NC, 1$
		pop	hl                  ; BC: its y
		ld	c, (hl)
		inc	hl
		ld	b, (hl)
		push	hl              ; (its second byte, kept)
		push	de
		ld	hl, (_zone_ram + VIEW_Y) ; the screen has Y down, from the view: view_y + 97h - y
		ld	de, #0x97
		add	hl, de
		pop	de
		or	a, a
		sbc	hl, bc
		ld	b, h
		ld	c, l                ; BC: Y
		ld	hl, #40             ; the same limits up and down
		add	hl, bc
		ld	a, h
		or	a, a
		jr	NZ, 1$
		ld	a, l
		cp	a, #232
		jr	NC, 1$
		pop	hl
		ex	(sp), hl            ; the frame * 4
		add	hl, hl
		add	hl, hl
		ex	(sp), hl
		push	de
		ld	de, #20 - 7
		add	hl, de
		ld	a, (hl)             ; its flip, in bits 0 and 1
		rlca
		rlca
		and	a, #3
		ld	de, #30 - 20        ; HL: its held, which goes to the stack
		add	hl, de
		pop	de
		ex	(sp), hl
		or	a, l                ; HL: the frame * 4 and the flip
		ld	l, a
		push	bc              ; DE: X; on the stack: Y, and held
		call	_sprites_draw       ; (it takes its two off the stack)
		ret
	1$:
		pop	hl                  ; off the screen
		pop	de
		ret
	__endasm;
}

/* The stars and the waves (points[]): sprites of their own tiles, straight to the step's SAT, in ~100 cycles each and ~60 one that is
   not seen: sprites_draw takes 700 for each frame. The picture is 256 pixels wide, over and over */
#include "chaotic_points.h"
#define FIRST_POINT_TILE 81                     /* in the act's (convert_chaotic_space.py): then 14 in a row, and one of the body's */
#define POINT_TILES_AT 3                        /* the step the first ones are sent in, 14 a step; */
#define POINTS_FROM 9                           /* and the first one they are drawn in */
#define LONG_WAVES 2                            /* the first groups are theirs */
#define KEPT_TILE 182                           /* from here on they are there when he dies too: the others' places are the player's */
#define ROOM_WANTED 20                          /* with less for the scenery, the sprites that are not seen leave theirs */
#define BY_BODY 28                              /* the scenery's at most when the body is there too: those steps are the longest */
#define OVER_SPRITES 40                         /* with GAME OVER, which has its own to add */

static uint8_t point_x, point_y, point_after;   /* the picture's left side, its horizon's line in the SAT; only the tiles after this one */
static uint8_t point_count, point_room;         /* how many, and how many sprites at most (neither 0) */
static uint8_t hides;                           /* the body is on the screen, over them: its two boxes, X and Y in the SAT's places; or he dies */
static uint8_t hide[4], hide_from, hide_to;     /* and the lines of both, as the groups have theirs */
static uint8_t groups_left;
#define HIDE_WIDE 71                            /* 64 and a sprite's 7 */
#define HIDE_HIGH 63
#define HIDE_LOW_HIGH 47

/* The points from p (HL) on; HL is past them after, if there was room for all */
static void draw_points(const uint8_t *p) __naked
{
	(void)p;
	__asm
		ld	a, (_point_count)   ; B the points, C the left side, HL the point, DE the X and tile pairs
		ld	b, a
		ld	a, (_point_x)
		ld	c, a
		ld	de, (_place_xn)
		exx
		ld	a, (_point_room)    ; the other registers: B the room, C the line, DE the Ys
		ld	b, a
		ld	a, (_point_y)
		ld	c, a
		ld	de, (_place_ys)
		exx
	1$:
		ld	a, (hl)             ; its X on the screen: 0 to 159, or up to 7 out at the left
		inc	hl
		sub	a, c
		cp	a, #160
		jr	C, 2$
		cp	a, #249
		jr	C, 7$
	2$:
		add	a, #48              ; the display begins at 48 in the SAT
		ld	(de), a
		ld	a, (hl)             ; its line
		inc	hl
		exx
		add	a, c
		ld	(de), a
		exx
		sub	a, #16              ; the display is 24 to 167
		cp	a, #151
		jr	NC, 8$
		ld	a, (_hides)
		or	a, a
		jr	NZ, 5$
	3$:
		inc	de                  ; seen: its tile too, and the next place
		ld	a, (hl)
		ld	(de), a
		inc	de
		exx
		inc	de
		dec	b
		exx
		jr	Z, 9$               ; (no room for more)
	8$:                         ; not seen: the next one goes over it
		inc	hl
		djnz	1$
	9$:
		ld	(_place_xn), de     ; the places after the last one, for who comes next
		exx
		ld	(_place_ys), de
		ld	hl, #_sat_count     ; as many more as the room is less
		ld	a, (_point_room)
		sub	a, b
		add	a, (hl)
		ld	(hl), a
		ld	a, b
		ld	(_point_room), a
		exx
		ret
	7$:                         ; past a side: its line and its tile are not looked at
		inc	hl
		inc	hl
		djnz	1$
		jr	9$
	5$:
		ld	a, (_point_after)   ; the body is there, or he dies: is it a tile that stays
		cp	a, (hl)
		jr	NC, 8$
		ld	a, (de)
		exx
		ld	hl, #_hide          ; in the upper box of the body, X and Y: not drawn
		sub	a, (hl)
		cp	a, #HIDE_WIDE
		jr	NC, 6$
		inc	hl
		ld	a, (de)
		sub	a, (hl)
		cp	a, #HIDE_HIGH
		exx
		jr	C, 8$
		exx
	6$:                         ; nor in the lower one
		exx
		ld	a, (de)
		exx
		ld	hl, #_hide + 2
		sub	a, (hl)
		cp	a, #HIDE_WIDE
		jr	NC, 10$
		inc	hl
		ld	a, (de)
		sub	a, (hl)
		cp	a, #HIDE_LOW_HIGH
	10$:                        ; (carry: it is in that box)
		exx
		jr	NC, 3$              ; in none
		jr	8$
	__endasm;
}

/* The groups that are on the screen now, from p on: ~200 cycles each and its points' */
static void draw_groups(const uint8_t *p) __naked
{
	(void)p;
	__asm
		ld	iy, #_groups        ; IY: the group (groups[]), HL: its first point
	1$:
		ld	a, (_zone_ram + VIEW_Y) ; is any of it on the screen, by how high the view is
		sub	a, 0 (iy)
		cp	a, 1 (iy)
		jr	C, 2$
		ld	e, 2 (iy)           ; past its points, 3 bytes each
		ld	d, #0
		add	hl, de
		add	hl, de
		add	hl, de
		jr	5$
	2$:
		ld	a, (_point_after)   ; is any of it behind the body, or he dies
		or	a, a
		jr	NZ, 4$
		ld	a, (_hide_to)
		cp	a, 3 (iy)           ; its first line under the last of the body: no
		ld	a, #0
		jr	C, 4$
		ld	a, (_hide_from)
		ld	b, a
		ld	a, 4 (iy)           ; its last over the first of the body: no
		cp	a, b
		ld	a, #0
		jr	C, 4$
		inc	a
	4$:
		ld	(_hides), a         ; not 0: draw_points looks at each one
		ld	a, 2 (iy)
		ld	(_point_count), a
		call	_draw_points
		ld	a, (_point_room)
		or	a, a
		ret	Z                   ; no room for more
	5$:
		ld	de, #5              ; the next group
		add	iy, de
		ld	a, (_groups_left)
		dec	a
		ld	(_groups_left), a
		jr	NZ, 1$
		ret
	__endasm;
}

/* The step's sprites so far that are off the screen (the rockets' and the jet's cells past its sides) leave their places to the
   scenery: the SAT has 64. ~75 cycles each, ~130 once one has gone */
static void drop_unseen(void) __naked
{
	__asm
		ld	a, (_sat_count)
		sub	a, #HUD_SPRITES
		ret	Z
		ld	b, a                ; B the ones left, HL the next Y, DE where it goes; the other registers: the X and tile pairs
		ld	e, a
		ld	d, #0
		ld	hl, (_place_ys)
		or	a, a
		sbc	hl, de
		push	hl
		ld	hl, (_place_xn)
		sbc	hl, de              ; (no carry: it is over the first)
		sbc	hl, de
		push	hl
		exx
		pop	hl
		exx
		pop	hl
	1$:
		ld	a, (hl)             ; all seen so far
		sub	a, #16              ; Y: 16 to 166 is seen
		cp	a, #151
		jr	NC, 2$
		exx
		ld	a, (hl)
		exx
		sub	a, #41              ; X: 41 to 207
		cp	a, #167
		jr	NC, 2$
		inc	hl
		exx
		inc	hl
		inc	hl
		exx
		djnz	1$
		ret
	2$:
		ld	e, l                ; the first to go: DE, in both sets, is its place
		ld	d, h
		exx
		ld	e, l
		ld	d, h
		exx
		jr	4$
	3$:                         ; the rest: each one that is seen goes down to DE
		ld	a, (hl)
		sub	a, #16
		cp	a, #151
		jr	NC, 4$
		exx
		ld	a, (hl)
		exx
		sub	a, #41
		cp	a, #167
		jr	NC, 4$
		ld	a, (hl)             ; its Y
		inc	hl
		ld	(de), a
		inc	de
		exx
		ldi                     ; its X and its tile
		ldi
		exx
		djnz	3$
		jr	5$
	4$:                         ; not seen: one less in the SAT
		inc	hl
		exx
		inc	hl
		inc	hl
		exx
		ld	a, (_sat_count)
		dec	a
		ld	(_sat_count), a
		djnz	3$
	5$:                         ; the next free places
		ld	(_place_ys), de
		exx
		ld	(_place_xn), de
		ret
	__endasm;
}

/* some of the tiles to VRAM, by the level's queue (its slots are 0 to 254, the sprites' tiles from 256 on) */
static void send_points(uint8_t n)
{
	uint16_t *to = (uint16_t *)tile_queue_end;
	const uint8_t end = n + 14;
	for (; n < end; n++, to += 2)
	{
		to[0] = FIRST_POINT_TILE + n + n / 14;
		to[1] = n < 32 ? 384 + n : 256 + KEPT_TILE - 32 + n;
	}
	tile_queue_end = (uint8_t *)to;
}

/* The stars and the waves, the step's last sprites: as many as the others leave room for. Their tiles go to VRAM in the act's first steps,
   and they are drawn from POINTS_FROM on. The ones behind the machine's body are left out, as a sprite would be over it */
static void draw_scenery(void)
{
	const int16_t x = space.body_x - space.view_x;
	int16_t y = space.view_y + 0x97 - space.body_y;
	uint8_t most = 64;
	if (space.steps < POINTS_FROM && !space.sent)
	{
		if (space.steps >= POINT_TILES_AT && space.steps < POINT_TILES_AT + POINT_TILES / 14)
			send_points((space.steps - POINT_TILES_AT) * 14);
		return;
	}
	space.sent = 1;
	if (sat_count > 64 - ROOM_WANTED)
		drop_unseen();
	groups_left = GROUPS;
	if (death_mode && tally_phase)
	{
		most = OVER_SPRITES;
		groups_left = LONG_WAVES;
	}
	if (sat_count >= most)
		return;
	point_room = most - sat_count;
	point_x = space.view_x + space.drift;
#ifndef DIRECT
	closing_x = point_x;
#endif
	point_y = space.view_y - 64 + 24 - 4 - 1;
	point_after = death_mode ? KEPT_TILE - 1 : 0;
	hide[0] = hide[2] = 210;                    /* (past the last X: no box) */
	hide_from = 0xFF;
	hide_to = 0;
	if (x > -60 && x < 204 && y > -48 && y < 196)       /* all of the body but the corner under its back */
	{
		if (point_room > BY_BODY)
			point_room = BY_BODY;
		hide[0] = x - 0x2C + 24 + 48 - 7;
		hide[1] = y - 0x30 + 24 - 4 - 1 - 7;
		hide[2] = hide[0] - 24;
		hide[3] = hide[1] + 56;
		y += 128 + 64 - 0x30 - 7;               /* its lines from the horizon's, + 128 (space.view_y to go) */
		y -= space.view_y;
		if (y < 256)
			hide_from = y < 0 ? 0 : y;
		y += 0x60 + 7;
		if (y >= 0)
			hide_to = y > 255 ? 255 : y;
	}
	draw_groups(points);
}

/* b7_PlacePlane: the act's level, moved for the body to be there. Past the screen it stays just out of it */
static void place_body(void)
{
	int16_t x = space.body_x - space.view_x, y = space.view_y + 0x97 - space.body_y;
	if (x > 0xCC)
		x = 0xCC;
	if (x < -0x48)
		x = -0x48;
	if (y > 200)
		y = 200;
	if (y < -40)
		y = -40;
	x = BODY_X - (x - 0x2C);
	y = BODY_Y - (y - 4 - 0x30);
	if (death_mode)                             /* he falls by cam (player.c) */
	{
		player.x += x - cam.pos_x;
		player.y += (LEVEL_HEIGHT * 32 - 0x94 - y) - cam.pos_y;
	}
	cam.pos_x = cam.last_x = x;
	cam.pos_y = cam.last_y = LEVEL_HEIGHT * 32 - 0x94 - y;
	level_move(x, y);
}

/* all the colours white for a step (SetGlobalFade), and back */
static void whole_screen(uint8_t white)
{
	while (level_text_on)
		__asm__("halt");
	if (white)
	{
		memset(level_text_colours, 0xFF, sizeof level_text_colours);
		memset(sky.colours, 0xFF, sizeof sky.colours + sizeof sky.lines);
	}
	else
	{
		SMS_mapROMBank(act_bank);
		memcpy(level_text_colours, (const void *)PALETTE_AT, 32);
		memcpy(level_text_colours + 16, (const void *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32), 32);
		memcpy(sky.colours, line_0, sizeof line_0);
		memcpy(sky.lines, horizon, sizeof horizon);
	}
	level_text_count = 0;
	level_text_colours_on = 1;
	level_text_on = 1;
}

/* the sky's part of a fade (tally.c's darker) */
static void darker(void)
{
	uint16_t *colour = sky.colours, c;
	uint8_t n;
	for (n = SKY_COLOURS + SKY_LINES + 1; n; n--)
	{
		c = *colour;
		c -= (c & 0x00E ? 2 : c & 1) + (c & 0x0E0 ? 0x20 : c & 0x10) + (c & 0xE00 ? 0x200 : c & 0x100);
		*colour++ = c;
	}
}

/* b7_CyclePal every other step, the hit's flashing, Super Sonic's yellow (Plr_CSFrame's 110h and 111h) */
static void colours(void)
{
	static uint8_t faded;
	if (tally_phase >= TALLY_STILL)             /* the other entries are the text's */
		sky.count = 1;
	if (tally_phase == FADING)
	{
		if (++faded == 3)
		{
			faded = 0;
			darker();
		}
		return;
	}
	faded = 0;
	if (boss.state == WHITE)
		return;
	if (space.steps & 1)
	{
		if (++flame == 3)
			flame = 0;
		memcpy(sky.colours + FLAMES, flames[flame], sizeof flames[0]);
	}
	sky.colours[BODY_BLACK] = space.flash & 1 ? 0xFFF : 0x000;
	sky.glow = space.steps & 1 ? 0xFFF : 0x0DF;
}

/* ---- Super Sonic ---- */

/* Plr_CSClampPos */
static void hero_move(void)
{
	move_x(&hero);
	move_y(&hero);
	if (hero.x < space.limit_left + 0x0E)
		hero.x = space.limit_left + 0x0E;
	if (hero.x > space.limit_right + 0x92)
		hero.x = space.limit_right + 0x92;
	if (hero.y < 0x5C)
		hero.y = 0x5C;
	if (hero.y > 0x142)
		hero.y = 0x142;
}

/* GetJoypadDir: the eighth of a turn the pad says, FFh none */
static uint8_t pad_way(void)
{
	static const uint8_t ways[16] = { 0xFF, 2, 6, 0xFF, 4, 3, 5, 0xFF, 0, 1, 7, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	return ways[pad_hold & 0x0F];
}

/* the object's speeds to go that way (100h the turn, 0 to the right, 40h up), speed a pixel each 100h */
static void set_speed(Object *o, uint8_t angle, int16_t speed)
{
	coll_sine(angle, speed, &o->speed_x, &o->speed_y);
}

/* Plr_CSFrame: he goes back when he is far right, and the view goes with him */
static void hero_frame(void)
{
	int16_t v;
	if (space.invulnerable)
		space.invulnerable--;
	if (hero.state <= KNOCKED && hero.x > space.limit_left + 0x50)
		hero.x -= 2;
	if (follows)
	{
		v = hero.x - 0x28;
		if (v < space.limit_left)
			v = space.limit_left;
		if (v > space.limit_right)
			v = space.limit_right;
		space.view_x = v;
	}
	v = hero.y + 0x4C - 0x97;
	if (v > 0xB8)
		v = 0xB8;
	if (v < 0x50)
		v = 0x50;
	space.view_y = v;
}

/* Super Sonic's step, by his state, the end's too (TO_SPOT to REST: he goes to his place by the machine, and through it) */
static void hero_step(void)
{
	uint8_t way;
	int16_t x, y;
	switch (hero.state)
	{
	case WAIT_BOSS:                             /* Plr_CSWaitBoss */
		if (boss.state == WAIT_START)
			hero.state = FLY_IN;
		break;
	case FLY_IN:                                /* Plr_CSFlyIn */
		move_x(&hero);
		if (hero.x >= 0x28)
		{
			player.signal = 1;
			hero.state = FLY;
		}
		break;
	case FLY:                                   /* Plr_CSFly */
		way = pad_way();
		if (way != 0xFF)
		{
			set_speed(&hero, way << 5, 0x500);
			hero_move();
		}
		if (hero.timer)
		{
			hero.timer--;
			break;
		}
		if (!(pad_press & (PAD_A | PAD_B)))
			break;
		hero.a = way == 0xFF ? 0 : way << 5;
		set_speed(&hero, hero.a, 0xB00);        /* Plr_CSDashInit */
		hero.timer = 5;
		hero.state = DASH;
		/* fallthrough */
	case DASH:
		hero_move();
		if (!--hero.timer)
		{
			hero.timer = 5;
			hero.state = FLY;
		}
		break;
	case HURT:
		if (!--hero.timer)
			hero.state = FLY;
		break;
	case KNOCKED:                               /* thrown back 160 pixels, or to the screen's left */
		hero_move();
		if (++hero.timer >= 8 && (hero.x - space.limit_left <= 0x40 || hero.x <= hero.home))
		{
			hero.timer = 0;
			hero.state = FLY;
		}
		break;
	case TO_SPOT:                               /* Plr_CSEndFlyTo */
		x = boss.x - 0x40;
		y = boss.y + 4;
		set_speed(&hero, coll_atan(x - hero.x, y - hero.y), 0x200);
		move_x(&hero);
		move_y(&hero);
		if ((uint16_t)(x - hero.x + 2) <= 4 && (uint16_t)(y - hero.y + 2) <= 4)
			hero.state = AT_SPOT;
		break;
	case AT_SPOT:
		if (boss.state != EGGMAN_WAIT)
			break;
		hero.timer = 0x3C;
		hero.state = PAUSE;
		break;
	case PAUSE:
		if (--hero.timer)
			break;
		follows = 0;
		hero.speed_x = 0xA00;
		hero.state = THROUGH;
		break;
	case THROUGH:                               /* Plr_CSEndDash */
		move_x(&hero);
		if (hero.x >= boss.x + 0x20)
		{
			hero.speed_x = -0x80;
			hero.state = DRIFT;
		}
		break;
	case DRIFT:
		move_x(&hero);
		if (hero.x - space.view_x <= 0x50)
			hero.state = REST;
		break;
	}
	hero_frame();
}

/* Plr_TakeHit in Chaotic Space: a rocket holds him where he is, the rest throws him back; no ring is lost */
static uint8_t take_hit(uint8_t rocket)
{
	if (space.invulnerable || hero.state > KNOCKED || hero.state < FLY)
		return 0;
	space.invulnerable = 0x2D;
	if (rocket)
	{
		hero.timer = 0x1F;
		hero.state = HURT;
		return 1;
	}
	hero.home = hero.x - 0xA0;
	hero.timer = 0;
	hero.speed_x = -0x800;
	hero.speed_y = 0;
	hero.state = KNOCKED;
	return 1;
}

/* He flickers while nothing can hurt him; held by a rocket's hit, he shakes by 4 pixels */
static void hero_draw(void)
{
	uint16_t frame;
	if (space.invulnerable & 1)
		return;
	hero.ani++;
	if (hero.state == KNOCKED)
		frame = FRAME_CSKnock_0 + (hero.ani >> 1 & 3);
	else
		frame = FRAME_CSFly_0 + (hero.ani & 1);
	draw(frame, 0, hero.x, hero.y - (hero.state == HURT && hero.ani & 2 ? 4 : 0), &hero.held);
}

/* he is Sonic again, the act's player, where Super Sonic is */
static void hero_out(void)
{
	space.dead = 1;
	player.x = cam.pos_x + hero.x - space.view_x;
	player.y = cam.pos_y + hero.y - space.view_y;
}

/* Death_SuperOut: with no rings left he goes down past the screen first */
static void hero_falls(void)
{
	hero_out();
	hero.state = OUT;
	hero.speed_y = 0;
	death_mode = 1;                             /* DoDeath */
	player.state = ST_DEATH_WAIT;
	player.ani_script = 0xFFFF;                 /* PlrAni_SupOut's frames are the walk's, 2 steps each */
	player.gnd_speed = 0x300;
	player.ani_frame = player.ani_tmr = 0;
	player.spr_flags = 0x18;
}

/* he falls until he is off the screen, and there he dies as the act's player */
static void hero_drop(void)                     /* Death_SuperDrop */
{
	hero.speed_y -= 0x80;
	move_y(&hero);
	hero_out();
	if (space.view_y + 0x97 - hero.y <= 0xA0)
		return;
	hero.state = REST;
	death_mode = 0;
	player_kill();                              /* and up he goes, as in the other acts (player.c) */
}

/* ---- the rings ---- */

/* CS_RingScript: so many steps, then a row of three at a height */
static const uint8_t ring_rows[][2] = {
	{ 10, 0xD0 >> 1 }, { 60, 0x96 >> 1 }, { 120, 0xFA >> 1 }, { 30, 0xFA >> 1 }, { 60, 0x12C >> 1 }, { 30, 0x12C >> 1 }, { 120, 0x64 >> 1 },
	{ 30, 0x64 >> 1 }, { 10, 0x96 >> 1 }, { 150, 0xD0 >> 1 }, { 10, 0xFA >> 1 }, { 60, 0xFA >> 1 }, { 150, 0x96 >> 1 }, { 90, 0x64 >> 1 },
	{ 10, 0x64 >> 1 }, { 90, 0xD0 >> 1 }, { 150, 0xFA >> 1 }
};

/* When the wait is over, the next row: three rings, 16 pixels apart, from the right at 6 pixels a step */
static void ring_script(void)
{
	uint8_t n;
	Object *o;
	if (--space.ring_wait)
		return;
	for (n = 0; n < 3; n++)
		if (o = make(RING, space.view_x + 0xC0 + (n << 4), ring_rows[space.ring_row][1] << 1))
			o->speed_x = -0x600;
	if (++space.ring_row == sizeof ring_rows / 2)
		space.ring_row = 0;
	space.ring_wait = ring_rows[space.ring_row][0];
}

/* CSRingCnt_Main */
static void ring_countdown(void)
{
	if (++space.ring_timer < 0x2D)
		return;
	space.ring_timer = 0;
	game_add_rings(-1);
	if (!ring_count)
		hero_falls();
}

/* ---- the machine ---- */

#define WEAK (space.hits <= 4)                  /* b7_ChkWeak */

/* b7_AimGun: a neighbour of its aim, or the same (0 up, 1 ahead, 2 down) */
static void aim_gun(void)
{
	static const uint8_t aims[5] = { 1, 0, 1, 2, 1 };
	uint8_t n = object_random() & 3;
	if (n == 3)
		n = 1;
	space.aim = aims[space.aim + n];
}

/* a rocket, the way the gun aims: up, ahead or down to the left; rocket() shows the gun's fire first */
static void fire_rocket(void)                   /* b7_RktInit */
{
	Object *o = make(ROCKET, boss.x, boss.y);
	if (!o)
		return;
	OBJECT_SOUND(0xCF);
	o->b = space.aim;
	o->a = 0x60 + (space.aim << 5);
}

/* a shot at him, up to an eighth of a turn off; faster once the machine is weak */
static void fire_shot(void)                     /* b7_ShotInit */
{
	Object *o = make(SHOT, boss.x + 0x18, boss.y + 0x10);
	if (!o)
		return;
	set_speed(o, coll_atan(hero.x - o->x, hero.y - o->y) + (object_random() & 0x3F) - 0x20, WEAK ? 0x500 : 0x300);
}

/* b7_Gun with b7_GunAni, b7_Launcher with b7_LnchAni1 or 2: their scripts start over while it is not open to hits */
static void guns(void)
{
	if (!space.open)
	{
		space.gun = space.launcher = 0;
		return;
	}
	if (boss.x - hero.x <= 0xB0)
		switch (++space.gun)
		{
		case 5: case 23: case 41:
			aim_gun();
			break;
		case 8: case 26: case 44:
			fire_rocket();
			break;
		case 52:
			space.aim = 1;
			break;
		case 89:
			space.gun = 0;
			break;
		}
	space.launcher++;
	if (space.launcher == 5 || space.launcher == 20 || space.launcher == 35)
		fire_shot();
	else if (space.launcher >= (WEAK ? 90 : 150))
		space.launcher = 0;
}

/* a random speed, from 1 to 3 pixels a step */
static int16_t bob_speed(void)
{
	uint16_t r = object_random() | (object_random() & 1) << 8;
	return 0x100 + r;
}

/* b7_Bob: 40 pixels up and down */
static void bob(void)
{
	move_y(&boss);
	if (boss.y > BOSS_Y + 0x28)
	{
		boss.y = BOSS_Y + 0x28;
		boss.speed_y = -bob_speed();
	}
	else if (boss.y <= BOSS_Y - 0x28)
	{
		boss.y = BOSS_Y - 0x28;
		boss.speed_y = bob_speed();
	}
}

/* the right limit goes to its goal, 2 pixels a step: a rocket that hits the machine takes the goal a screen further */
static void drag_scroll(void)                   /* b7_DragScroll */
{
	if (space.goal > space.limit_right)
		space.limit_right += space.goal - space.limit_right > 2 ? 2 : space.goal - space.limit_right;
}

/* an explosion there, each 8 steps; boss.timer counts them */
static void blast(int16_t x, int16_t y)         /* b7_Expl: every 8 steps */
{
	if (boss.timer++ & 7)
		return;
	make(BLAST, x, y);
	OBJECT_SOUND(0x8A);
}

/* The machine's step, by its state; its body is where it is, until it falls off */
static void boss_steps(void)
{
	Object *o = objects;
	uint8_t n;
	switch (boss.state)
	{
	case COMING:                                /* b7_Init */
		if (--boss.timer)
			break;
		OBJECT_SOUND(0xD0);
		boss.speed_x = 0x800;
		boss.state = MOVE_IN;
		/* fallthrough */
	case MOVE_IN:
		move_x(&boss);
		if (boss.x > 0xCC)
			boss.state = WAIT_START;
		break;
	case WAIT_START:
		if (player.signal != 1)
			break;
		boss.speed_x = -0x200;
		boss.state = ADVANCE;
		break;
	case ADVANCE:
		move_x(&boss);
		if (boss.x > 0xB0)
			break;
		boss.x = 0xB0;
		space.ring_wait = ring_rows[0][0];
		boss.speed_y = 0x200;
		boss.state = FIGHT;
		break;
	case FIGHT:                                 /* b7_Main */
		if (!space.hits)
		{
			space.flash = 0;
			hud_gone();
			boss.state = BEATEN;
			break;
		}
		drag_scroll();
		space.open = !space.flash;
		bob();
		if (over(&boss, &body_box, -8, 8))
			take_hit(0);
		if (!space.flash || --space.flash)
			break;
		space.goal += 0xA0;                     /* b7_FlyAhead */
		boss.home = boss.x + 0xA0;
		boss.speed_x = 0x800;
		boss.state = FLY_AHEAD;
		/* fallthrough */
	case FLY_AHEAD:
		move_x(&boss);
		if (boss.x >= boss.home)
		{
			boss.x = boss.home;
			boss.state = FIGHT;
		}
		break;
	case BEATEN:                                /* back to its first height */
		if (boss.y > BOSS_Y + 4)
			boss.y -= 4;
		else if (boss.y < BOSS_Y - 4)
			boss.y += 4;
		else
		{
			boss.y = BOSS_Y;
			boss.state = WHITE;                 /* b7_EndStart */
			whole_screen(1);
			hero.state = TO_SPOT;
			space.invulnerable = 0;
		}
		break;
	case WHITE:
		whole_screen(0);
		for (n = OBJECTS; n; n--, o++)          /* KillChildObjs */
			if (o->type >= SHOT)
				o->type = 0;
		boss.state = END_WAIT;
		break;
	case END_WAIT:
		drag_scroll();
		if (hero.state != AT_SPOT)
			break;
		boss.timer = 0;
		boss.speed_x = boss.speed_y = -0x16A;   /* (200h down to the left) */
		boss.state = BODY_FALL;
		break;
	case BODY_FALL:                             /* b7_BodyFall2: its body falls off Eggman's craft */
		space.body_x = boss.x + (int16_t)((boss.timer * boss.speed_x) >> 8);
		space.body_y = boss.y + (int16_t)((boss.timer * boss.speed_y) >> 8);
		blast(space.body_x, space.body_y);
		if (space.body_y <= 0x4C)
			boss.state = EGGMAN_WAIT;
		break;
	case EGGMAN_WAIT:
		if (hero.state < DRIFT)
			break;
		boss.speed_x = boss.speed_y = -0x110;   /* (180h) */
		boss.timer = 0;
		boss.state = EGGMAN_FALL;
		break;
	case EGGMAN_FALL:                           /* b7_EndFall */
		move_x(&boss);
		move_y(&boss);
		blast(boss.x, boss.y);
		if (boss.y >= 0x50)
			break;
		boss.state = OVER;
		game_score(4, 1);                       /* LvlCS_GameClear */
		act_cleared = 2;
		tally_then = TALLY_THEN;
		player.x = cam.pos_x - 200;             /* (his pose is not seen: tally.c) */
		player.y = cam.pos_y;
		cam.min_x = cam.max_x = cam.pos_x;
		break;
	}
	if (boss.state < BODY_FALL)
	{
		space.body_x = boss.x;
		space.body_y = boss.y;
	}
}

/* Its sprites: the gun, up to its end; then Eggman's craft, once the body has fallen 12 pixels from it */
static void boss_draw(void)
{
	int16_t x = boss.x, y = boss.y;
	uint8_t n;
	if (boss.state >= MOVE_IN && boss.state <= WHITE)
	{
		if (boss.state >= MOVE_IN)
			draw(FRAME_CSGun_0 + space.aim, 0, x, y, &space.held_gun);
		return;
	}
	if (boss.state < BODY_FALL || boss.state >= OVER || boss.y - space.body_y < 12)        /* (behind its body in spa) */
		return;
	boss.ani++;
	n = 0;
	if (boss.state == EGGMAN_FALL)
	{
		x += object_random() % 3 - 1;
		y += object_random() % 3 - 1;
		n = boss.ani % 6 >= 3 ? 3 : 2;
	}
	else if (boss.ani % 12 >= 6)
		n = 1;
	draw(FRAME_CSEggman_0 + n, 0, x, y, &space.held_craft);
}

/* ---- its rockets and shots ---- */

/* he is as near as 40 pixels, across: over()'s ~700 cycles are only for those */
#define NEAR(o) ((uint16_t)((o)->x - hero.x + 40) < 80)

/* the rocket's boxes at its angle (b7_RktBoxTbl), over his lines low to high */
static uint8_t rocket_over(Object *o, int8_t low, int8_t high)
{
	const uint8_t eighth = o->a >> 5, flip = o->flip;
	uint8_t hit;
	o->flip = flip & 0xC0;
	if (eighth & 1)
		hit = over(o, rocket_boxes + 2, low, high) || over(o, rocket_boxes + 3, low, high) || over(o, rocket_boxes + 4, low, high);
	else
		hit = over(o, rocket_boxes + (eighth >> 1 & 1), low, high);
	return hit;
}

/* b7_RktHitBoss: a box of the rocket's middle against the machine's */
static uint8_t rocket_hits_boss(const Object *o)
{
	const uint8_t eighth = o->a >> 5;
	const uint8_t half_x = eighth & 1 ? 12 : eighth & 2 ? 4 : 16, half_y = eighth & 1 ? 12 : eighth & 2 ? 15 : 4;
	const int16_t dx = o->x - boss.x, dy = o->y - boss.y;
	return !space.flash && space.hits && ring_count && boss.state == FIGHT
	       && dx + half_x > -20 && dx - half_x < 38 && dy + half_y > 0 && dy - half_y < 44;
}

/* the rocket blows up where it is */
static void bang(Object *o)                     /* b7_RktBoom */
{
	OBJECT_SOUND(0x8F);
	o->type = BANG;
	o->ani = 0;
	o->flip = 0;
	draw_object(o, FRAME_CSBoom_0);
}

/* b7_ChkGone: 1 when it is 32 pixels off the screen to the left, up or down, or that far past the place's right limit */
static uint8_t gone_off(const Object *o)
{
	return o->x >= space.limit_right + 0xC0 || o->x - space.view_x <= -0x20 || (uint16_t)(space.view_y + 0x97 - o->y + 0x20) >= 0xD8;
}

/* A rocket's step, by its state: 0 and 1, the gun's fire; 2, it flies; 3, his dash has sent it back, and it goes round. Sent back it takes a
   hit off the machine; if not, it hurts him */
static void rocket(Object *o)
{
	static const struct { int8_t x, y; } mouths[3] = { { -33, 30 }, { -48, 4 }, { -33, -22 } };         /* Boss7_RktOfs */
	static const uint8_t flips[8] = { 0x80, 0x80, 0, 0, 0, 0x40, 0x40, 0 };        /* Boss7_RktFlip */
	static const uint8_t pictures[8] = { 0, 2, 4, 2, 0, 2, 4, 2 };
	uint8_t eighth;
	if (o->state < 2)                           /* b7_RktLaunch: the gun's fire */
	{
		o->x = boss.x;
		o->y = boss.y;
		draw_object(o, FRAME_CSLaunch_0 + o->b + (o->state ? 3 : 0));
		if (++o->state < 2)
			return;
		set_speed(o, o->a, WEAK ? 0x700 : 0x500);
		o->x += mouths[o->b].x;
		o->y += mouths[o->b].y;
		return;
	}
	if (o->state == 3)                          /* b7_RktBack: it goes round */
		o->a -= 0x40;
	move_x(o);
	move_y(o);
	if (gone_off(o))
	{
		o->type = 0;
		return;
	}
	eighth = (uint8_t)(o->a + 0x10) >> 5;
	o->flip = flips[eighth];
	if (o->state == 3)
	{
		if (rocket_hits_boss(o))
		{
			OBJECT_SOUND(0x8B);
			space.flash = 0x14;
			space.open = 0;
			if (!--space.hits)
				player.signal = 2;              /* DoActClear: the time and the rings stop */
			bang(o);
			return;
		}
	}
	else if (hero.state == DASH && NEAR(o) && rocket_over(o, -12, 12))
	{
		OBJECT_SOUND(0xCE);
		set_speed(o, hero.a, 0x800);
		o->state = 3;
	}
	else if (!death_mode && hero.state <= KNOCKED && NEAR(o) && rocket_over(o, -8, 8))
	{
		take_hit(1);
		bang(o);
		return;
	}
	draw_object(o, FRAME_CSRocket_0a + pictures[eighth] + (space.steps & 1));
}

/* a shot's step: straight on, until it is off the screen or hits him */
static void shot(Object *o)
{
	move_x(o);
	move_y(o);
	if (gone_off(o) || !death_mode && NEAR(o) && over(o, &shot_box, -8, 8) && take_hit(0))
	{
		o->type = 0;
		return;
	}
	draw_object(o, FRAME_CSShot_0 + (space.steps & 1));
}

/* a ring's step: to the left, until it is past the place's left limit or he takes it */
static void ring(Object *o)
{
	move_x(o);
	if (o->x < space.limit_left - 0x10)
	{
		o->type = 0;
		return;
	}
	if (!death_mode && hero.state <= KNOCKED && NEAR(o) && over(o, &ring_box, -8, 8))
	{
		OBJECT_SOUND(0x9A);
		game_add_rings(1);
		o->type = TWINKLE;
		o->ani = 0;
		return;
	}
	draw_object(o, FRAME_LostRing_f0 + (o->ani++ >> 2 & 3));
}

/* an animation of so many frames, then nothing */
static void play_once(Object *o, uint16_t frame, uint8_t count, uint8_t slow)
{
	const uint8_t n = o->ani++ >> slow;
	if (n >= count)
		o->type = 0;
	else
		draw_object(o, frame + n);
}

/* sky.there: the objects there are, looked for once a step (28 places, ~40 cycles each) */
static void find_objects(Object **to) __naked
{
	(void)to;
	__asm
		ex	de, hl              ; DE: the list
		ld	hl, #_objects
		ld	b, #OBJECTS         ; HL: an object, B: how many are left
	1$:
		ld	a, (hl)             ; its type, 0 when the place is free
		or	a, a
		jr	Z, 2$
		ld	a, l                ; its address goes to the list
		ld	(de), a
		inc	de
		ld	a, h
		ld	(de), a
		inc	de
	2$:                         ; the next one
		ld	a, l
		add	a, #OBJECT_BYTES
		ld	l, a
		jr	NC, 3$
		inc	h
	3$:
		djnz	1$
		xor	a, a                ; a 0 after the last
		ld	(de), a
		inc	de
		ld	(de), a
		ret
	__endasm;
}

/* type FIRST to LAST: the ones in front of him are drawn before */
static void objects_of(uint8_t first, uint8_t last)
{
	Object **next = sky.there, *o;
	while (o = *next++)
	{
		if (o->type < first || o->type > last)
			continue;
		switch (o->type)
		{
		case RING:
			ring(o);
			break;
		case TWINKLE:
			play_once(o, FRAME_RingSparkle_f0, 6, 1);
			break;
		case SHOT:
			shot(o);
			break;
		case ROCKET:
			rocket(o);
			break;
		case BANG:
			play_once(o, FRAME_CSBoom_0, 7, 0);
			break;
		case BLAST:
			play_once(o, FRAME_CSBlast_0, 4, 1);
			break;
		}
	}
}

/* ---- the act ---- */

/* The act's start: the two come from the left, he waits for the machine; 50 rings, and the sky */
static void begin(void)                         /* LoadLevelCS, LvlCS_StartPlay, Plr_CSInit, b7_Load */
{
	space.begun = 1;
	hero.held = boss.held = space.held_gun = space.held_craft = SPRITE_NONE;
	hero.x = -0x32;
	hero.y = boss.y = BOSS_Y;
	hero.speed_x = 0x400;
	follows = 1;
	boss.x = -0x30;
	boss.timer = 0x1E;
	space.limit_right = space.goal = 0xA0;
	space.hits = option_easy ? 6 : 8;
	space.aim = 1;
	player.signal = 2;                          /* (the time waits: game.c) */
	game_add_rings(50);
	memcpy(sky.colours, line_0, sizeof line_0);
	memcpy(sky.lines, horizon, sizeof horizon);
	sky_start();
}

/* The left limit goes after the right one, 12 pixels a step at most, and he is pushed on by it; when he is further on, it comes up to
   40 pixels behind him */
static void scroll(void)                        /* LvlCS_Scroll */
{
	int16_t step = space.limit_right - 0xA0 - space.limit_left, v;
	if (step <= 0 || hero.state > KNOCKED)
		return;
	if (step > 12)
		step = 12;
	space.limit_left += step;
	if (hero.x < space.limit_left + 0x28)
		hero.x += step;
	v = hero.x - 0x28;
	if (v > space.limit_right - 0xA0)
		v = space.limit_right - 0xA0;
	if (v > space.limit_left)
		space.limit_left = v;
}

/* The act's step: he, the rings, the machine, the view and the sky, and then all the sprites, the ones in front first */
void zone_chaotic_space(void) __banked
{
	if (!space.begun)
		begin();
	space.steps++;
	space.drift += space.steps & 1;
	if (!death_mode)
	{
		scroll();
		hero_step();
		if (player.signal == 1)
			ring_countdown();
	}
	near_x = hero.x - 64;                       /* object_code.h's over() */
	near_y = hero.y - 64;
	if (!death_mode)
	{
		boss_steps();
		if (boss.state >= FIGHT && boss.state < BEATEN)
			ring_script();
		guns();
	}
	else
	{
		if (hero.state == OUT)
			hero_drop();
		else if (!space.dead)                   /* the time is over (game.c) */
			hero_out();
		if (boss.x - space.view_x < 240)        /* it flies on: GAME OVER needs its lines' 8 sprites */
			space.body_x = boss.x += 4;
	}
	place_body();
	sky_top(space.view_y - 61);
	colours();
	if (tally_phase == FADING)
		return;
	/* the first ones are over the others, and the ones a line of 8 sprites shows: he and the rockets take turns */
	find_objects(sky.there);
	objects_of(SHOT, SHOT);
	if (space.steps & 1)
		objects_of(ROCKET, BLAST);
	if (!death_mode)
		hero_draw();
	if (!(space.steps & 1))
		objects_of(ROCKET, BLAST);
	objects_of(RING, TWINKLE);
	boss_draw();
	draw_scenery();
}
