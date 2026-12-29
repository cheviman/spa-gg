/* spa-gg: Cosmic Casino's own objects, ported from spa's zone_cosmic_casino.c and objects_common.c (the names in the comments are
   spa's). zone_cosmic_casino() is their step: objects.c's calls it after the common objects'. The still pictures of the round and the
   triangle bumpers and the slot machines' frames are in the act's map: those objects draw nothing until they are hit */
#include "object_code.h"
#include "anim.h"
#include "frames_cosmic_casino.h"
#include "game.h"
#include "object_4d.h"
#include "object_68.h"
#include "boss.h"
#include "zone_cosmic_casino.h"

#define ST_LEAVE_GROUND 0x39AAC6UL
#define ST_PATH 0x39A8ABUL

enum
{
	BLOCK_Y = 0x2F, BLOCK_X, ELEVATOR, TRIANGLE, SQUARE, ROUND, PINBALL, RECTANGLE, CHARGE_SPRING = 0x4A, ROLLER, FLIPPER,
	POINTS = 0x4E, BLOCK_SWING = 0x70,
	POINTS_SPRITE = ZONE_MADE
};

/* over zone_ram */
typedef struct
{
	uint8_t cycle;                  /* LvlCycle1: 0 to 159, the swinging blocks' */
	uint8_t sent;                   /* the reels' tiles in VRAM (or on their way): SYMBOL_TILES when all are */
	uint8_t reels_set;
	uint8_t rows[3][3];             /* each reel's rows from the top: symbol * 3 + the symbol's row */
	uint8_t steps[3], phase[3], pos[3];     /* the turning reels' (Obj4E's Reel1Cnt...) */
	int16_t bump_x, bump_y;         /* bump's */
} Zone;
typedef char zone_fits[sizeof(Zone) <= CC_ZONE_RAM ? 1 : -1];
#define zone (*(Zone *)zone_ram)
#define bump_x zone.bump_x
#define bump_y zone.bump_y

extern uint8_t player_timer;        /* GlobalTimer */

#define REACH 2
#define CLOSE 4                                 /* 24 pixels across, 40 up or down: what the small boxes need */

/* is_far and the first part of over() in one, ~250 cycles: 0 when the object is far off the screen, else 1; with REACH too (3) when it is
   within 64 pixels of the player: only then can he touch it; and with CLOSE too (7) when it is that near */
static uint8_t where(const Object *o) __naked
{
	(void)o;
	__asm
	inc	hl                      ; HL: the object, then its x and y
	inc	hl
	inc	hl
	inc	hl
	ld	e, (hl)
	inc	hl
	ld	d, (hl)                 ; DE: its x
	inc	hl
	ld	c, (hl)
	inc	hl
	ld	b, (hl)                 ; BC: its y
	ld	hl, (_far_x)            ; its x from 64 pixels left of the screen: 0 to 287, or it is far
	ld	a, e
	sub	a, l
	ld	l, a
	ld	a, d
	sbc	a, h
	jr	Z, 1$
	dec	a                       ; (the high byte 1: 256 and more)
	jr	NZ, 4$
	ld	a, l
	cp	a, #288 - 256
	jr	NC, 4$
1$:
	ld	hl, (_far_y)            ; and its y from 64 under it: 0 to 279
	ld	a, c
	sub	a, l
	ld	l, a
	ld	a, b
	sbc	a, h
	jr	Z, 2$
	dec	a                       ; (as before)
	jr	NZ, 4$
	ld	a, l
	cp	a, #280 - 256
	jr	NC, 4$
2$:
	ld	hl, (_near_x)           ; its x from 64 pixels left of the player: 0 to 127, or he cannot reach it
	ld	a, e
	sub	a, l
	ld	l, a
	ld	a, d
	sbc	a, h
	jr	NZ, 3$
	bit	7, l
	jr	NZ, 3$
	ld	e, l                    ; E: that x
	ld	hl, (_near_y)           ; and its y from 64 under him, the same, in L
	ld	a, c
	sub	a, l
	ld	l, a
	ld	a, b
	sbc	a, h
	jr	NZ, 3$
	bit	7, l
	jr	NZ, 3$
	ld	a, l                    ; CLOSE: 40 pixels up or down, 24 to a side
	sub	a, #64 - 40
	cp	a, #81
	jr	NC, 5$
	ld	a, e
	sub	a, #64 - 24
	cp	a, #49
	jr	NC, 5$
	ld	a, #7                   ; near the screen, REACH and CLOSE
	ret
5$:
	ld	a, #3                   ; near the screen and REACH
	ret
3$:
	ld	a, #1                   ; near the screen
	ret
4$:
	xor	a, a                    ; far
	ret
	__endasm;
}

/* ---- what they do to the player ---- */

static void set_speeds(int16_t x, int16_t y)
{
	player.speed_x = x;
	player.speed_y = y;
}

/* he is rolled up: its boxes, and 3 pixels less to his feet, which stay where they are */
static void roll(void)              /* Plr_HBox_Roll */
{
	if (player.body_box == BOX_ROLL)
		return;
	player.body_box = BOX_ROLL;
	player.atk_box = BOX_ROLL;
	player.flags |= 4;
	player.radius_x = 7;
	if (player.radius_y == 0x0A)
		return;
	player.radius_y = 0x0A;
	player.y -= 3;
}

/* Plr_ChrgSpGrab, Plr_FlipperGrab, Plr_CCPtsGrab: rolled up and stopped; from now on he only moves by his speeds */
static void hold_player(void)
{
	player.ani_script |= 0xFFFF;
	player.gnd_speed = 0x200;
	roll();
	set_speeds(0, 0);
	player.stand_obj = 0;
	player.state = ST_HELD;
}

/* what held him throws him into the air at a speed; his sprites, which the machines hide, are shown again */
static void let_go(int16_t speed_x, int16_t speed_y)
{
	player.spr_flags &= ~2;
	set_speeds(speed_x, speed_y);
	player.state = ST_LEAVE_GROUND;
}

static uint8_t angle_from_prev(const Object *o)     /* from the object to where he was a step ago */
{
	return coll_atan(player.prev_x - o->x, player.prev_y - o->y);
}

/* CalcBumpSpd: the speeds he leaves with a face at an angle, moving at another: half the reflected scale, and the push.
   0 when he was already going away from it */
static uint8_t bump(int16_t scale, int16_t push, uint8_t face, uint8_t contact)
{
	int16_t x, y;
	if ((uint8_t)(face - contact + 0x40) < 0x80)
		return 0;
	coll_sine((uint8_t)(face * 2 - contact + 0x80), scale, &x, &y);
	coll_sine(face, push, &bump_x, &bump_y);
	bump_x += x >> 1;
	bump_y += y >> 1;
	return 1;
}

/* ---- the platforms ---- */

static const Box block_box = { -16, -16, 32, 40 }, elevator_box = { -9, -8, 18, 16 };

/* the end of every moving block's step: shown, and solid on its four sides, unless it is far off the screen */
static void block_draw(Object *o)
{
	if (!where(o))
		return;
	show(o, FRAME_CCBlock);
	solid(o, &block_box, 0x0F);
}

/* Obj_PltfrmMain: up and down, or left and right, between two places (last_x, last_y), still a moment at each */
static uint8_t block_turns(Object *o, int16_t at)       /* 1 when it is still */
{
	if (o->timer)
		return --o->timer;
	if (at > o->last_x && at < o->last_y)
		return 0;
	o->speed_x = -o->speed_x;
	o->speed_y = -o->speed_y;
	o->timer = 2;
	return 1;
}

/* Obj30: the block that goes left and right */
static void block_x(Object *o)
{
	if (!block_turns(o, o->x))
		move_x(o);
	block_draw(o);
}

/* Obj2F: the one that goes up and down */
static void block_y(Object *o)
{
	if (!block_turns(o, o->y))
		move_y(o);
	block_draw(o);
}

/* Obj_OscMove: all of them together, by the zone's cycle */
static void block_swing(Object *o)
{
	int16_t off = zone.cycle >= 0x50 ? 0x9F - zone.cycle : zone.cycle;
	off -= 0x28;
	o->y = ARG(o, 1) ? o->home - off : o->home + off;
	block_draw(o);
}

/* Obj31: it takes the player who stands at its middle up (argument 1: down) by its argument 2, his X held; once he is off it goes
   back with no box. a: the steps it comes in with, flickering; home: what is left of its way */
static void elevator(Object *o)
{
	const uint8_t stands = player.stand_obj && stand_at == &o->x;
	int8_t by = ARG(o, 1) ? -4 : 4;
	int16_t dx;
	uint8_t frame = FRAME_Obj31_Loop_f0;

	if (!o->state && !stands && !where(o))
		return;
	if (++o->ani & 4)
		frame += 2;
	if (ARG(o, 1))
		frame++;
	if (o->a)
		o->a--;
	if (!(o->a & 2))
		show(o, frame);
	switch (o->state)
	{
	case 0:                                     /* Obj31_Wait */
		dx = player.x - o->x;
		if (!stands || dx >= 6 || dx <= -6)
			break;
		OBJECT_SOUND(0x90);
		player.x = o->x;                        /* LockPlayerX */
		player.flags |= 0x80;
		o->home = ARG(o, 2) << 3;
		o->state = 1;
		break;
	case 4:                                     /* Obj31_Return */
		by = -by;
	case 1:                                     /* Obj31_Move */
		o->y += by;
		o->home -= 4;
		if (o->home)
			break;
		if (o->state == 4)
			o->state = 0;
		else
		{
			o->state = 2;
			player.flags &= 0x7F;
		}
		break;
	case 2:                                     /* Obj31_WaitOff */
		if (stands)
			break;
		o->timer = 0x14;
		o->state = 3;
		break;
	case 3:                                     /* Obj31_Delay */
		if (--o->timer)
			break;
		o->home = ARG(o, 2) << 3;
		o->state = 4;
	}
	if (o->state != 4)
		solid(o, &elevator_box, 1);
}

/* ---- the bumpers ---- */

static const Box flat_box = { -32, -8, 64, 20 }, flat_atk = { -8, 0, 16, 16 }, upright_box = { -14, -32, 24, 64 },
                 upright_atk = { -22, -8, 14, 16 };

/* Obj32: a triangle, flat (its variant's bit 1 clear) or upright, turned over with bit 0. Its long face, its ends or its two sloped
   sides, by where he goes and which half of it he is at */
static void triangle(Object *o)
{
	static const uint8_t faces[8] = { 0x30, 0x50, 0xD0, 0xB0, 0x70, 0x90, 0x10, 0xF0 };    /* Obj32_Angles */
	const uint8_t variant = ARG(o, 1), upright = variant & 2;
	uint8_t contact, face, in, under;
	int16_t speed;

	if (!(where(o) & REACH))
		return;
	in = TOUCHED(o, upright ? &upright_box : &flat_box);
	if (!in && !TOUCHED(o, upright ? &upright_atk : &flat_atk))
		return;
	contact = coll_atan(player.speed_x, player.speed_y);
	under = upright ? player.y < o->y : player.x < o->x;
	if (in && (contact & 0x7F) == (upright ? 0x40 : 0))
		face = (upright ? 0x40 : 0) + (under ? 0x80 : 0);
	else
	{
		switch (variant)                        /* Obj32_SideTbl: the ways the two sloped sides are hit */
		{
		case 0:
			in = contact >= 0x80 && contact != 0xFF;
			break;
		case 1:
			in = contact < 0x7F;
			break;
		case 2:
			in = contact < 0x3F || contact >= 0xC4 && contact != 0xFF;
			break;
		default:
			in = contact >= 0x40 && contact < 0xC3;
			if (!contact)
			{
				contact = 0x80;
				in = 1;
			}
		}
		if (!in)
			return;
		face = faces[(variant & 3) * 2 + under];
	}
	if (!bump(0xC00, 0x400, face, contact))
		return;
	OBJECT_SOUND(0x9D);
	if (player.flags & 2)                       /* Obj32_SetPlrSpd */
	{
		set_speeds(bump_x, bump_y);
		return;
	}
	speed = bump_y ? bump_y : bump_x;
	if (player.gnd_speed >= 0)
		player.spr_flags ^= 0x80;
	player.gnd_speed = speed < 0 ? -speed : speed;
}

static int16_t wobble(int16_t speed)            /* Obj33_Wobble: the other way, a little less each step */
{
	if (!speed)
		return 0;
	return speed > 0 ? 0x80 - speed : -0x80 - speed;
}

static const Box square_box = { -16, -9, 32, 18 }, square_atk = { -4, -12, 8, 24 };

static uint8_t to_corner(const Object *o, uint8_t n)        /* Obj33_CornerAng */
{
	static const int8_t corners[6][2] = { { 15, 8 }, { 0, 11 }, { -16, 8 }, { -16, -9 }, { 0, -12 }, { 15, -9 } };
	return coll_atan(corners[n][0] + o->x - (int16_t)player.prev_x, corners[n][1] + o->y - (int16_t)player.prev_y);
}

/* Obj33_Bounce: the side he came at, by where he was, then by which side of its corners he goes */
static void square_bounce(Object *o)
{
	static const uint8_t limits[5] = { 0x17, 0x40, 0x69, 0x97, 0xC0 };
	/* each side's corners with the face before each, and the face after them; a face: its angle, which way it shakes */
	static const uint8_t sides[6][8] = {
		{ 0xFF, 0x00, 2 }, { 1, 0x57, 1, 0, 0x29, 1, 0x00, 2 }, { 2, 0x80, 3, 1, 0x57, 1, 0x29, 1 },
		{ 0xFF, 0x80, 3 }, { 4, 0xD7, 0, 3, 0xA9, 0, 0x80, 3 }, { 5, 0x00, 2, 4, 0xD7, 0, 0xA9, 0 } };
	const uint8_t contact = coll_atan(player.speed_x, player.speed_y), at = angle_from_prev(o);
	const uint8_t *face;
	uint8_t n = 0;

	if (at <= 0xE9)
		while (n < 5 && at > limits[n])
			n++;
	face = sides[n];
	if (*face == 0xFF)
		face++;
	else if (to_corner(o, *face++) < contact)
	{
		face += 2;
		if (to_corner(o, *face++) < contact)
			face += 2;
	}
	if (!bump(0xA00, 0x800, *face, contact))
		return;
	set_speeds(bump_x, bump_y);
	o->timer = 3;
	o->speed_x = o->speed_y = 0;
	n = face[1];
	if (n & 2)
		o->speed_x = n & 1 ? -0x380 : 0x380;
	else
		o->speed_y = n & 1 ? 0x380 : -0x380;
	OBJECT_SOUND(0x94);
}

/* it bounces him, and shakes: it is shown twice its speeds' pixels off its place, where its boxes stay. timer: the steps until it can be
   touched again */
static void square_busy(Object *o)              /* the player is near, or it shakes */
{
	int16_t x;

	if (o->timer)
		o->timer--;
	else if (TOUCHED(o, &square_box) || TOUCHED(o, &square_atk))
		square_bounce(o);
	o->speed_x = wobble(o->speed_x);
	o->speed_y = wobble(o->speed_y);
	x = o->x;
	o->x += (int8_t)(o->speed_x >> 8) * 2;
	show_at(o, FRAME_CCSqBump, -(int8_t)(o->speed_y >> 8) * 2, &o->held);
	o->x = x;
}

/* Obj33, a square bumper. (Each bumper's, flipper's and machine's own function only draws it, in ~300 cycles: what is long is in another) */
static void square(Object *o)
{
	const uint8_t at = where(o);
	if (!at)
		return;
	if (at & CLOSE || o->speed_x | o->speed_y)
		square_busy(o);
	else
		show(o, FRAME_CCSqBump);
}

static const Box round_box = { -9, -10, 20, 20 };

/* Obj34: away from it, by where he is and was, a little at random. timer: the steps it still shows its hit */
static void round_bumper(Object *o)
{
	int16_t x, y;

	if (o->timer)
	{
		if (o->timer & 1)
			show(o, FRAME_RoundBumpHit);
		o->timer--;                             /* Obj34_Hit: he goes through it */
		return;
	}
	if (!(where(o) & CLOSE) || !TOUCHED(o, &round_box))
		return;
	x = ((player.x + (int16_t)player.prev_x) >> 1) - o->x;
	y = ((player.y + (int16_t)player.prev_y) >> 1) - o->y;
	coll_sine((uint8_t)(coll_atan(x, y) + ((object_random() & 15) * 5 >> 4) - 2), 0x800, &x, &y);
	set_speeds(x, y);
	o->timer = 10;
	OBJECT_SOUND(0x94);
}

static const Box rect_flat = { -11, -5, 23, 9 }, rect_slant = { -5, -5, 10, 9 };

/* Obj36's: half of the speed back, and the push that way (0x800 at most) */
static int16_t rect_bounce(int16_t speed, int16_t push)
{
	speed = push - (speed >> 1);
	if (push > 0)
		return speed > 0x800 ? 0x800 : speed;
	return speed < -0x800 ? -0x800 : speed;
}

/* 100 points, and their sprite over what gave them */
static void points_at(const Object *o)
{
	Object *points = make(POINTS_SPRITE, o->x, o->y + 0x10);
	if (points)
		points->timer = 60;
	game_score(5, 1);
}

/* a step of touching Obj36: 100 points; the first step of each touch is one of its hits too, and throws him off: a flat one up or down, a
   slanted one along both, by which side of its slope he was on. With one hit left it shows its next frame (d) */
static void rect_hit(Object *o)
{
	const uint8_t kind = ARG(o, 1);
	const int16_t x = (int16_t)player.prev_x - o->x;
	int16_t from = (int16_t)player.prev_y - o->y;

	if (o->b)
	{
		game_score(5, 1);
		return;
	}
	points_at(o);
	o->b = 1;
	if (--o->a == 1)
		o->d++;
	OBJECT_SOUND(0x9C);
	o->c = 8;
	if (!kind)
	{
		player.speed_y = rect_bounce(player.speed_y, from >= 0 ? 0x600 : -0x600);
		return;
	}
	from += kind == 1 ? x : -x;
	player.speed_y = rect_bounce(player.speed_y, from >= 0 ? 0x440 : -0x440);
	player.speed_x = rect_bounce(player.speed_x, (from >= 0) == (kind == 1) ? 0x440 : -0x440);
}

/* Obj36: flat, or slanted one way or the other by its argument 1: 100 points a step of touching it; gone after 5 hits. a: the hits
   left, b: he touches it, c: the steps it still shakes, d: its frame */
static void rect_busy(Object *o)
{
	int8_t off = 0;

	if (!o->a)                                  /* the step after its last hit */
	{
		destroy(o);
		o->type = 0;
		return;
	}
	if (!TOUCHED(o, ARG(o, 1) ? &rect_slant : &rect_flat))
		o->b = 0;
	else
		rect_hit(o);
	if (o->c)                                   /* 2 one way, 2 the other, 1, 1 */
	{
		o->c--;
		off = o->c >= 4 ? 2 : 1;
		if (o->c & 2)
			off = -off;
	}
	if (ARG(o, 1))
		o->x += off;
	show_at(o, o->d, -off, &o->held);
	if (ARG(o, 1))
		o->x -= off;
}

/* Obj36's step: the long part is rect_busy's, only with the player near or while it shakes */
static void rectangle(Object *o)
{
	const uint8_t at = where(o);
	if (!at)
		return;
	if (at & CLOSE || o->c)
	{
		rect_busy(o);
		return;
	}
	o->b = 0;
	show(o, o->d);
}

/* InitPtsSprite: the points over what gave them */
static void points_sprite(Object *o)
{
	if (!--o->timer)
	{
		remove(o);
		return;
	}
	if (o->timer > 50)
		o->y++;
	show(o, FRAME_PtsSprite);
}

/* ---- the flippers ---- */

static const Box pinball_top = { -4, 0, 10, 8 }, pinball_box = { -6, -24, 13, 25 };

/* Obj35: the upright one throws him along the floor, to the side he came from. timer: its flip's steps */
static void pinball(Object *o)
{
	static const uint8_t frames[4] = { FRAME_CCFlipper_f3, FRAME_CCFlipper_f4, FRAME_CCFlipper_f5, FRAME_CCFlipper_f4 };
	const uint8_t at = where(o);
	if (!at)
		return;
	if (!o->timer)
	{
		solid(o, &pinball_top, 1);
		if (at & REACH && TOUCHED(o, &pinball_box))
		{
			OBJECT_SOUND(0x9E);
			o->timer = 8;
			o->flip = (int16_t)player.prev_x >= o->x ? 0x80 : 0;
			if (!death_mode)                    /* Obj35_LaunchPlr */
			{
				roll();
				player.spr_flags = player.spr_flags & 0x7F | (o->flip ^ 0x80);
				let_go(o->flip ? 0xF00 : -0xF00, player.speed_y);
			}
		}
	}
	show(o, frames[(o->timer + 1) >> 1 & 3]);
	if (o->timer)
		o->timer--;
}

static const Box flipper_boxes[3] = { { -4, -4, 8, 8 }, { -12, -7, 8, 8 }, { -20, -10, 8, 8 } };

/* 1 when he comes onto it from above. From under it he is thrown back the way he came, at twice his speed if it was under 3 pixels a step.
   timer: the steps until it looks at him again */
static uint8_t flipper_takes(Object *o)         /* Obj4C_ChkPlr */
{
	uint8_t from;
	int16_t x, y;

	if (o->timer && --o->timer)
		return 0;
	if (!TOUCHED(o, flipper_boxes) && !TOUCHED(o, flipper_boxes + 1) && !TOUCHED(o, flipper_boxes + 2))
		return 0;
	from = angle_from_prev(o) - (o->flip ? 0xEC : 0x94);
	if (o->flip ? !(from & 0x80) : from & 0x80)
		return 1;
	x = -player.speed_x;                        /* from under it: back, harder when slow */
	y = -player.speed_y;
	from = (uint16_t)((x < 0 ? -x : x) + (y < 0 ? -y : y)) < 0x300;
	set_speeds(from ? x * 2 : x, from ? y * 2 : y);
	player.gnd_speed = from ? player.gnd_speed * -2 : -player.gnd_speed;
	o->timer = 2;
	return 0;
}

/* state 0: if he comes onto it he is put on its slope, facing down it, and held from there on */
static void flipper_waits(Object *o)
{
	int16_t along;

	if (death_mode || !flipper_takes(o))
		return;
	along = player.x - o->x;                    /* Obj4C_PlacePlr */
	player.spr_flags &= 0x7F;
	if (!o->flip)
	{
		player.spr_flags |= 0x80;
		along = -along;
	}
	if (along < 0)
	{
		player.x = o->x;
		along = 0;
	}
	player.y = o->y - ((uint16_t)along * 0x8A >> 8) + 0x13;
	hold_player();
	o->state = 1;
}

/* state 1: he slides, pushed down the slope each step, to its end, 40 pixels along, or until A or B. state 2: its flip, five frames of two
   steps, the 2nd and the 4th upside down */
static void flipper_busy(Object *o)
{
	static const uint8_t frames[5] = { FRAME_CCFlipper_f1, FRAME_CCFlipper_f0, FRAME_CCFlipper_f2, FRAME_CCFlipper_f0, FRAME_CCFlipper_f1 };
	int16_t along, sine;

	if (o->state == 2)
	{
		along = o->a >> 1;
		if (along & 1)
			o->flip |= 0x40;
		show(o, frames[along]);
		o->flip &= 0x80;
		if (++o->a == 10)
			o->state = 0;
		return;
	}
	show(o, FRAME_CCFlipper_f0);
	if (death_mode)
	{
		o->state = 0;
		return;
	}
	player.speed_x += o->speed_x;
	player.speed_y += o->speed_y;
	along = player.x - o->x;
	if (along < 0)
		along = -along;
	if (along >= 0x28)
	{
		player.state = ST_LEAVE_GROUND;
		o->state = 0;
	}
	else if (pad_press & (PAD_A | PAD_B))
	{
		coll_sine((uint8_t)along, 0xF00, &along, &sine);
		let_go(o->flip ? sine : -sine, 0xF00);
		OBJECT_SOUND(0x9E);
		o->state = 2;
		o->a = 0;
	}
}

/* Obj4C: he slides down it, until its end or until A or B throws him up, further to the side the further he is along it.
   state: 1 he is on it, 2 it flips; a: the flip's steps; speed_x, speed_y: the push down its slope */
static void flipper(Object *o)
{
	const uint8_t at = where(o);
	if (o->state)
	{
		flipper_busy(o);
		return;
	}
	if (!at)
		return;
	show(o, FRAME_CCFlipper_f0);
	if (at & REACH)
		flipper_waits(o);
}

/* ---- the charge spring ---- */

enum { SPRING_WAIT, SPRING_HOLD, SPRING_CHARGE, SPRING_FLIES, SPRING_CATCH };
static const Box spring_box = { -8, -8, 16, 16 };
#define spring_charge last_y
#define spring_home_x last_x

static uint8_t on_path(void)                    /* Obj4A_PlrOnPath */
{
	return player.state == ST_PATH || player.state == ST_PATH_MOVING;
}

/* half a pixel a step less, along its way: what stops its flight and brings it back */
static void spring_slows(Object *o)             /* Obj4A_SlowDown */
{
	int16_t x, y;
	coll_sine(ARG(o, 1) ? 0x20 : 0x40, 0x80, &x, &y);
	o->speed_x -= x;
	o->speed_y -= y;
}

/* Obj4A: straight up or, with argument 1, along the diagonal: it holds him; A or B held pull it back and, let go, it flies with him
   as far as its argument 2, slowing down: from there he goes on alone, or falls back with it; it catches him when he falls on it. The
   spring itself is always drawn at its place: x, y are where it carries him */
static void spring_busy(Object *o)
{
	const uint8_t diagonal = ARG(o, 1), angle = diagonal ? 0x20 : 0x40, ofs_y = diagonal ? 13 : 0x12;
	const int16_t at_x = o->x, at_y = o->y;
	int16_t pull_x = 0, pull_y = 0, to;
	uint8_t frame = o->d;

	if (o->state == SPRING_FLIES && on_path())
		o->state = SPRING_CATCH;
	to = o->spring_charge;
	if (to)                                     /* Obj4A_GetPull */
	{
		if (diagonal)
			to = (to >> 2) * 3;
		coll_sine(angle, to, &pull_x, &pull_y);
		pull_x >>= 8;
		pull_y >>= 8;
	}
	if (o->state == SPRING_CHARGE)              /* a frame a step, then the other two */
	{
		if (o->ani++)
			frame++;
		if (o->ani == 3)
			o->ani = 0;
	}
	o->x = o->spring_home_x - pull_x;
	o->y = o->home;
	show_at(o, frame, -pull_y, &o->held);
	o->x = at_x;
	o->y = at_y;
	if (death_mode)
		return;
	if (o->state == SPRING_CATCH)
	{
		if (player.speed_y >= 0 || !TOUCHED(o, &spring_box) || on_path())
			return;
		o->y = player.y - ofs_y;
		o->y_frac = player.y_frac;
		coll_sine(angle + 0x80, -player.speed_y, &o->speed_x, &o->speed_y);
		hold_player();
		spring_slows(o);
		move_x(o);
		move_y(o);
		o->state = SPRING_FLIES;
		return;
	}
	player.x = o->x - pull_x + (diagonal ? 13 : 0);     /* Obj4A_HoldPlr */
	player.y = o->y - pull_y + ofs_y;
	if (o->state == SPRING_HOLD)
	{
		if (pad_press & (PAD_A | PAD_B))
		{
			o->state = SPRING_CHARGE;
			o->ani = 0;
		}
	}
	else if (o->state == SPRING_CHARGE)
	{
		if (!(player_timer & 7))
			OBJECT_SOUND(0xA3);
		o->spring_charge += 0x80;
		if (o->spring_charge > 0x1000)
			o->spring_charge = 0x1000;
		if (pad_hold & (PAD_A | PAD_B))
			return;
		coll_sine(angle, (o->spring_charge >> 3) * 0x1D >> 2, &o->speed_x, &o->speed_y);   /* E8h/100h of it, and 80h */
		coll_sine(angle, 0x80, &pull_x, &pull_y);
		o->speed_x += pull_x;
		o->speed_y += pull_y;
		OBJECT_SOUND(0xA2);
		o->spring_charge = 0;
		o->timer = 0x18;
		o->state = SPRING_FLIES;
	}
	else
	{
		if (o->timer)
			o->timer--;
		if (!o->timer)
			spring_slows(o);
		move_x(o);
		move_y(o);
		set_speeds(o->speed_x, o->speed_y);
		to = o->y - o->home;
		if (to <= 0)
		{
			o->x = o->spring_home_x;
			o->y = o->home;
			set_speeds(0, 0);
			o->state = SPRING_HOLD;
		}
		else if (to >= ARG(o, 2))
		{
			player.state = ST_LEAVE_GROUND;
			o->state = SPRING_CATCH;
		}
	}
}

/* Obj4A's step: until he touches it (SPRING_WAIT) it is only drawn; the rest is spring_busy's. d: its frame, by its way */
static void charge_spring(Object *o)
{
	uint8_t at;
	if (o->state)
	{
		spring_busy(o);
		return;
	}
	at = where(o);
	if (!at)
		return;
	show(o, o->d);
	if (at & CLOSE && !death_mode && TOUCHED(o, &spring_box))
	{
		hold_player();
		o->state = SPRING_HOLD;
	}
}

/* ---- the points machines and the slot machines ---- */

enum { MACHINE_WAITS, MACHINE_PAYS, MACHINE_REELS, MACHINE_PRIZE, MACHINE_LEFT };

#define SYMBOL_TILES 54                         /* 6 symbols of 3x3: tools/slot_symbols.py, after the act's tiles */
#define SYMBOL_SLOT 201u                        /* the last 54 slots: no cell of the zone's two acts has them */
#define WINDOW_W 25                             /* level.c's */
#define WINDOW_H 23
#define QUEUE_FULL ((192 - 72) * 4)
#define NO_WINDOW 0x7000

extern unsigned char queue_cells[], tile_queue[];       /* (level.c's) */

/* the first cell of each symbol's three rows: its tile, its line (tools/slot_symbols.py's LINES) */
#define SYMBOL(n, line) SYMBOL_SLOT + (n) * 9 | (line) * 0x800u, SYMBOL_SLOT + (n) * 9 + 3 | (line) * 0x800u, SYMBOL_SLOT + (n) * 9 + 6 | (line) * 0x800u
static const uint16_t symbol_rows[2][18] = {
	{ SYMBOL(0, 0), SYMBOL(1, 0), SYMBOL(2, 0), SYMBOL(3, 1), SYMBOL(4, 1), SYMBOL(5, 0) },
	{ SYMBOL(0, 0), SYMBOL(1, 0), SYMBOL(2, 0), SYMBOL(3, 0), SYMBOL(4, 0), SYMBOL(5, 1) }
};

/* three cells of the name table's queue: entry, entry + 1, entry + 2 from place on, round the name table's row */
static void put_three(uint16_t place, uint16_t entry) __naked
{
	(void)place;
	(void)entry;
	__asm
	ld	c, l                    ; BC: the place, DE: the entry
	ld	b, h
	ld	hl, (_queue_end)        ; HL: where the queue goes on
	push	hl
	ld	a, #3                   ; A: the cells left
1$:
	ld	(hl), c                 ; a cell: its place, its entry
	inc	hl
	ld	(hl), b
	inc	hl
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	inc	de                      ; the next tile, the next column
	inc	c
	ex	af, af'                 ; (the count waits in the other AF)
	ld	a, c                    ; past the 32nd column: the first one of the same row
	and	a, #31
	jr	NZ, 2$
	ld	a, c
	sub	a, #32
	ld	c, a
2$:
	ex	af, af'
	dec	a
	jr	NZ, 1$
	ld	(_queue_end), hl        ; the queue has the three
	pop	hl                      ; (nobody uses it)
	ret
	__endasm;
}

/* A reel's cells that came into the window since it was at (old_x, old_y), to the name table */
static void put_reel(uint8_t reel, uint16_t x, uint16_t y, uint16_t old_x, uint16_t old_y)
{
	const uint8_t *row = zone.rows[reel];
	const uint8_t whole = x - level_window_x < WINDOW_W - 2, had = x - old_x < WINDOW_W - 2;
	uint16_t place = (y % 28) * 32 + ((uint8_t)x & 31), entry, cell;
	uint16_t *to;
	uint8_t left, keep;

	for (left = 3; left; left--, y++, row++)
	{
		keep = y - old_y < WINDOW_H;
		if (y - level_window_y < WINDOW_H && !(keep && whole && had))
		{
			entry = symbol_rows[act_number & 1][*row];
			if (whole && !keep)
				put_three(place, entry);
			else
				for (cell = x; cell != x + 3; cell++, entry++)
				{
					if (cell - level_window_x >= WINDOW_W || keep && cell - old_x < WINDOW_W)
						continue;
					to = (uint16_t *)queue_end;
					to[0] = place & 0xFFE0 | (uint8_t)cell & 31;
					to[1] = entry;
					queue_end += 4;
				}
		}
		place += 32;
		if (place >= 28 * 32)
			place -= 28 * 32;
	}
}

#define reel_x(o) ((uint16_t)((o)->x - 0x2C) >> 3)
#define reel_y(o) ((uint16_t)(o)->speed_y)

/* Obj4E_DrawReels: the symbols' tiles in VRAM as the first machine comes, then the cells of its reels as the window gets to them.
   last_x, last_y: where the window was at the last ones; speed_y: their first row */
static void reels_show(Object *o)
{
	uint16_t x, y;
	uint8_t n;

	if (!zone.reels_set)                        /* InitSlotReels */
	{
		zone.reels_set = 1;
		for (n = 0; n < 9; n++)
			zone.rows[n / 3][n % 3] = n;
	}
	if (zone.sent != SYMBOL_TILES)
	{
		if ((unsigned int)(tile_queue_end - tile_queue) < 24 * 4)
			for (n = 6; n; n--, zone.sent++)
				level_queue_tile(act.ring_frames + act.ring_tiles * 4 + zone.sent, SYMBOL_SLOT + zone.sent);
		return;
	}
	if ((unsigned int)(queue_end - queue_cells) > QUEUE_FULL)
		return;
	x = reel_x(o);
	y = reel_y(o);
	if (x + 11 - level_window_x < WINDOW_W + 11 && y + 3 - level_window_y < WINDOW_H + 3
	    && !(x - level_window_x < WINDOW_W - 10 && x - o->last_x < WINDOW_W - 10
	         && y - level_window_y < WINDOW_H - 2 && y - o->last_y < WINDOW_H - 2))     /* (all of them in it before and now) */
		for (n = 0; n < 3; n++)
			put_reel(n, x + n * 4, y, o->last_x, o->last_y);
	o->last_x = level_window_x;
	o->last_y = level_window_y;
}

/* Obj4E_ReelsInit: how long each one turns, and from where; often the same place of the strip as the reel before */
static void reels_start(void)
{
	uint8_t n, pos, last = 0;
	for (n = 0; n < 3; n++)
	{
		zone.steps[n] = 0x14 + n * 10;
		zone.phase[n] = 0;
		pos = object_random();
		if (n && (pos ^ last) & 3 && object_random() & 1)
			pos = last;
		zone.pos[n] = last = pos & 31;
	}
}

/* Obj4E_SpinReels: each reel a row down; 1 when the three have stopped */
static uint8_t reels_turn(Object *o)
{
	static const uint8_t strip[32] = { 4, 1, 2, 3, 0, 4, 5, 3, 0, 1, 2, 3, 0, 1, 5, 4, 4, 1, 2, 3, 0, 4, 5, 3, 0, 1, 2, 4, 0, 1, 4, 3 };
	uint8_t n, still = 0, *rows;
	for (n = 0; n < 3; n++)
	{
		if (!(zone.steps[n] | zone.phase[n]))
		{
			still++;
			continue;
		}
		if (++zone.phase[n] == 3)
			zone.phase[n] = 0;
		else if (zone.phase[n] == 1)
			zone.steps[n]--;
		rows = zone.rows[n];
		rows[2] = rows[1];
		rows[1] = rows[0];
		rows[0] = strip[(zone.steps[n] + zone.pos[n]) & 31] * 3 + (zone.phase[n] ? 3 - zone.phase[n] : 0);
		if (zone.sent == SYMBOL_TILES && (unsigned int)(queue_end - queue_cells) <= QUEUE_FULL)
			put_reel(n, reel_x(o) + n * 4, reel_y(o), NO_WINDOW, NO_WINDOW);
	}
	return still == 3;
}

static int16_t reels_prize(void)                /* Obj4E_ChkTriple, Obj4E_ChkPair */
{
	static const int16_t triples[6] = { 20, 20, -100, 30, 50, 150 };
	static const uint8_t pairs[6] = { 4, 4, 2, 4, 10, 4 };
	const uint8_t a = zone.rows[0][0] / 3, b = zone.rows[1][0] / 3, c = zone.rows[2][0] / 3;
	if (a == b && b == c)
		return triples[a];
	if (a == b || a == c)
		return pairs[a];
	return b == c ? pairs[b] : 2;
}

/* a frame dx to the right of the object's point and dy over it */
static void sprite_near(Object *o, uint8_t frame, int16_t dx, int16_t dy, uint8_t *held)
{
	const int16_t x = o->x;
	o->x += dx;
	show_at(o, frame, dy, held);
	o->x = x;
}

/* Obj4E_PayPrize: what it gives, or takes, two rings with each pair of sprites that gets to it along a spiral. home: what is left,
   speed_x: the first pair's distance, b: its angle, c: it takes them */
static uint8_t prize(Object *o)
{
	const uint8_t frame = o->c ? FRAME_BadPrize : FRAME_LostRing_f0;
	int16_t x, y, far, left;
	uint8_t angle;

	o->speed_x -= 4;
	if (o->speed_x < 0x1C)
	{
		o->home -= 2;
		o->speed_x += 0x12;
		o->b += 0x18;
		game_add_rings(o->c ? -2 : 2);
		OBJECT_SOUND(o->c ? 0x87 : 0x9A);
		if (o->home <= 0)
			return 1;
	}
	o->d ^= 0x80;                               /* one of each pair a step */
	angle = o->b + o->d;
	for (far = o->speed_x, left = o->home; far <= 0x78 && left > 0; far += 0x12, left -= 2, angle += 0x18)
	{
		coll_sine(angle, far, &x, &y);
		sprite_near(o, frame, x, y, &o->held2);
	}
	return 0;
}

/* Obj4E: it holds the player and gives 100 points its argument 2 times or, with argument 1, turns its reels and pays their prize */
static void machine_busy(Object *o)
{
	static const Box box = { -15, -12, 30, 18 };
	static const uint8_t held_ball[8] = { 0, 4, 2, 3, 0, 1, 4, 3 };
	int16_t off;
	uint8_t angle;

	if (death_mode)
	{
		o->state = MACHINE_WAITS;
		return;
	}
	if (o->state == MACHINE_LEFT)
	{
		if (!TOUCHED(o, &box))
			o->state = MACHINE_WAITS;
		return;
	}
	if (o->state == MACHINE_WAITS)              /* Obj4E_ChkGrab */
	{
		if (!TOUCHED(o, &box))
			return;
		off = (int16_t)player.prev_x - o->x;
		if (off > 15 || off < -15)
		{
			OBJECT_SOUND(0x9D);
			angle = angle_from_prev(o) + 0x20;
			if (angle & 0x40)
				player.speed_y = -player.speed_y;
			else
				player.speed_x = -player.speed_x;
			return;
		}
		OBJECT_SOUND(0x9B);
		player.x = o->x;
		player.y = cur_player_chr ? o->y : o->y + 4;
		hold_player();
		o->ani = 0;
		if (ARG(o, 1))
		{
			o->a = SPRITE_NONE;
			reels_start();
			o->state = MACHINE_REELS;
		}
		else
		{
			o->a = (ARG(o, 2) ? ARG(o, 2) : 1) + 1;
			o->timer = 1;
			o->state = MACHINE_PAYS;
		}
	}
	if (!(player_timer & 7))                    /* Obj4E_AniSnd */
		OBJECT_SOUND(0x9B);
	if (++o->ani & 1)                           /* (its three lamps) */
		show(o, FRAME_CCPoints);
	/* he turns behind its bars (PlrAni_Jump's frames, cut by them): his own sprites stay hidden, a step in which he blinks */
	o->flip = player.spr_flags & 0x80;
	show_at(o, (cur_player_chr ? FRAME_HeldTails_0 : FRAME_HeldSonic_0) + held_ball[o->ani & 7], 0, &o->arg[3]);
	o->flip = 0;
	if (cur_player_chr)
		show_at(o, FRAME_HeldTailsTails_0 + (player_timer >> 1 & 3), 0, &tails_held);
	player.blink_tmr = 2;
	player.spr_flags |= 2;
	if (o->state != MACHINE_PAYS)
		plr_screen_x1 = 0x50;                   /* the camera has all of it on the screen */
	switch (o->state)
	{
	case MACHINE_PAYS:                          /* Obj4E_GivePts */
		if (--o->timer)
			return;
		if (--o->a)
		{
			o->timer = 0x10;
			points_at(o);
			return;
		}
		break;
	case MACHINE_REELS:                         /* Obj4E_WaitReels, Obj4E_PrizeInit */
		if (!reels_turn(o))
			return;
		o->home = reels_prize();
		o->c = o->home < 0;
		if (o->c)
			o->home = -o->home;
		o->speed_x = 0x40;
		o->b = o->d = 0;
		o->state = MACHINE_PRIZE;
		return;
	default:
		if (!prize(o))
			return;
	}
	let_go(0, -0x200);
	player.blink_tmr = 0;
	player.spr_flags &= ~2;
	o->state = MACHINE_LEFT;
}

/* Obj4E's step: with argument 1 its reels' cells, only when the window has moved since the last ones; the rest is machine_busy's, with the
   player near or held */
static void machine(Object *o)
{
	if (ARG(o, 1) && ((uint16_t)o->last_x != level_window_x || (uint16_t)o->last_y != level_window_y))
		reels_show(o);
	if (o->state || where(o) & CLOSE)
		machine_busy(o);
}

/* ---- */

/* an object the list brought in: its first state */
static void start(Object *o)
{
	o->state = 0;
	switch (o->type)
	{
	case BLOCK_X:
		o->home = o->x;
		/* fallthrough */
	case BLOCK_Y:
		o->speed_y = ARG(o, 1) | ARG(o, 2) << 8;
		if (ARG(o, 3))
			o->speed_y = -o->speed_y;
		if (!ARG(o, 4))
			o->speed_y = 0;
		o->last_x = o->home - ARG(o, 4);
		o->last_y = o->home + ARG(o, 4);
		if (o->type == BLOCK_X)
		{
			o->speed_x = o->speed_y;
			o->speed_y = 0;
		}
		break;
	case ELEVATOR:
		o->y -= 8;
		o->a = 8;
		break;
	case TRIANGLE:
		if (ARG(o, 1) & 1)
			o->flip = 0xC0;
		break;
	case RECTANGLE:
		o->a = 5;
		o->d = ARG(o, 1) ? FRAME_RectSlant : FRAME_RectFlat;    /* (the ones of its last hit are after them) */
		if (ARG(o, 1) > 1)
			o->flip = 0x80;
		break;
	case FLIPPER:
		if (ARG(o, 1))
			o->flip = 0x80;
		coll_sine(o->flip ? 0xEC : 0x94, 0x20, &o->speed_x, &o->speed_y);
		break;
	case CHARGE_SPRING:
		o->spring_home_x = o->x;
		o->spring_charge = 0;
		o->d = ARG(o, 1) ? FRAME_InitChargeSprng_f2 : FRAME_InitChargeSprng_f0;
		break;
	case POINTS:
		o->last_x = o->last_y = NO_WINDOW;
		o->speed_y = (LEVEL_HEIGHT * 32 - 1 - (o->y - 0x20)) >> 3;      /* the reels' first row of cells (y is from the bottom line, 0) */
		break;
	case CONVEYOR:
		conveyor_start(o);
		break;
	case MOVING_SPIKES:
		moving_spikes_start(o);
		break;
	case BOSS:
	case BLOCK_SWING:
	case SQUARE:
	case ROUND:
	case PINBALL:
	case ROLLER:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

static void roller(Object *o)                   /* Obj4B: he rolls up as he goes through */
{
	static const Box box = { -16, -16, 32, 32 };
	if (where(o) & REACH && !death_mode && TOUCHED(o, &box))
		roll();
}

/* the boss, its floor and its explosions (zone_cosmic_casino_boss.c) */
static void cosmic_casino_boss_part(Object *o)
{
	cosmic_casino_boss(o);
}

static void (*const steps[])(Object *) = {
	block_y, block_x, elevator, triangle, square, round_bumper, pinball, rectangle,             /* 2F to 36 */
	charge_spring, roller, flipper, conveyor, machine,                                          /* 4A to 4E */
	moving_spikes, block_swing, points_sprite, cosmic_casino_boss_part };

/* The step of each object that IS_ZONE, started first when FRESH; always in spa's order: of two bumpers he touches at once the
   first one throws him. Its type gives its place in steps[], and the function there is jumped to */
static void step_all(void) __naked
{
	__asm
	ld	b, #OBJECTS             ; B: the ones left
	ld	hl, #_objects           ; HL: the object
1$:
	ld	a, (hl)                 ; its type (0: a free place)
	or	a, a
	call	NZ, 3$
	ld	de, #32                 ; the next one: an object has 32 bytes
	add	hl, de
	djnz	1$
	ret
3$:                             ; one object: back at once if it is not one of the zone
	cp	a, #ZONE_FIRST
	jr	NC, 4$
	cp	a, #0x12                ; BOSS
	ret	NZ
4$:
	ld	c, a                    ; C: its type
	sub	a, #0x80                ; SPARKLE to ZONE_MADE
	cp	a, #0x90 - 0x80
	ret	C
	push	hl
	push	bc
	inc	hl
	inc	hl
	ld	a, (hl)                 ; its state
	dec	hl
	dec	hl
	inc	a                       ; FRESH: it is started first (its type is 0 after it if it is not ported)
	jr	NZ, 5$
	push	hl
	call	_start
	pop	hl
	ld	c, (hl)
5$:
	ld	a, c                    ; A: its place in steps[]: 0 to 7, BLOCK_Y to RECTANGLE
	sub	a, #0x2F
	cp	a, #8
	jr	C, 7$
	sub	a, #0x4A - 0x2F         ; 8 to 12, CHARGE_SPRING to POINTS
	cp	a, #5
	jr	C, 6$
	ld	b, #16                  ; and the others one by one, B from the last place down
	cp	a, #0x112 - 0x4A        ; BOSS
	jr	Z, 61$
	cp	a, #0x91 - 0x4A         ; CC_BOSS_FLOOR
	jr	Z, 61$
	cp	a, #0xBF - 0x4A         ; BOSS_BOOM
	jr	Z, 61$
	dec	b
	cp	a, #0x90 - 0x4A         ; POINTS_SPRITE
	jr	Z, 61$
	dec	b
	cp	a, #0x70 - 0x4A         ; BLOCK_SWING
	jr	Z, 61$
	dec	b
	cp	a, #0x68 - 0x4A         ; MOVING_SPIKES
	jr	NZ, 8$                  ; none of them
61$:
	ld	a, b
	jr	7$
6$:
	add	a, #8
7$:
	ex	de, hl                  ; DE: the object; BC: the function at that place
	add	a, a
	ld	c, a
	ld	b, #0
	ld	hl, #_steps
	add	hl, bc
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	ex	de, hl                  ; HL: the object, as a call has it
	ld	de, #8$                 ; the function will come back to 8$, and this ret goes to it
	push	de
	push	bc
	ret
8$:
	pop	bc
	pop	hl
	ret
	__endasm;
}

/* the zone's step: its cycle (the swinging blocks' and the boss's lights), its objects, and the boss's sprites after all the others' */
void zone_cosmic_casino(void) __banked
{
	if (++zone.cycle == 160)                    /* CC_CycleTimer */
		zone.cycle = 0;
	step_all();
	if (boss_on)
		cosmic_casino_boss_show();
}
