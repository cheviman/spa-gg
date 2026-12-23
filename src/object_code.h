/* spa-gg: the objects' helpers, in each file that has objects (objects.c, zone_*.c): each code bank has its own copy, and
   calls none of another bank's */
#include "object.h"
#include "camera.h"
#include "collision.h"
#include "level.h"
#include "level_data.h"
#include "player.h"
#include "sound.h"
#include "sprites.h"

/* A new object at (x, y) in the first free place; 0 when there is none. Its variables are 0, but home, last_x, last_y and arg, which keep
   what the one before left there */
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

/* It is out of play; one of the act's list comes again when the screen is near it (destroy: it does not) */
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

/* o->x and x_frac += speed_x, 8.8 (in C it was ~1,200 cycles) */
static void move_x(Object *o) __naked
{
	(void)o;
	__asm
	ld	bc, #10                 ; speed_x
	add	hl, bc
	ld	c, (hl)                 ; BC: the speed; HL, from here on: what it is added to
	inc	hl
	ld	b, (hl)
	dec	hl
	dec	hl
	dec	hl                      ; x_frac
	ld	a, b
	rlca
	sbc	a, a
	ld	d, a                    ; its sign
	ld	a, (hl)                 ; the fraction and C
	add	a, c
	ld	(hl), a
	ld	c, l
	ld	e, h
	dec	hl
	dec	hl
	dec	hl
	dec	hl                      ; x
	ld	a, (hl)                 ; x and B with its sign, and what is carried
	adc	a, b
	ld	(hl), a
	inc	hl
	ld	a, (hl)
	adc	a, d
	ld	(hl), a
	ret
	__endasm;
}

/* the same with y: o->y and y_frac += speed_y */
static void move_y(Object *o) __naked
{
	(void)o;
	__asm
	ld	bc, #12                 ; speed_y
	add	hl, bc
	ld	c, (hl)                 ; BC: the speed; HL, from here on: what it is added to
	inc	hl
	ld	b, (hl)
	dec	hl
	dec	hl
	dec	hl
	dec	hl                      ; y_frac
	ld	a, b
	rlca
	sbc	a, a
	ld	d, a                    ; its sign
	ld	a, (hl)                 ; the fraction and C
	add	a, c
	ld	(hl), a
	dec	hl
	dec	hl
	dec	hl                      ; y
	ld	a, (hl)                 ; y and B with its sign, and what is carried
	adc	a, b
	ld	(hl), a
	inc	hl
	ld	a, (hl)
	adc	a, d
	ld	(hl), a
	ret
	__endasm;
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
	if (from > 6 || (int8_t)(from + box->w) <= -7)      /* (his is 14 wide, -7 to 6) */
		return 0;
	y = (int8_t)dy + (o->flip & 0x40 ? 2 - box->y - (int8_t)box->h : box->y);  /* (2: GetHitBoxCoords') */
	return y < high && (int8_t)(y + box->h) > low;
}

#define TOUCHED(o, box) (has_body && over(o, box, plr_bottom, plr_top))         /* Coll_TouchPlr, Coll_AtkPlr */
#define ATTACKED(o, box) (attacks && over(o, box, atk_bottom, atk_top))         /* Coll_AtkByPlr */

/* solid's usual case, an object not turned over, in ~550 cycles (a quarter of the C's): 0 when the box is past the 256 pixels and
   the C is to do it */
static uint8_t solid_near(const Object *o, const Box *box, uint8_t sides) __naked
{
	(void)o;
	(void)box;
	(void)sides;
	__asm
	inc	hl
	inc	hl
	inc	hl
	inc	hl
	push	hl                      ; the owner: its x
	ld	bc, (_push_x)           ; A: how far its x is from push_x
	ld	a, (hl)
	sub	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	hl
	sbc	a, b
	jr	NZ, 1$                  ; (256 or more)
	push	bc
	ld	bc, (_push_y)           ; the same with y
	ld	a, (hl)
	sub	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	sbc	a, b
	ld	a, c
	pop	bc
	jr	NZ, 1$
	ld	b, a                    ; C, B: its x and y from push_x, push_y
	ex	de, hl                  ; HL: the box, its x, y, width, height
	ld	a, (hl)
	inc	hl
	add	a, c
	ld	c, a                    ; left
	ld	a, (hl)
	inc	hl
	add	a, b
	ld	b, a                    ; bottom
	ld	a, (hl)
	inc	hl
	dec	a
	add	a, c
	jr	C, 2$
	ld	e, a                    ; right
	ld	a, b
	add	a, (hl)
	dec	a
	ld	d, a                    ; top: 84 to 223
	sub	a, #84
	cp	a, #140
	jr	NC, 1$
	ld	a, b                    ; bottom: not 173 to 223
	sub	a, #173
	cp	a, #223 - 172
	jr	C, 1$
	ld	a, e                    ; right: 84 or more; left: 172 at most
	cp	a, #84
	jr	C, 1$
	ld	a, #172
	cp	a, c
	jr	C, 1$
	ld	a, (_push_count)        ; is there room for one more
	cp	a, #PUSH_BOXES
	jr	NC, 1$
	ld	l, a                    ; its 7 bytes of push_boxes
	inc	a
	ld	(_push_count), a
	ld	a, l                    ; 7 times the number
	add	a, a
	add	a, l
	add	a, a
	add	a, l
	add	a, #<(_push_boxes)
	ld	l, a
	ld	a, #>(_push_boxes)
	adc	a, #0
	ld	h, a
	ex	de, hl                  ; DE: there; H: top, L: right
	ex	(sp), hl
	ex	de, hl                  ; DE: the owner
	ld	(hl), e                 ; the owner, then its sides
	inc	hl
	ld	(hl), d
	inc	hl
	ex	de, hl
	ld	hl, #4                  ; sides
	add	hl, sp
	ld	a, (hl)
	ex	de, hl
	ld	(hl), a
	inc	hl
	ld	(hl), c                 ; left, right, top, bottom
	inc	hl
	pop	de
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	(hl), b
	jr	3$
1$:
	pop	hl
3$:
	ld	a, #1                   ; out, with sides (a byte) off the stack: 1, it is done or too far to matter
4$:
	pop	hl
	inc	sp
	jp	(hl)
2$:
	pop	hl                      ; 0: the C does it
	xor	a, a
	jr	4$
	__endasm;
}

/* PushPlrOutOfBox: the box is solid for the player's next step, by its sides (collision.h's: 1 top, 2 bottom, 4 left,
   8 right). push_boxes has its edges from push_x, push_y, which is 128 pixels left of and under the player; the last pixel's as
   GetHitBoxCoords has them */
static void solid(Object *o, const Box *box, uint8_t sides)
{
	PushBox *push;
	uint16_t d;
	uint8_t x, y, left, right, top, bottom;

	if (!o->flip && solid_near(o, box, sides))
		return;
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
		top = y - box->y + 1;
		bottom = top - box->h + 1;
		sides = sides & 0x0C | (sides & 1) << 1 | (sides & 2) >> 1;
	}
	else
	{
		bottom = y + box->y;
		top = bottom + box->h - 1;
	}
	if ((uint8_t)(top - 84) >= 140 || bottom > 172 && bottom < 224)     /* top 84 to 223, bottom to 172 */
		return;
	if (o->flip & 0x80)
	{
		right = x - box->x - 1;
		left = right - box->w + 1;
		sides = sides & 3 | (sides & 4) << 1 | (sides & 8) >> 1;
	}
	else
	{
		left = x + box->x;
		right = left + box->w - 1;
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

/* the object's frame at its point: sprites_show does nearly all of them */
static void show(Object *o, uint16_t frame)
{
	if (!sprites_show(o, frame))
		show_at(o, frame, 0, &o->held);
}

/* 1 when it is far enough off the screen to do nothing (the ones that only wait for the player) */
static uint8_t is_far(const Object *o)
{
	return (uint16_t)(o->x - far_x) >= 288 || (uint16_t)(o->y - far_y) >= 280;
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

/* DoBadnikFrame's hits: 1 when the player destroyed it */
static uint8_t badnik_hits(Object *o, const Box *body, const Box *attack)
{
	if (ATTACKED(o, body))
	{
		object_explode(o, 1);
		return 1;
	}
	if (TOUCHED(o, attack))
		objects_hurt();
	return 0;
}

/* its two frames, three steps each */
static uint8_t three_and_three(Object *o)
{
	if (++o->ani >= 6)
		o->ani = 0;
	return o->ani >= 3;
}
