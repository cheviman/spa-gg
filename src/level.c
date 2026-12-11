/* spa-gg: an act on the screen (plan stage 2). The act (tools/convert.py, banked by tools/pack.py) is a map of
   32x32 blocks of 4x4 cells; a cell is 2 bytes: bits 0-11 the act's tile, 12 H flip, 13 V flip, 14 line,
   15 priority. The screen shows a window of 21x19 cells of it (160x144 and a cell more each way while it scrolls by
   pixels), kept in the name table at the cells' places modulo 32x28, so that only the column and the row the camera
   brings in are written. The act's tiles (99-627) do not all fit in VRAM's 448: the tile cache keeps those of the
   window's cells, each in a slot with the count of the window's cells that show it, and frees the slot when the
   count goes to 0; shown[] keeps the slot of each name table cell, so that a cell going out of the window is given
   back without reading the act again.

   A column or a row is walked from the map once: one division for its first block, then pointers that move a block
   at a time (the Z80 has no division, and SDCC's costs ~1,000 cycles).

   The functions are not static, so that tools/profile_rom.py sees them in the .noi.

   level_scroll() runs in the step and queues what VRAM has to change; level_flush() sends it in VBLANK, the tiles
   first, then the name table, then the scroll registers. */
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

static unsigned int slot_of[LEVEL_TILES];        /* the act's tile -> its slot, or NONE */
static unsigned int tile_in[SLOTS];              /* a slot -> the act's tile it holds */
static unsigned int users[SLOTS];                /* the window's cells that show the slot (up to 399: 16 bits) */
static unsigned int free_slots[SLOTS];
static unsigned int free_count;
static unsigned int shown[32 * 28];              /* the slot each name table cell shows */
static unsigned int window_x, window_y;          /* the window's top left cell */

static unsigned int queued_tile[QUEUE_CELLS], queued_slot[QUEUE_CELLS];
static unsigned char queued_tiles;
static unsigned int queued_place[QUEUE_CELLS], queued_entry[QUEUE_CELLS];
static unsigned char queued_cells;

/* The walk of the map: the bank and the place of a block number in it */
static unsigned char map_bank;
static const unsigned char *map_at;

void level_map_seek(unsigned int block_x, unsigned int block_y)
{
	map_bank = LEVEL_MAP_BANK + block_y / LEVEL_MAP_ROWS_PER_BANK;
	map_at = BANK + (block_y % LEVEL_MAP_ROWS_PER_BANK) * ROW_BYTES + block_x * 2;
}

void level_map_down(void)
{
	map_at += ROW_BYTES;
	if (map_at >= BANK + LEVEL_MAP_ROWS_PER_BANK * ROW_BYTES)
	{
		map_bank++;
		map_at -= LEVEL_MAP_ROWS_PER_BANK * ROW_BYTES;
	}
}

/* The block the walk is at: its bank (mapped) and the place of its first cell */
const unsigned char *level_block_cells(void)
{
	unsigned int block;
	SMS_mapROMBank(map_bank);
	block = map_at[0] | map_at[1] << 8;
	SMS_mapROMBank(LEVEL_BLOCKS_BANK + (block >> 9));
	return BANK + ((block & 511) << 5);
}

/* A slot for the act's tile, its data queued if it was not in VRAM */
unsigned int level_take(unsigned int tile)
{
	unsigned int slot = slot_of[tile];
	if (slot == NONE)
	{
		if (!free_count)
		{
			cache_full++;
			return 0;
		}
		slot = free_slots[--free_count];
		slot_of[tile] = slot;
		tile_in[slot] = tile;
		queued_tile[queued_tiles] = tile;
		queued_slot[queued_tiles++] = slot;
		cache_uploads++;
		if (++cache_resident > cache_most)
			cache_most = cache_resident;
	}
	users[slot]++;
	return slot;
}

void level_give_back(unsigned int place)
{
	unsigned int slot = shown[place];
	if (!--users[slot])
	{
		slot_of[tile_in[slot]] = NONE;
		free_slots[free_count++] = slot;
		cache_resident--;
	}
}

/* A cell comes into the window at the name table's place: its tile taken, its entry queued */
void level_bring(const unsigned char *cell, unsigned int place)
{
	unsigned int entry = cell[0] | cell[1] << 8;
	unsigned int slot = level_take(entry & 0xFFF);
	shown[place] = slot;
	queued_place[queued_cells] = place;
	queued_entry[queued_cells++] = slot | ((entry >> 3) & 0x1E00);
}

/* The window's column at the act's cell x, rows window_y on */
void level_bring_column(unsigned int x)
{
	unsigned char i, sub = (window_y & 3) << 3;
	unsigned int place = (window_y % 28) * 32 + (x & 31);
	const unsigned char *cells;
	level_map_seek(x >> 2, window_y >> 2);
	cells = level_block_cells() + (x & 3) * 2;
	for (i = 0; i < WINDOW_H; i++)
	{
		level_bring(cells + sub, place);
		place += 32;
		if (place >= 32 * 28)
			place -= 32 * 28;
		sub += 8;
		if (sub == 32 && i != WINDOW_H - 1)
		{
			sub = 0;
			level_map_down();
			cells = level_block_cells() + (x & 3) * 2;
		}
	}
}

/* The window's row at the act's cell y, columns window_x on */
void level_bring_row(unsigned int y)
{
	unsigned char i, sub = (window_x & 3) << 1;
	unsigned int row = (y % 28) * 32, column = window_x & 31;
	const unsigned char *cells;
	level_map_seek(window_x >> 2, y >> 2);
	cells = level_block_cells() + ((y & 3) << 3);
	for (i = 0; i < WINDOW_W; i++)
	{
		level_bring(cells + sub, row + column);
		column = (column + 1) & 31;
		sub += 2;
		if (sub == 8 && i != WINDOW_W - 1)
		{
			sub = 0;
			map_at += 2;
			cells = level_block_cells() + ((y & 3) << 3);
		}
	}
}

void level_give_back_column(unsigned int x)
{
	unsigned char i;
	unsigned int place = (window_y % 28) * 32 + (x & 31);
	for (i = 0; i < WINDOW_H; i++)
	{
		level_give_back(place);
		place += 32;
		if (place >= 32 * 28)
			place -= 32 * 28;
	}
}

void level_give_back_row(unsigned int y)
{
	unsigned char i;
	unsigned int row = (y % 28) * 32, column = window_x & 31;
	for (i = 0; i < WINDOW_W; i++)
	{
		level_give_back(row + column);
		column = (column + 1) & 31;
	}
}

void level_flush(void)
{
	unsigned char i;
	for (i = 0; i < queued_tiles; i++)
	{
		unsigned int tile = queued_tile[i];
		SMS_mapROMBank(LEVEL_TILES_BANK + (tile >> 9));
		SMS_loadTiles(BANK + ((tile & 511) << 5), queued_slot[i], 32);
	}
	for (i = 0; i < queued_cells; i++)
	{
		SMS_setNextTileatLoc(queued_place[i]);
		SMS_setTile(queued_entry[i]);
	}
	queued_tiles = queued_cells = 0;
	SMS_setBGScrollX((unsigned char)(48 - camera_x));
	SMS_setBGScrollY((unsigned char)((camera_y + 224 - 24) % 224));
	shown_x = camera_x;
	shown_y = camera_y;
}

void level_start(unsigned int x, unsigned int y)
{
	unsigned int i, cy;
	for (i = 0; i < LEVEL_TILES; i++)
		slot_of[i] = NONE;
	for (i = 0; i < SLOTS; i++)
	{
		users[i] = 0;
		free_slots[i] = SLOTS - 1 - i;
	}
	free_count = SLOTS;
	cache_resident = cache_most = cache_uploads = cache_full = 0;
	GG_loadBGPalette(level_palette);
	GG_loadSpritePalette(level_palette + 32);
	camera_x = x;
	camera_y = y;
	window_x = x >> 3;
	window_y = y >> 3;
	for (cy = window_y; cy < window_y + WINDOW_H; cy++)
	{
		level_bring_row(cy);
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
	x = camera_x >> 3;
	y = camera_y >> 3;
	/* the camera moves 8 pixels a step at most: a column and a row at most come in */
	if (x != window_x)
	{
		if (x > window_x)
		{
			level_give_back_column(window_x);
			window_x = x;
			level_bring_column(x + WINDOW_W - 1);
		}
		else
		{
			level_give_back_column(window_x + WINDOW_W - 1);
			window_x = x;
			level_bring_column(x);
		}
	}
	if (y != window_y)
	{
		if (y > window_y)
		{
			level_give_back_row(window_y);
			window_y = y;
			level_bring_row(y + WINDOW_H - 1);
		}
		else
		{
			level_give_back_row(window_y + WINDOW_H - 1);
			window_y = y;
			level_bring_row(y);
		}
	}
}
