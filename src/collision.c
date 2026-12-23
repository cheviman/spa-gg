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

#ifndef __SDCC
static uint8_t half;                                /* the tile's collision half (GetCollDataPtr's record) */
#endif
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
#if defined(__SDCC) && !defined(SPA)
__at(0xDD00) struct cell_kept cells[CELLS];         /* a page of its own, after level.c's variant_in (tools/build.py's GAME_PAGES) */
static uint8_t cell_slot;                           /* the low byte of one's address */
#else
static struct cell_kept cells[CELLS];
#endif
static uint8_t cell_index;                          /* the cell's place in its block: ((top >> 3) & 3) * 4 + ((x >> 3) & 3) */

/* The act's rows, its height and its cells' banks, for tile_at, and no cell kept from the act before */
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
static uint8_t probe_plane;
/* x in HL, y in DE, the plane in probe_plane (0 or 1); the half in A, and pixel; the C below is the same. ~330 cycles for a cell
   that is kept */
static void tile_at(void) __naked
{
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
	ld	hl, (_coll_top)     ; DE = top & ~7, top = COLL_SIZE_Y - 1 - y; + 1 on plane 2
	or	a, a
	sbc	hl, de
	ex	de, hl
	ld	a, (_probe_plane)
	ld	l, a
	ld	a, e
	and	a, #0xF8
	or	a, l
	ld	e, a
	and	a, #0x38            ; the slot of the cell: cells + (top bits 3-5 : x bits 3-4) * 8
	add	a, a
	add	a, a
	ld	l, a
	ld	a, c
	and	a, #0x18
	or	a, l
	ld	l, a
	ld	h, #0xDD            ; cells
	ld	a, (hl)             ; is it the cell kept there? its x, then its top and plane
	cp	a, c
	jr	NZ, 00001$
	inc	l
	ld	a, (hl)
	cp	a, b                ; (the high byte of x)
	jr	NZ, 00006$
	inc	l
	ld	a, (hl)
	cp	a, e                ; (top and plane)
	jr	NZ, 00007$
	inc	l
	ld	a, (hl)
	cp	a, d
	jr	NZ, 00005$
	inc	l                   ; it is: its half
	ld	a, (hl)
	ret
00005$:                             ; it is not: HL back to the first byte of the slot
	dec	l
00007$:
	dec	l
00006$:
	dec	l
00001$:
	ld	a, l
	ld	(_cell_slot), a     ; the slot is this cell now: x, top and plane; the half once found
	ld	(hl), c
	inc	l
	ld	(hl), b
	inc	l
	ld	(hl), e
	inc	l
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
	ld	a, e                ; (A = row, 8 bits: D << 3 and the top 3 bits of E)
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
	ld	hl, #_coll_height   ; past the last row of the act: half 0 too
	cp	a, (hl)
	jr	C, 00003$
00002$:
	xor	a, a
	jp	00008$
00003$:
	ld	l, a                ; HL = row
	ld	h, #0
	push	de                  ; (top and plane, for the plane)
	push	hl
	add	hl, hl
	ld	de, #_map_row_at
	add	hl, de
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = the row of the map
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
	ex	de, hl              ; DE = the place of the block in the map
	pop	hl
	ld	bc, #_map_row_bank  ; the bank of the row of the map, into slot 2
	add	hl, bc
	ld	a, (hl)
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ex	de, hl              ; HL = the place of the block in the map
	pop	bc                  ; C: bit 0 the plane
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = the block: bits 0-7 of its index; bit 8 and its bank
	ld	a, d                ; the bank of the block, into slot 2: the first one of the blocks + D >> 1
	srl	a
	ld	hl, #_blocks_bank
	add	a, (hl)
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ld	a, d                ; HL = 0xB800 + index * 4 + plane * 2
	and	a, #1
	ld	h, a
	ld	l, e
	add	hl, hl
	add	hl, hl
	ld	a, h
	add	a, #0xB8
	ld	h, a
	ld	a, (_coll_cells_bank) ; A = the bank of the cells of the plane
	bit	0, c
	jr	Z, 00004$
	set	1, l
	ld	a, (_coll_cells_bank + 1)
00004$:
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = its 16 cells
	ld	(_ROM_bank_to_be_mapped_on_slot2), a ; A = the half: the byte at DE + cell_index
	ld	a, (_cell_index)
	or	a, e
	ld	e, a
	ld	a, (de)
00008$:
	ld	b, a                ; the half into the slot, for the next time, and in A
	ld	a, (_cell_slot)
	add	a, #4
	ld	l, a
	ld	h, #0xDD
	ld	(hl), b
	ld	a, b
	ret
	__endasm;
}
#else
/* the same in C: it leaves the half in half, and pixel */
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

#ifndef __SDCC
/* the half's angle: byte 0 the floor's, byte 1 the wall's */
static uint8_t angle_of(uint8_t which)
{
	return BANK(COLL_TABLES_BANK)[half * 6 + which];
}

/* The place of the pixel in the half's map (byte 2: the floor map, byte 4: the wall map), the tables bank mapped */
static const uint8_t *map_at(uint8_t which)
{
	const uint8_t *tables = BANK(COLL_TABLES_BANK), *def = tables + half * 6 + which;
	return tables + (def[0] | def[1] << 8) + pixel;
}

static uint8_t scan_value;
/* A probe's pixels, n of them from p on, stride apart: the first that is not 0 and has the sign sought (negative 1: 80h to FFh). It
   leaves its value in scan_value and returns the pixels left, that one with them; 0: none */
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

#define MAP_OFFSET(p) ((uint16_t)((p) - BANK(COLL_TABLES_BANK)))
#endif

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
	ld	c, a                ; C = the side, to the end
	pop	hl
	ex	(sp), hl            ; HL = Y, the return address alone on the stack
	ld	a, (_push_x)        ; X less push_x (E), then Y less push_y (D): over a byte, he is by no box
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
	ld	a, (_push_count)    ; B = the boxes left to look at
	or	a, a
	jp	Z, 00159$
	ld	b, a
	ld	hl, #(_push_boxes + 2) ; HL = the sides of the box, after its owner
00151$:
	ld	a, (hl)             ; its sides
	and	a, c
	jr	Z, 00158$
	push	hl                  ; it has the side: the push from it in A, as each side says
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
	ld	d, (hl)             ; DE = its owner, the 2 bytes before its sides
	dec	hl
	ld	e, (hl)
	ld	(_push_owner), de
	inc	a                   ; DE = the push, 1 to 16
	ld	e, a
	ld	d, #0
	ld	a, c
	and	a, #9
	ret	NZ                  ; the top, the right: up, to the right
	xor	a, a                ; the bottom, the left: down, to the left: DE = less the push
	sub	a, e
	ld	e, a
	ld	d, #0xFF
	ret
00157$:                             ; not in this box: the next one, 7 bytes on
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
	ld	de, #0              ; in none
	ret
	__endasm;
}
#else
/* the same in C */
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

#ifdef __SDCC
static uint16_t probe_x, probe_y;                   /* the point, which goes on by the tiles */
static uint8_t probe_left;                          /* the pixels still to look at */
static int8_t probe_dist;                           /* how far it has gone */

/* The probes in assembly (the C below is the same, and says what they do): x in HL, y in DE, the plane and the reach on the
   stack, which they pop. BYTE: where the half has its map's offset (2 the floor's, 4 the wall's); ROOM: from the pixel in A, the pixels to
   the tile's edge; STRIDE and TEST: the scan (jumps to 00005$ at the pixel, to 00004$ when it is none); GO: A = the way gone, on by C
   pixels; AXIS and AXIS_GO: the coordinate it goes along, on by BC; ANGLE: the half's byte with the angle; NOTHING: what follows the scan
   that found none.
   Its labels: 00002$ a tile (its half, the pixel's place in the map in HL, C = the pixels to look at in it), 00009$ a pixel (HL its
   place, B the ones left), 00006$ on to the next tile, 00007$ nothing in all the reach, 00005$ found: the pixel's value and the way gone
   are the push.
   ~2,000 cycles a call in play, tile_at with them */
#define PROBE(BYTE, ROOM, STRIDE, TEST, GO, AXIS, AXIS_GO, ANGLE, NOTHING) \
	__asm__("	ld	(_probe_x), hl\n	ld	(_probe_y), de\n	pop	hl\n	pop	bc\n	push	hl\n" \
	        "	ld	a, c\n	or	a, a\n	jr	Z, 00001$\n	ld	a, #1\n00001$:\n	ld	(_probe_plane), a\n" \
	        "	ld	a, b\n	ld	(_probe_left), a\n	xor	a, a\n	ld	(_probe_dist), a\n" \
	        "00002$:\n	ld	hl, (_probe_x)\n	ld	de, (_probe_y)\n	call	_tile_at\n" \
	        "	ld	e, a\n	ld	d, #0\n	ld	l, a\n	ld	h, #0x20\n	add	hl, hl\n	add	hl, de\n	add	hl, hl\n"    /* 0x8000 + half * 6 */ \
	        "	ld	a, #" COLL_TABLES_TEXT "\n	ld	(_ROM_bank_to_be_mapped_on_slot2), a\n" \
	        "	ld	c, #" BYTE "\n	ld	b, d\n	add	hl, bc\n	push	hl\n	ld	e, (hl)\n	inc	hl\n	ld	d, (hl)\n" \
	        "	ld	a, (_pixel)\n	ld	l, a\n	ld	h, #0x80\n	add	hl, de\n" \
	        ROOM "	inc	a\n	ld	c, a\n" \
	        "	ld	a, (hl)\n	cp	a, #0x7F\n	jr	NZ, 00003$\n" \
	        "	ld	a, (_probe_left)\n	sub	a, c\n	jr	C, 00007$\n	jr	Z, 00007$\n	jp	00006$\n" \
	        "00003$:\n	ld	a, (_probe_left)\n	cp	a, c\n	jr	NC, 00008$\n	ld	c, a\n" \
	        "00008$:\n	ld	b, c\n	ld	de, #" STRIDE "\n00009$:\n	ld	a, (hl)\n	or	a, a\n" TEST \
	        "00004$:\n	add	hl, de\n	djnz	00009$\n" \
	        "	ld	a, (_probe_left)\n	sub	a, c\n	jp	NZ, 00006$\n	sbc	hl, de\n" \
	        "00007$:\n	pop	de\n	ld	a, l\n	add	a, #" SPA_LOW_TEXT "\n	ld	(_coll_angle), a\n	ld	hl, #0\n	ld	(_coll_push), hl\n" NOTHING \
	        "00006$:\n	ld	(_probe_left), a\n	pop	hl\n	ld	a, (_probe_dist)\n" GO "	ld	(_probe_dist), a\n" \
	        "	ld	hl, (" AXIS ")\n	ld	b, #0\n" AXIS_GO "	ld	(" AXIS "), hl\n	jp	00002$\n" \
	        "00005$:\n	ld	e, a\n	ld	a, c\n	sub	a, b\n	ld	c, a\n	ld	a, (_probe_dist)\n" GO "	add	a, e\n" \
	        "	ld	l, a\n	rlca\n	sbc	a, a\n	ld	h, a\n	ld	(_coll_push), hl\n" \
	        "	pop	hl\n	ld	de, #(" ANGLE " - " BYTE ")\n	add	hl, de\n	ld	a, (hl)\n	ld	(_coll_angle), a\n	ret\n")
#define TEXT_OF(n) #n
#define TEXT(n) TEXT_OF(n)
#define COLL_TABLES_TEXT TEXT(COLL_TABLES_BANK)
#define SPA_LOW_TEXT "(0xAA - " TEXT(COLL_MAPS) " & 0xFF)"   /* SPA_LOW */
/* the solid objects, once a scan has found none: the point is where it is less the way gone */
#define BOXES(side, angle, AXIS) \
	"	ld	a, (_push_count)\n	or	a, a\n	ret	Z\n	ld	a, (_probe_dist)\n	ld	e, a\n	rlca\n	sbc	a, a\n	ld	d, a\n" \
	"	ld	hl, (" AXIS ")\n	or	a, a\n	sbc	hl, de\n	ld	(" AXIS "), hl\n	ld	hl, (_probe_y)\n	push	hl\n	ld	de, (_probe_x)\n" \
	"	ld	a, #" side "\n	call	_box_push\n	ld	(_coll_push), de\n	ld	a, d\n	or	a, e\n	ret	Z\n	ld	a, #" angle "\n	ld	(_coll_angle), a\n	ret\n"
#define BY_COLUMN "	ld	a, (_pixel)\n	and	a, #7\n"
#define BY_ROW "	ld	a, (_pixel)\n	rrca\n	rrca\n	rrca\n	and	a, #7\n"
#define FROM_THE_OTHER "	xor	a, #7\n"
#define NEGATIVE "	jp	M, 00005$\n"
#define POSITIVE "	jp	M, 00004$\n	jr	NZ, 00005$\n"
#define LESS "	sub	a, c\n"
#define MORE "	add	a, c\n"
#define LESS_16 "	or	a, a\n	sbc	hl, bc\n"
#define MORE_16 "	add	hl, bc\n"

/* BGCollChk1: scans the floor map left from the point for a wall (a negative pixel) */
void coll_near1(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __naked
{
	(void)x; (void)y; (void)plane; (void)reach;
	PROBE("2", BY_COLUMN, "-1", NEGATIVE, LESS, "_probe_x", LESS_16, "0", BOXES("4", "0x40", "_probe_x"));
}

/* BGCollChk2: scans the floor map right from the point for a wall (a positive pixel) */
void coll_near2(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __naked
{
	(void)x; (void)y; (void)plane; (void)reach;
	PROBE("2", BY_COLUMN FROM_THE_OTHER, "1", POSITIVE, MORE, "_probe_x", MORE_16, "0", BOXES("8", "0xC0", "_probe_x"));
}

/* BGCollChk3: scans the wall map down from the point for a ceiling (a negative pixel) */
void coll_near3(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __naked
{
	(void)x; (void)y; (void)plane; (void)reach;
	PROBE("4", BY_ROW FROM_THE_OTHER, "8", NEGATIVE, LESS, "_probe_y", LESS_16, "1", BOXES("2", "0x80", "_probe_y"));
}

/* coll_near4 without the solid objects: the level's floor only */
static void near4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __naked
{
	(void)x; (void)y; (void)plane; (void)reach;
	PROBE("4", BY_ROW, "-8", POSITIVE, MORE, "_probe_y", MORE_16, "1", "	ret\n");
}

/* BGCollChk4: scans the wall map up from the point for a floor (a positive pixel), after the solid objects' tops */
void coll_near4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __naked
{
	(void)x; (void)y; (void)plane; (void)reach;
	__asm
	ld	a, (_push_count)    ; no solid object by him: only the level, which returns to the caller
	or	a, a
	jp	Z, _near4
	push	hl                  ; x and y kept, and y once more for box_push, which takes it off the stack
	push	de
	push	de
	ex	de, hl              ; the tops: the side 1 in A, x in DE
	ld	a, #1
	call	_box_push
	ld	(_coll_push), de    ; DE = the push, 0: on no top, the level then
	ld	a, d
	or	a, e
	pop	de
	pop	hl
	jp	Z, _near4
	xor	a, a                ; on a top: flat ground
	ld	(_coll_angle), a
	pop	hl                  ; the return address, and the plane and the reach off the stack
	pop	bc
	jp	(hl)
	__endasm;
}
#else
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
#endif

#ifdef __SDCC
/* coll_near1, 2 or 3 by side, from any bank: in asm because the bank is full (a wrapper in C each is as long as this) */
void coll_side(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach, uint8_t side) __banked __naked
{
	(void)x; (void)y; (void)plane; (void)reach; (void)side;
	__asm
	ld	hl, #11                 ; (after the 5 bytes of __banked)
	add	hl, sp
	ld	a, (hl)             ; A = side, the last argument; the ones before it downwards
	dec	hl
	ld	d, (hl)
	dec	hl
	ld	e, (hl)                 ; plane, reach
	push	de
	ld	bc, #1$             ; the probe takes plane and reach off the stack, and comes back to the ret below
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
	dec	a                   ; side 1, 2 or 3
	jp	Z, _coll_near1
	dec	a
	jp	Z, _coll_near2
	jp	_coll_near3
1$:
	ret
	__endasm;
}
#else
/* the same in C */
void coll_side(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach, uint8_t side)
{
	(side == 1 ? coll_near1 : side == 2 ? coll_near2 : coll_near3)(x, y, plane, reach);
}
#endif

/* coll_near4 for the other banks' code */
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
00131$:                             ; for each bit of C, the top one first: AHL twice, and DE more if it is 1
	add	hl, hl
	rla
	rlc	c
	jr	NC, 00132$
	add	hl, de
	adc	a, #0
00132$:
	djnz	00131$
	ld	d, a                ; DE = bits 8-23, L = bits 0-7
	ld	e, h
	ld	a, l
	ld	(_mul_low), a
	ret
	__endasm;
}

/* mul_high without the signs, then the result's: a negative product with bits under the 8th is rounded down, 1 further from 0 */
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
/* the same in C */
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

#ifdef __SDCC
/* small * 0x100 / large, small under large: coll_atan's division in assembly */
static uint8_t ratio(uint16_t small, uint16_t large) __naked
{
	(void)small;
	(void)large;
	__asm
	ld	bc, #0x0800         ; B = the 8 bits to find, C = the ones found
1$:
	add	hl, hl              ; what is left (HL) twice; the bit is 1 if the divisor (DE) fits in it
	or	a, a
	sbc	hl, de
	jr	NC, 2$
	add	hl, de              ; it does not: put back
2$:
	ccf                         ; the bit, from the carry into C
	rl	c
	djnz	1$
	ld	a, c
	ret
	__endasm;
}
#endif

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
#ifdef __SDCC
		swap = ratio(small, large);
#else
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
#endif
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
