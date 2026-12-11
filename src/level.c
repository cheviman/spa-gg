/* spa-gg: an act on the screen (plan stage 2). The act (tools/convert.py, banked by tools/pack.py) is a map of
   32x32 blocks of 4x4 cells; a cell is 2 bytes: bits 0-11 the act's tile, 12 H flip, 13 V flip, 14 line,
   15 priority. The screen shows a window of 21x19 cells of it (160x144 and a cell more each way while it scrolls by
   pixels), kept in the name table at the cells' places modulo 32x28, so that only the column and the row the camera
   brings in are written. The act's tiles (99-627) do not all fit in VRAM's 448: the tile cache keeps those of the
   window's cells, each in a slot with the count of the window's cells that show it, and frees the slot when the
   count goes to 0; shown[] keeps the slot of each name table cell, so that a cell going out of the window is given
   back without reading the act again.

   What is done for each cell is Z80 assembly (the C of 3ab5b6b took ~2,500 cycles a cell, SDCC's code for arrays
   of 16 bits): level_column_run and level_row_run bring the cells of one block, level_give_column and
   level_give_row give back a column or a row, level_flush_cells writes the name table. The C walks the map a block
   at a time, with the map's rows' banks and places counted once in level_start (no division in a step).

   level_scroll() runs in the step and queues what VRAM has to change; level_flush() sends it in VBLANK, the tiles
   first, then the name table, then the scroll registers. The functions are not static, so that
   tools/profile_rom.py sees them in the .noi. */
#define TARGET_GG
#include "SMSlib.h"
#include "level.h"
#include "level_data.h"

#define SLOTS 448
#define NONE 0xFFFF
#define WINDOW_W 21
#define WINDOW_H 19
#define QUEUE_CELLS (WINDOW_W + WINDOW_H)
#define ROW_BYTES (LEVEL_WIDTH * 2)
#define BANK ((const unsigned char *)0x8000)

unsigned int camera_x, camera_y;
unsigned int shown_x, shown_y;                 /* the camera the scroll registers show, set in VBLANK */
unsigned int cache_resident, cache_most, cache_uploads, cache_full;

/* the cache and the queues (not static: the assembly names them) */
unsigned int slot_of[LEVEL_TILES];              /* the act's tile -> its slot, or NONE */
unsigned int tile_in[SLOTS];                    /* a slot -> the act's tile it holds */
unsigned int users[SLOTS];                      /* the window's cells that show the slot (up to 399: 16 bits) */
unsigned int free_slots[SLOTS];
unsigned int free_count;
unsigned int shown[32 * 28];                    /* the slot each name table cell shows */
unsigned char tile_queue[QUEUE_CELLS * 4];      /* the tiles' queue: the act's tile, its slot (2 bytes each) */
unsigned char *tile_queue_end;
unsigned char tiles_bank;                       /* LEVEL_TILES_BANK, for the assembly */
static unsigned char scroll_x, scroll_y;        /* the scroll registers for the camera, set in the step */
unsigned char queue_cells[QUEUE_CELLS * 4];      /* the name table's queue: place, entry (2 bytes each) */
unsigned char *queue_end;
unsigned char run_count;                        /* the cells of a run (level_column_run, level_row_run) */
unsigned int run_place;                         /* the name table place of the run's next cell */
unsigned int run_entry, run_tile, run_slot_at;  /* the assembly's own */

static unsigned int window_x, window_y;         /* the window's top left cell */
static unsigned int window_place_y;             /* (window_y % 28) * 32 */
static unsigned char map_row_bank[LEVEL_HEIGHT];
static const unsigned char *map_row_at[LEVEL_HEIGHT];

void level_column_run(const unsigned char *cells) __naked;
void level_row_run(const unsigned char *cells) __naked;
void level_give_column(unsigned int place) __naked;
void level_give_row(unsigned int place) __naked;
void level_flush_cells(void) __naked;
void level_flush_tiles(void) __naked;

/* The cells of a run, in the mapped bank: HL the first, 8 bytes apart (a block's column) or 2 (a block's row) */
void level_column_run(const unsigned char *cells) __naked
{
	(void)cells;
	__asm
		ld	bc, (_run_place)
		ld	a, (_run_count)
	00101$:
		push	af
		push	hl
		call	bring_cell
		pop	hl
		ld	de, #8
		add	hl, de
		; the place a row down, modulo 28 rows (896 = 0x380)
		ld	a, c
		add	a, #32
		ld	c, a
		jr	NC, 00102$
		inc	b
	00102$:
		ld	a, b
		cp	a, #3
		jr	C, 00103$
		ld	a, c
		cp	a, #0x80
		jr	C, 00103$
		sub	a, #0x80
		ld	c, a
		ld	b, #0
	00103$:
		pop	af
		dec	a
		jr	NZ, 00101$
		ld	(_run_place), bc
		ret

	; bring_cell: HL the 2 bytes of the cell (mapped), BC its name table place; keeps BC
	bring_cell:
		ld	a, (hl)
		inc	hl
		ld	h, (hl)
		ld	l, a
		ld	a, h
		ld	(_run_entry + 1), a
		and	a, #0x0F
		ld	h, a
		add	hl, hl
		ld	de, #_slot_of
		add	hl, de
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		ld	a, d
		inc	a
		jp	Z, 00220$
	00210$:
		; DE the slot: one more cell shows it
		ld	hl, #_users
		add	hl, de
		add	hl, de
		inc	(hl)
		jr	NZ, 00211$
		inc	hl
		inc	(hl)
	00211$:
		; shown[place] = slot
		ld	h, b
		ld	l, c
		add	hl, hl
		push	de
		ld	de, #_shown
		add	hl, de
		pop	de
		ld	(hl), e
		inc	hl
		ld	(hl), d
		; the name table entry: the slot, and the act bits 12-15 as the VDP bits 9-12
		ld	a, (_run_entry + 1)
		rrca
		rrca
		rrca
		and	a, #0x1E
		or	a, d
		ld	d, a
		; queued: the place and the entry
		ld	hl, (_queue_end)
		ld	(hl), c
		inc	hl
		ld	(hl), b
		inc	hl
		ld	(hl), e
		inc	hl
		ld	(hl), d
		inc	hl
		ld	(_queue_end), hl
		ret

	00220$:
		; not in VRAM: HL - 1 is slot_of[tile]
		dec	hl
		ld	(_run_slot_at), hl
		push	bc
		ld	de, #_slot_of
		or	a, a
		sbc	hl, de
		srl	h
		rr	l
		ld	(_run_tile), hl
		pop	bc
		ld	hl, (_free_count)
		ld	a, h
		or	a, l
		jr	NZ, 00201$
		ld	hl, (_cache_full)
		inc	hl
		ld	(_cache_full), hl
		ld	de, #0
		jp	00210$
	00201$:
		dec	hl
		ld	(_free_count), hl
		add	hl, hl
		ld	de, #_free_slots
		add	hl, de
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		ld	hl, (_run_slot_at)
		ld	(hl), e
		inc	hl
		ld	(hl), d
		push	bc
		ld	bc, (_run_tile)
		ld	hl, #_tile_in
		add	hl, de
		add	hl, de
		ld	(hl), c
		inc	hl
		ld	(hl), b
		; queued: the tile and its slot
		ld	hl, (_tile_queue_end)
		ld	(hl), c
		inc	hl
		ld	(hl), b
		inc	hl
		ld	(hl), e
		inc	hl
		ld	(hl), d
		inc	hl
		ld	(_tile_queue_end), hl
		pop	bc
		ld	hl, (_cache_uploads)
		inc	hl
		ld	(_cache_uploads), hl
		ld	hl, (_cache_resident)
		inc	hl
		ld	(_cache_resident), hl
		push	de
		ld	de, (_cache_most)
		or	a, a
		sbc	hl, de
		jr	C, 00202$
		jr	Z, 00202$
		ld	hl, (_cache_resident)
		ld	(_cache_most), hl
	00202$:
		pop	de
		jp	00210$
	__endasm;
}

void level_row_run(const unsigned char *cells) __naked
{
	(void)cells;
	__asm
		ld	bc, (_run_place)
		ld	a, (_run_count)
	00401$:
		push	af
		push	hl
		call	bring_cell
		pop	hl
		inc	hl
		inc	hl
		; the place a column right, modulo 32 columns
		ld	a, c
		and	a, #0xE0
		ld	d, a
		ld	a, c
		inc	a
		and	a, #0x1F
		or	a, d
		ld	c, a
		pop	af
		dec	a
		jr	NZ, 00401$
		ld	(_run_place), bc
		ret
	__endasm;
}

/* give_cell: BC a name table place going out of the window: its slot's count less one, freed at 0; keeps BC */
void level_give_column(unsigned int place) __naked
{
	(void)place;
	__asm
		ld	b, h
		ld	c, l
		ld	a, #19
	00701$:
		push	af
		call	give_cell
		ld	a, c
		add	a, #32
		ld	c, a
		jr	NC, 00702$
		inc	b
	00702$:
		ld	a, b
		cp	a, #3
		jr	C, 00703$
		ld	a, c
		cp	a, #0x80
		jr	C, 00703$
		sub	a, #0x80
		ld	c, a
		ld	b, #0
	00703$:
		pop	af
		dec	a
		jr	NZ, 00701$
		ret

	give_cell:
		ld	h, b
		ld	l, c
		add	hl, hl
		ld	de, #_shown
		add	hl, de
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		ld	hl, #_users
		add	hl, de
		add	hl, de
		ld	a, (hl)
		sub	a, #1
		ld	(hl), a
		inc	hl
		ld	a, (hl)
		sbc	a, #0
		ld	(hl), a
		dec	hl
		or	a, (hl)
		ret	NZ
		; no cell shows it: the slot is free
		ld	hl, #_tile_in
		add	hl, de
		add	hl, de
		ld	a, (hl)
		inc	hl
		ld	h, (hl)
		ld	l, a
		add	hl, hl
		push	de
		ld	de, #_slot_of
		add	hl, de
		ld	(hl), #0xFF
		inc	hl
		ld	(hl), #0xFF
		ld	hl, (_free_count)
		push	hl
		inc	hl
		ld	(_free_count), hl
		pop	hl
		add	hl, hl
		ld	de, #_free_slots
		add	hl, de
		pop	de
		ld	(hl), e
		inc	hl
		ld	(hl), d
		ld	hl, (_cache_resident)
		dec	hl
		ld	(_cache_resident), hl
		ret
	__endasm;
}

void level_give_row(unsigned int place) __naked
{
	(void)place;
	__asm
		ld	b, h
		ld	c, l
		ld	a, #21
	01001$:
		push	af
		call	give_cell
		ld	a, c
		and	a, #0xE0
		ld	d, a
		ld	a, c
		inc	a
		and	a, #0x1F
		or	a, d
		ld	c, a
		pop	af
		dec	a
		jr	NZ, 01001$
		ret
	__endasm;
}

/* The queued name table entries to VRAM (0x3800 + place * 2), in VBLANK */
void level_flush_cells(void) __naked
{
	__asm
		ld	hl, (_queue_end)
		ld	de, #_queue_cells
		or	a, a
		sbc	hl, de
		ret	Z
		ld	a, l
		rrca
		rrca
		and	a, #0x3F
		ld	b, a
		ex	de, hl
	01301$:
		ld	e, (hl)
		inc	hl
		ld	a, (hl)
		inc	hl
		sla	e
		rla
		or	a, #0x78
		ld	d, a
		ld	a, e
		out	(0xBF), a
		ld	a, d
		out	(0xBF), a
		ld	a, (hl)
		inc	hl
		out	(0xBE), a
		ld	a, (hl)
		inc	hl
		out	(0xBE), a
		djnz	01301$
		ret
	__endasm;
}

/* The queued tiles to VRAM at their slots, in VBLANK: each one's bank mapped, its 32 bytes sent with outi (~650
   cycles a tile; SMS_loadTiles and the loop in C took ~1,700) */
void level_flush_tiles(void) __naked
{
	__asm
		ld	hl, (_tile_queue_end)
		ld	de, #_tile_queue
		or	a, a
		sbc	hl, de
		ret	Z
		ld	a, l
		rrca
		rrca
		and	a, #0x3F
		ld	b, a
		ex	de, hl
	01601$:
		push	bc
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	c, (hl)
		inc	hl
		ld	b, (hl)
		inc	hl
		push	hl
		; the bank: tiles_bank + tile / 512
		ld	a, d
		srl	a
		ld	hl, #_tiles_bank
		add	a, (hl)
		ld	(0xFFFF), a
		; VRAM at slot * 32
		ld	h, b
		ld	l, c
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		ld	a, l
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
		; the data at 0x8000 + (tile % 512) * 32
		ld	a, d
		and	a, #1
		ld	h, a
		ld	l, e
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		ld	a, h
		or	a, #0x80
		ld	h, a
		ld	c, #0xBE
		.rept	32
		outi
		.endm
		pop	hl
		pop	bc
		dec	b
		jp	NZ, 01601$
		ret
	__endasm;
}

/* A place of the name table's rows, k rows below the window's top */
static unsigned int row_place(unsigned char k)
{
	unsigned int place = window_place_y + k * 32;
	return place >= 32 * 28 ? place - 32 * 28 : place;
}

/* The window's column at the act's cell x, rows window_y on */
void level_bring_column(unsigned int x)
{
	unsigned char left = WINDOW_H, sub = window_y & 3, n, by = window_y >> 2;
	unsigned int block, along = (x >> 2) * 2, inside = (x & 3) * 2;
	run_place = window_place_y + (x & 31);
	for (;;)
	{
		const unsigned char *at = map_row_at[by] + along;
		SMS_mapROMBank(map_row_bank[by]);
		block = at[0] | at[1] << 8;
		SMS_mapROMBank(LEVEL_BLOCKS_BANK + (block >> 9));
		n = 4 - sub;
		if (n > left)
			n = left;
		run_count = n;
		level_column_run(BANK + ((block & 511) << 5) + inside + (sub << 3));
		left -= n;
		if (!left)
			break;
		sub = 0;
		by++;
	}
}

/* The window's row at the act's cell y (at the name table's row place), columns window_x on */
void level_bring_row(unsigned int y, unsigned int place)
{
	unsigned char left = WINDOW_W, sub = window_x & 3, n, by = y >> 2;
	unsigned int block, inside = (y & 3) << 3;
	const unsigned char *at = map_row_at[by] + (window_x >> 2) * 2;
	run_place = place + (window_x & 31);
	for (;;)
	{
		SMS_mapROMBank(map_row_bank[by]);
		block = at[0] | at[1] << 8;
		SMS_mapROMBank(LEVEL_BLOCKS_BANK + (block >> 9));
		n = 4 - sub;
		if (n > left)
			n = left;
		run_count = n;
		level_row_run(BANK + ((block & 511) << 5) + inside + (sub << 1));
		left -= n;
		if (!left)
			break;
		sub = 0;
		at += 2;
	}
}

/* The scroll registers for the camera: the GG screen is the display's x 48-207, y 24-167 */
static void set_scroll(void)
{
	unsigned int y = camera_y + 224 - 24;
	while (y >= 224)
		y -= 224;
	scroll_x = (unsigned char)(48 - camera_x);
	scroll_y = (unsigned char)y;
}

void level_flush(void)
{
	level_flush_tiles();
	level_flush_cells();
	tile_queue_end = tile_queue;
	queue_end = queue_cells;
	SMS_setBGScrollX(scroll_x);
	SMS_setBGScrollY(scroll_y);
	shown_x = camera_x;
	shown_y = camera_y;
}

void level_start(unsigned int x, unsigned int y)
{
	unsigned int i;
	unsigned char bank = LEVEL_MAP_BANK, k;
	const unsigned char *at = BANK;
	for (i = 0; i < LEVEL_HEIGHT; i++)
	{
		map_row_bank[i] = bank;
		map_row_at[i] = at;
		at += ROW_BYTES;
		if (at >= BANK + LEVEL_MAP_ROWS_PER_BANK * ROW_BYTES)
		{
			bank++;
			at = BANK;
		}
	}
	for (i = 0; i < LEVEL_TILES; i++)
		slot_of[i] = NONE;
	for (i = 0; i < SLOTS; i++)
	{
		users[i] = 0;
		free_slots[i] = SLOTS - 1 - i;
	}
	free_count = SLOTS;
	cache_resident = cache_most = cache_uploads = cache_full = 0;
	tiles_bank = LEVEL_TILES_BANK;
	tile_queue_end = tile_queue;
	queue_end = queue_cells;
	GG_loadBGPalette(level_palette);
	GG_loadSpritePalette(level_palette + 32);
	camera_x = x;
	camera_y = y;
	window_x = x >> 3;
	window_y = y >> 3;
	window_place_y = (window_y % 28) * 32;
	set_scroll();
	for (k = 0; k < WINDOW_H; k++)
	{
		level_bring_row(window_y + k, row_place(k));
		level_flush();
	}
}

void level_scroll(int dx, int dy)
{
	unsigned int x, y;
	/* a cell short of the act's edge: the window's 21st column and 19th row stay in the act */
	int most_x = LEVEL_WIDTH * 32 - 168, most_y = LEVEL_HEIGHT * 32 - 152;
	int to_x = (int)camera_x + dx, to_y = (int)camera_y + dy;
	to_x = to_x < 0 ? 0 : to_x > most_x ? most_x : to_x;
	to_y = to_y < 0 ? 0 : to_y > most_y ? most_y : to_y;
	camera_x = to_x;
	camera_y = to_y;
	set_scroll();
	x = camera_x >> 3;
	y = camera_y >> 3;
	/* the camera moves 8 pixels a step at most: a column and a row at most come in */
	if (x != window_x)
	{
		if (x > window_x)
		{
			level_give_column(window_place_y + (window_x & 31));
			window_x = x;
			level_bring_column(x + WINDOW_W - 1);
		}
		else
		{
			level_give_column(window_place_y + ((window_x + WINDOW_W - 1) & 31));
			window_x = x;
			level_bring_column(x);
		}
	}
	if (y != window_y)
	{
		if (y > window_y)
		{
			level_give_row(window_place_y + (window_x & 31));
			window_y = y;
			window_place_y = row_place(1);
			level_bring_row(y + WINDOW_H - 1, row_place(WINDOW_H - 1));
		}
		else
		{
			level_give_row(row_place(WINDOW_H - 1) + (window_x & 31));
			window_y = y;
			window_place_y = window_place_y ? window_place_y - 32 : 32 * 27;
			level_bring_row(y, window_place_y);
		}
	}
}
