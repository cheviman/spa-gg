/* spa-gg: the level's collision, ported from spa's player_collision.c (BGCollChk1-4, GetCollDataPtr) and
   level.c (GetPosY_Invert, GetLevelTileXY, GetCollValue), over tools/pack_collision.py's banks:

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

/* Each block row's place in the planes' banks (the bank past the plane's first, the offset): coll_start's */
static uint8_t row_bank[COLL_HEIGHT];
static uint16_t row_at[COLL_HEIGHT];
/* The 8x8 cell tile_at found last: x & ~7, top & ~7 (little-endian words) and the plane; the plane 0xFF none */
static uint8_t cell_cache[5];
static uint8_t cell_index;                          /* the cell's place in its block: ((top >> 3) & 3) * 4 + ((x >> 3) & 3) */

void coll_start(void) __banked
{
	uint8_t row;

	for (row = 0; row < COLL_HEIGHT; row++)
	{
		row_bank[row] = row / COLL_ROWS_PER_BANK;
		row_at[row] = (uint16_t)(row % COLL_ROWS_PER_BANK) * (COLL_WIDTH * 2);
	}
	cell_cache[4] = 0xFF;
}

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
	ld	a, #<(COLL_SIZE_Y - 1)   ; DE = top & ~7, top = COLL_SIZE_Y - 1 - y
	sub	a, e
	ld	e, a
	ld	a, #>(COLL_SIZE_Y - 1)
	sbc	a, d
	ld	d, a
	ld	a, e
	and	a, #0xF8
	ld	e, a
	ld	hl, #_cell_cache    ; the cell of the last call?
	ld	a, c
	cp	a, (hl)
	jr	NZ, 00001$
	inc	hl
	ld	a, b
	cp	a, (hl)
	jr	NZ, 00001$
	inc	hl
	ld	a, e
	cp	a, (hl)
	jr	NZ, 00001$
	inc	hl
	ld	a, d
	cp	a, (hl)
	jr	NZ, 00001$
	inc	hl
	push	hl
	ld	hl, #4
	add	hl, sp
	ld	a, (hl)
	pop	hl
	cp	a, (hl)
	jr	NZ, 00001$
	pop	hl
	inc	sp
	jp	(hl)
00001$:
	ld	hl, #_cell_cache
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
	cp	a, #COLL_HEIGHT
	jr	C, 00003$
00002$:
	xor	a, a
	ld	(_half), a
	pop	hl
	inc	sp
	jp	(hl)
00003$:
	ld	l, a
	ld	h, #0
	push	hl
	add	hl, hl
	ld	de, #_row_at
	add	hl, de
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = row_at[row]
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
	set	7, h                ; in slot 2
	ex	de, hl
	pop	hl
	ld	bc, #_row_bank
	add	hl, bc
	ld	a, (hl)
	ld	hl, #2              ; the plane, again (the cache keeps it too)
	add	hl, sp
	ld	c, (hl)
	add	a, #COLL_PLANE1_BANK
	inc	c
	dec	c
	jr	Z, 00004$
	add	a, #(COLL_PLANE2_BANK - COLL_PLANE1_BANK)
00004$:
	ld	b, a                ; the plane, kept in the cache
	ld	a, c
	ld	(_cell_cache + 4), a
	ld	a, b
	ex	de, hl
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ld	e, (hl)
	inc	hl
	ld	d, (hl)             ; DE = the block
	ld	a, d                ; the cells bank: + block >> 10
	rrca
	rrca
	and	a, #0x3F
	add	a, #COLL_CELLS_BANK
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	ld	a, d                ; HL = 0x8000 + (block & 0x3FF) * 16 + cell_index
	and	a, #3
	ld	h, a
	ld	l, e
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	set	7, h
	ld	a, (_cell_index)
	or	a, l
	ld	l, a
	ld	a, (hl)
	ld	(_half), a
	pop	hl
	inc	sp
	jp	(hl)
	__endasm;
}
#else
void tile_at(uint16_t x, uint16_t y, uint8_t plane)
{
	uint16_t top = (uint16_t)(COLL_SIZE_Y - 1 - y);    /* GetPosY_Invert */
	uint16_t row, block, cx = x & ~7u, ct = top & ~7u;
	const uint8_t *at;

	pixel = (uint8_t)((((uint8_t)~y & 7) << 3) | (x & 7));
	if (cell_cache[0] == (uint8_t)cx && cell_cache[1] == (uint8_t)(cx >> 8) && cell_cache[2] == (uint8_t)ct
	    && cell_cache[3] == (uint8_t)(ct >> 8) && cell_cache[4] == plane)
		return;
	cell_cache[0] = (uint8_t)cx;
	cell_cache[1] = (uint8_t)(cx >> 8);
	cell_cache[2] = (uint8_t)ct;
	cell_cache[3] = (uint8_t)(ct >> 8);
	cell_cache[4] = plane;
	cell_index = (uint8_t)(((top >> 1) & 0x0C) | ((x >> 3) & 3));
	row = top >> 5;
	if (row >= COLL_HEIGHT)
	{
		half = 0;
		return;
	}
	at = BANK((plane ? COLL_PLANE2_BANK : COLL_PLANE1_BANK) + row_bank[row]) + row_at[row] + ((x >> 5) << 1);
	block = at[0] | (at[1] << 8);
	at = BANK(COLL_CELLS_BANK + (block >> 10)) + ((block & 0x3FF) << 4);
	half = at[cell_index];
}
#endif

/* The half's map (byte 2: the floor map, byte 4: the wall map), as an offset in the tables bank */
uint16_t map_of(uint8_t which)
{
	const uint8_t *def = BANK(COLL_TABLES_BANK) + half * 6 + which;
	return def[0] | (def[1] << 8);
}

uint8_t angle_of(uint8_t which)
{
	return BANK(COLL_TABLES_BANK)[half * 6 + which];
}

#define MAP(offset) (BANK(COLL_TABLES_BANK)[offset])

/* BGCollChk1: scans the floor map left from the point for a wall (a negative pixel) */
void coll_chk1(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked
{
	uint8_t dist = 0, left = reach, old, step, column, value;
	uint16_t at;

	for (;;)
	{
		tile_at(x, y, plane);
		at = map_of(2) + pixel;
		column = x & 7;
		if (MAP(at) == 0x7F)
		{
			step = column + 1;
			old = left;
			left = old - step;
			if ((int8_t)old <= (int8_t)step)
				break;
			dist -= step;
			x -= step;
			continue;
		}
		do
		{
			value = MAP(at);
			if ((int8_t)value < 0)
			{
				coll_push = (int8_t)(uint8_t)(value + dist);
				coll_angle = angle_of(0);
				return;
			}
			old = left--;
			if (old == 1)
			{
				coll_push = 0;
				coll_angle = SPA_LOW(at);
				return;
			}
			x--;
			dist--;
			at--;
		} while ((int8_t)--column >= 0);
	}
	coll_push = 0;
	coll_angle = SPA_LOW(at);
}

/* BGCollChk2: scans the floor map right from the point for a wall (a positive pixel) */
void coll_chk2(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked
{
	uint8_t dist = 0, left = reach, old, step, column, value;
	uint16_t at;

	for (;;)
	{
		tile_at(x, y, plane);
		at = map_of(2) + pixel;
		column = (uint8_t)~x & 7;
		if (MAP(at) == 0x7F)
		{
			step = column + 1;
			old = left;
			left = old - step;
			if ((int8_t)old <= (int8_t)step)
				break;
			dist += step;
			x += step;
			continue;
		}
		do
		{
			value = MAP(at);
			at++;
			if ((int8_t)value > 0)
			{
				coll_push = (int8_t)(uint8_t)(value + dist);
				coll_angle = angle_of(0);
				return;
			}
			old = left--;
			if (old == 1)
			{
				coll_push = 0;
				coll_angle = SPA_LOW(at);
				return;
			}
			x++;
			dist++;
		} while ((int8_t)--column >= 0);
	}
	coll_push = 0;
	coll_angle = SPA_LOW(at);
}

/* BGCollChk3: scans the wall map down from the point for a ceiling (a negative pixel) */
void coll_chk3(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked
{
	uint8_t dist = 0, left = reach, old, step, row, value;
	uint16_t at;

	for (;;)
	{
		tile_at(x, y, plane);
		at = map_of(4) + pixel;
		row = y & 7;
		if (MAP(at) == 0x7F)
		{
			step = row + 1;
			old = left;
			left = old - step;
			if ((int8_t)old <= (int8_t)step)
				break;
			dist -= step;
			y -= step;
			continue;
		}
		do
		{
			value = MAP(at);
			if ((int8_t)value < 0)
			{
				coll_push = (int8_t)(uint8_t)(value + dist);
				coll_angle = angle_of(1);
				return;
			}
			old = left--;
			if (old == 1)
			{
				coll_push = 0;
				coll_angle = SPA_LOW(at);
				return;
			}
			y--;
			dist--;
			at += 8;
		} while ((int8_t)--row >= 0);
	}
	coll_push = 0;
	coll_angle = SPA_LOW(at);
}

/* BGCollChk4: scans the wall map up from the point for a floor (a positive pixel); spa looks at the solid
   objects' tops first (ChkPushHbTop), which the port does not have yet */
void coll_chk4(uint16_t x, uint16_t y, uint8_t plane, uint8_t reach) __banked
{
	uint8_t dist = 0, left = reach, old, step, row, value;
	uint16_t at;

	for (;;)
	{
		tile_at(x, y, plane);
		at = map_of(4) + pixel;
		row = (uint8_t)~y & 7;
		if (MAP(at) == 0x7F)
		{
			step = row + 1;
			old = left;
			left = old - step;
			if ((int8_t)old <= (int8_t)step)
				break;
			dist += step;
			y += step;
			continue;
		}
		do
		{
			value = MAP(at);
			if ((int8_t)value > 0)
			{
				coll_push = (int8_t)(uint8_t)(value + dist);
				coll_angle = angle_of(1);
				return;
			}
			old = left--;
			if (old == 1)
			{
				coll_push = 0;
				coll_angle = SPA_LOW(at);
				return;
			}
			y++;
			dist++;
			at -= 8;
		} while ((int8_t)--row >= 0);
	}
	coll_push = 0;
	coll_angle = SPA_LOW(at);
}

/* DoSineLookup: SineVals[angle] and SineVals[angle + 64] times the factor, the product's bits 8-23 */
void coll_sine(uint8_t angle, int16_t factor, int16_t *cosine, int16_t *sine) __banked
{
	const uint8_t *table = BANK(COLL_TABLES_BANK) + COLL_SINE + angle * 2;
	int16_t s = (int16_t)(table[0] | (table[1] << 8));
	int16_t c = (int16_t)(table[0x80] | (table[0x81] << 8));

	*cosine = (int16_t)(((int32_t)c * factor) >> 8);
	*sine = (int16_t)(((int32_t)s * factor) >> 8);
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
	angle = BANK(COLL_TABLES_BANK)[COLL_ATAN + (uint16_t)(((uint32_t)small << 8) / large)];
	if (steep)
		angle = (uint8_t)(0x40 - angle);
	if (x < 0)
		angle = (uint8_t)(0x80 - angle);
	if (y < 0)
		angle = (uint8_t)-angle;
	return angle;
}
