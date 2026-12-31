/* spa-gg: the PUZZLE ROOM (spa's puzzle.c and the puzzle's part of options.c): its menu, BUILD PUZZLE, VIEW PUZZLE and PUZZLE INITIALIZE.

   The 96 parts found in the acts (save.c's puzzle_parts) are in the stock, 11 pages of 9 slots, or in the six boards of 16 slots, where
   the player puts them; a board with the 16 parts of a picture in their order is done, and its picture can be seen in colour.

   BUILD PUZZLE has two views, the stock and the boards. The boards' is wider than the screen: 30 columns, the tabs at the left, 80 pixels
   away from the board. The cursor goes from place to place: 0 is EXIT, from 1 on the slots, from TABS on the tabs (spa's tables say where
   each direction leads). VRAM: the held part's 25 sprite tiles, the glove's, the view's own (tools/convert_puzzle.py), and the slots' last,
   16 each, whose cells are in the name table only while they have a part.

   The colours are 64 bytes in RAM (lines): the six pictures' at once, a frame's (a board's own) and the held part's. In pictures.c's bank. */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "pictures.h"
#include "save.h"
#include "sound.h"
#include "screens.h"
#include "puzzle_data.h"

extern const unsigned char puzzle_first_bank;

#define lines screen_buffer                     /* the screen's colours, 32 entries of 2 bytes */
#define ROWS 19                                 /* of a screen of spa's, 152 lines: the first 4 and the last 4 are out */
#define CROP 4

typedef struct { unsigned char bank; unsigned int at; unsigned char run, runs; } Screen;        /* its colours and cells; its tiles, in runs */
typedef struct { unsigned char bank; unsigned int at, tiles; } Run;
typedef struct { unsigned char x, y, go[4]; } Place;            /* a place of the cursor; where UP, RIGHT, DOWN and LEFT lead */

static const Screen screens[] = { PUZZLE_SCREENS };
static const Run runs[] = { PUZZLE_RUNS };
#define GLOVE 0                                 /* only tiles */
#define STOCK 1
#define BOARD 2
#define VIEW 3                                  /* the six pictures */
#define ROOM 9
#define RESET 10

/* what is after the 64 bytes of colours, in the mapped bank */
#define CELLS(screen) ((const unsigned int *)(screens[screen].at + 64))
#define STOCK_TABS (CELLS(STOCK) + 20 * ROWS)                   /* a page's 4 first columns */
#define BOARD_FRAMES CELLS(BOARD)                               /* each board's 4 colours */
#define BOARD_CELLS (BOARD_FRAMES + 6 * 4)
#define WORLD 30                                                /* the columns of the boards' view */
#define BOARD_TABS (BOARD_CELLS + WORLD * ROWS)                 /* a board's 5 columns, from the 5th */
#define BOARD_ARROWS (BOARD_TABS + 6 * 5 * ROWS)                /* the arrow to the board and the one to the tabs, 2x3 */
#define BOARD_BLANK (BOARD_ARROWS + 2 * 6)                      /* a picture not finished yet */

/* ---- the screen ---- */

/* bytes to VRAM slowly enough for the VDP to take them while it draws (37 cycles each; 0: 256) */
static void vram_slow(unsigned int address, const unsigned char *from, unsigned char count) __naked
{
	(void)address; (void)from; (void)count;
	__asm
		di
		ld	a, l
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
		ei
		pop	hl
		dec	sp
		pop	bc                  ; b = count
		push	hl
		ex	de, hl
	1$:
		ld	a, (hl)
		inc	hl
		out	(0xBE), a
		nop
		djnz	1$
		ret
	__endasm;
}

/* A part's 256 bytes to 16 tiles, the screen on: each row of 8 pixels is its two bytes, the first two planes, and then the other two,
   the same all along: they say which of the line's four blocks of colours it is */
static void part_out(unsigned int address, const unsigned char *from, unsigned int planes) __naked
{
	(void)address; (void)from; (void)planes;
	__asm
		di
		ld	a, l
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
		ei
		ex	de, hl              ; HL: the part
		pop	bc
		pop	de                  ; DE: planes
		push	bc
		ld	b, #128             ; the 16 tiles' rows
	1$:
		ld	a, (hl)             ; plane 0
		inc	hl
		out	(0xBE), a
		nop
		nop
		ld	a, (hl)             ; plane 1
		inc	hl
		out	(0xBE), a
		nop
		nop
		nop
		ld	a, e                ; plane 2: the low byte
		out	(0xBE), a
		nop
		nop
		nop
		ld	a, d                ; plane 3: the high one
		out	(0xBE), a
		djnz	1$
		ret
	__endasm;
}

/* a rectangle of cells, from a table of stride cells a row, at a column and row of the view: its columns go round the name table */
static void put_block(const unsigned int *from, unsigned char stride, unsigned char column, unsigned char row, unsigned char columns, unsigned char rows)
{
	const unsigned char first = (column + 6) & 31, before = first + columns > 32 ? 32 - first : columns;
	unsigned int address = 0x3800 + (row + 3) * 64;
	for (; rows; rows--, address += 64, from += stride)
	{
		vram_slow(address + first * 2, (const unsigned char *)from, before * 2);
		if (before != columns)
			vram_slow(address, (const unsigned char *)(from + before), (columns - before) * 2);
	}
}

/* a screen's tiles from a number on, with the screen off, and its colours to lines; its bank is left mapped */
static void load(unsigned char n, unsigned int tile)
{
	const Screen *screen = screens + n;
	const Run *run = runs + screen->run;
	unsigned char left;
	for (left = screen->runs; left; left--, tile += run->tiles, run++)
	{
		SMS_mapROMBank(puzzle_first_bank + run->bank);
		put_tiles(tile, (const unsigned char *)run->at, run->tiles);
	}
	SMS_mapROMBank(puzzle_first_bank + screen->bank);
	if (n != GLOVE)
		memcpy(lines, (const unsigned char *)screen->at, 64);
}

/* a colour of lines: its entry, from 0 to 31 */
static void set_colour(unsigned char entry, unsigned int colour)
{
	((unsigned int *)lines)[entry] = colour;
}

/* lines on the screen, in VBLANK */
static void show_lines(void)
{
	GG_loadBGPalette(lines);
	GG_loadSpritePalette(lines + 32);
}

/* ---- BUILD PUZZLE ---- */

#define TABS 0x11                               /* the cursor's place on the first tab */
#define TO_SLOTS 0xFE                           /* where a direction leads: from the tabs to the first slot */
#define TO_TABS 0xFF                            /* and back */
#define NONE 0xFF                               /* no part */
#define PAGE_SLOTS 9
#define BOARD_SLOTS 16
#define FIRST_BOARD 99                          /* the first board's first slot; before, the stock's */
#define SLOT_TILE(slot) ((boards ? 192 : 304) + (slot) * 16)
#define TABS_X 80                               /* how far the board is from the tabs */
#define REPEAT 5                                /* frames until the cursor moves again */
#define HELD_TILES 25                           /* 5x5: the part with its edge and its shadow */
#define HELD_ENTRY 24                           /* its colours: line 1's 8 to 11 */

static const Place stock_places[] = { PUZZLE_STOCK_CURSOR }, board_places[] = { PUZZLE_BOARD_CURSOR };
static const struct { signed char x, y; unsigned char tile; } glove[] = { PUZZLE_GLOVE };
static const unsigned char picture_entry[6] = { 0, 4, 8, 12, 20, 16 };          /* where lines has each picture's 4 colours */
static const unsigned char frame_entry[4] = { 0, 4, 8, 12 };                    /* and a frame's: base, light, dark, empty */

static unsigned char boards;                    /* the view: 0 the stock, 1 the boards */
static unsigned char cursors[2], pages[2];      /* each view's cursor, and its page or board */
static unsigned char held;                      /* the part in the hand, or NONE */
static unsigned char repeat;                    /* frames until the pad is looked at */
static unsigned char camera;                    /* the boards' view: 0 on the tabs, TABS_X on the board */
static unsigned int glove_x;                    /* the cursor on the screen */
static unsigned char glove_y;

#define cursor cursors[boards]
#define page pages[boards]

/* the part in a slot, or NONE */
static unsigned char part_at(unsigned char slot)
{
	unsigned char part;
	for (part = 0; part < PUZZLE_PARTS; part++)
		if (puzzle_parts[part] == PART_IN(slot))
			return part;
	return NONE;
}

/* the page's or board's first slot */
static unsigned char first_slot(void)
{
	return boards ? FIRST_BOARD + page * BOARD_SLOTS : page * PAGE_SLOTS;
}

/* a part's 256 bytes, their bank mapped (the first of the puzzle's, 64 a bank) */
static const unsigned char *part_tiles(unsigned char part)
{
	SMS_mapROMBank(puzzle_first_bank + (part >> 6));
	return (const unsigned char *)(0x8000 + ((part & 63) << 8));
}

/* a slot of the page as it is now: its part, or the frame's own cells */
static void draw_slot(unsigned char n)
{
	unsigned int cells[4], entry = SLOT_TILE(n);
	const unsigned char part = part_at(first_slot() + n), block = picture_entry[part >> 4];
	const unsigned char column = boards ? 12 + (n & 3) * 4 : 4 + n % 3 * 5, row = boards ? 1 + (n >> 2) * 4 : 2 + n / 3 * 5;
	const unsigned int at = entry * 32;
	unsigned char i, j;
	if (part == NONE)
	{
		SMS_mapROMBank(puzzle_first_bank + screens[STOCK + boards].bank);
		if (boards)
			put_block(BOARD_CELLS + row * WORLD + column, WORLD, column, row, 4, 4);
		else
			put_block(CELLS(STOCK) + row * 20 + column, 20, column, row, 4, 4);
		return;
	}
	part_out(at, part_tiles(part), (block & 4 ? 0xFF : 0) | (block & 8 ? 0xFF00 : 0));
	if (block & 16)
		entry |= 0x800;
	for (i = 0; i < 4; i++)
	{
		for (j = 0; j < 4; j++)
			cells[j] = entry++;
		put_block(cells, 4, column, row + i, 4, 1);
	}
}

/* the page's slots */
static void draw_page(void)
{
	unsigned char n;
	for (n = 0; n < (boards ? BOARD_SLOTS : PAGE_SLOTS); n++)
		draw_slot(n);
}

/* the tabs with the page's in front; a board's come with its frame's colours, for the next show_lines */
static void draw_tabs(void)
{
	unsigned char i;
	SMS_mapROMBank(puzzle_first_bank + screens[STOCK + boards].bank);
	if (!boards)
	{
		put_block(STOCK_TABS + page * 4 * ROWS, 4, 0, 0, 4, ROWS);
		return;
	}
	for (i = 0; i < 4; i++)
		set_colour(frame_entry[i], BOARD_FRAMES[page * 4 + i]);
	set_colour(16, BOARD_FRAMES[page * 4]);
	set_colour(31, BOARD_FRAMES[page * 4 + 2]);
	put_block(BOARD_TABS + page * 5 * ROWS, 5, 5, 0, 5, ROWS);
}

/* the arrow between the board and its tabs, the way that the cursor can go */
static void draw_arrow(void)
{
	SMS_mapROMBank(puzzle_first_bank + screens[BOARD].bank);
	put_block(camera ? BOARD_ARROWS + 6 : BOARD_ARROWS, 2, 10, 8, 2, 3);
}

/* The held part's sprites: 25 tiles, 5 a row, of the part a pixel in from the left and the top, a black edge around it and a shadow of 2
   pixels at the right and the bottom. Its colours go to their place in lines */
static void draw_held(void)
{
	static const unsigned char first_row[5] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xC0 }, last_row[5] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xF0 },
	                           shadow[5] = { 0x3F, 0xFF, 0xFF, 0xFF, 0xF0 };
	unsigned char tile[32], *to, column, y, row, black, inside, colours;
	const unsigned char *part, *from;
	if (held == NONE)
		return;
	colours = picture_entry[held >> 4];
	for (row = 0; row < 4; row++)
		set_colour(HELD_ENTRY + row, ((unsigned int *)lines)[colours + row]);
	part = part_tiles(held);
	for (row = 0; row < 5; row++)
		for (column = 0; column < 5; column++)
		{
			to = tile;
			for (y = row * 8; to != tile + 32; y++, to += 4)
			{
				to[0] = to[1] = black = inside = 0;
				if (!y)
					black = first_row[column];
				else if (y == 33)
					black = last_row[column];
				else if (y == 34 || y == 35)
					black = shadow[column];
				else if (y < 33)
				{
					from = part + ((y - 1 & 0x18) << 3) + ((y - 1 & 7) << 1) + column * 16;     /* the byte under these pixels */
					if (column != 4)
					{
						to[0] = from[0] >> 1;
						to[1] = from[1] >> 1;
						inside = 0x7F;
					}
					else
						black = y == 1 ? 0x40 : 0x70;
					if (column)
					{
						to[0] |= from[-16] << 7;
						to[1] |= from[-15] << 7;
						inside |= 0x80;
					}
					else
						black = 0x80;
				}
				to[2] = black;                  /* entry 12, the black; the part's, 8 to 11 */
				to[3] = black | inside;
			}
			vram_slow((row * 5 + column) * 32, tile, 32);
		}
}

/* the glove and the part it has to the sprites' table; on the boards' tabs the part waits at the corner */
static void put_glove(void)
{
	const unsigned char corner = boards && cursor >= TABS;
	unsigned char n, x, y, left, top;
	SMS_initSprites();
	left = 48 + (unsigned char)glove_x;
	top = 24 - CROP + glove_y;
	for (n = 0; n < sizeof glove / sizeof *glove; n++)
		SMS_addSprite(left + glove[n].x, top + glove[n].y, glove[n].tile);
	if (held == NONE)
		return;
	if (corner)
	{
		left = 48 + 0x18;
		top = 24 - CROP + 0x20;
	}
	n = 0;
	for (y = 0; y < 40; y += 8)
		for (x = 0; x < 40; x += 8)
			SMS_addSprite(left - 19 + x, top - 27 + y, n++);
}

/* the cursor at its place */
static void place_glove(void)
{
	const Place *place = (boards ? board_places : stock_places) + cursor;
	glove_x = place->x;
	glove_y = place->y;
}

/* a frame of the build screen; it ends at the VBLANK with the sprites sent */
static void build_frame(void)
{
	put_glove();
	wait_frame();
	SMS_copySpritestoSAT();
	if (boards)
		SMS_setBGScrollX((unsigned char)-camera);
}

/* a view from the start: its tiles, its frame, the page or the board, and the cursor; a finished board has it on its tab */
static void draw_view(void)
{
	screen_off(CROP);
	load(GLOVE, HELD_TILES);
	load(STOCK + boards, PUZZLE_FRAME_TILES);
	camera = 0;
	if (!boards)
		put_block(CELLS(STOCK), 20, 0, 0, 20, ROWS);
	else
	{
		if (cursor < TABS)
		{
			if (puzzle_boards & 1 << page)
				cursor = TABS + page;
			else
				camera = TABS_X;
		}
		put_block(BOARD_CELLS, WORLD, 0, 0, WORLD, ROWS);
		draw_arrow();
	}
	SMS_setBGScrollX((unsigned char)-camera);
	draw_tabs();
	draw_page();
	draw_held();
	place_glove();
	show_picture(lines);
	wait_frames(4);
}

/* 9 frames from the board to its tabs, or from the tabs to the board, the glove along with the board; then at its new place */
static void slide(unsigned char to)
{
	unsigned int at = camera << 8;
	unsigned char frames;
	for (frames = 9; frames; frames--)
	{
		if (to)
			at += 0x8E3, glove_x -= 9;
		else
			at -= 0x8E3, glove_x += 9;
		camera = at >> 8;
		build_frame();
	}
	camera = to;
	place_glove();
	draw_arrow();
}

/* the held part to the first free slot of the stock */
static void put_back(void)
{
	if (held != NONE)
		puzzle_stock(held);
	held = NONE;
}

/* 1 when the board has the 16 parts of a picture in their order; its first part to *first */
static unsigned char board_whole(unsigned char *first)
{
	const unsigned char slot = first_slot(), part = part_at(slot);
	unsigned char n;
	if (part & 15)                              /* (or NONE) */
		return 0;
	for (n = 1; n < BOARD_SLOTS; n++)
		if (puzzle_parts[part + n] != PART_IN(slot + n))
			return 0;
	*first = part;
	return 1;
}

#define LEAVE 0xFF                              /* build's and see_board's: to the room */
#define BACK 0xFE                               /* see_board's: to the boards */
#define IN_WHITE 0x80                           /* build's, with the picture to see: it comes in from white */

/* Puzzle_Main: the cursor by the pad. 1: to see the board's finished picture */
static unsigned char move(void)
{
	const Place *place = (boards ? board_places : stock_places) + cursor;
	unsigned char to;
	if (repeat)
	{
		repeat--;
		return 0;
	}
	if (last_keys & PORT_A_KEY_UP)
		to = place->go[0];
	else if (last_keys & PORT_A_KEY_RIGHT)
		to = place->go[1];
	else if (last_keys & PORT_A_KEY_DOWN)
		to = place->go[2];
	else if (last_keys & PORT_A_KEY_LEFT)
		to = place->go[3];
	else
		return 0;
	if (to == cursor || !to && held != NONE)    /* (EXIT is not for a full hand) */
		return 0;
	if (to == TO_SLOTS)
	{
		if (boards && puzzle_boards & 1 << page)
			return 1;
		cursor = 1;
		repeat = REPEAT;
		if (boards)
			slide(TABS_X);
	}
	else if (to == TO_TABS)
	{
		cursor = TABS + page;
		if (boards)
			slide(0);
	}
	else
	{
		cursor = to;
		repeat = REPEAT;
		if (to < TABS)
			OBJECT_SOUND(0xCA);
		else
		{
			OBJECT_SOUND(0x82);
			page = to - TABS;
			draw_tabs();
			place_glove();
			build_frame();
			show_lines();
			draw_page();
		}
	}
	place_glove();
	return 0;
}

/* The slot's part to the hand and the hand's to the slot. Not 0 when that finishes the board: IN_WHITE and its picture */
static unsigned char swap(void)
{
	const unsigned char n = cursor - 1, slot = first_slot() + n, was = held;
	unsigned char part;
	held = part_at(slot);
	if (held != NONE)
		puzzle_parts[held] = PART_PICKED;       /* (a save from here has it back in the stock) */
	if (was != NONE)
		puzzle_parts[was] = PART_IN(slot);
	if (held != NONE)
	{
		OBJECT_SOUND(0xC8);
		draw_held();
		wait_frame();
		show_lines();
	}
	else if (was != NONE)
		OBJECT_SOUND(0xC7);
	draw_slot(n);
	if (!boards || !board_whole(&part))
		return 0;
	part >>= 4;
	puzzle_boards |= 1 << page;
	puzzle_pictures |= 1 << part;
	OBJECT_SOUND(0xC9);
	return IN_WHITE | part;
}

/* the build screen until it is left: LEAVE; or the picture to see, IN_WHITE with it when it has just been finished */
static unsigned char build(void)
{
	unsigned char part;
	draw_view();
	for (;;)
	{
		build_frame();
		if (move())
		{
			part = part_at(first_slot());
			return part >> 4;
		}
		if (pressed & PORT_A_KEY_1 && cursor && cursor < TABS)
		{
			part = swap();
			if (part)
			{
				put_glove();
				wait_frames(20);
				fade_out(lines, 15);
				return part;
			}
		}
		else if (pressed & PORT_A_KEY_1 && !cursor || pressed & START)
		{
			put_back();
			if (!cursor)
				glove_y++;                      /* (EXIT pressed) */
			OBJECT_SOUND(0x81);
			for (part = 10; part; part--)
				build_frame();
			fade_out(lines, 0);
			return LEAVE;
		}
		else if (pressed & PORT_A_KEY_2)
		{
			OBJECT_SOUND(0x82);
			boards ^= 1;
			draw_view();
		}
	}
}

/* ---- VIEW PUZZLE ---- */

/* a picture, the screen off: in colour when it is done, or its frame alone in its board's colours */
static void draw_picture(unsigned char picture)
{
	unsigned char i;
	screen_off(CROP);
	if (puzzle_pictures & 1 << picture)
	{
		load(VIEW + picture, 0);
		put_block(CELLS(VIEW + picture), 20, 0, 0, 20, ROWS);
		return;
	}
	load(BOARD, PUZZLE_FRAME_TILES);
	for (i = 0; i < 4; i++)
		set_colour(frame_entry[i], BOARD_FRAMES[picture * 4 + i]);
	put_block(BOARD_BLANK, 20, 0, 0, 20, ROWS);
}

/* a board's picture, in from white or at once; BACK by button 2 or LEFT to the boards, LEAVE by START to the room */
static unsigned char see_board(unsigned char picture)
{
	unsigned char level;
	draw_picture(picture & 7);
	if (picture & IN_WHITE)
	{
		shade(lines, 0, 15);
		wait_frame();
		show_shade();
		SMS_displayOn();
		for (level = 1; level <= 5; level++)
		{
			shade(lines, level * 3, 15);
			wait_frames(6);
			show_shade();
		}
	}
	else
		show_picture(lines);
	for (;;)
	{
		wait_frame();
		if (pressed & (PORT_A_KEY_2 | PORT_A_KEY_LEFT))
			return BACK;
		if (pressed & START)
		{
			OBJECT_SOUND(0x81);
			fade_out(lines, 0);
			return LEAVE;
		}
	}
}

/* the six pictures, up and down, until button 2 or START */
static void gallery(void)
{
	unsigned char picture = 0;
	for (;;)
	{
		draw_picture(picture);
		show_picture(lines);
		do
			wait_frame();
		while (!(pressed & (PORT_A_KEY_UP | PORT_A_KEY_DOWN | PORT_A_KEY_2 | START)));
		if (pressed & (PORT_A_KEY_2 | START))
			break;
		OBJECT_SOUND(0x82);
		if (pressed & PORT_A_KEY_UP)
			picture = picture ? picture - 1 : 5;
		else
			picture = picture == 5 ? 0 : picture + 1;
	}
	OBJECT_SOUND(0x81);
	fade_out(lines, 0);
}

/* ---- PUZZLE INITIALIZE ---- */

/* RESET DATA's NO (0), YES (1) or what is said after it (2) */
static void put_reset(unsigned char which)
{
	put_block(CELLS(RESET) + which * 20 * ROWS, 20, 0, 0, 20, ROWS);
}

/* RESET DATA ?: YES clears the parts and the pictures, in the save too */
static void reset(void)
{
	unsigned char yes = 0;
	screen_off(CROP);
	load(RESET, 0);
	put_reset(0);
	show_picture(lines);
	for (;;)
	{
		wait_frame();
		if (pressed & (yes ? PORT_A_KEY_RIGHT : PORT_A_KEY_LEFT))
		{
			OBJECT_SOUND(0x82);
			yes ^= 1;
			put_reset(yes);
		}
		if (pressed & PORT_A_KEY_2)
			yes = 0;
		if (pressed & FIRE)
			break;
	}
	OBJECT_SOUND(yes ? 0x80 : 0x81);
	if (yes)
	{
		puzzle_clear();
		save_write();
		wait_frames(20);
		put_reset(2);
		do
			wait_frame();
		while (!(pressed & FIRE));
		OBJECT_SOUND(0x80);
	}
	fade_out(lines, 0);
}

/* ---- the room ---- */

#define TO_BUILD 0
#define TO_VIEW 1
#define TO_RESET 2
#define FLASH 9                                 /* the chosen one's colour, so many frames lit and so many not */

/* the room's menu from a line on, until one is taken: it; LEAVE by button 2 */
static unsigned char choose(unsigned char at)
{
	static const struct { unsigned char entry[2]; unsigned int dim, lit; } items[3] = { PUZZLE_ROOM_LIT };
	unsigned char timer = 0, was, above = TO_BUILD;
	screen_off(CROP);
	load(ROOM, 0);
	put_block(CELLS(ROOM), 20, 0, 0, 20, ROWS);
	show_picture(lines);
	for (;;)
	{
		if (!timer || timer == FLASH)
		{
			set_colour(items[at].entry[0], timer ? items[at].dim : items[at].lit);
			if (items[at].entry[1] != 0xFF)
				set_colour(items[at].entry[1], timer ? items[at].dim : items[at].lit);
		}
		wait_frame();
		show_lines();
		if (++timer == FLASH * 2)
			timer = 0;
		was = at;
		if (at != TO_RESET)
		{
			above = at;
			if (pressed & PORT_A_KEY_LEFT)
				at = TO_BUILD;
			else if (pressed & PORT_A_KEY_RIGHT)
				at = TO_VIEW;
			else if (pressed & PORT_A_KEY_DOWN)
				at = TO_RESET;
		}
		else if (pressed & PORT_A_KEY_UP)
			at = above;
		if (at != was)
		{
			OBJECT_SOUND(0x82);
			timer = 0;
			set_colour(items[was].entry[0], items[was].dim);
			if (items[was].entry[1] != 0xFF)
				set_colour(items[was].entry[1], items[was].dim);
		}
		else if (pressed & FIRE)
		{
			if (pressed & PORT_A_KEY_2)
				at = LEAVE;                     /* (now: the fade reads the pad again) */
			OBJECT_SOUND(at == LEAVE ? 0x81 : 0x80);
			fade_out(lines, 0);
			return at;
		}
	}
}

/* The PUZZLE ROOM, from the title's menu. What was done is saved as each of its screens is left */
void puzzle_room(void)
{
	unsigned char at = TO_BUILD, to;
	SMS_useFirstHalfTilesforSprites(1);
	while ((at = choose(at)) != LEAVE)
	{
		if (at == TO_VIEW)
			gallery();
		else if (at == TO_RESET)
			reset();
		else
		{
			boards = repeat = 0;
			held = NONE;
			cursors[0] = cursors[1] = 1;
			pages[0] = pages[1] = 0;
			while ((to = build()) != LEAVE)
			{
				save_write();
				if (see_board(to) == LEAVE)
				{
					put_back();
					break;
				}
				boards = 1;
				cursor = TABS + page;
			}
			save_write();
		}
	}
}
