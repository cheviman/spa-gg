/* spa-gg: the level's collision, ported from spa's player_collision.c (BGCollChk1-4, GetCollDataPtr) and
   level.c (GetPosY_Invert, GetLevelTileXY, GetCollValue). On the Game Gear a point's block is the picture's (level.c's
   map, tools/pack_level.py): the block's bank has, from 0xB800 on, where the 16 cells of its collision are in the cells'
   bank, for each plane. On the PC, over tools/pack_collision.py's banks:

   - plane 1's and plane 2's block lists: rows of COLL_WIDTH words, COLL_ROWS_PER_BANK rows a bank
   - the cells: a byte for each of a block's 16 cells, the collision record's half (record * 2 + mirror)
   - the tables bank: the halves (6 bytes: Angle1, Angle2, the floor map's and the wall map's offsets in the
     bank), the 82 maps of 8x8 bytes from COLL_MAPS, SineVals from COLL_SINE

   A probe scans a map a pixel at a time, as spa does. When it finds nothing spa still hands on the map address it
   stopped at as its angle register, and its callers compare that byte (Plr_ProbeGround): coll_angle keeps the
   address's low byte as spa's ROM has it (the maps are in spa's order, so it is the offset's plus a constant). */
#include "collision.h"
#include "collision_data.h"

#ifdef __SDCC
#define TARGET_GG
#include "SMSlib.h"
#define BANK(n) (SMS_mapROMBank(n), (const uint8_t *)0x8000)
#else
extern const uint8_t *const coll_banks[];          /* tools/host_test.py's: the act's banks by number */
#define BANK(n) (coll_banks[n])
#endif

#define SPA_MAPS_LOW 0xAA                          /* the low byte of 396EAA, spa's first map */
#define SPA_LOW(offset) ((uint8_t)((offset) + (uint8_t)(SPA_MAPS_LOW - COLL_MAPS)))

int16_t coll_push;
uint8_t coll_angle;
uint8_t coll_radius_x, coll_radius_y;
uint8_t coll_reach_x, coll_reach_y;

static uint8_t half;                                /* the tile's collision half (GetCollDataPtr's record) */
static uint8_t pixel;                               /* the pixel's place in the map: row * 8 + column */

#ifndef __SDCC
/* Each block row's place in the planes' banks (the bank past the plane's first, the offset): coll_start's */
static uint8_t row_bank[COLL_HEIGHT];
static uint16_t row_at[COLL_HEIGHT];
#elif !defined(SPA)
/* the act's, for the assembly */
uint8_t coll_height, coll_cells_bank[2];
#endif
uint16_t coll_top;                                  /* COLL_SIZE_Y - 1 */
/* The last 8x8 cells tile_at found, by the low bits of their place (4 across, 8 down: the player's probes of a step and
   of the next ones look at the same few): x & ~7, (top & ~7) + the plane (0 or 1), the half */
struct cell_kept { uint16_t x, top; uint8_t half; uint8_t pad[3]; };
#ifdef SPA
#define CELLS 1                                     /* (spa's C has its own collision: no point is looked up here) */
#else
#define CELLS 32
#endif
static struct cell_kept cells[CELLS];
#ifdef __SDCC
static struct cell_kept *cell_slot;
#endif
static uint8_t cell_index;                          /* the cell's place in its block: ((top >> 3) & 3) * 4 + ((x >> 3) & 3) */

void coll_start(void) __banked
{
	uint8_t row;

	coll_top = (uint16_t)COLL_SIZE_Y - 1;
#ifndef __SDCC
	for (row = 0; row < COLL_HEIGHT; row++)
	{
		row_bank[row] = row / COLL_ROWS_PER_BANK;
		row_at[row] = (uint16_t)(row % COLL_ROWS_PER_BANK) * (COLL_WIDTH * 2);
	}
#elif !defined(SPA)
	coll_height = act.height;
	coll_cells_bank[0] = act.cells_bank[0];
	coll_cells_bank[1] = act.cells_bank[1];
#endif
	for (row = 0; row < CELLS; row++)
		cells[row].x = 1;                           /* no cell's */
}

#ifndef SPA                                         /* (--spa: spa's C has its own) */
/* GetCollDataPtr: the half of the tile under the point and the pixel's place in its maps. y is bottom-up. Above or
   under the act spa reads its plane's list far past its end (other data of its ROM, which the Game Gear does not
   have): there the port finds half 0, nothing. An x past the act's width reads on into the next row, as spa's does */
#ifdef __SDCC
/* x in HL, y in DE, plane on the stack, which the function pops (SDCC's sdcccall(1)); the C below is the same */
void tile_at(uint16_t x, uint16_t y, uint8_t plane) __naked
{
	(void)x; (void)y; (void)plane;
	__asm
	ld	a, e                ; pixel = ((~y & 7) << 3) | (x & 7)
	cpl
	and	a, #7
	add	a, a
	add	a, a
	add	a, a
	ld	b, a
	ld	a, l
	and	a, #7
	or	a, b
	ld	(_pixel), a
	ld	a, l                ; BC = x & ~7
	and	a, #0xF8
	ld	c, a
	ld	b, h
	ld	hl, (_coll_top)     ; DE = top & ~7, top = COLL_SIZE_Y - 1 - y
	or	a, a
	sbc	hl, de
	ex	de, hl
	ld	a, e
	and	a, #0xF8
	ld	e, a
	ld	hl, #2              ; + 1 on plane 2
	add	hl, sp
	ld	a, (hl)
	or	a, a
	jr	Z, 00005$
	inc	e
00005$:
	ld	a, c                ; the cell's slot: cells + (top bits 3-5 : x bits 3-4) * 8
	and	a, #0x18
	ld	l, a
	ld	h, #0
	ld	a, e
	and	a, #0x38
	add	a, a
	add	a, a
	jr	NC, 00006$
	inc	h
00006$:
	or	a, l
	add	a, #<(_cells)
	ld	l, a
	ld	a, h
	adc	a, #>(_cells)
	ld	h, a
	ld	a, (hl)
	cp	a, c
	jr	NZ, 00001$
	inc	hl
	ld	a, (hl)
	dec	hl
	cp	a, b
	jr	NZ, 00001$
	inc	hl
	inc	hl
	ld	a, (hl)
	cp	a, e
	jr	NZ, 00007$
	inc	hl
	ld	a, (hl)
	dec	hl
	cp	a, d
	jr	NZ, 00007$
	inc	hl
	inc	hl
	ld	a, (hl)
	ld	(_half), a
	pop	hl
	inc	sp
	jp	(hl)
00007$:
	dec	hl
	dec	hl
00001$:
	ld	(_cell_slot), hl
	ld	(hl), c
	inc	hl
	ld	(hl), b
	inc	hl
	ld	(hl), e
	inc	hl
	ld	(hl), d
	ld	a, e                ; cell_index = ((top >> 1) & 0x0C) | ((x >> 3) & 3)
	rrca
	and	a, #0x0C
	ld	l, a
	ld	a, c
	rrca
	rrca
	rrca
	and	a, #3
	or	a, l
	ld	(_cell_index), a
	ld	a, d                ; A = row = top >> 5; above or under the act, half 0
	cp	a, #0x20
	jr	NC, 00002$
	ld	a, e
	rlca
	rlca
	rlca
	and	a, #7
	ld	l, a
	ld	a, d
	add	a, a
	add	a, a
	add	a, a
	or	a, l
	ld	hl, #_coll_height
	cp	a, (hl)
	jr	C, 00003$
00002$:
	xor	a, a
	jp	00008$
00003$:
	ld	l, a
	ld	h, #0
	push	hl
	add	hl, hl
	ld	de, #_map_row_at
	add	hl, de
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = the map's row
	ld	h, b                ; HL = (x >> 5) * 2 = (x >> 4) & ~1
	ld	l, c
	srl	h
	rr	l
	srl	h
	rr	l
	srl	h
	rr	l
	srl	h
	rr	l
	res	0, l
	add	hl, de
	ex	de, hl
	pop	hl
	ld	bc, #_map_row_bank
	add	hl, bc
	ld	a, (hl)
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ex	de, hl
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = the block: its index's bits 0-7; bit 8 and its bank
	ld	a, d
	srl	a
	ld	hl, #_blocks_bank
	add	a, (hl)
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ld	hl, #2              ; C = the plane (0 or not), again
	add	hl, sp
	ld	c, (hl)
	ld	a, d                ; HL = 0xB800 + index * 4 + plane * 2
	and	a, #1
	ld	h, a
	ld	l, e
	add	hl, hl
	add	hl, hl
	ld	a, h
	add	a, #0xB8
	ld	h, a
	ld	a, (_coll_cells_bank)
	inc	c
	dec	c
	jr	Z, 00004$
	set	1, l
	ld	a, (_coll_cells_bank + 1)
00004$:
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = its 16 cells
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ld	a, (_cell_index)
	or	a, e
	ld	e, a
	ld	a, (de)
00008$:
	ld	(_half), a
	ld	hl, (_cell_slot)
	ld	bc, #4
	add	hl, bc
	ld	(hl), a
	pop	hl
	inc	sp
	jp	(hl)
	__endasm;
}
#else
void tile_at(uint16_t x, uint16_t y, uint8_t plane)
{
	uint16_t top = (uint16_t)(COLL_SIZE_Y - 1 - y);    /* GetPosY_Invert */
	uint16_t row, block, key_x = x & ~7u, key_top = (top & ~7u) + (plane != 0);
	struct cell_kept *cell = &cells[((top >> 3) & 7) * 4 + ((x >> 3) & 3)];
	const uint8_t *at;

	pixel = (uint8_t)((((uint8_t)~y & 7) << 3) | (x & 7));
	if (cell->x == key_x && cell->top == key_top)
	{
		half = cell->half;
		return;
	}
	cell_index = (uint8_t)(((top >> 1) & 0x0C) | ((x >> 3) & 3));
	row = top >> 5;
	half = 0;
	if (row < COLL_HEIGHT)
	{
		at = BANK((plane ? COLL_PLANE2_BANK : COLL_PLANE1_BANK) + row_bank[row]) + row_at[row] + ((x >> 5) << 1);
		block = at[0] | (at[1] << 8);
		at = BANK(COLL_CELLS_BANK + (block >> 10)) + ((block & 0x3FF) << 4);
		half = at[cell_index];
	}
	cell->x = key_x;
	cell->top = key_top;
	cell->half = half;
}
#endif

/* the half's angle: byte 0 the floor's, byte 1 the wall's */
static uint8_t angle_of(uint8_t which)
{
	return BANK(COLL_TABLES_BANK)[half * 6 + which];
}

/* The place of the pixel in the half's map (byte 2: the floor map, byte 4: the wall map), the tables bank mapped */
#ifdef __SDCC
static const uint8_t *map_at(uint8_t which) __naked
{
	(void)which;
	__asm
	ld	c, a
	ld	a, #COLL_TABLES_BANK
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ld	a, (_half)
	ld	l, a
	ld	h, #0x20            ; 0x8000 once doubled twice
	ld	e, a
	ld	d, #0
	add	hl, hl
	add	hl, de
	add	hl, hl              ; half * 6 + 0x8000
	ld	b, #0
	add	hl, bc
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	ld	hl, (_pixel)
	ld	h, #0x80
	add	hl, de
	ex	de, hl
	ret
	__endasm;
}

/* The next n pixels from p on, a stride apart: how many are left (the found one with them) at the first one with ground,
   its value in scan_value; 0: none has any. chk1 and chk3 look for a negative pixel, chk2 and chk4 for a positive one.
   ~50 cycles a pixel */
static uint8_t scan_value;
#define SCAN(name, stride, test) \
static uint8_t name(const uint8_t *p, uint16_t n) __naked \
{ \
	(void)p; (void)n; \
	__asm__("ld	b, e\n	ld	de, #" stride "\n00141$:\n	ld	a, (hl)\n	or	a, a\n" test \
	        "00142$:\n	add	hl, de\n	djnz	00141$\n	ld	a, b\n	ret\n" \
	        "00143$:\n	ld	(_scan_value), a\n	ld	a, b\n	ret\n"); \
}
SCAN(scan1, "-1", "	jp	M, 00143$\n")
SCAN(scan2, "1", "	jp	M, 00142$\n	jr	NZ, 00143$\n")
SCAN(scan3, "8", "	jp	M, 00143$\n")
SCAN(scan4, "-8", "	jp	M, 00142$\n	jr	NZ, 00143$\n")
#else
static const uint8_t *map_at(uint8_t which)
{
	const uint8_t *tables = BANK(COLL_TABLES_BANK), *def = tables + half * 6 + which;
	return tables + (def[0] | def[1] << 8) + pixel;
}

static uint8_t scan_value;
static uint8_t scan(const uint8_t *p, uint8_t n, int8_t stride, uint8_t negative)
{
	for (; n; n--, p += stride)
		if (*p && (*p >> 7) == negative)
		{
			scan_value = *p;
			return n;
		}
	return 0;
}
#define scan1(p, n) scan(p, n, -1, 1)
#define scan2(p, n) scan(p, n, 1, 0)
#define scan3(p, n) scan(p, n, 8, 1)
#define scan4(p, n) scan(p, n, -8, 0)
#endif

#define MAP_OFFSET(p) ((uint16_t)((p) - BANK(COLL_TABLES_BANK)))

PushBox push_boxes[PUSH_BOXES];
uint8_t push_count;
const int16_t *push_owner;

int16_t push_x, push_y;

#ifdef __SDCC
/* the side in A, X in DE, Y on the stack; ~75 cycles a box it is not in (the C below is the same) */
int16_t box_push(uint8_t side, int16_t at_x, int16_t at_y) __naked
{
	(void)side; (void)at_x; (void)at_y;
	__asm
	ld	c, a
	pop	hl
	ex	(sp), hl            ; HL = Y, the return address alone on the stack
	ld	a, (_push_x)
	ld	b, a
	ld	a, e
	sub	a, b
	ld	e, a
	ld	a, (_push_x + 1)
	ld	b, a
	ld	a, d
	sbc	a, b
	jp	NZ, 00159$          ; E = X from push_x
	ld	a, (_push_y)
	ld	b, a
	ld	a, l
	sub	a, b
	ld	d, a                ; D = Y from push_y
	ld	a, (_push_y + 1)
	ld	b, a
	ld	a, h
	sbc	a, b
	jp	NZ, 00159$
	ld	a, (_push_count)
	or	a, a
	jp	Z, 00159$
	ld	b, a
	ld	hl, #(_push_boxes + 2)
00151$:
	ld	a, (hl)             ; its sides
	and	a, c
	jr	Z, 00158$
	push	hl
	bit	0, c
	jr	NZ, 00152$
	bit	1, c
	jr	NZ, 00152$
	inc	hl                  ; a side: Y in bottom to top, then X from the edge
	ld	a, (hl)             ; left
	inc	hl
	bit	2, c
	jr	NZ, 00153$
	ld	a, (hl)             ; right
	sub	a, e
	jr	00154$
00153$:
	neg
	add	a, e
00154$:
	cp	a, #16
	jr	NC, 00157$
	push	af
	inc	hl
	ld	a, (hl)             ; top
	cp	a, d
	jr	C, 00156$
	inc	hl
	ld	a, d
	cp	a, (hl)             ; bottom
	jr	C, 00156$
	pop	af
	jr	00155$
00156$:
	pop	af
	jr	00157$
00152$:                             ; the top or the bottom: X in left to right, then Y from the edge
	inc	hl
	ld	a, e
	cp	a, (hl)             ; left
	jr	C, 00157$
	inc	hl
	ld	a, (hl)             ; right
	cp	a, e
	jr	C, 00157$
	inc	hl
	bit	0, c
	jr	Z, 00160$
	ld	a, (hl)             ; top
	sub	a, d
	jr	00161$
00160$:
	inc	hl
	ld	a, d
	sub	a, (hl)             ; bottom
00161$:
	cp	a, #16
	jr	NC, 00157$
00155$:                             ; found: A = the push less 1
	pop	hl
	dec	hl
	ld	d, (hl)
	dec	hl
	ld	e, (hl)
	ld	(_push_owner), de
	inc	a
	ld	e, a
	ld	d, #0
	ld	a, c
	and	a, #9
	ret	NZ                  ; the top, the right: up, to the right
	xor	a, a
	sub	a, e
	ld	e, a
	ld	d, #0xFF
	ret
00157$:
	pop	hl
00158$:
	ld	a, l
	add	a, #7
	ld	l, a
	jr	NC, 00162$
	inc	h
00162$:
	djnz	00151$
00159$:
	ld	de, #0
	ret
	__endasm;
}
#else
int16_t box_push(uint8_t side, int16_t at_x, int16_t at_y)
{
	const PushBox *box = push_boxes;
	uint8_t n, x, y, push;
	uint16_t d;

	d = at_x - push_x;
	if (d >= 256)
		return 0;
	x = (uint8_t)d;
	d = at_y - push_y;
	if (d >= 256)
		return 0;
	y = (uint8_t)d;
	for (n = push_count; n; n--, box++)
	{
		if (!(box->sides & side))
			continue;
		if (side < 4)
		{
			if (x < box->left || x > box->right)
				continue;
			push = side == 1 ? box->top - y : y - box->bottom;
		}
		else
		{
			if (y < box->bottom || y > box->top)
				continue;
			push = side == 4 ? x - box->left : box->right - x;
		}
		if (push >= 16)
			continue;
		push_owner = box->owner;
		push++;
		return side & 9 ? (int16_t)push : -(int16_t)push;      /* the top and the right: up, to the right */
	}
	return 0;
}
#endif

/* a probe that found nothing: the solid objects. The point is where the scan is less the pixels it has gone */
#define BOXES(side, angle, px, py) \
	if (push_count && (coll_push = box_push(side, px, py)) != 0) coll_angle = angle

/* A probe: tile by tile along its way, the pixels of the half's map from the point to the tile's edge (ROOM of them), for
   reach of them in all. A map's 7Fh is an empty tile's: none of it is looked at. dist is how far the scan has gone; the
   found pixel's value is the rest of the push. With nothing found, the solid objects, and the map address the scan ended
   at as the angle (spa's register has it still, and Plr_ProbeGround compares it) */
#define PROBE(BYTE, ROOM, SCAN_PIXELS, STRIDE, SIGN, AXIS, ANGLE) \
	uint8_t left = reach, room, found; \
	int8_t dist = 0; \
	const uint8_t *at; \
	for (;;) \
	{ \
		tile_at(x, y, plane); \
		at = map_at(BYTE); \
		room = (uint8_t)(ROOM) + 1; \
		if (*at == 0x7F) \
		{ \
			if (left <= room) \
				break; \
		} \
		else \
		{ \
			if (left < room) \
				room = left; \
			found = SCAN_PIXELS(at, room); \
			if (found) \
			{ \
				coll_push = (int8_t)(uint8_t)(scan_value + dist SIGN (uint8_t)(room - found)); \
				coll_angle = angle_of(ANGLE); \
				return; \
			} \
			if (left == room) \
			{ \
				at += (STRIDE) * (int8_t)(room - 1); \
				break; \
			} \
		} \
		left -= room; \
		dist = dist SIGN room; \
		AXIS = AXIS SIGN room; \
	} \
	coll_push = 0; \
	coll_angle = SPA_LOW((uint8_t)MAP_OFFSET(at))

/* BGCollChk1: scans the floor map left from the point for a wall (a negative pixel) */
void coll_near1(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach)
{
	PROBE(2, x & 7, scan1, -1, -, x, 0);
	BOXES(4, 0x40, x - dist, y);
}

/* BGCollChk2: scans the floor map right from the point for a wall (a positive pixel) */
void coll_near2(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach)
{
	PROBE(2, (uint8_t)~x & 7, scan2, 1, +, x, 0);
	BOXES(8, 0xC0, x - dist, y);
}

/* BGCollChk3: scans the wall map down from the point for a ceiling (a negative pixel) */
void coll_near3(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach)
{
	PROBE(4, y & 7, scan3, 8, -, y, 1);
	BOXES(2, 0x80, x, y - dist);
}

/* BGCollChk4: scans the wall map up from the point for a floor (a positive pixel), after the solid objects' tops */
void coll_near4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach)
{
	if (push_count && (coll_push = box_push(1, x, y)) != 0)
	{
		coll_angle = 0;
		return;
	}
	{
	PROBE(4, (uint8_t)~y & 7, scan4, -8, +, y, 1);
	}
}

/* coll_near1, 2 or 3 by side, from any bank: in asm because the bank is full (a wrapper in C each is as long as this) */
#ifdef __SDCC
void coll_side(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach, uint8_t side) __banked __naked
{
	(void)x; (void)y; (void)plane; (void)reach; (void)side;
	__asm
	ld	hl, #11                 ; (after __banked's own 5 bytes)
	add	hl, sp
	ld	a, (hl)
	dec	hl
	ld	d, (hl)
	dec	hl
	ld	e, (hl)                 ; plane, reach
	push	de
	ld	bc, #1$
	push	bc
	dec	hl
	ld	d, (hl)
	dec	hl
	ld	e, (hl)                 ; DE = y
	dec	hl
	ld	b, (hl)
	dec	hl
	ld	l, (hl)
	ld	h, b                    ; HL = x
	dec	a
	jp	Z, _coll_near1
	dec	a
	jp	Z, _coll_near2
	jp	_coll_near3
1$:
	ret
	__endasm;
}
#else
void coll_side(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach, uint8_t side)
{
	(side == 1 ? coll_near1 : side == 2 ? coll_near2 : coll_near3)(x, y, plane, reach);
}
#endif

void coll_chk4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked
{
	coll_near4(x, y, plane, reach);
}

/* factor * value / 256, rounded down, for a SineVals value (-100h to 100h): 8 by 16 bits (SDCC's 32-bit product took
   ~3,300 cycles, this ~600) */
#ifdef __SDCC
static uint8_t mul_low;
/* A * DE (value, factor: positive): its bits 8-23, the bits 0-7 in mul_low */
static uint16_t mul_high(uint8_t value, uint16_t factor) __naked
{
	(void)value; (void)factor;
	__asm
	ld	c, a                ; AHL = C * DE
	xor	a, a
	ld	h, a
	ld	l, a
	ld	b, #8
00131$:
	add	hl, hl
	rla
	rlc	c
	jr	NC, 00132$
	add	hl, de
	adc	a, #0
00132$:
	djnz	00131$
	ld	d, a
	ld	e, h
	ld	a, l
	ld	(_mul_low), a
	ret
	__endasm;
}

static int16_t scaled(int16_t value, int16_t factor)
{
	uint8_t negative = 0;
	uint16_t high, size = (uint16_t)factor;

	if (value < 0)
	{
		value = -value;
		negative = 1;
	}
	if (factor < 0)
	{
		size = (uint16_t)-factor;
		negative ^= 1;
	}
	if (value >> 8)                         /* 100h: 1 */
		return negative ? (int16_t)-size : (int16_t)size;
	high = mul_high((uint8_t)value, size);
	if (!negative)
		return (int16_t)high;
	if (mul_low)
		high++;
	return (int16_t)-high;
}
#else
static int16_t scaled(int16_t value, int16_t factor)
{
	return (int16_t)(((int32_t)value * factor) >> 8);
}
#endif

/* DoSineLookup: SineVals[angle] and SineVals[angle + 64] times the factor, the product's bits 8-23 */
void coll_sine(uint8_t angle, int16_t factor, int16_t *cosine, int16_t *sine) __banked
{
	const uint8_t *table = BANK(COLL_TABLES_BANK) + COLL_SINE + angle * 2;
	int16_t s = (int16_t)(table[0] | (table[1] << 8));
	int16_t c = (int16_t)(table[0x80] | (table[0x81] << 8));

	*cosine = scaled(c, factor);
	*sine = scaled(s, factor);
}

/* CalcAngle: the angle (0x100 the turn) of the vector (x, y), from AtanTable */
uint8_t coll_atan(int16_t x, int16_t y) __banked
{
	uint16_t small = x < 0 ? (uint16_t)-x : (uint16_t)x, large = y < 0 ? (uint16_t)-y : (uint16_t)y, swap;
	uint8_t angle = 0, steep = 1;

	if (large < small)
	{
		swap = small;
		small = large;
		large = swap;
		steep = 0;
	}
	if (large == 0)
		return 0;
	swap = 0x100;                               /* small * 0x100 / large, a bit at a time (a 32-bit division took ~12,000 cycles) */
	if (small != large)
	{
		swap = 1;
		do
		{
			small <<= 1;
			swap <<= 1;
			if (small >= large)
			{
				small -= large;
				swap |= 1;
			}
		}
		while (swap < 0x100);
		swap &= 0xFF;
	}
	angle = BANK(COLL_TABLES_BANK)[COLL_ATAN + swap];
	if (steep)
		angle = (uint8_t)(0x40 - angle);
	if (x < 0)
		angle = (uint8_t)(0x80 - angle);
	if (y < 0)
		angle = (uint8_t)-angle;
	return angle;
}
#endif
