/* spa-gg: the screens out of the act (the SEGA logo, the title, the menus, ...): the K2GE's memory, as spa's own
   copies leave it in the cartridge's RAM bank 1 (board.c, spa_video.c), turned into the Game Gear's VDP.

   The planes: each of the screen's cells (20x19, the Pocket's 160x152) is plane 1's and plane 2's cell under it at
   their scroll (by whole cells), the front one over the back one (8030h's bit 7: plane 2 in front). A cell of one
   plane only (or whose front tile has no transparent pixel) is that tile in one of 4 colour slots, its flips the
   Game Gear's; a cell of both is a tile made of the two. The Game Gear's tile from the Pocket's 2-bit one in slot s:
   its 2 low bit planes the Pocket's pixel, the 2 high ones s where the pixel is not 0, so a pixel c shows colour
   4s + c of the background's palette (entry 0 the back colour, main.c's). Each slot holds one of the Pocket's 32
   plane palettes (16 a plane) the screen uses; a palette past the fourth shares the last slot.
   The sprites: the K2GE's 64 (their chains, the offset at 8020h), each a Game Gear sprite whose tile is the Pocket's
   in one of 4 slots of the sprites' palette, flipped as asked (the Game Gear's sprites do not flip), in VRAM's tiles
   256-447.
   The tiles are cached in VRAM (the background's 1-254, the sprites' 256-447) under what they show; a pass works
   out the screen again only when spa wrote something it shows (board.c's screen_dirty). The VDP is written from C
   (more than the 26 cycles the VDP needs between writes while it draws), each address and its bytes with the
   interrupts off, as the frame interrupt reads the VDP's status. The Pocket's point (x, y) is the Game Gear's
   display point (48 + x, 20 + y): the middle 144 of the 152 lines. */
#ifdef SPA
#include <stdint.h>
#include <string.h>
#define TARGET_GG
#include "SMSlib.h"
#include "board.h"
#include "screen.h"

__sfr __at 0xBF vdp_control;
__sfr __at 0xBE vdp_data;

#define K(offset) (SLOT2[(offset)])                     /* the K2GE's byte at 8000h + offset (VIDEO_BANK paged) */
#define KW(offset) (K(offset) | ((uint16_t)K((offset) + 1) << 8))

#define COLUMNS 20
#define ROWS 19
#define FIRST_COLUMN 6                                  /* the name table's cell of the Pocket's cell (0, 0) */
#define FIRST_ROW 3
#define SCROLL_Y 4                                      /* name table row 3 at line 20 */
#define BG_SLOTS 255                                    /* VRAM tiles 1-254 (0: blank) */
#define SPRITE_SLOTS 192                                /* VRAM tiles 256-447 */
#define HASH 512
#define TOMB 0xFF
#define NO_PALETTE 0xFF

uint8_t screen_dirty = SCREEN_ALL;
uint8_t screen_tile_dirty[64];                          /* the Pocket's 512 tiles written since the last pass */

static uint8_t tile_empty[64], tile_opaque[64];         /* each tile: no pixel shown / no pixel transparent */
/* the screens' background caches, and in their place in the act (which draws no background here) the act's sprite
   caches: the GG RAM has no room for both */
static union
{
	struct
	{
		uint32_t key[BG_SLOTS];                 /* what each background tile shows (0: nothing) */
		uint8_t hash[HASH];                     /* key's hash -> tile, 0 empty, TOMB a key taken away */
	} bg;
	struct
	{
		uint16_t key_high[SPRITE_SLOTS];        /* each sprite tile's key's high half (ACT_* bits and the
		                                           entries of its 3 colours; 0: nothing) */
		uint8_t hash[256];                      /* key's hash -> sprite tile + 1, 0 empty, TOMB a key taken away */
		uint8_t empty[SPRITE_SLOTS / 8];        /* the sprite tiles with no pixel shown */
		uint16_t last_high[64];                 /* each K2GE sprite's key's high half last frame */
		uint16_t palette_map[16];               /* each sprite palette's entries (ACT_MAP), 0: none yet */
		uint16_t palette_colours[16][3];        /* the colours they were given for */
		uint16_t entry_colour[16];              /* the sprites' CRAM: the level's 1-8, the act's 9-15 */
		uint8_t palette_seen[16];               /* the palettes this frame's sprites use */
		uint8_t entries_taken;                  /* the entries 9-15 the palettes' maps use (bit e - 8) */
		uint8_t line_sprites[192];              /* lines_over's count of each line's sprites (here, not in RAM
		                                           of its own: the stack needs the room) */
		uint16_t rom_tile[65];                  /* the Pocket's tiles 447-511: spa's ROM tile last copied there */
	} act;
} cache;
#define bg_key cache.bg.key
#define bg_hash cache.bg.hash
static uint8_t bg_used[32], bg_used_before[32];         /* the tiles this pass's cells use, the last pass's */
static uint8_t bg_next = 1;
static uint16_t sprite_key[SPRITE_SLOTS];               /* the sprites' tiles: code + 1 (0: nothing); in the act
                                                           the key's low half (the Pocket's tile or spa's ROM's) */
static uint16_t sprite_last_code[64];                   /* each K2GE sprite's tile code last frame, and its tile */
static uint8_t sprite_last_slot[64];
static uint8_t sprite_next;
static uint8_t slot_palette[2][4];                      /* the background's and the sprites' slots: palette id */
static uint8_t first_slot[2];                           /* the slots that can be given: in the act the sprites' 2-3
                                                           (the level's tiles use entries 0-8 of the sprites' line) */
static uint8_t palette_seen[2][32 / 8];                 /* the palettes this pass uses (bits) */
static uint8_t tile_buffer[32];
static uint8_t sat_y[65], sat_xn[128];

/* a 2-bit row byte (4 pixels, the left one in bits 7-6) -> bit plane 0 of them in the low nibble, plane 1 in the
   high one (the left pixel in bit 3); and a byte's bits reversed */
static const uint8_t two_planes[256] = {
#define P(b) ((((b) >> 6 & 1) << 3) | (((b) >> 4 & 1) << 2) | (((b) >> 2 & 1) << 1) | ((b) & 1) \
              | (((b) >> 7 & 1) << 7) | (((b) >> 5 & 1) << 6) | (((b) >> 3 & 1) << 5) | (((b) >> 1 & 1) << 4))
#define P4(b) P(b), P(b + 1), P(b + 2), P(b + 3)
#define P16(b) P4(b), P4(b + 4), P4(b + 8), P4(b + 12)
#define P64(b) P16(b), P16(b + 16), P16(b + 32), P16(b + 48)
	P64(0), P64(64), P64(128), P64(192)
};
static const uint8_t reversed[256] = {
#define R(b) ((((b) & 1) << 7) | (((b) & 2) << 5) | (((b) & 4) << 3) | (((b) & 8) << 1) | (((b) & 16) >> 1) \
              | (((b) & 32) >> 3) | (((b) & 64) >> 5) | (((b) & 128) >> 7))
#define R4(b) R(b), R(b + 1), R(b + 2), R(b + 3)
#define R16(b) R4(b), R4(b + 4), R4(b + 8), R4(b + 12)
#define R64(b) R16(b), R16(b + 16), R16(b + 32), R16(b + 48)
	R64(0), R64(64), R64(128), R64(192)
};

/* ---- the VDP ---- */

static void vdp_address(uint16_t address)
{
	vdp_control = (uint8_t)address;
	vdp_control = (uint8_t)(address >> 8) | 0x40;
}

static void vdp_send(uint16_t address, const uint8_t *bytes, uint8_t count)
{
	__asm__("di");
	vdp_address(address);
	do
		vdp_data = *bytes++;
	while (--count);
	__asm__("ei");
}

static void cram_send(uint8_t entry, uint16_t colour)
{
	__asm__("di");
	vdp_control = entry << 1;
	vdp_control = 0xC0;
	vdp_data = (uint8_t)colour;
	vdp_data = (uint8_t)(colour >> 8);
	__asm__("ei");
}

/* ---- the Pocket's tiles ---- */

/* a tile's row (its 2 bytes, the Pocket's word) as the Game Gear's 4 bit planes in slot s: out[0..3] */
static void tile_row(const uint8_t *bytes, uint8_t slot, uint8_t hflip, uint8_t *out)
{
	const uint8_t left = two_planes[bytes[1]], right = two_planes[bytes[0]];
	uint8_t plane0 = (left << 4) | (right & 0x0F), plane1 = (left & 0xF0) | (right >> 4), mask;

	if (hflip)
	{
		plane0 = reversed[plane0];
		plane1 = reversed[plane1];
	}
	mask = plane0 | plane1;
	out[0] = plane0;
	out[1] = plane1;
	out[2] = slot & 1 ? mask : 0;
	out[3] = slot & 2 ? mask : 0;
}

/* a Pocket's tile (its 16 bytes) in slot s, flipped (0x800 hflip, 0x1000 vflip), to the 32 bytes of a Game Gear
   tile, over what `out` has where its pixel is 0 (with over 0: alone) */
static void draw_bytes(const uint8_t *bytes, uint8_t slot, uint16_t flips, uint8_t *out, uint8_t over)
{
	uint8_t row, mask, *at = out;
	uint8_t planes[4];

	for (row = 0; row < 8; row++, at += 4)
	{
		tile_row(bytes + ((flips & 0x1000 ? 7 - row : row) << 1), slot, flips & 0x800, planes);
		if (over)
		{
			mask = ~(planes[0] | planes[1]);
			at[0] = planes[0] | (at[0] & mask);
			at[1] = planes[1] | (at[1] & mask);
			at[2] = planes[2] | (at[2] & mask);
			at[3] = planes[3] | (at[3] & mask);
		}
		else
			memcpy(at, planes, 4);
	}
}

/* a code (the K2GE's tile 9 bits, slot 2, hflip, vflip) the same way (VIDEO_BANK paged) */
static void draw_code(uint16_t code, uint8_t *out, uint8_t over)
{
	draw_bytes(SLOT2 + 0x2000 + ((code & 0x1FF) << 4), (code >> 9) & 3, code & 0x1800, out, over);
}

/* the empty and opaque marks of the tiles spa wrote since the last pass */
/* the empty and opaque bits of the Pocket's chars spa wrote; whether one of them was empty and is not now */
static uint8_t mark_tiles(void)
{
	uint16_t tile, at;
	uint8_t byte, dirty, row, bit, any, all, filled = 0;
	uint16_t word;

	for (byte = 0; byte < 64; byte++)
	{
		if (!(dirty = screen_tile_dirty[byte]))
			continue;
		for (bit = 1, tile = (uint16_t)byte << 3; bit; bit <<= 1, tile++)
		{
			if (!(dirty & bit))
				continue;
			any = 0;
			all = 1;
			at = 0x2000 + (tile << 4);
			for (row = 0; row < 8; row++, at += 2)
			{
				word = KW(at);
				any |= word != 0;
				if (((word | (word >> 1)) & 0x5555) != 0x5555)
					all = 0;
			}
			if (any && (tile_empty[byte] & bit))
				filled = 1;
			tile_empty[byte] = any ? tile_empty[byte] & ~bit : tile_empty[byte] | bit;
			tile_opaque[byte] = all ? tile_opaque[byte] | bit : tile_opaque[byte] & ~bit;
		}
	}
	return filled;
}

static const uint8_t bit_of[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
#define TILE_BIT(set, tile) ((set)[(tile) >> 3] & bit_of[(tile) & 7])

/* ---- the colour slots ---- */

/* the slot of palette id (0-31: plane 1's 0-15, plane 2's 16-31; the sprites' 0-15) in palettes `which` (0 the
   background's, 1 the sprites'): the one it has, else a free one, else the last */
static uint8_t slot_of(uint8_t which, uint8_t id)
{
	uint8_t slot;

	palette_seen[which][id >> 3] |= bit_of[id & 7];
	for (slot = first_slot[which]; slot < 4; slot++)
		if (slot_palette[which][slot] == id)
			return slot;
	for (slot = first_slot[which]; slot < 4; slot++)
		if (slot_palette[which][slot] == NO_PALETTE)
		{
			slot_palette[which][slot] = id;
			screen_dirty |= SCREEN_PALETTES;
			return slot;
		}
	return 3;
}

/* the slots of palettes the last pass did not use are free again */
static void free_slots(uint8_t which)
{
	uint8_t slot, id;

	for (slot = 0; slot < 4; slot++)
	{
		id = slot_palette[which][slot];
		if (id != NO_PALETTE && !(palette_seen[which][id >> 3] & (bit_of[id & 7])))
			slot_palette[which][slot] = NO_PALETTE;
	}
	memset(palette_seen[which], 0, sizeof(palette_seen[which]));
}

/* the colours of the slots: the background's palette (entries 4s + 1..3, the K2GE's 8280h or 8300h + id * 8), the
   sprites' (16 + 4s + 1..3, 8200h + id * 8) */
static void send_palettes(void)
{
	uint8_t which, slot, c;
	uint16_t base;

	for (which = 0; which < 2; which++)
		for (slot = 0; slot < 4; slot++)
		{
			if (slot_palette[which][slot] == NO_PALETTE)
				continue;
			base = which ? 0x200 + (slot_palette[which][slot] << 3)
			             : 0x280 + (slot_palette[which][slot] << 3);      /* plane 2's ids follow plane 1's */
			for (c = 1; c < 4; c++)
				cram_send((which << 4) + (slot << 2) + c, KW(base + (c << 1)) & 0x0FFF);
		}
}

/* ---- the background's tiles ---- */

static uint16_t hash_of(uint32_t key)
{
	return ((uint16_t)key ^ (uint16_t)(key >> 16) * 7u ^ (uint16_t)(key >> 9)) & (HASH - 1);
}

static uint8_t bg_find(uint32_t key)
{
	uint16_t h = hash_of(key);
	uint8_t tile;

	while ((tile = bg_hash[h]) != 0)
	{
		if (tile != TOMB && bg_key[tile] == key)
			return tile;
		h = (h + 1) & (HASH - 1);
	}
	return 0;
}

static void bg_insert(uint32_t key, uint8_t tile)
{
	uint16_t h = hash_of(key);

	while (bg_hash[h] != 0 && bg_hash[h] != TOMB)
		h = (h + 1) & (HASH - 1);
	bg_hash[h] = tile;
}

static void bg_remove(uint32_t key)
{
	uint16_t h = hash_of(key);
	uint8_t tile;

	while ((tile = bg_hash[h]) != 0)
	{
		if (tile != TOMB && bg_key[tile] == key)
		{
			bg_hash[h] = TOMB;
			return;
		}
		h = (h + 1) & (HASH - 1);
	}
}

/* the tile showing key (a code alone: 0x10000 | code without flips; two: 0x80000000 | front << 16 | back), sent to
   VRAM when it is new; a tile neither this pass nor the last one used is taken first */
static uint8_t bg_tile(uint32_t key)
{
	uint8_t tile = bg_find(key), tries;

	if (!tile)
	{
		for (tries = 0; tries < BG_SLOTS - 1; tries++)
		{
			tile = bg_next;
			bg_next = bg_next == BG_SLOTS - 1 ? 1 : bg_next + 1;
			if (!TILE_BIT(bg_used, tile) && (!TILE_BIT(bg_used_before, tile) || tries > BG_SLOTS / 2))
				break;
		}
		if (bg_key[tile])
			bg_remove(bg_key[tile]);
		bg_key[tile] = key;
		bg_insert(key, tile);
		if (key & 0x80000000UL)
		{
			draw_code((uint16_t)key & 0x1FFF, tile_buffer, 0);          /* the back one, then the front over it */
			draw_code((uint16_t)(key >> 16) & 0x1FFF, tile_buffer, 1);
		}
		else
			draw_code((uint16_t)key & 0x07FF, tile_buffer, 0);
		vdp_send(tile << 5, tile_buffer, 32);
	}
	bg_used[tile >> 3] |= bit_of[tile & 7];
	return tile;
}

/* the cells of the planes to the name table */
static void draw_planes(void)
{
	const uint8_t front2 = K(0x30) & 0x80;
	const uint16_t front_map = front2 ? 0x1800 : 0x1000, back_map = front2 ? 0x1000 : 0x1800;
	const uint8_t front_x = K(front2 ? 0x34 : 0x32), front_y = K(front2 ? 0x35 : 0x33);
	const uint8_t back_x = K(front2 ? 0x32 : 0x34), back_y = K(front2 ? 0x33 : 0x35);
	const uint8_t front_id = front2 ? 16 : 0, back_id = front2 ? 0 : 16;
	uint8_t cx, cy, slot, row[COLUMNS * 2];
	uint16_t front, back, front_code, back_code, entry, tile;
	uint32_t key;

	memcpy(bg_used_before, bg_used, sizeof(bg_used));
	memset(bg_used, 0, sizeof(bg_used));
	for (cy = 0; cy < ROWS; cy++)
	{
		for (cx = 0; cx < COLUMNS; cx++)
		{
			front = KW(front_map + ((((cy << 3) + front_y) >> 3 & 31) << 6) + ((((cx << 3) + front_x) >> 3 & 31) << 1));
			back = KW(back_map + ((((cy << 3) + back_y) >> 3 & 31) << 6) + ((((cx << 3) + back_x) >> 3 & 31) << 1));
			front_code = back_code = 0xFFFF;
			tile = front & 0x1FF;
			if (!TILE_BIT(tile_empty, tile))
			{
				slot = slot_of(0, front_id + ((front >> 9) & 15));
				front_code = tile | (slot << 9) | (front & 0x8000 ? 0x800 : 0) | (front & 0x4000 ? 0x1000 : 0);
			}
			tile = back & 0x1FF;
			if (!TILE_BIT(tile_empty, tile) && (front_code == 0xFFFF || !TILE_BIT(tile_opaque, front & 0x1FF)))
			{
				slot = slot_of(0, back_id + ((back >> 9) & 15));
				back_code = tile | (slot << 9) | (back & 0x8000 ? 0x800 : 0) | (back & 0x4000 ? 0x1000 : 0);
			}
			if (front_code == 0xFFFF && back_code == 0xFFFF)
				entry = 0;
			else if (front_code == 0xFFFF || back_code == 0xFFFF)
			{
				if (front_code == 0xFFFF)
					front_code = back_code;
				key = 0x10000UL | (front_code & 0x7FF);
				entry = bg_tile(key) | (front_code & 0x800 ? 0x200 : 0) | (front_code & 0x1000 ? 0x400 : 0);
			}
			else
			{
				key = 0x80000000UL | ((uint32_t)front_code << 16) | back_code;
				entry = bg_tile(key);
			}
			row[cx << 1] = (uint8_t)entry;
			row[(cx << 1) + 1] = (uint8_t)(entry >> 8);
		}
		vdp_send(0x3800 + (((FIRST_ROW + cy) * 32 + FIRST_COLUMN) << 1), row, COLUMNS * 2);
	}
}

/* ---- the sprites ---- */

/* the sprite tile (0-191) showing code (tile, slot, hflip, vflip), sent when new */
static uint8_t sprite_tile(uint16_t code)
{
	uint8_t tile;

	for (tile = 0; tile < SPRITE_SLOTS; tile++)
		if (sprite_key[tile] == code + 1)
			return tile;
	tile = sprite_next;
	sprite_next = sprite_next == SPRITE_SLOTS - 1 ? 0 : sprite_next + 1;
	sprite_key[tile] = code + 1;
	draw_code(code, tile_buffer, 0);
	vdp_send((256 + tile) << 5, tile_buffer, 32);
	return tile;
}

static void draw_sprites(void)
{
	uint8_t i, count = 0, x = 0, y = 0, slot, tile;
	uint16_t data, code;
	int16_t sx, sy;

	for (i = 0; i < 64; i++)
	{
		data = KW(0x800 + (i << 2));
		x = data & 0x0400 ? x + K(0x802 + (i << 2)) : K(0x20) + K(0x802 + (i << 2));
		y = data & 0x0200 ? y + K(0x803 + (i << 2)) : K(0x21) + K(0x803 + (i << 2));
		if (!(data & 0x1800) || TILE_BIT(tile_empty, data & 0x1FF))
			continue;
		slot = slot_of(1, K(0xC00 + i) & 15);
		code = (data & 0x1FF) | (slot << 9) | (data & 0x8000 ? 0x800 : 0) | (data & 0x4000 ? 0x1000 : 0);
		if (sprite_last_code[i] == code && sprite_key[sprite_last_slot[i]] == code + 1)
			tile = sprite_last_slot[i];
		else
		{
			tile = sprite_tile(code);
			sprite_last_code[i] = code;
			sprite_last_slot[i] = tile;
		}
		sx = 48 + (int16_t)x;
		sy = 20 + (int16_t)(y >= 0xF8 ? (int8_t)y : y);
		if (x >= 160 || sy < 24 - 8 || sy >= 24 + 144)
			continue;
		sat_y[count] = (uint8_t)(sy - 1);
		sat_xn[count << 1] = (uint8_t)sx;
		sat_xn[(count << 1) + 1] = tile;
		count++;
	}
	sat_y[count] = 0xD0;
	vdp_send(0x3F00, sat_y, count + 1);
	if (count)
		vdp_send(0x3F80, sat_xn, count << 1);
}

/* ---- the pass ---- */

/* the screens' layer takes the VDP (from the act's layer, or at the start): no tile of the act's is kept */
void screen_start(void) __banked
{
	memset(bg_key, 0, sizeof(bg_key));
	memset(bg_hash, 0, sizeof(bg_hash));
	memset(bg_used, 0, sizeof(bg_used));
	memset(sprite_key, 0, sizeof(sprite_key));
	memset(sprite_last_code, 0xFF, sizeof(sprite_last_code));
	memset(slot_palette, NO_PALETTE, sizeof(slot_palette));
	first_slot[1] = 0;
	memset(tile_buffer, 0, sizeof(tile_buffer));
	vdp_send(0x0000, tile_buffer, 32);                  /* tile 0: blank */
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(SCROLL_Y);
	memset(screen_tile_dirty, 0xFF, sizeof(screen_tile_dirty));
	screen_dirty = SCREEN_ALL;
}

/* ---- the act's sprites ----

   In the act spa's CopySprToVDP copies nothing (spa_video.c): its sprites are read here from spa's RAM, as it would
   copy them (SpriteRAM is the K2GE's sprite table, SpritePalIDs its palette codes), and the tiles it would copy to
   the Pocket's 447 on (SpriteTileIDs' SprTileCount tiles of SpriteTiles) straight from spa's ROM. A sprite tile is
   kept in VRAM under a key: its low half the Pocket's tile (below 447) or spa's ROM tile, its high half ACT_*, the
   flips and the CRAM entries of its palette's 3 colours. The sprites have the entries 9-15 of their palette (the
   level's colours take 1-8): a colour goes to a level's entry of the same colour, else to a free one, else to the
   nearest entry (a palette at a time would leave Sonic in the rings' colours). */

#define ACT_VALID 0x8000
#define ACT_ROM 0x4000                                  /* the low half is spa's ROM tile */
#define ACT_HFLIP 0x2000
#define ACT_VFLIP 0x1000
#define ACT_MAP 0x0FFF                                  /* the GG entries of the Pocket's colours 1-3, 4 bits each */
#define FIRST_FREE_ENTRY 9                              /* the level's colours take the sprites' entries 1-8 */
#define SPRITE_RAM 0x0B6Eu                              /* spa's, in SLOT2 with WORK_RAM_BANK paged */
#define SPRITE_TILE_IDS 0x0C6Eu
#define SPRITE_TILE_COUNT 0x0CEEu
#define SPRITE_PALETTE_IDS 0x0CF0u
#define PALETTE_RAM 0x0EF8u
#define SPRITE_TILES 0x20CB34UL                         /* spa's SpriteTiles, in its ROM */
#define FIRST_COPIED 447                                /* the Pocket's tile CopySprToVDP copies the first to */
#define COPIED 65
#define NO_TILE 0xFFFF

extern const unsigned char spa_bank_gg[0x80];
extern const unsigned char level_palette[64];            /* the act's CRAM (level.c): the sprites' 16 from 32 */
extern const unsigned char level_kept_entries;          /* its entries 9-15 the level's cells use too (pack.py; bit
                                                           e - 8): the sprites' colours it shares, never given away */
uint8_t screen_sprites_new;                             /* spa_video.c's CopySprToVDP: spa has a new frame's sprites */
static uint8_t act_tombs;
static uint8_t rom_bytes[16];
static uint8_t act_slot_used[SPRITE_SLOTS / 8];         /* the slots the SAT this pass is making shows (bits): taking
                                                           one for another key would change a sprite already placed */

static uint8_t act_hash_of(uint16_t low, uint16_t high)
{
	return (uint8_t)low ^ (uint8_t)((uint8_t)(low >> 8) * 5u) ^ (uint8_t)((uint8_t)high * 3u) ^ (uint8_t)(high >> 8);
}

static void act_insert(uint16_t low, uint16_t high, uint8_t tile)
{
	uint8_t h = act_hash_of(low, high);

	while (cache.act.hash[h] != 0 && cache.act.hash[h] != TOMB)
		h++;
	if (cache.act.hash[h] == TOMB)
		act_tombs--;
	cache.act.hash[h] = tile + 1;
}

/* the hash again from the tiles' keys, without its tombs */
static void act_rehash(void)
{
	uint8_t tile;

	memset(cache.act.hash, 0, sizeof(cache.act.hash));
	act_tombs = 0;
	for (tile = 0; tile < SPRITE_SLOTS; tile++)
		if (cache.act.key_high[tile])
			act_insert(sprite_key[tile], cache.act.key_high[tile], tile);
}

/* the sprite tile with this key + 1 (0: none) */
static uint8_t act_find(uint16_t low, uint16_t high)
{
	uint8_t h = act_hash_of(low, high), entry;

	while ((entry = cache.act.hash[h]) != 0)
	{
		if (entry != TOMB && sprite_key[entry - 1] == low && cache.act.key_high[entry - 1] == high)
			return entry;
		h++;
	}
	return 0;
}

static void act_forget(uint8_t tile)
{
	uint8_t h = act_hash_of(sprite_key[tile], cache.act.key_high[tile]), entry;

	while ((entry = cache.act.hash[h]) != 0)
	{
		if (entry == tile + 1)
		{
			cache.act.hash[h] = TOMB;
			act_tombs++;
			break;
		}
		h++;
	}
	cache.act.key_high[tile] = 0;
}

/* a Pocket's tile (16 bytes) to a Game Gear tile whose colours 1-3 are the entries of high's ACT_MAP, flipped by its
   ACT_HFLIP and ACT_VFLIP */
static void draw_mapped(const uint8_t *bytes, uint16_t high, uint8_t *out)
{
	/* static, and the map's bits as masks once a tile (it tested 12 bits a row) */
	static uint8_t row, left, right, plane0, plane1, one, two, three;
	static uint8_t mask1[4], mask2[4], mask3[4];
	static const uint8_t *at;

	mask1[0] = high & 0x001 ? 0xFF : 0, mask1[1] = high & 0x002 ? 0xFF : 0;
	mask1[2] = high & 0x004 ? 0xFF : 0, mask1[3] = high & 0x008 ? 0xFF : 0;
	mask2[0] = high & 0x010 ? 0xFF : 0, mask2[1] = high & 0x020 ? 0xFF : 0;
	mask2[2] = high & 0x040 ? 0xFF : 0, mask2[3] = high & 0x080 ? 0xFF : 0;
	mask3[0] = high & 0x100 ? 0xFF : 0, mask3[1] = high & 0x200 ? 0xFF : 0;
	mask3[2] = high & 0x400 ? 0xFF : 0, mask3[3] = high & 0x800 ? 0xFF : 0;
	for (row = 0; row < 8; row++, out += 4)
	{
		at = bytes + ((high & ACT_VFLIP ? 7 - row : row) << 1);
		left = two_planes[at[1]];
		right = two_planes[at[0]];
		plane0 = (left << 4) | (right & 0x0F);
		plane1 = (left & 0xF0) | (right >> 4);
		if (high & ACT_HFLIP)
		{
			plane0 = reversed[plane0];
			plane1 = reversed[plane1];
		}
		one = plane0 & ~plane1;
		two = plane1 & ~plane0;
		three = plane0 & plane1;
		out[0] = (one & mask1[0]) | (two & mask2[0]) | (three & mask3[0]);
		out[1] = (one & mask1[1]) | (two & mask2[1]) | (three & mask3[1]);
		out[2] = (one & mask1[2]) | (two & mask2[2]) | (three & mask3[2]);
		out[3] = (one & mask1[3]) | (two & mask2[3]) | (three & mask3[3]);
	}
}

static uint8_t colour_distance(uint16_t a, uint16_t b)
{
	uint8_t d = 0, i, x, y;

	for (i = 0; i < 3; i++, a >>= 4, b >>= 4)
	{
		x = a & 15;
		y = b & 15;
		d += x > y ? x - y : y - x;
	}
	return d;
}

/* the sprites' CRAM entry showing colour: the level's or one taken with it, else a free one (9-15) given it, else
   the nearest of those */
static uint8_t entry_of(uint16_t colour)
{
	uint8_t e, best = 1, distance, best_distance = 0xFF;

	for (e = 1; e < 16; e++)
		if ((e < FIRST_FREE_ENTRY || cache.act.entries_taken & bit_of[e - 8]) && cache.act.entry_colour[e] == colour)
			return e;
	for (e = FIRST_FREE_ENTRY; e < 16; e++)
		if (!(cache.act.entries_taken & bit_of[e - 8]))
		{
			cache.act.entries_taken |= bit_of[e - 8];
			cache.act.entry_colour[e] = colour;
			cram_send(16 + e, colour);
			return e;
		}
	for (e = 1; e < 16; e++)
		if ((distance = colour_distance(colour, cache.act.entry_colour[e])) < best_distance)
		{
			best_distance = distance;
			best = e;
		}
	return best;
}

/* a sprite palette's 3 entries (ACT_MAP), from its colours in spa's PaletteRAM (WORK_RAM_BANK paged): the last
   frame's while its colours are the same */
static uint16_t palette_entries(uint8_t id)
{
	const uint8_t *line;
	uint16_t colour, map = 0;
	uint8_t c, same;

	if (cache.act.palette_seen[id])
		return cache.act.palette_map[id];
	cache.act.palette_seen[id] = 1;
	line = SLOT2 + PALETTE_RAM + id * 6;
	same = cache.act.palette_map[id] != 0;
	for (c = 0; c < 3; c++)
		if (((line[c << 1] | (line[(c << 1) + 1] << 8)) & 0x0FFF) != cache.act.palette_colours[id][c])
			same = 0;
	if (same)
		return cache.act.palette_map[id];
	for (c = 0; c < 3; c++)
	{
		colour = (line[c << 1] | (line[(c << 1) + 1] << 8)) & 0x0FFF;
		cache.act.palette_colours[id][c] = colour;
		map |= (uint16_t)entry_of(colour) << (c << 2);
	}
	return cache.act.palette_map[id] = map;
}

/* the entries 9-15 that the palettes this frame used keep (and the level's, always); the other palettes' maps are made again when used */
static void free_entries(void)
{
	uint8_t id, c, e;

	cache.act.entries_taken = level_kept_entries;
	for (id = 0; id < 16; id++)
	{
		if (!cache.act.palette_seen[id])
		{
			cache.act.palette_map[id] = 0;
			continue;
		}
		for (c = 0; c < 3; c++)
			if ((e = (cache.act.palette_map[id] >> (c << 2)) & 15) >= FIRST_FREE_ENTRY)
				cache.act.entries_taken |= bit_of[e - 8];
	}
	memset(cache.act.palette_seen, 0, sizeof(cache.act.palette_seen));
}

/* the sprite tile showing the key, made and sent to VRAM when new (WORK_RAM_BANK paged, as it leaves it) */
/* a sprite slot's tile drawn in VRAM from its key (spa's ROM tile or the Pocket's char), its empty bit set */
static void act_draw(uint8_t tile)
{
	uint16_t low = sprite_key[tile], high = cache.act.key_high[tile];
	uint8_t i, first, any = 0;
	uint32_t address;
	uint16_t offset;
	const uint8_t *bytes = rom_bytes;

	if (high & ACT_ROM)
	{
		address = SPRITE_TILES + ((uint32_t)low << 4);
		offset = (uint16_t)address & 0x3FFF;
		SMS_disableSRAM();
		SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
		if (offset <= 0x4000 - 16)
			memcpy(rom_bytes, SLOT2 + offset, 16);
		else                                            /* across two of spa's banks */
		{
			first = (uint8_t)(0x4000 - offset);
			memcpy(rom_bytes, SLOT2 + offset, first);
			SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80 + 1]);
			memcpy(rom_bytes + first, SLOT2, 16 - first);
		}
	}
	else
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		memcpy(rom_bytes, SLOT2 + 0x2000 + (low << 4), 16);
	}
	SMS_enableSRAMBank(WORK_RAM_BANK);
	for (i = 0; i < 16; i++)
		any |= bytes[i];
	if (any)
		cache.act.empty[tile >> 3] &= ~(bit_of[tile & 7]);
	else
		cache.act.empty[tile >> 3] |= bit_of[tile & 7];
	draw_mapped(bytes, high, tile_buffer);
	vdp_send((256 + tile) << 5, tile_buffer, 32);
}

static uint8_t act_tile(uint16_t low, uint16_t high)
{
	uint8_t entry = act_find(low, high), tile;

	if (entry)
		return entry - 1;
	if (act_tombs > 48)
		act_rehash();
	do                                              /* never a slot a sprite of this pass shows: 64 of 192 at most */
	{
		tile = sprite_next;
		sprite_next = sprite_next == SPRITE_SLOTS - 1 ? 0 : sprite_next + 1;
	} while (TILE_BIT(act_slot_used, tile));
	if (cache.act.key_high[tile])
		act_forget(tile);
	sprite_key[tile] = low;
	cache.act.key_high[tile] = high;
	act_insert(low, high, tile);
	act_draw(tile);
	return tile;
}

/* spa's sprites to the SAT (WORK_RAM_BANK paged, as it leaves it) */
/* where lines_over counts (the act's cache's, set by screen_act_start: global, for its assembly) */
uint8_t *screen_line_sprites;

/* the GG's VDP shows 8 sprites on a line, the K2GE more: whether a line of sat_y's first `count` has more than 8
   (4 rings in a row are 8 already, and Sonic among them lost his body) */
static uint8_t lines_over(uint8_t count) __naked
{
	/* each line starts at 7 and its count + 7 is ORed into C: a line of 9 or more sets bit 4 (in asm: the C was
	   24,000 cycles a frame). count in A, the answer in A (sdcccall(1)) */
	(void)count;
	__asm
	cp	a, #9
	jr	nc, 1$
	xor	a, a
	ret
1$:
	push	af
	ld	hl, (_screen_line_sprites)
	ld	d, h
	ld	e, l
	inc	de
	ld	bc, #191
	ld	(hl), #7
	ldir
	pop	af
	ld	b, a
	ld	c, #0
	ld	de, #_sat_y
2$:
	ld	a, (de)
	inc	de
	cp	a, #184
	jr	nc, 4$
	inc	a
	ld	hl, (_screen_line_sprites)
	add	a, l
	ld	l, a
	adc	a, h
	sub	a, l
	ld	h, a
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
	inc	hl
	ld	a, (hl)
	inc	a
	ld	(hl), a
	or	a, c
	ld	c, a
4$:
	djnz	2$
	ld	a, c
	and	a, #0xF0
	ret
	__endasm;
}

/* when a line has more than the VDP shows: every other frame the sprites in the reverse order, so that those the
   VDP leaves out take turns (they flicker, as the GG's own games do) instead of one being always gone */
static void take_turns(uint8_t count)
{
	static uint8_t turn, k, j, t;

	turn ^= 1u;
	if (!turn)
		return;
	for (k = 0, j = count - 1u; k < j; k++, j--)
	{
		t = sat_y[k], sat_y[k] = sat_y[j], sat_y[j] = t;
		t = sat_xn[k << 1], sat_xn[k << 1] = sat_xn[j << 1], sat_xn[j << 1] = t;
		t = sat_xn[(k << 1) + 1], sat_xn[(k << 1) + 1] = sat_xn[(j << 1) + 1], sat_xn[(j << 1) + 1] = t;
	}
}

static void draw_act_sprites(void)
{
	/* static, and bytes: SDCC's locals are IX's, 19 cycles a byte, and its 16-bit work on statics goes through them
	   too (the loop was 1,800 cycles a sprite, its first line 450) */
	static uint8_t i, count, x, y, tile, copied, offset_x, offset_y, flags;
	static uint16_t low, high;
	static const uint8_t *sprite;
	static uint8_t *ys, *xns;

	count = x = y = 0;
	SMS_enableSRAMBank(VIDEO_BANK);
	offset_x = K(0x20);
	offset_y = K(0x21);
	SMS_enableSRAMBank(WORK_RAM_BANK);
	copied = SLOT2[SPRITE_TILE_COUNT];
	if (copied > 64)
		copied = 64;
	memcpy(cache.act.rom_tile, SLOT2 + SPRITE_TILE_IDS, (uint16_t)copied << 1);  /* (little-endian words) */
	ys = sat_y;
	xns = sat_xn;
	memset(act_slot_used, 0, sizeof(act_slot_used));
	for (i = 0, sprite = SLOT2 + SPRITE_RAM; i < 64; i++, sprite += 4)
	{
		/* the K2GE's sprite: its tile's low 8 bits, then 80 H flip, 40 V flip, 18 the priority (0: not shown), 04 x
		   after the last's, 02 y after the last's, 01 the tile's bit 8; then x and y */
		flags = sprite[1];
		x = (flags & 0x04 ? x : offset_x) + sprite[2];
		y = (flags & 0x02 ? y : offset_y) + sprite[3];
		if (!(flags & 0x18))
			continue;
		low = sprite[0];
		if (flags & 0x01)
			low |= 0x100;
		high = ACT_VALID;
		if (low >= FIRST_COPIED)
		{
			low = cache.act.rom_tile[low - FIRST_COPIED];
			if (low == NO_TILE)
				continue;
			high |= ACT_ROM;
		}
		else if (TILE_BIT(tile_empty, low))
			continue;
		tile = SLOT2[SPRITE_PALETTE_IDS + i] & 15;
		high |= cache.act.palette_seen[tile] ? cache.act.palette_map[tile] : palette_entries(tile);
		if (flags & 0x80)
			high |= ACT_HFLIP;
		if (flags & 0x40)
			high |= ACT_VFLIP;
		tile = sprite_last_slot[i];
		if (sprite_last_code[i] != low || cache.act.last_high[i] != high || sprite_key[tile] != low
		    || cache.act.key_high[tile] != high)
		{
			tile = act_tile(low, high);
			sprite_last_code[i] = low;
			cache.act.last_high[i] = high;
			sprite_last_slot[i] = tile;
		}
		act_slot_used[tile >> 3] |= bit_of[tile & 7];
		if (TILE_BIT(cache.act.empty, tile))
			continue;
		/* on the GG's screen: x + 48 for x below 160; y + 20, y F8-FF being -8 to -1, shown from 16 to 167 (y
		   below 148 or from FC), the SAT's y one less */
		if (x >= 160 || (y >= 148 && y < 0xFC))
			continue;
		*ys++ = (uint8_t)(y + 19);
		*xns++ = (uint8_t)(x + 48);
		*xns++ = tile;
		count++;
	}
	if (lines_over(count))
		take_turns(count);
	sat_y[count] = 0xD0;
	vdp_send(0x3F00, sat_y, count + 1);
	if (count)
		vdp_send(0x3F80, sat_xn, count << 1);
}

/* the act's layer has the VDP (level.c): the sprites only, in VRAM's 256-447 and the sprites' entries 9-11 and 13-15 */
void screen_act_start(void) __banked
{
	uint8_t i;

	memset(&cache.act, 0, sizeof(cache.act));
	memset(cache.act.rom_tile, 0xFF, sizeof(cache.act.rom_tile));
	screen_line_sprites = cache.act.line_sprites;
	for (i = 1; i < 16; i++)
		if (i < FIRST_FREE_ENTRY || level_kept_entries & bit_of[i - 8])
			cache.act.entry_colour[i] = level_palette[32 + (i << 1)] | (level_palette[33 + (i << 1)] << 8);
	cache.act.entries_taken = level_kept_entries;
	act_tombs = 0;
	sprite_next = 0;
	memset(sprite_key, 0, sizeof(sprite_key));
	memset(sprite_last_code, 0xFF, sizeof(sprite_last_code));
	memset(slot_palette[1], NO_PALETTE, sizeof(slot_palette[1]));
	first_slot[1] = 2;
	memset(screen_tile_dirty, 0xFF, sizeof(screen_tile_dirty));
	screen_dirty = SCREEN_ALL;
	screen_sprites_new = 1;
}

/* a frame of the act: spa's sprites when it made new ones (their colours from spa's PaletteRAM, lines of 3 colours, 6
   bytes, the sprites' first: spa's ApplyPalettes does not run in the act); VIDEO_BANK paged by the caller, and paged
   when it ends */
void screen_act_frame(void) __banked
{
	uint8_t dirty = screen_dirty, tile, was_empty;

	screen_dirty = 0;
	if (dirty & SCREEN_TILES)
	{
		/* the sprites' tiles showing a Pocket's char spa wrote (the rings' turning, every 4 frames) drawn again in
		   their slots: the sprites stay where they are, unless a tile left out as empty is not now */
		if (mark_tiles())
			screen_sprites_new = 1;
		for (tile = 0; tile < SPRITE_SLOTS; tile++)
			if (cache.act.key_high[tile] && !(cache.act.key_high[tile] & ACT_ROM)
			    && TILE_BIT(screen_tile_dirty, sprite_key[tile]))
			{
				was_empty = TILE_BIT(cache.act.empty, tile);
				act_draw(tile);
				if (was_empty && !TILE_BIT(cache.act.empty, tile))
					screen_sprites_new = 1;
			}
		memset(screen_tile_dirty, 0, sizeof(screen_tile_dirty));
		SMS_enableSRAMBank(VIDEO_BANK);
	}
	if (!screen_sprites_new)
		return;
	screen_sprites_new = 0;
	draw_act_sprites();
	free_entries();
	SMS_enableSRAMBank(VIDEO_BANK);
}

/* a frame of the screens: what spa wrote that shows, to the VDP (with VIDEO_BANK paged by the caller) */
void screen_frame(void) __banked
{
	uint8_t dirty = screen_dirty;

	screen_dirty = 0;
	if (dirty & SCREEN_TILES)
	{
		mark_tiles();
		memset(bg_key, 0, sizeof(bg_key));              /* a tile written may be in any of them */
		memset(bg_hash, 0, sizeof(bg_hash));
		memset(sprite_key, 0, sizeof(sprite_key));
		memset(screen_tile_dirty, 0, sizeof(screen_tile_dirty));
	}
	if (dirty & (SCREEN_MAPS | SCREEN_TILES | SCREEN_PALETTES))
	{
		draw_planes();
		free_slots(0);
	}
	if (dirty & (SCREEN_SPRITES | SCREEN_TILES | SCREEN_PALETTES))
	{
		draw_sprites();
		free_slots(1);
	}
	if ((dirty | screen_dirty) & SCREEN_PALETTES)
		send_palettes();
	screen_dirty &= ~SCREEN_PALETTES;
}
#endif
