/* spa-gg: an act on the screen (plan stage 2). The act (tools/convert.py, banked by tools/pack_level.py) is a map of
   32x32 blocks of 4x4 cells. The screen shows a window of 21x19 cells of it (160x144 and a cell more each way while it
   scrolls by pixels), kept in the name table at the cells' places modulo 32x28, so that only the column and the row
   the camera brings in are written.

   The act's tiles (99-631) do not all fit in VRAM. Each has its place there for good, its slot, worked out on the PC
   (tools/slots.py): two tiles that one window can show never have the same one (the 13 acts take 79 to 174 slots). A cell
   is then 2 bytes of the ROM: the slot, and the name table entry's high byte (its bits 1-4) with the number of its tile
   among its slot's (the variant: bits 5-7, and 0 for its bit 3); bringing it is a copy, and a comparison with the variant
   its slot holds (variant_in), whose tile is queued when it is another. Nothing is given back when a cell goes out of
   the window. (Until 21-12-2026 a cache counted the cells that show each tile: ~700 cycles a cell in and out, and a
   step that brought two columns and two rows took ~90,000; now ~200 a cell.) VRAM's tiles 256-447 are the sprites'.

   level_column_run and level_row_run are Z80 assembly; the map's rows' banks and places are counted once in
   level_start (no division in a step). level_move() runs in the step and queues what VRAM has to change; the frame
   interrupt sends it (main.c).

   Also here, for they are the same VRAM and the same VBLANKs: the act's rings and breakable walls, which are cells of its
   map; the colours that go round; and what others leave to be sent over the act: a boss's body (level_patch_...) and
   text (level_text_...).

   The assembly sends to the VDP by its two ports: 0xBF takes an address, low byte first (its top bits: 40h to write
   VRAM, C0h the colours), and 0xBE the bytes for it, one after another. 0xFFFF is the mapper's: the bank seen at 0x8000. */
#define TARGET_GG
#include "SMSlib.h"
#include "anim.h"
#include "boss.h"
#include "boss_data.h"
#include "level.h"
#include "level_data.h"
#include "sound.h"
#include "tally.h"
#include <string.h>

#define NONE 0xFF                               /* variant_in's: the slot holds no tile yet */
#define VARIANT 0xE1                            /* a cell's second byte: the variant's bits; the others are the entry's */
#define VARIANT_TILE(v) ((unsigned char)((v) << 3 | (v) >> 5))      /* its number */
/* the window: the screen's 21x19 cells and MARGIN more on each side, brought before the camera shows them, so that
   what a flush leaves for the next (TILE_CAP, CELL_CAP) is not seen; the assembly takes the sizes as numbers */
#define MARGIN 2
#define WINDOW_W 25                             /* 21 + 2 * MARGIN, at most the name table's 32 */
#define WINDOW_H 23                             /* 19 + 2 * MARGIN, at most its 28 */
#define TILE_CAP 4                              /* the tiles the step's flush sends at most (~1,000 cycles each) */
#define WAIT_TILE_CAP 14                        /* with level_tiles_wait: until the VBLANK's end */
#define ISR_TILE_CAP 12                         /* the tiles the VBLANK in the middle of the step sends */
#define ISR_TILES 25                            /* and the sprites' tiles (sprites.c) that VBLANK sends, with them */
extern unsigned char isr_tiles;
#define CELL_CAP 64                             /* the name table entries the step's flush sends (~150 cycles each) */
#define PATCH_CELL_CAP 24                       /* and with a patch */
#define WIDE_PATCH_CELL_CAP 6
#define RAMP_CELL_CAP 50                        /* (with zone_neo_south_island.c's, 45 cells) */
#define LAST_UTOPIA 7                           /* act.zone: its boss's colours are in line 0 (tools/frames/last_utopia.py) */
#define ISR_CELL_TILES 14                       /* and entries, when those tiles are fewer than these: 4 for each one less */
#define ISR_TILE_CELLS 4
#define QUEUE_CELLS 192                         /* the name table's queue: 2 columns and 2 rows, and what waits */
#define QUEUE_TILES 96                          /* the tiles' (a step brings ~6, 33 at most in spa's recordings) */
#define JUMP 4                                  /* a move of more cells than that brings the whole window again */
#define STEP_RUNS 2                             /* past those columns and rows, a step leaves the window's last one for the
                                                   next (it is still in the margin) */
#define BANK ((const unsigned char *)0x8000)

unsigned int camera_x, camera_y;
unsigned int shown_x, shown_y;                 /* the camera the scroll registers show, set in VBLANK */
unsigned int level_jumps;                       /* the window brought whole, the screen off */

/* the tiles in VRAM and the queues (not static: the assembly names them) */
__at(0xDC00) unsigned char variant_in[0x100];   /* a slot -> the variant it holds (a cell's bits), or NONE; at
                                                   a page of its own (tools/build.py's GAME_PAGES) */
unsigned char tile_queue[QUEUE_TILES * 4];      /* the tiles' queue: the tile, its slot (2 bytes each, the high 0) */
unsigned char *tile_queue_head, *tile_queue_end;    /* the next to send, the end */
unsigned char tiles_bank, blocks_bank;          /* the act's, for the assembly */
unsigned int row_step;                          /* a row of the map's bytes, less one */
unsigned int rows_past;                         /* 10000h less where a bank's rows of the map end */
unsigned char ring_tiles_count;
unsigned char flush_cap;                        /* the tiles level_flush_tiles sends at most */
#define VBLANK_LINES 0x3A                       /* the V counter goes C0-DA and D5-FF in VBLANK: a tile starts before FA */
unsigned char level_tiles_wait;                 /* 1: they go in the step's own VBLANK only, with the patch they are for (the ship's) */
static unsigned char *tiles_due;                /* the queue's end when the step to show ended */
unsigned char flush_lines = VBLANK_LINES;       /* and until when: VBLANK_LINES, or 0 for any time (the screen off) */
unsigned char scroll_x, scroll_y;        /* the scroll registers for the camera, set in the step */
static unsigned char flush_x, flush_y;          /* and the ones the next flush sets (level_commit) */
static unsigned int flush_camera_x, flush_camera_y;
unsigned char queue_cells[QUEUE_CELLS * 4];      /* the name table's queue: place, entry (2 bytes each) */
unsigned char *queue_head, *queue_end;
/* a run of cells (level_column_run, level_row_run) */
unsigned char run_left;                         /* its cells to bring */
unsigned char run_first;                        /* how many of them its next block has */
unsigned char run_bank;                         /* where the map has its next block */
const unsigned char *run_map;
unsigned char run_offset, run_next;             /* the first cell in the next block, and in the blocks after it */
unsigned int run_place;                         /* the name table place of the run's next cell */

unsigned int level_window_x;                    /* the window's top left cell */
#define window_x level_window_x
unsigned int level_window_y;
#define window_y level_window_y
static unsigned int window_place_y;             /* (window_y % 28) * 32 */
unsigned char map_row_bank[ACT_MAX_HEIGHT];     /* (the collision reads the map too: collision.c) */
const unsigned char *map_row_at[ACT_MAX_HEIGHT];

void level_flush_cells(void) __naked;
void level_flush_tiles(void) __naked;

/* A run of cells of the act, run_left of them from the map's block at run_map (the cell run_offset of it) on: each one's entry
   queued for its name table place, and its tile when its slot holds another. ~200 cycles a cell and ~250 a block, ~250
   more a tile that is queued */
void level_column_run(void) __naked
{
	__asm
		ld	bc, (_run_place)    ; BC, all along: the name table place of the cell
	00101$:
		; the next block: its index and bank from the map
		ld	a, (_run_bank)
		ld	(0xFFFF), a
		ld	hl, (_run_map)
		ld	e, (hl)             ; DE: the number of the block
		inc	hl
		ld	d, (hl)
		push	de
		ld	de, (_row_step)     ; HL: the block under it, a row of the map further
		add	hl, de
		ex	de, hl
		ld	hl, (_rows_past)    ; past the rows of the bank: the next bank
		add	hl, de
		ex	de, hl
		jr	NC, 00104$
		ex	de, hl
		set	7, h
		ld	a, (_run_bank)
		inc	a
		ld	(_run_bank), a
	00104$:
		ld	(_run_map), hl
		pop	de
		ld	a, d                ; the bank after the blocks' first, and the index's bit 8
		srl	a
		ld	hl, #_blocks_bank
		add	a, (hl)
		ld	(0xFFFF), a
		; its cells at 0x8000 + index * 32: H = 80h, bit 8 as 20h, bits 3-7; L = bits 0-2, then the cell
		ld	a, e
		rrca
		rrca
		rrca
		ld	e, a
		and	a, #0x1F
		bit	0, d                ; (8 of the bits are in E, the ninth in D)
		jr	Z, 00103$
		or	a, #0x20
	00103$:
		or	a, #0x80
		ld	d, a
		ld	a, e
		and	a, #0xE0
		ld	hl, #_run_offset    ; HL: the first cell the run takes of it
		add	a, (hl)
		ld	l, a
		ld	h, d
		ld	a, (_run_next)      ; the blocks after it are taken from their first cell
		ld	(_run_offset), a
		; how many: run_first of them, or the ones left
		ld	a, (_run_first)
		ld	e, a
		ld	a, #4
		ld	(_run_first), a
		ld	a, (_run_left)
		sub	a, e
		jr	NC, 00105$
		add	a, e
		ld	e, a
		xor	a, a
	00105$:
		ld	(_run_left), a      ; E: how many of this block, and that less are left
		ld	a, e
		exx                         ; the other registers: B how many, H variant_in's page
		ld	b, a
		ld	h, #0xDC
		exx
		ld	de, (_queue_end)    ; DE: the end of the queue; HL: the cell, in its block
	00106$:
		ld	a, c                ; its place, to the queue
		ld	(de), a
		inc	de
		ld	a, b
		ld	(de), a
		inc	de
		ld	a, (hl)             ; the slot
		ld	(de), a
		inc	de
		inc	l
		exx
		ld	l, a                ; the others: HL, what its slot holds now
		exx
		ld	a, (hl)             ; the entry's high byte
		and	a, #0x1E
		ld	(de), a
		inc	de
		xor	a, (hl)             ; and the variant
		exx
		cp	a, (hl)
		call	NZ, bring_tile      ; another tile: this one is queued
		exx
		ld	a, l                ; the cell under it: 8 bytes on, in the same 32
		add	a, #7
		ld	l, a
		; the place a row down, modulo 28 rows (896 = 0x380)
		ld	a, c
		add	a, #32
		ld	c, a
		jr	C, 00107$
		jp	P, 00108$
		ld	a, b                ; past the last of the rows: from the first on
		cp	a, #3
		jr	NZ, 00108$
		res	7, c
		ld	b, #0
		jr	00108$
	00107$:
		inc	b
	00108$:
		exx                         ; the next cell of the block
		dec	b
		exx
		jp	NZ, 00106$
		ld	(_queue_end), de    ; the block is done: the next one, while the run has cells
		ld	a, (_run_left)
		or	a, a
		jp	NZ, 00101$
		ret

	; bring_tile: the slot at HL (variant_in) gets the variant A: its tile is queued. Keeps H and BC
	bring_tile:
		push	bc
		ld	(hl), a
		rlca                        ; C: the number of the variant (as VARIANT_TILE)
		rlca
		rlca
		ld	c, a
		ld	b, l                ; B: the slot
		ld	h, #0
		add	hl, hl
		ld	de, #_slot_first    ; DE: the tile, slot_first of the slot and C more
		add	hl, de
		ld	a, (hl)
		inc	hl
		ld	d, (hl)
		add	a, c
		ld	e, a
		jr	NC, 00110$
		inc	d
	00110$:
		ld	hl, (_tile_queue_end) ; to the queue: the tile, the slot
		ld	(hl), e
		inc	hl
		ld	(hl), d
		inc	hl
		ld	(hl), b
		inc	hl
		ld	(hl), #0
		inc	hl
		ld	(_tile_queue_end), hl
		pop	bc                  ; as they were
		ld	h, #0xDC
		ret
	__endasm;
}

/* The same for a row of cells: each one is to the right of the last, and so are the blocks, which the map has one after another (a
   row of it is whole in its bank) */
void level_row_run(void) __naked
{
	__asm
		ld	bc, (_run_place)    ; BC, all along: the name table place of the cell
	00401$:
		; the next block: its index and bank from the map
		ld	a, (_run_bank)
		ld	(0xFFFF), a
		ld	hl, (_run_map)
		ld	e, (hl)             ; DE: the number of the block
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	(_run_map), hl
		ld	a, d                ; the bank after the blocks' first, and the index's bit 8
		srl	a
		ld	hl, #_blocks_bank
		add	a, (hl)
		ld	(0xFFFF), a
		; its cells at 0x8000 + index * 32: H = 80h, bit 8 as 20h, bits 3-7; L = bits 0-2, then the cell
		ld	a, e
		rrca
		rrca
		rrca
		ld	e, a
		and	a, #0x1F
		bit	0, d                ; (8 of the bits are in E, the ninth in D)
		jr	Z, 00403$
		or	a, #0x20
	00403$:
		or	a, #0x80
		ld	d, a
		ld	a, e
		and	a, #0xE0
		ld	hl, #_run_offset    ; HL: the first cell the run takes of it
		add	a, (hl)
		ld	l, a
		ld	h, d
		ld	a, (_run_next)      ; the blocks after it are taken from their first cell
		ld	(_run_offset), a
		; how many: run_first of them, or the ones left
		ld	a, (_run_first)
		ld	e, a
		ld	a, #4
		ld	(_run_first), a
		ld	a, (_run_left)
		sub	a, e
		jr	NC, 00405$
		add	a, e
		ld	e, a
		xor	a, a
	00405$:
		ld	(_run_left), a      ; E: how many of this block, and that less are left
		ld	a, e
		exx                         ; the other registers: B how many, H variant_in's page
		ld	b, a
		ld	h, #0xDC
		exx
		ld	de, (_queue_end)    ; DE: the end of the queue; HL: the cell, in its block
	00406$:
		ld	a, c                ; its place, to the queue
		ld	(de), a
		inc	de
		ld	a, b
		ld	(de), a
		inc	de
		ld	a, (hl)             ; the slot
		ld	(de), a
		inc	de
		inc	l
		exx
		ld	l, a                ; the others: HL, what its slot holds now
		exx
		ld	a, (hl)             ; the entry's high byte
		and	a, #0x1E
		ld	(de), a
		inc	de
		xor	a, (hl)             ; and the variant
		exx
		cp	a, (hl)
		call	NZ, bring_tile      ; another tile: this one is queued
		exx
		inc	l                   ; the cell to its right
		; the place a column right, modulo 32 columns
		inc	c
		ld	a, c
		and	a, #0x1F
		jr	NZ, 00407$
		ld	a, c
		sub	a, #32              ; (B stays: inc c does not carry into it)
		ld	c, a
	00407$:
		exx                         ; the next cell of the block
		dec	b
		exx
		jp	NZ, 00406$
		ld	(_queue_end), de    ; the block is done: the next one, while the run has cells
		ld	a, (_run_left)
		or	a, a
		jp	NZ, 00401$
		ret
	__endasm;
}

/* The 2 bytes of a cell (in the mapped bank) queued for the name table's place, and its tile when its slot lacks it */
static void put_cell(const unsigned char *cell, unsigned int place)
{
	const unsigned char slot = cell[0], variant = cell[1] & VARIANT;
	unsigned int *to = (unsigned int *)queue_end;
	to[0] = place;
	to[1] = slot | (cell[1] & (unsigned char)~VARIANT) << 8;
	queue_end = (unsigned char *)(to + 2);
	if (variant_in[slot] != variant)
	{
		variant_in[slot] = variant;
		to = (unsigned int *)tile_queue_end;
		to[0] = slot_first[slot] + VARIANT_TILE(variant);
		to[1] = slot;
		tile_queue_end = (unsigned char *)(to + 2);
	}
}

unsigned char cell_cap;                         /* the entries level_flush_cells sends at most */
/* The queued name table entries to VRAM (0x3800 + place * 2), in VBLANK (or with the screen off), cell_cap (1 or more) at most */
void level_flush_cells(void) __naked
{
	__asm
		ld	hl, (_queue_end)    ; HL: the bytes that wait, from DE on
		ld	de, (_queue_head)
		or	a, a
		sbc	hl, de
		ret	Z
		srl	h                   ; 4 each: the entries
		rr	l
		srl	h
		rr	l
		ld	a, (_cell_cap)      ; B: how many now, cell_cap or the ones that wait
		ld	b, a
		ld	a, h
		or	a, a
		jr	NZ, 01302$
		ld	a, l
		cp	a, b
		jr	NC, 01302$
		ld	b, a
	01302$:
		ex	de, hl              ; HL: the queue
	01301$:
		ld	e, (hl)             ; the place
		inc	hl
		ld	a, (hl)
		inc	hl
		sla	e                   ; DE: 0x3800 + place * 2, and the bit to write (78h)
		rla
		or	a, #0x78
		ld	d, a
		ld	a, e                ; the address
		out	(0xBF), a
		ld	a, d
		out	(0xBF), a
		ld	a, (hl)             ; the entry
		inc	hl
		out	(0xBE), a
		ld	a, (hl)
		inc	hl
		out	(0xBE), a
		djnz	01301$
		ld	(_queue_head), hl   ; the rest waits from there
		ret
	__endasm;
}

/* The queued tiles to VRAM at their slots, in VBLANK: each one's bank mapped, its 32 bytes sent with outi (~650
   cycles a tile; SMS_loadTiles and the loop in C took ~1,700) */
void level_flush_tiles(void) __naked
{
	__asm
		ld	hl, (_tile_queue_end) ; HL: the bytes that wait, from DE on
		ld	de, (_tile_queue_head)
		or	a, a
		sbc	hl, de
		ret	Z
		srl	h                   ; 4 each: the tiles
		rr	l
		srl	h
		rr	l
		ld	a, (_flush_cap)     ; at most flush_cap
		inc	h
		dec	h
		jr	NZ, 01603$
		cp	a, l
		jr	C, 01603$
		ld	a, l
	01603$:
		ld	b, a                ; B: how many now; HL: the queue
		ex	de, hl
	01601$:
		ld	a, (_flush_lines)   ; past the VBLANK's last lines the rest waits (0: the screen is off)
		or	a, a
		jr	Z, 01604$
		ld	e, a                ; the line, from the first of the VBLANK (C0h)
		in	a, (0x7E)
		sub	a, #0xC0
		cp	a, e
		jr	NC, 01605$
	01604$:
		push	bc                  ; DE: the tile, BC: its slot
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
		ld	a, l                ; the address, with the bit to write (40h)
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
#ifdef PLAY
		bit	7, d
		jr	NZ, 01606$
#endif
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
		ld	a, h                ; HL: the tile in its bank
		or	a, #0x80
		ld	h, a
	01607$:
		ld	c, #0xBE            ; its 32 bytes
		.rept	32
		outi
		.endm
		pop	hl
		pop	bc
		dec	b
		jp	NZ, 01601$
	01605$:
		ld	(_tile_queue_head), hl ; the rest waits from there
		ret
#ifdef PLAY
	01606$:                         ; (LEVEL_MADE: in goal_parts)
		ld	l, e
		ld	h, #0
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		ld	de, #_goal_parts    ; HL: goal_parts + 32 * its number
		add	hl, de
		jr	01607$
#endif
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
	const unsigned char sub = window_y & 3, by = window_y >> 2, inside = (x & 3) * 2;
	run_place = window_place_y + (x & 31);
	run_map = map_row_at[by] + (x >> 2) * 2;
	run_bank = map_row_bank[by];
	run_left = WINDOW_H;
	run_first = 4 - sub;
	run_offset = sub * 8 + inside;
	run_next = inside;
	level_column_run();
}

/* The window's row at the act's cell y (at the name table's row place), columns window_x on */
void level_bring_row(unsigned int y, unsigned int place)
{
	const unsigned char sub = window_x & 3, by = y >> 2, inside = (y & 3) * 8;
	run_place = place + (window_x & 31);
	run_map = map_row_at[by] + (window_x >> 2) * 2;
	run_bank = map_row_bank[by];
	run_left = WINDOW_W;
	run_first = 4 - sub;
	run_offset = sub * 2 + inside;
	run_next = inside;
	level_row_run();
}

/* The rings (tools/convert.py): cells of plane 1's ring over plane 2's, each a tile of the act. The list (ring_places) goes by
   block columns; a ring's bit in rings_taken says it is gone, and its cells then show ring_under's, put after the
   map's each time they come into the window. */
#define ring_columns ((const unsigned int *)RING_COLUMNS_AT)     /* in the act's bank (acts.h) */
#define ring_places ((const unsigned char *)RING_PLACES_AT)
#define ring_under ((const unsigned char *)RING_UNDER_AT)
#define wall_bits ((const unsigned char *)WALL_BITS_AT)
unsigned char rings_taken[ACT_MAX_RINGS / 8];
static unsigned char any_ring_taken;            /* until one is, a column or row brought has nothing to look for */
static unsigned char column_taken[ACT_MAX_WIDTH];     /* the rings taken in a block column: most have none to put */
static const unsigned char ring_bit[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };

#define NO_RING 0xFFFF
/* The number of the ring at place in the block column (ring_places' byte), NO_RING when there is none; ~230 cycles */
static unsigned int find_ring(unsigned char column, unsigned char place) __naked
{
	(void)column;
	(void)place;
	__asm
		ld	c, a                ; BC: the column
		ld	a, (_act_bank)
		ld	(0xFFFF), a
		ld	b, #0
		ld	a, l                ; the place
		ld	hl, #RING_COLUMNS_AT ; its entry, 2 bytes
		add	hl, bc
		add	hl, bc
		ld	e, (hl)             ; the first of the column
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	c, a
		ld	a, (hl)             ; and how many (a byte)
		sub	a, e
		jr	Z, 02001$
		ld	hl, #RING_PLACES_AT ; HL: the places of its rings
		add	hl, de
		ld	e, a                ; A: the place, BC: how many to look at
		ld	a, c
		ld	c, e
		cpir                        ; (it stops one after the place it finds)
		jr	NZ, 02001$
		dec	hl
		ld	de, #RING_PLACES_AT ; the number: how far from the first of all
		or	a, a
		sbc	hl, de
		ex	de, hl
		ret
	02001$:
		ld	de, #0xFFFF
		ret
	__endasm;
}

/* The ring n's cells of its row j (0 or 1), those the window has across, put over the map's */
static void ring_row_gone(unsigned int n, unsigned int cell_x, unsigned char j, unsigned int row)
{
	const unsigned char *under = ring_under + n * 8;
	if (j)
		under += 4;
	if (cell_x - window_x < WINDOW_W)
		put_cell(under, row + (cell_x & 31));
	cell_x++;
	if (cell_x - window_x < WINDOW_W)
		put_cell(under + 2, row + (cell_x & 31));
}

/* The taken rings with a cell in the window's row at the act's cell y, just brought to the name table's row */
static void rings_gone_row(unsigned char y, unsigned int row)
{
	unsigned char column = window_x >> 2, last = (window_x + WINDOW_W - 1) >> 2, half;
	unsigned int n;
	const unsigned char *taken = column_taken + column;
	for (; column <= last; column++)
		if (*taken++)
			for (half = 0; half < 2; half++)
			{
				n = find_ring(column, y & 0xFE | half);
				if (n != NO_RING && rings_taken[n >> 3] & ring_bit[(unsigned char)n & 7])
					ring_row_gone(n, column * 4 + half * 2, y & 1, row);
			}
}

/* and in its column at the act's cell x */
static void rings_gone_column(unsigned int x)
{
	const unsigned char column = x >> 2, half = (unsigned char)x >> 1 & 1, right = (unsigned char)x & 1;
	unsigned int n, end;
	unsigned char place, j;
	const unsigned char *under;
	if (!column_taken[column])
		return;
	SMS_mapROMBank(act_bank);
	end = ring_columns[column + 1];
	for (n = ring_columns[column]; n != end; n++)
	{
		place = ring_places[n];
		if ((place & 1) != half || !(rings_taken[n >> 3] & ring_bit[(unsigned char)n & 7]))
			continue;
		under = ring_under + n * 8;
		if (right)
			under += 2;
		place = (place & 0xFE) - (unsigned char)window_y;       /* (from -1: the ring's second row) */
		for (j = 0; j < 2; j++, place++, under += 4)
			if (place < WINDOW_H)
				put_cell(under, row_place(place) + (x & 31));
	}
}

unsigned int level_patch_cells[PATCH_CELLS];
unsigned int level_patch_x, level_patch_y, level_patch_colours[2];
unsigned char level_patch_rows, level_patch_columns, level_patch_on;
/* the step's, for its flush */
#define patch_cells ((unsigned int *)level_text_tiles)          /* (no text comes while a boss is there) */
static unsigned char patch_row, patch_column, patch_rows, patch_columns, patch_on;
static unsigned int patch_colours[2];

__sfr __at 0xBF patch_control;
/* count entries (E, not 0) from cells (HL) to the name table's place the VDP was given */
static void send_entries(const unsigned int *cells, unsigned int count) __naked
{
	(void)cells;
	(void)count;
	__asm
		ld	a, e                ; B: the bytes, 2 an entry
		add	a, a
		ld	b, a
		ld	c, #0xBE            ; otir: B bytes from HL to the port C
		otir
		ret
	__endasm;
}

static unsigned int patch_place;                /* the VDP's address of a row's first cell */
static unsigned char patch_first, patch_rest;   /* the bytes of its run, and of the one after the name table's right end */
/* patch_rows rows (1 or more) from cells (HL) */
static void send_rows(const unsigned int *cells) __naked
{
	(void)cells;
	__asm
		ld	c, #0xBE            ; HL, all along: the cells; C: the port for the data
	00001$:
		ld	de, (_patch_place)  ; DE: the address of the first of the row
		ld	a, e
		out	(0xBF), a
		ld	a, d
		out	(0xBF), a
		ld	a, (_patch_first)   ; the run up to the end of the row
		ld	b, a
		otir
		ld	a, (_patch_rest)    ; and what goes on at its start
		or	a, a
		jr	Z, 00002$
		ld	b, a
		ld	a, e
		and	a, #0xC0            ; the row's column 0
		out	(0xBF), a
		ld	a, d
		out	(0xBF), a
		otir
	00002$:
		ld	a, e                ; the next row, 28 of them
		add	a, #0x40
		ld	e, a
		jr	NC, 00003$
		inc	d
		ld	a, d
		cp	a, #0x7F            ; past the last row: the first one, 0x3800
		jr	NZ, 00003$
		ld	d, #0x78
	00003$:
		ld	(_patch_place), de
		ld	a, (_patch_rows)    ; the next, while there are
		dec	a
		ld	(_patch_rows), a
		jr	NZ, 00001$
		ret
	__endasm;
}

#if defined(PLAY) && !defined(SPA)
/* The level's colours that go round (spa's DoLvlPalAni): line 0's entries from 1 on. CYCLES_AT: how many cycles, their entries, then each
   one's steps and entries, and for each step its frames and colours */
#define CYCLES 3
#define CYCLE_ENTRIES 10
extern unsigned char act_cleared;
static unsigned char cycles, cycle_entries, cycles_due, cycle_timer[CYCLES], cycle_at[CYCLES];
static const unsigned char *cycle_steps[CYCLES];                /* each one's first step; its count of steps and of colours come before */
static unsigned char *cycle_to[CYCLES];
static unsigned char cycle_colours[CYCLE_ENTRIES * 2];

/* The cycle n's next step (after the last one, its first): its frames more to wait, and its colours to be sent in the next flush */
static void cycle_next(unsigned char n)
{
	const unsigned char *step = cycle_steps[n];
	unsigned char steps, bytes;
	SMS_mapROMBank(act_bank);
	steps = step[-2];
	bytes = step[-1] << 1;
	if (++cycle_at[n] >= steps)
		cycle_at[n] = 0;
	step += cycle_at[n] * (unsigned char)(bytes + 1);
	cycle_timer[n] += *step++;
	memcpy(cycle_to[n], step, bytes);
	cycles_due = 1;
}

/* A step of the game for all of them (level_commit); cycle_timer: the frames each one's colours still have */
static void cycles_step(void)
{
	unsigned char *timer = cycle_timer, n;
	for (n = 0; n != cycles; n++, timer++)
	{
		if (*timer <= 2)
			cycle_next(n);
		*timer -= 2;                            /* (a step is two frames) */
	}
}

/* An act's start, its bank mapped: each cycle at its first step. The colours are kept from here on, for a flush sends those of all the cycles */
static void cycles_start(void)
{
	const unsigned char *at = (const unsigned char *)CYCLES_AT;
	unsigned char *to = cycle_colours;
	unsigned char n, bytes;
	cycles = *at++;
	cycle_entries = *at++;
	cycles_due = 0;
	for (n = 0; n < cycles; n++)
	{
		bytes = at[1] << 1;
		cycle_at[n] = 0;
		cycle_timer[n] = at[2];
		cycle_steps[n] = at + 2;
		cycle_to[n] = to;
		memcpy(to, at + 3, bytes);
		to += bytes;
		at += 2 + at[0] * (unsigned char)(bytes + 1);
	}
}
#endif

/* In VBLANK: the patch by rows, each in one run, or two where the name table goes round */
static void flush_patch(void)
{
	patch_control = act.zone == LAST_UTOPIA ? 13 * 2 : BOSS_SKIN * 2 + 32;      /* (BOSS_OUTLINE is the next) */
	patch_control = 0xC0;
	send_entries(patch_colours, 2);
	if (patch_rows)
	{
		patch_place = 0x7800 | (((unsigned int)patch_row << 5) + patch_column) << 1;
		patch_first = patch_columns << 1;
		patch_rest = 0;
		if (patch_column + patch_columns > 32)
		{
			patch_first = (32 - patch_column) << 1;
			patch_rest = (patch_columns << 1) - patch_first;
		}
		send_rows(patch_cells);
	}
	patch_on = 0;
}

unsigned char level_text_tiles[TEXT_TILES * 32], level_text_slots[TEXT_TILES];
unsigned int level_text_places[TEXT_TILES], level_text_entries[TEXT_TILES], level_text_colours[32];
unsigned char level_text_count, level_text_colours_on;
volatile unsigned char level_text_on;

/* In VBLANK: the text over the level (level.h's level_text_...): the 32 colours when they are asked for, then each tile at its slot and
   its cell in the name table. With this done level_text_on is 0 again: the next can be put */
static void flush_text(void)
{
	const unsigned int *tile = (const unsigned int *)level_text_tiles;
	unsigned int address;
	unsigned char k;
	if (level_text_colours_on)
	{
		patch_control = 0;
		patch_control = 0xC0;
		send_entries(level_text_colours, 32);
		level_text_colours_on = 0;
	}
	for (k = 0; k < level_text_count; k++, tile += 16)
	{
		address = 0x4000 | (unsigned int)level_text_slots[k] << 5;
		patch_control = (unsigned char)address;
		patch_control = (unsigned char)(address >> 8);
		send_entries(tile, 16);
		address = 0x7800 | level_text_places[k] << 1;
		patch_control = (unsigned char)address;
		patch_control = (unsigned char)(address >> 8);
		send_entries(level_text_entries + k, 1);
	}
	level_text_on = 0;
}

/* A tile for a slot that the act's cells do not use (a boss's, Cosmic Casino's symbols), queued: tile is its number from the act's
   first one, or LEVEL_MADE's. The slot is marked as holding none of the act's variants */
void level_queue_tile(unsigned int tile, unsigned char slot)
{
	unsigned int *to = (unsigned int *)tile_queue_end;
	variant_in[slot] = NONE;
	to[0] = tile;
	to[1] = slot;
	tile_queue_end = (unsigned char *)(to + 2);
}
unsigned char level_shake;

static unsigned char taking_wall;               /* level_take_ring's: FFh for a breakable wall's cell */

/* A breakable wall's 16x16 cell gone (spa's RemoveFGCell): they are in the rings' list, wall_bits tells them apart */
void level_take_wall(unsigned int x, unsigned int y)
{
	taking_wall = 0xFF;
	level_take_ring(x, y);
	taking_wall = 0;
}

static unsigned int take_x, take_y, take_n;     /* level_take_ring's point, and what find_ring says of it */

/* the ring take_n, or the wall's cell */
static unsigned char take_found(void)
{
	unsigned int x = take_x, y = take_y, cell_x, cell_y;
	const unsigned int n = take_n;
	const unsigned char column = x >> 5;
	unsigned char bit, k;
	const unsigned char *under;
	bit = ring_bit[(unsigned char)n & 7];
	if ((rings_taken[n >> 3] | wall_bits[n >> 3] ^ taking_wall) & bit)
		return 0;
	column_taken[column]++;
	rings_taken[n >> 3] |= bit;
	any_ring_taken = 1;
	cell_x = x >> 4 << 1;
	cell_y = y >> 4 << 1;
	for (under = ring_under + n * 8, k = 0; k < 4; k++, under += 2)
	{
		x = cell_x + (k & 1);
		y = cell_y + (k >> 1);
		if (x - window_x < WINDOW_W && y - window_y < WINDOW_H)
			put_cell(under, row_place((unsigned char)(y - window_y)) + (x & 31));
	}
	return 1;
}

/* Takes the ring in the 16x16 cell of the act's pixel (x, y), y down; 1 when there was one (spa's BreakFGCell). Most have none:
   ~400 cycles */
unsigned char level_take_ring(unsigned int x, unsigned int y) __naked
{
	(void)x;
	(void)y;
	__asm
		ld	(_take_x), hl       ; HL: x, DE: y; B: the low byte of x
		ld	(_take_y), de
		ld	b, l
		ld	a, h
		cp	a, #0x20            ; (out of any act: x * 8 would not fit)
		jr	NC, 02301$
		add	hl, hl
		add	hl, hl
		add	hl, hl
		ld	a, (_act)           ; the width
		ld	c, h                ; the column
		dec	a
		cp	a, h
		jr	C, 02301$
		ld	a, d                ; the same with y
		cp	a, #0x20
		jr	NC, 02301$
		ex	de, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		ld	a, (_act + 1)       ; the height
		dec	a
		cp	a, h
		jr	C, 02301$
		add	hl, hl
		add	hl, hl
		ld	a, h                ; the place: y >> 3 without its last bit, and the half of the column
		and	a, #0xFE
		bit	4, b
		jr	Z, 02302$
		inc	a
	02302$:
		ld	l, a                ; A: the column, L: the place
		ld	a, c
		call	_find_ring
		ld	a, d
		and	a, e
		inc	a
		ret	Z                   ; (NO_RING; A 0)
		ld	(_take_n), de       ; there is one: take_found takes it
		jp	_take_found
	02301$:
		xor	a, a
		ret
	__endasm;
}

/* All the act's rings back (a new act, a new life) */
void level_rings_start(void)
{
	memset(rings_taken, 0, sizeof rings_taken);
	memset(column_taken, 0, sizeof column_taken);
	any_ring_taken = 0;
}

static unsigned char turn_room;                 /* the tiles the queue has room for */
static unsigned int turn_tile;                  /* the frame's first tile */
/* The rings' turn, every 4 steps (spa's DoRingAnimation): the next frame of each ring tile in VRAM is queued. ring_tiles
   has each one's slot and variant: it is there when its slot holds that variant; ~60 cycles one, ~130 more there */
static void turn_rings(void) __naked
{
	__asm
		ld	a, (_act_bank)
		ld	(0xFFFF), a
		ld	de, #RING_TILES_AT  ; DE: the list, a slot and a variant each
		ld	a, (_ring_tiles_count)
		ld	b, a                ; B: the ones left, C: the number of this one
		ld	c, #0
		ld	h, #0xDC            ; variant_in
	02101$:
		ld	a, (de)
		inc	de
		ld	l, a
		ld	a, (de)             ; its slot holds it: it is in VRAM
		inc	de
		cp	a, (hl)
		jr	Z, 02103$
	02102$:
		inc	c
		djnz	02101$
		ret
	02103$:
		ld	a, (_turn_room)     ; room for one more
		or	a, a
		ret	Z
		dec	a
		ld	(_turn_room), a
		push	de
		ld	a, l                ; A: its slot
		ld	hl, (_turn_tile)
		ld	d, #0
		ld	e, c
		add	hl, de              ; DE: its tile in this frame
		ex	de, hl
		ld	hl, (_tile_queue_end) ; to the queue: the tile, the slot
		ld	(hl), e
		inc	hl
		ld	(hl), d
		inc	hl
		ld	(hl), a
		inc	hl
		ld	(hl), #0
		inc	hl
		ld	(_tile_queue_end), hl       ; (the interrupt reads it whole or not yet)
		pop	de                  ; back to the list
		ld	h, #0xDC
		jr	02102$
	__endasm;
}

/* The rings' tiles in the frame of the step's timer (4 of them, 4 steps each), as many as the queue has room for: it keeps WINDOW_W
   places for a column or a row of this step */
void level_turn_rings(unsigned char timer)
{
	unsigned int used;
	if (!ring_tiles_count)
		return;
	turn_tile = act.ring_frames + (timer >> 2 & 3) * ring_tiles_count;
	used = (tile_queue_end - tile_queue) >> 2;
	if (used >= QUEUE_TILES - WINDOW_W)
		return;
	turn_room = QUEUE_TILES - WINDOW_W - used;
	turn_rings();
}

static unsigned int most_x, most_y;             /* level_start's: the camera's last place in the act, */
static unsigned int most_column, most_row;      /* and the window's */
static unsigned int to_x, to_y;                 /* the window's place for the camera */

/* The camera kept in the act (a cell short of its edge, so that the screen's 21st column and 19th row stay in it), its scroll
   registers (the Game Gear's screen is the display's x 48-207, y 24-167), and to_x, to_y: the window's first cell for the camera's,
   MARGIN before it, kept in the act (the window then holds more on the other side). 0 when that is the
   window's place. ~900 cycles; in C they were 3,000 */
static unsigned char aim(int x, int y) __naked
{
	(void)x;
	(void)y;
	__asm
		ld	bc, (_most_x)       ; HL: x, DE: y. The camera, kept in the act
		call	02201$
		ld	(_camera_x), hl
		ld	a, #48              ; the scroll: the act 48 pixels right, less the camera
		sub	a, l
		ld	(_scroll_x), a
		ld	bc, (_most_column)  ; the first column of the window
		call	02204$
		ld	(_to_x), hl
		ex	de, hl              ; and the same with y, now in HL
		ld	bc, (_most_y)
		call	02201$
		ld	(_camera_y), hl
		push	hl
		ld	bc, #200            ; (camera_y + 224 - 24) % 224: 256 is 32 more
		add	hl, bc
		ld	a, h
		ld	h, #0               ; HL: the low byte; A: the 256s, 32 each
		cp	a, #7               ; (7 of them are 224: nothing)
		jr	C, 02208$
		sub	a, #7
	02208$:
		rrca                        ; * 32
		rrca
		rrca
		ld	c, a
		ld	b, h
		add	hl, bc
		ld	bc, #-224           ; what is left of it by 224
	02206$:
		add	hl, bc
		jr	C, 02206$
		ld	a, l
		add	a, #224
		ld	(_scroll_y), a
		pop	hl
		ld	bc, (_most_row)     ; the first row of the window
		call	02204$
		ld	(_to_y), hl
		ld	bc, (_level_window_y) ; is the window there already
		or	a, a
		sbc	hl, bc
		jr	NZ, 02207$
		ld	hl, (_to_x)         ; (its row is)
		ld	bc, (_level_window_x)
		sbc	hl, bc
		jr	NZ, 02207$
		xor	a, a
		ret
	02207$:
		ld	a, #1               ; no: it has to move
		ret
	; HL from 0 to BC
	02201$:
		bit	7, h                ; under 0: 0
		jr	NZ, 02203$
	02202$:
		or	a, a                ; past BC: BC
		sbc	hl, bc
		jr	NC, 02205$
		add	hl, bc
		ret
	02205$:
		ld	h, b
		ld	l, c
		ret
	02203$:
		ld	hl, #0
		ret
	; HL / 8 - MARGIN, from 0 to BC
	02204$:
		ld	a, l                ; / 8
		srl	h
		rra
		srl	h
		rra
		srl	h
		rra
		ld	l, a                ; less MARGIN (2), but not under 0
		or	a, h
		jr	Z, 02203$
		dec	hl
		ld	a, l
		or	a, h
		jr	Z, 02203$
		dec	hl
		jr	02202$
	__endasm;
}

/* A step's scroll is the next flush's. The cells and the tiles need no such thing: the ones of the step after it may go
   out before it is shown, since they are for places and slots outside of what the screen shows (the name table is 32x28
   cells, the slots are apart in 27x25) */
void level_commit(void)
{
	flush_x = scroll_x;
	flush_y = scroll_y;
	flush_camera_x = camera_x;
	flush_camera_y = camera_y;
	tiles_due = tile_queue_end;
#if defined(PLAY) && !defined(SPA)
	if (cycles && !act_cleared && !act_fade && !tally_phase) /* (the tally has line 0 for its text; no cycles in a fade) */
		cycles_step();
#endif
	if (level_patch_on)
	{
		patch_rows = level_patch_rows;
		patch_columns = level_patch_columns;
		patch_row = (unsigned char)level_patch_y;
		while (patch_row >= 28)
			patch_row -= 28;
		patch_column = (unsigned char)level_patch_x & 31;
		patch_colours[0] = level_patch_colours[0];
		patch_colours[1] = level_patch_colours[1];
		memcpy(patch_cells, level_patch_cells, patch_rows * patch_columns * 2);
		patch_on = 1;
		if (!boss_on)                           /* (the colours that were there go back once) */
			level_patch_on = 0;
	}
}

/* In the VBLANK a step is shown in (the frame interrupt): the scroll registers first (the screen's new cells came in the
   margin before), then CELL_CAP entries at most; the rest waits for the next flush, in the margin */
void level_flush(void)
{
	SMS_setBGScrollX(flush_x);
	SMS_setBGScrollY(flush_y);
	shown_x = flush_camera_x;
	shown_y = flush_camera_y;
#if defined(PLAY) && !defined(SPA)
	if (cycles_due)
	{
		patch_control = 2;
		patch_control = 0xC0;
		send_entries((const unsigned int *)cycle_colours, cycle_entries);
		cycles_due = 0;
	}
	if (level_own_due)
	{
		patch_control = 62;
		patch_control = 0xC0;
		send_entries(&level_own_colour, 1);
		level_own_due = 0;
	}
#endif
	cell_cap = CELL_CAP;
	if (patch_on)
	{
		cell_cap = !boss_on ? RAMP_CELL_CAP : patch_columns > PATCH_COLUMNS ? WIDE_PATCH_CELL_CAP : PATCH_CELL_CAP;
		level_flush_cells();
		flush_patch();
		return;
	}
	level_flush_cells();
}

/* and after the sprites' table, TILE_CAP tiles, while the VBLANK lasts */
void level_flush_rest(void)
{
#ifdef PLAY
	if (level_text_on)                          /* (with tiles nothing else waits) */
	{
		flush_text();
		if (level_text_count)
			return;
	}
#endif
	SMS_saveROMBank();
	flush_cap = TILE_CAP;
	if (level_tiles_wait)                       /* (the ones after tiles_due are of the step that runs now) */
	{
		unsigned char *const end = tile_queue_end;
		if (tiles_due > tile_queue_head)
		{
			flush_cap = WAIT_TILE_CAP;
			tile_queue_end = tiles_due;
			level_flush_tiles();
			tile_queue_end = end;
		}
	}
	else
		level_flush_tiles();
	SMS_restoreROMBank();
}

/* In the VBLANK in the middle of the step (the frame interrupt, while the step runs): ISR_TILE_CAP tiles. A tile
   can go to its slot at any time: no cell the screen shows has that slot yet. The step's mapped bank is kept */
void level_flush_isr(void)
{
	unsigned char *const first = tile_queue_head;
	unsigned char sent;
#ifdef PLAY
	if (level_text_on && isr_tiles <= ISR_TILES - 2 * TEXT_TILES)    /* (a tile of it takes two of the sprites' time) */
	{
		flush_text();
		if (level_text_count)
			return;
	}
#endif
	SMS_saveROMBank();
	flush_cap = ISR_TILE_CAP;
#ifdef PLAY
	if (isr_tiles > ISR_TILES - ISR_TILE_CAP)   /* what the sprites' tiles leave of the VBLANK */
		flush_cap = isr_tiles < ISR_TILES ? ISR_TILES - isr_tiles : 1;
#endif
	if (!level_tiles_wait)
		level_flush_tiles();
	SMS_restoreROMBank();
#ifdef PLAY
	/* the entries that wait, when its tiles leave room (he goes fast on a slant: 2 columns and 2 rows a step) */
	sent = isr_tiles + (unsigned char)((unsigned int)(tile_queue_head - first) >> 2);
	if (queue_head != queue_end && tile_queue_head == tile_queue_end && sent < ISR_CELL_TILES)
	{
		cell_cap = (ISR_CELL_TILES - sent) * ISR_TILE_CELLS;
		sent = 0xFF - SMS_getVCount();      /* the VBLANK's lines left, an entry and a quarter each: it can begin late (compact_queues) */
		if (sent > 0x3F || sent < 4)
			return;
		sent += sent >> 2;
		if (cell_cap > sent)
			cell_cap = sent;
		level_flush_cells();
	}
#endif
}

/* What the flushes left goes to the queues' start (in the step, not in VBLANK; the frame interrupt, which sends
   tiles from the queue, is held off) */
static void compact_queues(void)
{
	unsigned int left;
	INTERRUPTS_OFF();
	if (tile_queue_head != tile_queue)
	{
		tiles_due = tiles_due > tile_queue_head ? tiles_due - (tile_queue_head - tile_queue) : tile_queue;
		left = tile_queue_end - tile_queue_head;
		if (left)
			memmove(tile_queue, tile_queue_head, left);
		tile_queue_head = tile_queue;
		tile_queue_end = tile_queue + left;
	}
	if (queue_head != queue_cells)
	{
		left = queue_end - queue_head;
		if (left)
			memmove(queue_cells, queue_head, left);
		queue_head = queue_cells;
		queue_end = queue_cells + left;
	}
	INTERRUPTS_ON();
}

/* Room in both queues for one more column or row (WINDOW_W cells at most, and 12 of taken rings put over them) */
static unsigned char room(void)
{
	return (unsigned int)(queue_end - queue_cells) <= (QUEUE_CELLS - WINDOW_W - 12) * 4
	       && (unsigned int)(tile_queue_end - tile_queue) <= (QUEUE_TILES - WINDOW_W) * 4;
}

/* The whole window brought at once, the screen off (a camera jump past the margin). It takes several frames: the
   frame interrupt is held off, since its read of the VDP's status between the two bytes of an address sent to the
   control port would make the VDP take the next byte as the address's first (the tiles then go elsewhere) */
static void level_bring_all(void)
{
	unsigned char k;
	__asm
		di
	__endasm;
	memset(variant_in, NONE, sizeof variant_in);
	flush_lines = 0;
	level_tiles_wait = 0;
	tile_queue_head = tile_queue_end = tile_queue;
	queue_head = queue_end = queue_cells;
	window_x = to_x;
	window_y = to_y;
	window_place_y = (window_y % 28) * 32;
	for (k = 0; k < WINDOW_H; k++)
	{
		level_bring_row(window_y + k, row_place(k));
		if (any_ring_taken)
			rings_gone_row(window_y + k, row_place(k));
		flush_cap = 255;
		cell_cap = CELL_CAP;
		while (tile_queue_head != tile_queue_end || queue_head != queue_end)
		{
			level_flush_tiles();
			level_flush_cells();
		}
		tile_queue_head = tile_queue_end = tile_queue;
		queue_head = queue_end = queue_cells;
#if defined(PLAY) && !defined(SPA)
		sound_poll();
#endif
	}
	flush_lines = VBLANK_LINES;
	level_commit();
	SMS_setBGScrollX(scroll_x);
	SMS_setBGScrollY(scroll_y);
	shown_x = camera_x;
	shown_y = camera_y;
	__asm
		ei
	__endasm;
}

unsigned char act_fade, level_own_due;          /* (level.h) */
unsigned int level_own_colour;
/* The border's colour, which is the whole screen's while it is off, is line 1's first: black, until level_start has the
   window in. An act that comes in from white (act_fade) has all its 32 colours white */
void level_black(void)
{
	static const unsigned int black = 0;
#if defined(PLAY) && !defined(SPA)
	if (act_fade)
	{
		memset(level_text_colours, 0xFF, sizeof level_text_colours);
		patch_control = 0;
		patch_control = 0xC0;
		send_entries(level_text_colours, 32);
		return;
	}
#endif
	patch_control = 32;
	patch_control = 0xC0;
	send_entries(&black, 1);
}

static unsigned int border;                     /* the act's own (level_start) */
/* and its own again */
void level_border(void)
{
	patch_control = 32;
	patch_control = 0xC0;
	send_entries(&border, 1);
}

/* The act (act_load's) from the camera (x, y), y down: its map's rows found, its palettes, its colours that go round, and the whole
   window. The screen has to be off, and stays off (main.c turns it on); the interrupts are on when it ends. The rings are
   level_rings_start's, before */
void level_start(int x, int y)
{
	unsigned int i;
	unsigned char bank = act.map_bank;
	const unsigned int row_bytes = LEVEL_WIDTH * 2, rows_bytes = act.map_rows * row_bytes;
	const unsigned char *at = BANK;
	row_step = row_bytes - 1;
	rows_past = 0x8000 - rows_bytes;
	ring_tiles_count = act.ring_tiles;
	for (i = 0; i < LEVEL_HEIGHT; i++)
	{
		map_row_bank[i] = bank;
		map_row_at[i] = at;
		at += row_bytes;
		if (at >= BANK + rows_bytes)
		{
			bank++;
			at = BANK;
		}
	}
	tiles_bank = act.tiles_bank;
	blocks_bank = act.blocks_bank;
	SMS_mapROMBank(act_bank);
	GG_loadBGPalette((const void *)PALETTE_AT);
#if defined(PLAY) && !defined(SPA)
	cycles_start();
	if (!act_fade)
#endif
#ifdef PLAY
	GG_loadSpritePalette((const void *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32));
#else
	GG_loadSpritePalette((const void *)(PALETTE_AT + 32));
#endif
	level_black();
	patch_on = level_patch_on = 0;              /* (a boss's, of the life before) */
	most_x = LEVEL_WIDTH * 32 - 168;
	most_y = LEVEL_HEIGHT * 32 - 152;
	most_column = LEVEL_WIDTH * 4 - WINDOW_W;
	most_row = LEVEL_HEIGHT * 4 - WINDOW_H;
	aim(x, y);
	level_bring_all();
	SMS_mapROMBank(act_bank);
#ifdef PLAY
	border = act_fade ? 0xFFF : *(const unsigned int *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32);      /* (main.c, with the screen) */
#else
	border = *(const unsigned int *)(PALETTE_AT + 32);
	__asm
		di
	__endasm;
	level_border();
	__asm
		ei
	__endasm;
#endif
}

/* The camera to (x, y), clamped to the act: the window follows a column and a row at a time; a move of more than
   JUMP cells, or one the queues have no room for, brings it again with the screen off, for some frames. y is down */
void level_move(int x, int y)
{
	static unsigned char runs;                  /* the columns and rows this step has brought */
	if (!aim(x, y))
	{
		compact_queues();
		return;
	}
	runs = 0;
	if (to_x + JUMP < window_x || window_x + JUMP < to_x || to_y + JUMP < window_y || window_y + JUMP < to_y)
		goto jump;
	compact_queues();
	while (window_x < to_x)
	{
		if (runs++ >= STEP_RUNS && to_x - window_x < MARGIN)
			break;
		if (!room())
			goto jump;
		window_x++;
		level_bring_column(window_x + WINDOW_W - 1);
		if (any_ring_taken)
			rings_gone_column(window_x + WINDOW_W - 1);
	}
	while (window_x > to_x)
	{
		if (runs++ >= STEP_RUNS && window_x - to_x < MARGIN)
			break;
		if (!room())
			goto jump;
		window_x--;
		level_bring_column(window_x);
		if (any_ring_taken)
			rings_gone_column(window_x);
	}
	while (window_y < to_y)
	{
		if (runs++ >= STEP_RUNS && to_y - window_y < MARGIN)
			break;
		if (!room())
			goto jump;
		window_y++;
		window_place_y = row_place(1);
		level_bring_row(window_y + WINDOW_H - 1, row_place(WINDOW_H - 1));
		if (any_ring_taken)
			rings_gone_row(window_y + WINDOW_H - 1, row_place(WINDOW_H - 1));
	}
	while (window_y > to_y)
	{
		if (runs++ >= STEP_RUNS && window_y - to_y < MARGIN)
			break;
		if (!room())
			goto jump;
		window_y--;
		window_place_y = window_place_y ? window_place_y - 32 : 32 * 27;
		level_bring_row(window_y, window_place_y);
		if (any_ring_taken)
			rings_gone_row(window_y, window_place_y);
	}
	return;
jump:
	level_jumps++;
	SMS_displayOff();
	level_bring_all();
	SMS_displayOn();
}

/* The camera moved by (dx, dy) pixels: the build with no player (main.c, --free-camera) */
void level_scroll(int dx, int dy)
{
	level_move((int)camera_x + dx, (int)camera_y + dy);
}
