/* spa-gg: Sky Chase's own objects, ported from spa's zone_sky_chase.c and badniks.c (the names in the comments are spa's). zone_sky_chase()
   is their step: objects.c's calls it after the common objects'.
   Tails's plane is not in the act's list: its record is in zone_ram, and it is drawn after everything else, so that a line with more than
   8 sprites drops pieces of it and not of the badniks. Its body is 8 sprites wide, so the rings are the act's cells (tools/convert.py). */
#include "object_code.h"
#include "anim.h"
#include "game.h"
#include "frames_sky_chase.h"
#include "object_68.h"

enum { NEBULA = 0x65, BALKIRY, RING, BOMB = ZONE_MADE };

/* ---- Tails's plane (TlsPln_...) ---- */

enum { FLY_IN, CHASE, CHK_STAND, TO_END, FLY_OFF, GONE };

typedef struct
{
	uint16_t ring_x, ring_y;                    /* ring_seen's: the first */
	Object o;                                   /* its point: the player's X, and his Y when he stands on it */
	int16_t stand[2];                           /* whose place he stands at: a pixel to the right each step (Plr_MoveWithObj), as the camera */
	int8_t dip, dip_target;                     /* DipY, DipTarget: it goes down 20 pixels under him */
	uint8_t held[2], held_turning[3];           /* sprites_draw's: a place each, not to look for them each step */
	uint8_t crowded;                            /* a badnik is on the plane's lines, or the SAT has no room for all of it */
} Plane;
#define plane (*(Plane *)zone_ram)

#define ST_STOP 0x3999F7UL
#define ST_LEAVE_GROUND 0x39AAC6UL
#define PLANE_TOP 0xF0                          /* DoYLimit240, and TlsPln_Steer's floor */
#define PLANE_FLOOR 0x58
#define SOLID_FEET 13                           /* his point over the plane's top */
#define PLANE_TILES 32

/* whether a badnik on the screen shares lines with the plane, whose own are from 4 to 46 under its point */
static void near_plane(const Object *o)
{
	if ((uint16_t)(plane.o.y + 16 - o->y) < 80 && (uint16_t)(o->x + 24 - cam.pos_x) < 160 + 48)
		plane.crowded = 1;
}

/* TlsPln_LimDraw. The front goes last: with the player on the plane 4 lines have 9 to 11 sprites, and what they drop is behind his feet. With a
   badnik there the front and the tail take turns to be the last */
static void plane_show(void)
{
	extern uint8_t player_timer;
	const uint8_t front_first = (plane.crowded || sat_count > 64 - PLANE_TILES) && player_timer & 1;
	uint8_t turning = player_timer & 3;
	int16_t x = plane.o.x - cam.pos_x, y;
	if (plane.o.y > PLANE_TOP)
		plane.o.y = PLANE_TOP;
	y = cam.pos_y + 0x97 - plane.o.y;
	plane.crowded = 0;
	if ((uint16_t)(x + 40) >= 240)
		return;
	if (front_first)
		sprites_draw(FRAME_PlaneFront * 4, x, y, plane.held + 1);
	if (x > 16)                                 /* (off the screen it would take 15 of the 64 sprites) */
		sprites_draw(FRAME_PlaneTail * 4, x, y, plane.held);
	if (turning)
		turning--;
	if (x < 160 - 14)
		sprites_draw((FRAME_PlanePropeller_0 + turning) * 4, x, y, plane.held_turning + turning);
	if (!front_first)
		sprites_draw(FRAME_PlaneFront * 4, x, y, plane.held + 1);
}

/* TlsPln_Dip: its dip goes to dip_target, 2 pixels a step at most, and its height with it */
static void plane_dip(void)
{
	int8_t step = plane.dip_target - plane.dip;
	if (step < -2)
		step = -2;
	if (step > 2)
		step = 2;
	plane.dip += step;
	plane.o.y += step;
}

/* TlsPln_Solid: its top holds the player. Whoever stands on it goes by plane.stand, a pixel to the right each step, not by its point */
static void plane_solid(void)
{
	static const Box body = { -18, -8 - SOLID_FEET, 36, 8 };
	const uint8_t before = push_count;
	if (plane.o.y > PLANE_TOP)
		plane.o.y = PLANE_TOP;
	plane.stand[0]++;
	plane.stand[1] = plane.o.y;
	solid(&plane.o, &body, 1);
	if (push_count != before)
		push_boxes[before].owner = plane.stand;
}

/* TlsPln_Steer: up or down on the pad flies it, with him on it */
static void plane_steer(void)
{
	if (!player.stand_obj || stand_at != plane.stand)
		return;
	plane.dip_target = -20;
	if (pad_hold & PAD_UP)
		plane.o.speed_y = 0x280;
	else if (pad_hold & PAD_DOWN)
		plane.o.speed_y = -0x280;
	else
		return;
	move_y(&plane.o);
	if (plane.o.y < PLANE_FLOOR)
		plane.o.y = PLANE_FLOOR;
}

/* The plane's step, by its state (TlsPln_FlyIn to TlsPln_FlyOff): it brings the player, stays under him over the act and, from X E00h on,
   waits for him to stand on it; at EC0h he jumps off and it flies on out of the screen */
static void plane_step(void)
{
	int16_t across;

	switch (plane.o.state)
	{
	case FLY_IN:                                /* from the left, 3 pixels a step, with him held on it */
		if (!plane.o.type)
		{
			plane.o.type = 0xFF;
			plane.held[0] = plane.held[1] = plane.held_turning[0] = plane.held_turning[1] = plane.held_turning[2] = SPRITE_NONE;
			plane.o.x = player.x;
			plane.o.y = player.y;
			plane.dip = plane.dip_target = -20;
		}
		plane_show();
		plane.o.x += 3;
		player.x = plane.o.x;
		if (plane.o.x - cam.pos_x >= 47)
		{
			player.signal = 1;
			player.state = ST_STOP;
			plane.o.state = CHASE;
		}
		plane_solid();
		break;
	case CHASE:
		plane.dip_target = 0;
		plane.o.x = player.x;
		if (player.y - plane.o.y > 100)         /* TlsPln_KeepNear */
			plane.o.y = player.y - 100;
		plane_show();
		if (!(player.flags & 2))
			plane_steer();
		plane_dip();
		plane_solid();
		if (plane.o.x >= 0xE00)
			plane.o.state = CHK_STAND;
		break;
	case CHK_STAND:
		if (!(player.flags & 2) && !death_mode)
		{
			player_hold(ANI_STAND);             /* Plr_PlnStand (Tails too: spa has only Sonic here) */
			player.spr_flags &= 0x7F;
			plane.o.state = TO_END;
		}
		/* fallthrough */
	case TO_END:                                /* to its last height, he at 32 pixels from the screen's left */
		plane.o.x = player.x;
		plane_show();
		if (plane.o.y != 0xE8)
			plane.o.y += plane.o.y > 0xE8 ? -1 : 1;
		plane_dip();
		plane_solid();
		if (plane.o.state == TO_END && PLAYER_HELD)     /* Plr_PlnMoveToX */
		{
			across = player.x - cam.last_x;
			player.x += across == 0x20 ? 1 : across > 0x20 ? 0 : 2;
			player.y = plane.o.y;
		}
		if (plane.o.x < 0xEC0 || death_mode)
			break;
		cam.min_y = cam.max_y = cam.pos_y;
		OBJECT_SOUND(0x85);                     /* Plr_PlnJumpOff */
		player.speed_x = 0;
		player.speed_y = 0x900;
		set_ani_script(ANI_JUMP);
		player.ctrl_lock_tmr = 0x19;
		player.state = ST_LEAVE_GROUND;
		plane.o.state = FLY_OFF;
		break;
	case FLY_OFF:
		plane.o.x += 5;
		plane_show();
		plane_dip();
		if (plane.o.x - cam.pos_x >= 0xD0)
			plane.o.state = GONE;
		break;
	}
}

/* ---- the badniks and the rings ---- */

static const Box nebula_box = { -11, -11, 22, 22 }, balkiry_box = { -20, -8, 40, 16 }, bomb_box = { -4, -4, 8, 8 },
                 ring_box = { -8, -8, 16, 16 };

/* Obj_OffScrnLeft: 1 when the camera has left it behind, for good */
static uint8_t left_behind(Object *o)
{
	if (o->x - cam.pos_x >= -40)
		return 0;
	destroy(o);
	o->type = 0;
	return 1;
}

/* Obj_ChkOffScrn: 1 when it is on the screen, or so near */
static uint8_t in_view(const Object *o, uint8_t half_width, uint8_t half_height)
{
	return (uint16_t)(o->x - cam.pos_x + half_width) < 160 + (half_width << 1)
	       && (uint16_t)(o->y - cam.pos_y + half_height) < 152 + (half_height << 1);
}

/* Obj65: state 0 waits for the player over it, then it goes up and sinks (1); a: BombDropped */
static void nebula(Object *o)
{
	const uint16_t across = player.x - o->x + 0x41;
	Object *bomb;

	if (left_behind(o))
		return;
	if (!o->state)
	{
		if (o->y <= player.y && across < 0x82)
		{
			o->state = 1;
			o->speed_y = 0x180;
		}
	}
	if (o->state)
	{
		o->speed_y -= 4;
		if (o->speed_y < -0x180)
			o->speed_y = -0x180;
		move_y(o);
	}
	if (!in_view(o, 11, 11))
		return;
	if (!o->a && (uint16_t)(o->y - cam.pos_y) < 0x98 && (uint16_t)(across - 0x41 + 0x1C) < 0x38)
	{
		o->a = 1;
		OBJECT_SOUND(0xBC);
		bomb = make(BOMB, o->x, o->y - 10);
		if (bomb)
			bomb->speed_y = -0x300;
	}
	if ((o->ani & 1 || attacks) && badnik_hits(o, &nebula_box, &nebula_box))
		return;                                 /* (it is slow: his body is looked for each second step) */
	o->ani++;
	near_plane(o);
	show_at(o, FRAME_NebulaRotor_0 + (o->ani >> 1 & 3), 0, &o->held2);
	show(o, FRAME_Nebula);
}

/* Obj66: state 0 waits for the screen, 1 flies until it is near, 2 speeds up (AccelX) by its kind (argument 1): ahead, down, up,
   to the player's height; a: its picture (0 flies, 1 turns, 2 up or down), b: its first tail's place */
static void balkiry(Object *o)
{
	uint8_t kind, frame;
	int16_t up;

	if (o->state == 0)
	{
		if ((uint16_t)(o->x - cam.pos_x) < 0xB4)
			o->state = 1;
		return;
	}
	if (left_behind(o))
		return;
	if (o->state == 1 && (uint16_t)(o->x - cam.pos_x) < 0x88)
	{
		o->state = 2;
		move_x(o);                              /* (at its first speed yet) */
		kind = ARG(o, 1);
		if (kind == 3)                          /* Obj66_DashAim */
		{
			up = player.y - o->y;
			kind = up < -0x18 ? 1 : up <= 0x18 ? 0 : 2;
		}
		if (kind)
		{
			o->speed_y = kind == 1 ? -0x100 : 0x100;
			o->a = 1;
			o->ani = 0;
		}
	}
	else
	{
		if (o->state == 2)
		{
			o->speed_x -= 0x80;
			if (o->speed_x <= -0x300)
				o->speed_x = -0x300;
			move_y(o);
		}
		move_x(o);
	}
	if (!in_view(o, 20, 12) || badnik_hits(o, &balkiry_box, &balkiry_box))
		return;
	if (++o->ani == 12 && o->a == 1)
		o->a = 2;
	frame = FRAME_Balkiry;
	if (o->a)
		frame = o->a == 1 ? FRAME_BalkiryTurn : FRAME_BalkiryDash;
	near_plane(o);
	show(o, frame);
	if (o->ani & 1)
		show_at(o, frame + 2, 0, &o->held2);
	else
		show_at(o, frame + 1, 0, &o->b);
}

/* The Nebula's bomb: straight down, 3 pixels a step, until it is off the screen */
static void bomb_step(Object *o)
{
	move_y(o);
	if ((uint16_t)(o->y - cam.pos_y + 0x10) >= 0xB8 || (uint16_t)(o->x - cam.pos_x + 0x10) >= 0xC0)
	{
		remove(o);
		return;
	}
	if (TOUCHED(o, &bomb_box))
		objects_hurt();
	o->ani++;
	near_plane(o);
	show(o, FRAME_Obj65_BombLp_f0 + (o->ani >> 1 & 1));
}

/* 1 when the ring is on the screen, at plane.ring_x and ring_y (zone_ram's first), 8 more; most of them are far off: ~250 cycles */
static uint8_t ring_seen(const Object *o) __naked
{
	(void)o;
	__asm
	ld	de, #4                  ; HL: the object
	add	hl, de
	ld	e, (hl)                 ; DE: its x
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	c, l                    ; BC: where its y is, for later
	ld	b, h
	ld	hl, (_cam)              ; the left edge of the screen
	ex	de, hl
	or	a, a
	sbc	hl, de
	ld	de, #8
	add	hl, de
	ld	(_zone_ram), hl         ; ring_x: from the left edge, and 8 more
	ld	a, h                    ; on the screen from 0 to 175: 160 pixels and 8 at each side
	or	a, a
	jr	NZ, 1$
	ld	a, l
	cp	a, #176
	jr	NC, 1$
	ld	a, (bc)                 ; DE: its y
	ld	e, a
	inc	bc
	ld	a, (bc)
	ld	d, a
	ld	hl, (_cam + 2)          ; the bottom line of the screen
	ld	bc, #0x97 + 8
	add	hl, bc
	or	a, a
	sbc	hl, de
	ld	(_zone_ram + 2), hl     ; ring_y: from the top line, y down, and 8 more
	ld	a, h                    ; and the same 176 of them
	or	a, a
	jr	NZ, 1$
	ld	a, l
	cp	a, #176
	jr	NC, 1$
	ld	a, #1                   ; it is on the screen
	ret
1$:
	xor	a, a                    ; it is not
	ret
	__endasm;
}

#define RING_ROW(o) (408 - (o)->y)              /* its first line in the act, y down */

/* A ring's cells away: its 16x16 pixels are over up to four of the act's 16x16 cells */
static void ring_cells_go(const Object *o)
{
	const uint16_t x = o->x - 8, y = RING_ROW(o);
	level_take_wall(x, y);
	level_take_wall(x + 15, y);
	level_take_wall(x, y + 15);
	level_take_wall(x + 15, y + 15);
}

/* 1 when both rings have pixels in a same 16x16 cell */
static uint8_t cells_shared(const Object *o, const Object *other)
{
	return (other->x - 8) >> 4 <= (o->x + 7) >> 4 && (o->x - 8) >> 4 <= (other->x + 7) >> 4
	       && RING_ROW(other) >> 4 <= (RING_ROW(o) + 15) >> 4 && RING_ROW(o) >> 4 <= (RING_ROW(other) + 15) >> 4;
}

/* Obj67: state 0, it is the act's cells; 1, a sprite, since one beside it that had pixels in its cells was taken */
static void ring(Object *o)
{
	extern uint8_t player_timer;
	Object *other;
	uint8_t n;
	if ((player_timer ^ o->slot) & 1 && TOUCHED(o, &ring_box))      /* (each second step: it is 16 pixels wide) */
	{
		OBJECT_SOUND(0x9A);
		game_add_rings(1);
		if (!o->state)
			ring_cells_go(o);
		for (n = OBJECTS, other = objects; n; n--, other++)
			if (other->type == RING && !other->state && other != o && cells_shared(o, other))
			{
				ring_cells_go(other);
				other->state = 1;
			}
		destroy(o);
		o->type = SPARKLE;
		o->ani = 0;
		return;
	}
	if (o->state)
		sprites_draw((FRAME_LostRing_f0 + (player_timer >> 2 & 3)) * 4, plane.ring_x - 8, plane.ring_y - 8, &o->held);
}

/* an object the list brought in: its first state */
static void start(Object *o)
{
	switch (o->type)
	{
	case MOVING_SPIKES:
		moving_spikes_start(o);
		break;
	case BALKIRY:
		o->speed_x = -0x100;
		o->b = SPRITE_NONE;
		break;
	case NEBULA:
	case RING:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

/* An object's step, by its type (object_loop.h's step_all calls it). The rings are looked for on the screen first: most are far off */
static void step_one(Object *o)
{
	uint8_t type = o->type;

	if (type == BOSS)
		return;
	if (o->state == FRESH)
	{
		o->state = 0;
		start(o);
		type = o->type;
	}
	if (type == RING)
	{
		if (ring_seen(o))
			ring(o);
		else if (plane.ring_x >> 8 & 0x80)
			left_behind(o);
		return;
	}
	switch (type)
	{
	case MOVING_SPIKES:
		if (o->ani >= 59)                       /* (out of the floor) */
			near_plane(o);
		moving_spikes(o);
		break;
	case NEBULA:
		nebula(o);
		break;
	case BALKIRY:
		balkiry(o);
		break;
	case BOMB:
		bomb_step(o);
		break;
	default:
		break;
	}
}

#include "object_loop.h"

/* The zone's step: its objects, then the plane, whose sprites are to be the last ones */
void zone_sky_chase(void) __banked
{
	step_all();
	plane_step();
}
