/* spa-gg: the screens out of the act (the SEGA logo, the title, the menus, ...): the K2GE's memory, as spa's own
   copies leave it in the cartridge's RAM bank 1 (board.c, spa_video.c), turned into the Game Gear's VDP.

   The planes: each of the screen's cells (20x19, the Pocket's 160x152) is plane 1's and plane 2's cell under it at
   their scroll (by whole cells), the front one over the back one (8030h's bit 7: plane 2 in front). A cell of one
   plane only (or whose front tile has no transparent pixel) is that tile in its palette's colours, its flips the
   Game Gear's; a cell of both is a tile made of the two. The colours: each of the Pocket's palettes the screen uses
   (its planes' 32, 16 a plane, and its sprites' 16) has its 3 colours in CRAM entries of one of the Game Gear's two
   lines, the background's (1-15) or the sprites' (17-31, which the background's tiles can show too: a name table
   entry's bit 11), a Pocket pixel c the entry of its colour c (0 the back colour, entries 0 and 16). A colour goes to
   an entry of the line with the same colour, else to a free one, else to the nearest: the sprites' palettes take the
   sprites' line, the planes' the background's while there is room, then the sprites'.
   The sprites: the K2GE's 64 (their chains, the offset at 8020h), each a Game Gear sprite whose tile is the Pocket's
   in its palette's colours, flipped as asked (the Game Gear's sprites do not flip), in VRAM's tiles 256-447.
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
#define BG_SLOTS 255                                    /* VRAM tiles 1-254 (0: blank) in bg_key */
#define BG_LAST 383                                     /* and 257-383: the sprites' 256-383, the screens' sprites
                                                           taking 384-447 only (the title shows 288 tiles) */
#define SPRITE_SLOTS 192                                /* VRAM tiles 256-447 */
#define SCREEN_SPRITES_FIRST 128                        /* the screens' sprite tiles: VRAM 384-447 */
#define HASH 512
#define TOMB 0xFF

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
		uint8_t hash[256];                      /* key's hash -> its first sprite tile + 1 (0: none) */
		uint8_t chain[SPRITE_SLOTS];            /* the next tile + 1 of the same hash (0: none) */
		uint8_t empty[SPRITE_SLOTS / 8];        /* the sprite tiles with no pixel shown */
		uint16_t palette_map[16];               /* each sprite palette's entries (ACT_MAP), 0: none yet */
		uint8_t palette_colours[16][6];         /* the colours they were given for (spa's bytes) */
		uint16_t entry_colour[16];              /* the sprites' CRAM: the level's 1-8, the act's 9-15 */
		uint8_t palette_taken[16];              /* the entries 9-15 its map has (bit e - 8) */
		uint8_t entries_taken;                  /* the entries 9-15 the palettes' maps use (bit e - 8) */
		uint8_t line_sprites[192];              /* lines_over's count of each line's sprites (here, not in RAM
		                                           of its own: the stack needs the room) */
	} act;
} cache;
#define bg_key cache.bg.key
#define bg_hash cache.bg.hash
static uint16_t bg_next = 1;
static uint16_t sprite_key[SPRITE_SLOTS];               /* the sprites' tiles: code + 1 (0: nothing); in the act
                                                           the key's low half (the Pocket's tile or spa's ROM's) */
static uint16_t sprite_last_code[64];                   /* each K2GE sprite's tile code last frame, and its tile */
static uint8_t sprite_last_slot[64];
static uint8_t sprite_next;
/* the colours' tables (the GG's RAM has no room for them): in the K2GE's memory as board.c keeps it (VIDEO_BANK, paged
   while the screens' layer runs), at 8900h-8BD5h, which the K2GE does not have and spa never writes (its ClearSprites
   clears 8800h-88FFh) */
#define PALETTES 48                                     /* the planes' 0-31 (plane 1's 0-15), the sprites' 32-47 */
#define FIRST_SPRITE_PALETTE 32
#define NO_LINE 0xFF
static __at(0x8900) uint8_t palette_entry[PALETTES][3]; /* the CRAM entries (1-15 of its line) of its colours 1-3 */
static __at(0x8990) uint8_t palette_line[PALETTES];     /* its line (bit 0), the colours given the nearest entry
                                                           (bits 1-3); NO_LINE: no entries */
static __at(0x89C0) uint16_t entry_colour[32];          /* the CRAM (line * 16 + entry) */
static __at(0x8A00) uint8_t entry_users[32];            /* the palettes' colours that have it */
static __at(0x8A20) uint16_t entry_wanted[32];          /* colours_changed's: the colour its palettes want */
static __at(0x8A60) uint8_t entry_torn[32];             /* ... and whether they want two */
static __at(0x8A80) uint8_t palette_seen[PALETTES];     /* the palettes this pass uses */
static __at(0x8AB0) uint16_t back_entry_colour;         /* the sprites' line's entry 0 (the background's is main.c's) */
static __at(0x8AB2) uint8_t pairs_stale;                /* the palettes' entries changed: the cells of two tiles too */
static __at(0x8AB3) uint8_t repack;                     /* a sprites' palette took the nearest colours: all again, the
                                                           sprites' first (2 while they are given) */
static __at(0x8AC0) uint8_t pair_line[16][16];          /* a cell of two tiles whose palettes are in different lines:
                                                           the line it is drawn in, by the front plane's palette and
                                                           the back one's (NO_LINE: not worked out yet) */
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

/* draw_bytes' (static, in the colours' bank: SDCC reaches a static at its address, a local through IX): a palette's
   entries as masks, for each of the Game Gear's 4 bit planes whether the Pocket's pixels 1, 2, 3 set it (as the act's
   draw_mapped) */
static __at(0x8BC0) uint8_t mask1[4];
static __at(0x8BC4) uint8_t mask2[4];
static __at(0x8BC8) uint8_t mask3[4];
/* (one to a line: __at gives a list of them all one address) */
static __at(0x8BCC) uint8_t draw_row;
static __at(0x8BCD) uint8_t draw_left;
static __at(0x8BCE) uint8_t draw_right;
static __at(0x8BCF) uint8_t draw_plane0;
static __at(0x8BD0) uint8_t draw_plane1;
static __at(0x8BD1) uint8_t draw_one;
static __at(0x8BD2) uint8_t draw_two;
static __at(0x8BD3) uint8_t draw_three;
static __at(0x8BD4) const uint8_t *draw_at;
static __at(0x8BD6) uint8_t bg_tombs;                   /* the TOMBs in bg_hash */
static __at(0x8D00) uint32_t bg_key_high[128];          /* bg_key of the tiles 256-383 (256: none) */
static __at(0x8F00) uint8_t bg_hash_high[HASH / 8];     /* each bg_hash entry's tile's bit 8 (its low byte in bg_hash:
                                                           0 empty, TOMB a key taken away, never tile 256 or 255) */
static __at(0x8F40) uint8_t bg_used[48];                /* the tiles this pass's cells use (bits), the last pass's */
static __at(0x8F70) uint8_t bg_used_before[48];
static __at(0x8FA0) uint8_t sprite_used[8];             /* the screens' sprite tiles (128-191) this pass's sprites
                                                           show (bits), the last pass's */
static __at(0x8FA8) uint8_t sprite_used_before[8];
#define BG_KEY(tile) (*((tile) < 256 ? &bg_key[(uint8_t)(tile)] : &bg_key_high[(uint8_t)(tile)]))
static __at(0x8BD8) uint8_t force_line;                 /* the line give puts a planes' palette in (NO_LINE: its own
                                                           choice) */
static __at(0x8BDA) uint16_t held_entries;             /* move_palette's: held_line's entries kept for the tiles of
                                                           a palette moved to the other line until they are drawn
                                                           again (not to be some other palette's nearest) */
static __at(0x8BDC) uint8_t held_line;

/* fits'; (after cross_cost, and after sprite_used_before) */
static __at(0x8CC0) uint8_t sim_users[32];
static __at(0x8FB0) uint16_t sim_colour[32];
static __at(0x8CE0) uint8_t held_count[16];             /* move_palettes': the uses of held_line's entries held */
static __at(0x8BD7) uint8_t free_from;                  /* free_tile's first search this pass that found some (0
                                                           neither pass's, 32 not this pass's, 64 none) */

static void planes_of(const uint8_t *entries)
{
	const uint8_t e1 = entries[0], e2 = entries[1], e3 = entries[2];

	mask1[0] = e1 & 1 ? 0xFF : 0, mask1[1] = e1 & 2 ? 0xFF : 0, mask1[2] = e1 & 4 ? 0xFF : 0, mask1[3] = e1 & 8 ? 0xFF : 0;
	mask2[0] = e2 & 1 ? 0xFF : 0, mask2[1] = e2 & 2 ? 0xFF : 0, mask2[2] = e2 & 4 ? 0xFF : 0, mask2[3] = e2 & 8 ? 0xFF : 0;
	mask3[0] = e3 & 1 ? 0xFF : 0, mask3[1] = e3 & 2 ? 0xFF : 0, mask3[2] = e3 & 4 ? 0xFF : 0, mask3[3] = e3 & 8 ? 0xFF : 0;
}

/* a Pocket's tile (its 16 bytes) in planes_of's colours, flipped (bit 0 hflip, bit 1 vflip), to the 32 bytes of a
   Game Gear tile, over what `out` has where its pixel is 0 (with over 0: alone) */
static void draw_bytes(const uint8_t *bytes, uint8_t flips, uint8_t *out, uint8_t over)
{
	for (draw_row = 0; draw_row < 8; draw_row++, out += 4)
	{
		draw_at = bytes + ((flips & 2 ? 7 - draw_row : draw_row) << 1);
		draw_left = two_planes[draw_at[1]];
		draw_right = two_planes[draw_at[0]];
		draw_plane0 = (draw_left << 4) | (draw_right & 0x0F);
		draw_plane1 = (draw_left & 0xF0) | (draw_right >> 4);
		if (flips & 1)
		{
			draw_plane0 = reversed[draw_plane0];
			draw_plane1 = reversed[draw_plane1];
		}
		draw_one = draw_plane0 & ~draw_plane1;
		draw_two = draw_plane1 & ~draw_plane0;
		draw_three = draw_plane0 & draw_plane1;
		if (over)
		{
			draw_left = ~(draw_plane0 | draw_plane1);  /* (what is under shows) */
			out[0] = (draw_one & mask1[0]) | (draw_two & mask2[0]) | (draw_three & mask3[0]) | (out[0] & draw_left);
			out[1] = (draw_one & mask1[1]) | (draw_two & mask2[1]) | (draw_three & mask3[1]) | (out[1] & draw_left);
			out[2] = (draw_one & mask1[2]) | (draw_two & mask2[2]) | (draw_three & mask3[2]) | (out[2] & draw_left);
			out[3] = (draw_one & mask1[3]) | (draw_two & mask2[3]) | (draw_three & mask3[3]) | (out[3] & draw_left);
		}
		else
		{
			out[0] = (draw_one & mask1[0]) | (draw_two & mask2[0]) | (draw_three & mask3[0]);
			out[1] = (draw_one & mask1[1]) | (draw_two & mask2[1]) | (draw_three & mask3[1]);
			out[2] = (draw_one & mask1[2]) | (draw_two & mask2[2]) | (draw_three & mask3[2]);
			out[3] = (draw_one & mask1[3]) | (draw_two & mask2[3]) | (draw_three & mask3[3]);
		}
	}
}

#define CODE_TILE 0x01FF                                /* a code: the K2GE's tile, its palette, the flips */
#define CODE_PALETTE(code) (((code) >> 9) & 31)
#define CODE_HFLIP 0x4000
#define CODE_VFLIP 0x8000
#define CODE_FLIPS(code) ((uint8_t)((code) >> 14))

/* the colours of palette id in line `line`: its own entries, or (a cell of two tiles whose palettes are in different
   lines: the back one in the front one's) for each colour the line's entry of that colour, else the nearest */
static uint8_t colour_distance(uint16_t a, uint16_t b);
static uint8_t entries_in[3];
static uint8_t entries_cost;                            /* entries_of's: how far its colours are from the palette's */
/* entries_of's for the planes' palettes in the line they are not in (after the K2GE's sprite palette codes, 8C00h-8C3Fh,
   which spa writes; 8C40h-8FFFh it does not either): NO_LINE in cross_cost, not worked out */
static __at(0x8C40) uint8_t cross_entries[32][3];
static __at(0x8CA0) uint8_t cross_cost[32];

static const uint8_t *entries_of(uint8_t id, uint8_t line)
{
	uint8_t c, e, best, distance, best_distance;
	uint16_t colour;

	entries_cost = 0;
	if ((palette_line[id] & 1) == line)
		return palette_entry[id];
	if (id < FIRST_SPRITE_PALETTE && cross_cost[id] != NO_LINE)
	{
		entries_cost = cross_cost[id];
		return cross_entries[id];
	}
	for (c = 0; c < 3; c++)
	{
		colour = entry_colour[((palette_line[id] & 1) << 4) + palette_entry[id][c]];
		best = 1;
		best_distance = 0xFF;
		for (e = 1; e < 16; e++)
			if (entry_users[(line << 4) + e] && !(line == held_line && held_entries & (1 << e))
			    && (distance = colour_distance(colour, entry_colour[(line << 4) + e])) < best_distance)
			{
				best_distance = distance;
				best = e;
			}
		entries_in[c] = best;
		entries_cost += best_distance;
	}
	if (id < FIRST_SPRITE_PALETTE)
	{
		memcpy(cross_entries[id], entries_in, 3);
		cross_cost[id] = entries_cost < NO_LINE ? entries_cost : NO_LINE - 1;
	}
	return entries_in;
}

/* the line a cell of the two palettes' tiles is drawn in: theirs, or the one where the other's nearest colours are
   nearer */
static uint8_t pair_line_of(uint8_t front, uint8_t front_line, uint8_t back, uint8_t back_line)
{
	uint8_t *at, front_cost;

	if (front_line == back_line)
		return front_line;
	at = &pair_line[front & 15][back & 15];
	if (*at == NO_LINE)
	{
		entries_of(front, back_line);
		front_cost = entries_cost;
		entries_of(back, front_line);
		*at = front_cost < entries_cost ? back_line : front_line;
	}
	return *at;
}

/* a code the same way, its palette's colours in line `line` (VIDEO_BANK paged) */
static void draw_code(uint16_t code, uint8_t id, uint8_t line, uint8_t *out, uint8_t over)
{
	planes_of(entries_of(id, line));
	draw_bytes(SLOT2 + 0x2000 + ((code & CODE_TILE) << 4), CODE_FLIPS(code), out, over);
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

/* mark_tiles' for the act, which has no use for the opaque bits (screen_start has all the tiles marked again) */
static uint8_t mark_empty(void)
{
	const uint8_t *at;
	uint8_t byte, dirty, bit, left, filled = 0;

	for (byte = 0; byte < 64; byte++)
	{
		if (!(dirty = screen_tile_dirty[byte]))
			continue;
		for (bit = 1, at = SLOT2 + 0x2000 + ((uint16_t)byte << 7); bit; bit <<= 1, at += left)
		{
			left = 16;                              /* (the bytes to the next tile) */
			if (!(dirty & bit))
				continue;
			while (!*at)
			{
				at++;
				if (--left == 0)
					break;
			}
			if (!left)
				tile_empty[byte] |= bit;
			else if (tile_empty[byte] & bit)
			{
				filled = 1;
				tile_empty[byte] &= ~bit;
			}
		}
	}
	return filled;
}

static const uint8_t bit_of[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
#define TILE_BIT(set, tile) ((set)[(tile) >> 3] & bit_of[(tile) & 7])

/* ---- the colours ---- */

static uint16_t colour_at(uint8_t id, uint8_t c)       /* palette id's colour c (1-3), the K2GE's 8280h/8200h on */
{
	const uint16_t at = (id < FIRST_SPRITE_PALETTE ? 0x280 : 0x100) + (id << 3) + (c << 1);

	return KW(at) & 0x0FFF;
}

/* the entries of line `line` the colours of palette id would need that it has none of (the same twice counted once) */
static uint8_t missing_in(uint8_t id, uint8_t line)
{
	uint8_t c, e, missing = 0;
	uint16_t colour;

	for (c = 1; c < 4; c++)
	{
		colour = colour_at(id, c);
		for (e = 1; e < 16; e++)
			if (entry_users[(line << 4) + e] && entry_colour[(line << 4) + e] == colour)
				break;
		if (e == 16 && (c == 1 || colour != colour_at(id, 1)) && (c < 3 || colour != colour_at(id, 2)))
			missing++;
	}
	return missing;
}

static uint8_t free_in(uint8_t line)
{
	uint8_t e, free = 0;

	for (e = 1; e < 16; e++)
		if (!entry_users[(line << 4) + e])
			free++;
	return free;
}

/* palette id's entries: the sprites' palettes in the sprites' line, the planes' in the background's while its colours
   fit there, else in the sprites' if they fit there, else in the background's; a colour the line has none of to a
   free entry, else to the nearest one */
static void give(uint8_t id)
{
	uint8_t line = 1, c, e, slot, best, distance, best_distance, nearest = 0;
	uint16_t colour;

	if (id < FIRST_SPRITE_PALETTE)
	{
		const uint8_t missing = missing_in(id, 0), missing1 = missing_in(id, 1);

		line = (missing && !missing1) || (missing > free_in(0) && missing1 <= free_in(1)) ? 1 : 0;
		if (force_line != NO_LINE)
			line = force_line;
	}
	pairs_stale = 1;
	memset(pair_line, NO_LINE, sizeof(pair_line));
	memset(cross_cost, NO_LINE, sizeof(cross_cost));
	for (c = 0; c < 3; c++)
	{
		colour = colour_at(id, c + 1);
		for (e = 1; e < 16; e++)
			if (entry_users[(line << 4) + e] && entry_colour[(line << 4) + e] == colour)
				break;
		if (e == 16)                                    /* the free entry already nearest the colour: a tile not */
		{                                               /* drawn again yet that shows it looks the least wrong */
			best = 0;
			best_distance = 0xFF;
			for (e = 1; e < 16; e++)
				if (!entry_users[(line << 4) + e]
				    && (distance = colour_distance(colour, entry_colour[(line << 4) + e])) < best_distance)
				{
					best_distance = distance;
					best = e;
					if (!distance)
						break;
				}
			if ((e = best ? best : 16) < 16 && best_distance)
			{
				entry_colour[(line << 4) + e] = colour;
				cram_send((line << 4) + e, colour);
			}
		}
		if (e == 16)
		{
			best = 1;
			best_distance = 0xFF;
			for (e = 1; e < 16; e++)
				if ((distance = colour_distance(colour, entry_colour[(line << 4) + e])) < best_distance)
				{
					best_distance = distance;
					best = e;
				}
			e = best;
			nearest |= 2 << c;
		}
		slot = (line << 4) + e;
		entry_users[slot]++;
		palette_entry[id][c] = e;
	}
	palette_line[id] = line | nearest;
	if (nearest && id >= FIRST_SPRITE_PALETTE && !repack)
		repack = 1;
}

static void draw_planes(void);
static void bg_remove(uint32_t key);
static void bg_rehash(void);

#define SPLIT_PAIRS 0xFE                           /* forget's: the cells of two tiles of palettes in different lines */

/* the tiles drawn in palette id (or, id NO_LINE, all the cells of two tiles; SPLIT_PAIRS, those drawn in one's nearest
   colours in the other's line) are not kept: its entries change */
static void forget(uint8_t id)
{
	uint8_t tile;
	uint16_t bg;
	uint32_t key;

	if (id >= FIRST_SPRITE_PALETTE && id < PALETTES)
	{
		for (tile = 0; tile < SPRITE_SLOTS; tile++)
			if (sprite_key[tile] && CODE_PALETTE(sprite_key[tile] - 1) == id - FIRST_SPRITE_PALETTE)
				sprite_key[tile] = 0;
		return;
	}
	for (bg = 1; bg <= BG_LAST; bg++)
	{
		if (bg == BG_SLOTS)
			bg = 257;
		if (!(key = BG_KEY(bg)))
			continue;
		if ((uint16_t)(key >> 16) == 0xFFFF ? CODE_PALETTE((uint16_t)key) == id
		    : id == NO_LINE || CODE_PALETTE((uint16_t)key) == id || CODE_PALETTE((uint16_t)(key >> 16)) == id
		      || (id == SPLIT_PAIRS
		          && (palette_line[CODE_PALETTE((uint16_t)key)] ^ palette_line[CODE_PALETTE((uint16_t)(key >> 16))]) & 1))
		{
			bg_remove(key);
			BG_KEY(bg) = 0;
		}
	}
	if (bg_tombs > HASH / 4)
		bg_rehash();
}

static void take_back(uint8_t id)                      /* palette id's entries are free again */
{
	uint8_t c, line = palette_line[id] & 1;

	for (c = 0; c < 3; c++)
		entry_users[(line << 4) + palette_entry[id][c]]--;
	palette_line[id] = NO_LINE;
	pairs_stale = 1;
	memset(pair_line, NO_LINE, sizeof(pair_line));
	memset(cross_cost, NO_LINE, sizeof(cross_cost));
}

/* the palette id (0-31 the planes': plane 1's 0-15, plane 2's 16-31; 32-47 the sprites') this pass uses: its line */
static uint8_t line_of(uint8_t id)
{
	palette_seen[id] = 1;
	if (palette_line[id] == NO_LINE)
		give(id);
	return palette_line[id] & 1;
}

/* the palettes from `first` to `last` the last pass did not use give their entries back */
static void free_palettes(uint8_t first, uint8_t last)
{
	uint8_t id;

	for (id = first; id <= last; id++)
	{
		if (!palette_seen[id] && palette_line[id] != NO_LINE)
		{
			take_back(id);
			forget(id);
		}
		palette_seen[id] = 0;
	}
}

/* spa changed colours: an entry all of whose palettes want the same new colour is given it; a palette whose entries
   others want in other colours, or that took the nearest colours, is given its entries again, and the tiles drawn in
   it are drawn again if they change */
static void colours_changed(void)
{
	uint8_t id, c, slot, torn, stale;
	uint8_t before[3], line_before;
	uint16_t colour;

	memset(entry_torn, 0, sizeof(entry_torn));
	memset(entry_wanted, 0xFF, sizeof(entry_wanted));
	for (id = 0; id < PALETTES; id++)
		if (palette_line[id] != NO_LINE)
			for (c = 0; c < 3; c++)
			{
				if (palette_line[id] & (2 << c))
					continue;
				slot = ((palette_line[id] & 1) << 4) + palette_entry[id][c];
				colour = colour_at(id, c + 1);
				if (entry_wanted[slot] == 0xFFFF)
					entry_wanted[slot] = colour;
				else if (entry_wanted[slot] != colour)
					entry_torn[slot] = 1;
			}
	for (slot = 0; slot < 32; slot++)
		if (!entry_torn[slot] && entry_wanted[slot] != 0xFFFF && entry_wanted[slot] != entry_colour[slot])
		{
			entry_colour[slot] = entry_wanted[slot];
			cram_send(slot, entry_colour[slot]);
			memset(cross_cost, NO_LINE, sizeof(cross_cost));
		}
	for (id = 0; id < PALETTES; id++)
	{
		if (palette_line[id] == NO_LINE)
			continue;
		torn = palette_line[id] & 0x0E;
		for (c = 0; c < 3; c++)
			torn |= entry_torn[((palette_line[id] & 1) << 4) + palette_entry[id][c]];
		if (!torn)
			continue;
		memcpy(before, palette_entry[id], 3);
		line_before = palette_line[id];
		stale = pairs_stale;
		take_back(id);
		give(id);
		if ((line_before ^ palette_line[id]) & 1 || memcmp(before, palette_entry[id], 3))
			forget(id);
		else
			pairs_stale = stale;                        /* the same entries again */
	}
}

/* fits': palette id's colours in line (sim_users, sim_colour) as give would put them; 0 with no entry left */
static uint8_t sim_add(uint8_t id, uint8_t line)
{
	uint8_t c, e;
	uint16_t colour;

	for (c = 1; c < 4; c++)
	{
		colour = colour_at(id, c);
		for (e = 1; e < 16; e++)
			if (sim_users[(line << 4) + e] && sim_colour[(line << 4) + e] == colour)
				break;
		if (e == 16)
			for (e = 1; e < 16; e++)
				if (!sim_users[(line << 4) + e])
				{
					sim_colour[(line << 4) + e] = colour;
					break;
				}
		if (e == 16)
			return 0;
		sim_users[(line << 4) + e]++;
	}
	return 1;
}

#define NEAREST_SPRITES(id) ((id) >= FIRST_SPRITE_PALETTE && palette_line[id] != NO_LINE && palette_line[id] & 0x0E)

/* plan_lines': as missing_in and free_in on sim_users, sim_colour */
static uint8_t sim_missing(uint8_t id, uint8_t line)
{
	uint8_t c, e, missing = 0;
	uint16_t colour;

	for (c = 1; c < 4; c++)
	{
		colour = colour_at(id, c);
		for (e = 1; e < 16; e++)
			if (sim_users[(line << 4) + e] && sim_colour[(line << 4) + e] == colour)
				break;
		if (e == 16 && (c == 1 || colour != colour_at(id, 1)) && (c < 3 || colour != colour_at(id, 2)))
			missing++;
	}
	return missing;
}

static uint8_t sim_free(uint8_t line)
{
	uint8_t e, free = 0;

	for (e = 1; e < 16; e++)
		if (!sim_users[(line << 4) + e])
			free++;
	return free;
}

/* the planes' palettes' lines (a bit each, set: the sprites' line) were they all given again, the sprites' first (as
   give puts them: the sprites' have only their line, the planes' theirs while it has room) */
static uint32_t plan_lines(void)
{
	uint8_t id, line, missing, missing1;
	uint32_t lines = 0;

	memset(sim_users, 0, sizeof(sim_users));
	memcpy(sim_colour, entry_colour, sizeof(sim_colour));
	for (id = FIRST_SPRITE_PALETTE; id < PALETTES; id++)
		if (palette_line[id] != NO_LINE)
			sim_add(id, 1);
	for (id = 0; id < FIRST_SPRITE_PALETTE; id++)
		if (palette_line[id] != NO_LINE)
		{
			missing = sim_missing(id, 0);
			missing1 = sim_missing(id, 1);
			line = (missing && !missing1) || (missing > sim_free(0) && missing1 <= sim_free(1)) ? 1 : 0;
			sim_add(id, line);
			if (line)
				lines |= (uint32_t)1 << id;
		}
	return lines;
}

/* the planes' palettes in ids (a bit each) to line, drawn there (now) while their entries in the other line keep their
   colours, which are free after */
static void move_palettes(uint32_t ids, uint8_t line)
{
	uint8_t id, c, e;

	if (!ids)
		return;
	forget(SPLIT_PAIRS);                                /* (their nearest colours may be in entries now held) */
	held_line = line ^ 1;
	held_entries = 0;
	memset(held_count, 0, sizeof(held_count));
	for (id = 0; id < FIRST_SPRITE_PALETTE; id++)
		if (ids >> id & 1)
		{
			for (c = 0; c < 3; c++)
			{
				held_count[palette_entry[id][c]]++;
				held_entries |= 1 << palette_entry[id][c];
			}
			palette_line[id] = NO_LINE;                 /* (its entries kept: held) */
		}
	force_line = line;
	for (id = 0; id < FIRST_SPRITE_PALETTE; id++)
		if (ids >> id & 1)
		{
			give(id);
			forget(id);
		}
	force_line = NO_LINE;
	draw_planes();                                      /* (the other cells of two tiles as they were: all of them */
	for (e = 1; e < 16; e++)                            /* would want more tiles than there are left) */
		entry_users[(held_line << 4) + e] -= held_count[e];
	held_entries = 0;
}

/* a sprites' palette took the nearest colours: the lines the palettes would have given again, the sprites' first
   (plan_lines), reached a few planes' palettes at a time, each drawn in its new line before its entries in the old are
   free (move_palettes): first those whose line has room for their colours; with none, the one fewest of whose colours
   it lacks, in the nearest ones until the planes' palettes with the nearest colours are given theirs again at the end.
   Then the sprites' are given theirs. The screen never shows a tile in entries that changed under it; spa waits the
   passes of draw_planes (on the title ~100 GG frames each). The caller draws the sprites and the planes again */
static void settle_sprites(void)
{
	uint8_t id, to, missing, fewest, worst = 0, room[2];
	uint32_t pending, batch[2];
	const uint32_t lines = plan_lines();

	repack = 2;
	pending = 0;
	for (id = 0; id < FIRST_SPRITE_PALETTE; id++)
		if (palette_line[id] != NO_LINE && (palette_line[id] & 1) != (uint8_t)(lines >> id & 1))
			pending |= (uint32_t)1 << id;
	while (pending)                                     /* those whose colours the line has room for first; with */
	{                                                   /* none, the one fewest of whose colours it lacks */
		batch[0] = batch[1] = 0;
		room[0] = free_in(0);
		room[1] = free_in(1);
		fewest = 0xFF;
		for (id = 0; id < FIRST_SPRITE_PALETTE; id++)
			if (pending >> id & 1)
			{
				to = (uint8_t)(lines >> id & 1);
				missing = missing_in(id, to);
				if (missing <= room[to])
				{
					room[to] -= missing;
					batch[to] |= (uint32_t)1 << id;
				}
				else if (missing < fewest)
				{
					fewest = missing;
					worst = id;
				}
			}
		if (!(batch[0] | batch[1]))
			batch[(uint8_t)(lines >> worst & 1)] = (uint32_t)1 << worst;
		move_palettes(batch[1], 1);
		move_palettes(batch[0], 0);
		pending &= ~(batch[0] | batch[1]);
	}
	for (id = 0; id < FIRST_SPRITE_PALETTE; id++)      /* (drawn by the caller: their entries before are others' too) */
		if (palette_line[id] != NO_LINE && palette_line[id] & 0x0E)
		{
			take_back(id);
			give(id);
			forget(id);
		}
	for (id = FIRST_SPRITE_PALETTE; id < PALETTES; id++)
		if (NEAREST_SPRITES(id))
		{
			take_back(id);
			palette_line[id] = 0xFE;                    /* (marked: given again below) */
		}
	for (id = FIRST_SPRITE_PALETTE; id < PALETTES; id++)
		if (palette_line[id] == 0xFE)
		{
			palette_line[id] = NO_LINE;
			give(id);
			forget(id);
		}
	forget(SPLIT_PAIRS);
	screen_dirty |= SCREEN_MAPS | SCREEN_SPRITES;
	repack = 0;
}

/* the sprites' line's entry 0 the back colour as the background's (main.c's): a background tile in the sprites' line
   shows it where its pixel is 0 */
static void send_back_colour(void)
{
	uint16_t colour = 0x3E0 + ((K(0x118) & 0xC0) == 0x80 ? (K(0x118) & 7) << 1 : 0);

	colour = KW(colour) & 0x0FFF;
	if (colour != back_entry_colour)
	{
		back_entry_colour = colour;
		cram_send(16, colour);
	}
}

/* ---- the background's tiles ---- */

static uint16_t hash_of(uint32_t key)
{
	return ((uint16_t)key ^ (uint16_t)(key >> 16) * 7u ^ (uint16_t)(key >> 9)) & (HASH - 1);
}

static uint16_t hash_tile(uint16_t h)                  /* bg_hash's tile at h (0 empty, TOMB) */
{
	const uint8_t low = bg_hash[h];

	return low == 0 || low == TOMB ? low : low | (bg_hash_high[h >> 3] & bit_of[h & 7] ? 0x100 : 0);
}

static uint16_t bg_find(uint32_t key)
{
	uint16_t h = hash_of(key), tile;

	while ((tile = hash_tile(h)) != 0)
	{
		if (tile != TOMB && BG_KEY(tile) == key)
			return tile;
		h = (h + 1) & (HASH - 1);
	}
	return 0;
}

static void bg_insert(uint32_t key, uint16_t tile)
{
	uint16_t h = hash_of(key);

	while (bg_hash[h] != 0 && bg_hash[h] != TOMB)
		h = (h + 1) & (HASH - 1);
	if (bg_hash[h] == TOMB)
		bg_tombs--;
	bg_hash[h] = (uint8_t)tile;
	if (tile & 0x100)
		bg_hash_high[h >> 3] |= bit_of[h & 7];
	else
		bg_hash_high[h >> 3] &= ~bit_of[h & 7];
}

/* bg_hash again from bg_key, without its TOMBs (bg_find goes on past them, to an empty place) */
static void bg_rehash(void)
{
	uint16_t tile;

	memset(bg_hash, 0, sizeof(bg_hash));
	bg_tombs = 0;
	for (tile = 1; tile <= BG_LAST; tile++)
	{
		if (tile == BG_SLOTS)
			tile = 257;
		if (BG_KEY(tile))
			bg_insert(BG_KEY(tile), tile);
	}
}

static void bg_remove(uint32_t key)
{
	uint16_t h = hash_of(key), tile;

	while ((tile = hash_tile(h)) != 0)
	{
		if (tile != TOMB && BG_KEY(tile) == key)
		{
			bg_hash[h] = TOMB;
			bg_tombs++;
			return;
		}
		h = (h + 1) & (HASH - 1);
	}
}

/* the tiles drawn from the Pocket's tiles spa wrote (screen_tile_dirty) are not kept */
static void forget_written(void)
{
	uint8_t tile;
	uint16_t bg, low, high;

	for (bg = 1; bg <= BG_LAST; bg++)
	{
		if (bg == BG_SLOTS)
			bg = 257;
		if (!BG_KEY(bg))
			continue;
		low = (uint16_t)BG_KEY(bg);
		high = (uint16_t)(BG_KEY(bg) >> 16);
		if (TILE_BIT(screen_tile_dirty, low & CODE_TILE)
		    || (high != 0xFFFF && TILE_BIT(screen_tile_dirty, high & CODE_TILE)))
		{
			bg_remove(BG_KEY(bg));
			BG_KEY(bg) = 0;
		}
	}
	if (bg_tombs > HASH / 4)
		bg_rehash();
	for (tile = 0; tile < SPRITE_SLOTS; tile++)
		if (sprite_key[tile] && TILE_BIT(screen_tile_dirty, (sprite_key[tile] - 1) & CODE_TILE))
			sprite_key[tile] = 0;
}

static uint16_t next_of(uint16_t tile)                  /* the background's tile after tile */
{
	return tile == BG_SLOTS - 1 ? 257 : tile == BG_LAST ? 1 : tile + 1;
}

/* a tile for a new key, from bg_next on: one neither this pass nor the last one used, else one this pass did not use,
   else (all 381 used) 0 (8 at a time: it was a tile at a time, a third of the screens' time) */
static uint16_t free_tile(void)
{
	uint8_t i, b = bg_next >> 3, bits;
	uint16_t tile;

	for (i = free_from; i < 96; i++, b = b == 47 ? 0 : b + 1)
	{
		if (i == 48)
			free_from = 48;                             /* (none of either pass's left this pass) */
		bits = i < 48 ? ~(bg_used[b] | bg_used_before[b]) : ~bg_used[b];
		if (b == 0)
			bits &= 0xFE;                               /* tile 0: blank */
		else if (b == 31)
			bits &= 0x7F;                               /* tile 255: TOMB */
		else if (b == 32)
			bits &= 0xFE;                               /* tile 256: bg_hash's 0 */
		if (bits)
		{
			for (tile = (uint16_t)b << 3; !(bits & 1); bits >>= 1)
				tile++;
			bg_next = next_of(tile);
			return tile;
		}
	}
	free_from = 96;
	return 0;
}

/* the tile showing key (a code alone: 0xFFFF0000 | code without flips; two: front << 16 | back), in line `line`, sent
   to VRAM when it is new. Should a screen show more than the 381 (20x19 cells: never), with none left this pass a cell
   of two shows its front one alone, and a code alone takes the next tile, which the pass shows elsewhere */
static uint16_t bg_tile(uint32_t key, uint8_t line)
{
	uint16_t tile = bg_find(key);

	if (!tile)
	{
		if (!(tile = free_tile()))
		{
			if ((uint16_t)(key >> 16) != 0xFFFF)
				return 0;
			tile = bg_next;
			bg_next = next_of(tile);
		}
		if (BG_KEY(tile))
			bg_remove(BG_KEY(tile));
		BG_KEY(tile) = key;
		bg_insert(key, tile);
		if ((uint16_t)(key >> 16) != 0xFFFF)
		{
			draw_code((uint16_t)key, CODE_PALETTE((uint16_t)key), line, tile_buffer, 0);   /* the back one, then */
			draw_code((uint16_t)(key >> 16), CODE_PALETTE((uint16_t)(key >> 16)), line, tile_buffer, 1); /* the front */
		}
		else
			draw_code((uint16_t)key, CODE_PALETTE((uint16_t)key), line, tile_buffer, 0);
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
	uint8_t cx, cy, front_line = 0, back_line = 0, id, row[COLUMNS * 2];
	uint16_t front, back, front_code, back_code, entry, tile;
	uint32_t key;

	memcpy(bg_used_before, bg_used, sizeof(bg_used));
	memset(bg_used, 0, sizeof(bg_used));
	free_from = 0;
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
				id = front_id + ((front >> 9) & 15);
				front_line = line_of(id);
				front_code = tile | (id << 9) | (front & 0x8000 ? CODE_HFLIP : 0) | (front & 0x4000 ? CODE_VFLIP : 0);
			}
			tile = back & 0x1FF;
			if (!TILE_BIT(tile_empty, tile) && (front_code == 0xFFFF || !TILE_BIT(tile_opaque, front & 0x1FF)))
			{
				id = back_id + ((back >> 9) & 15);
				back_line = line_of(id);
				back_code = tile | (id << 9) | (back & 0x8000 ? CODE_HFLIP : 0) | (back & 0x4000 ? CODE_VFLIP : 0);
			}
			if (front_code == 0xFFFF && back_code == 0xFFFF)
				entry = 0;
			else if (front_code == 0xFFFF || back_code == 0xFFFF)
			{
				if (front_code == 0xFFFF)
				{
					front_code = back_code;
					front_line = back_line;
				}
				key = 0xFFFF0000UL | (front_code & ~(CODE_HFLIP | CODE_VFLIP));
				entry = bg_tile(key, front_line) | (front_code & CODE_HFLIP ? 0x200 : 0)
				        | (front_code & CODE_VFLIP ? 0x400 : 0) | (front_line ? 0x800 : 0);
			}
			else
			{
				key = ((uint32_t)front_code << 16) | back_code;
				back_line = pair_line_of(CODE_PALETTE(front_code), front_line, CODE_PALETTE(back_code), back_line);
				if ((entry = bg_tile(key, back_line)) != 0)
					entry |= back_line ? 0x800 : 0;
				else                                    /* (no tile left: the front one alone) */
				{
					key = 0xFFFF0000UL | (front_code & ~(CODE_HFLIP | CODE_VFLIP));
					entry = bg_tile(key, front_line) | (front_code & CODE_HFLIP ? 0x200 : 0)
					        | (front_code & CODE_VFLIP ? 0x400 : 0) | (front_line ? 0x800 : 0);
				}
			}
			row[cx << 1] = (uint8_t)entry;
			row[(cx << 1) + 1] = (uint8_t)(entry >> 8);
		}
		vdp_send(0x3800 + (((FIRST_ROW + cy) * 32 + FIRST_COLUMN) << 1), row, COLUMNS * 2);
	}
}

/* ---- the sprites ---- */

/* the sprite tile (0-191) showing code (tile, the sprites' palette 0-15, hflip, vflip), sent when new */
static uint8_t sprite_tile(uint16_t code)
{
	uint8_t tile, i, bit;

	for (tile = 0; tile < SPRITE_SLOTS; tile++)
		if (sprite_key[tile] == code + 1)
			return tile;
	/* (the title shows 47 at once of the 64: one this pass or the last shows is not taken while there are others) */
	for (i = 0; i < 128; i++)
	{
		tile = sprite_next;
		sprite_next = sprite_next == SPRITE_SLOTS - 1 ? SCREEN_SPRITES_FIRST : sprite_next + 1;
		bit = (tile - SCREEN_SPRITES_FIRST) & 63;
		if (!TILE_BIT(sprite_used, bit) && (i >= 64 || !TILE_BIT(sprite_used_before, bit)))
			break;
	}
	sprite_key[tile] = code + 1;
	draw_code(code, FIRST_SPRITE_PALETTE + CODE_PALETTE(code), 1, tile_buffer, 0);
	vdp_send((256 + tile) << 5, tile_buffer, 32);
	return tile;
}

static void draw_sprites(void)
{
	uint8_t i, count = 0, x = 0, y = 0, id, tile;
	uint16_t data, code;
	int16_t sx, sy;

	memcpy(sprite_used_before, sprite_used, sizeof(sprite_used));
	memset(sprite_used, 0, sizeof(sprite_used));
	for (i = 0; i < 64; i++)
	{
		data = KW(0x800 + (i << 2));
		x = data & 0x0400 ? x + K(0x802 + (i << 2)) : K(0x20) + K(0x802 + (i << 2));
		y = data & 0x0200 ? y + K(0x803 + (i << 2)) : K(0x21) + K(0x803 + (i << 2));
		if (!(data & 0x1800) || TILE_BIT(tile_empty, data & 0x1FF))
			continue;
		id = K(0xC00 + i) & 15;
		line_of(FIRST_SPRITE_PALETTE + id);
		code = (data & 0x1FF) | (id << 9) | (data & 0x8000 ? CODE_HFLIP : 0) | (data & 0x4000 ? CODE_VFLIP : 0);
		if (sprite_last_code[i] == code && sprite_key[sprite_last_slot[i]] == code + 1)
			tile = sprite_last_slot[i];
		else
		{
			tile = sprite_tile(code);
			sprite_last_code[i] = code;
			sprite_last_slot[i] = tile;
		}
		id = (tile - SCREEN_SPRITES_FIRST) & 63;
		sprite_used[id >> 3] |= bit_of[id & 7];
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
	memset(bg_key_high, 0, sizeof(bg_key_high));
	bg_tombs = 0;
	memset(bg_used, 0, sizeof(bg_used));
	memset(bg_used_before, 0, sizeof(bg_used_before));
	sprite_next = SCREEN_SPRITES_FIRST;
	memset(sprite_used, 0, sizeof(sprite_used));
	memset(sprite_used_before, 0, sizeof(sprite_used_before));
	memset(sprite_key, 0, sizeof(sprite_key));
	memset(sprite_last_code, 0xFF, sizeof(sprite_last_code));
	memset(palette_line, NO_LINE, sizeof(palette_line));
	memset(palette_seen, 0, sizeof(palette_seen));
	memset(entry_users, 0, sizeof(entry_users));
	back_entry_colour = 0xFFFF;
	pairs_stale = 0;
	repack = 0;
	force_line = NO_LINE;
	held_entries = 0;
	memset(pair_line, NO_LINE, sizeof(pair_line));
	memset(cross_cost, NO_LINE, sizeof(cross_cost));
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
static uint8_t rom_bytes[16];
static uint8_t act_chars;                               /* the slots with a Pocket's char, which spa may write again */
static uint8_t act_new;                                 /* act_shown is not of this act yet */

/* In the cartridge's RAM with spa's (WORK_RAM_BANK), at the Pocket's 7CA0-7DFF: free (flash.c's table; the GG's RAM has
   no room) */
struct act_shown                                        /* what each K2GE sprite showed last: 5 bytes, in this order for */
{                                                       /* place_sprites */
	uint16_t low, high;                             /* its key */
	uint8_t slot;                                   /* its tile's slot, NOT_SHOWN: a tile with no pixel */
};
#define NOT_SHOWN 0xFF
static __at(0xBCA0) struct act_shown act_shown[64];
static __at(0xBDE0) uint16_t act_map[16];               /* each sprite palette's key bits this pass, 0: not used yet
                                                           (32 bytes in one page: place_sprites) */

static uint8_t act_hash_of(uint16_t low, uint16_t high)
{
	return (uint8_t)low ^ (uint8_t)((uint8_t)(low >> 8) * 5u) ^ (uint8_t)((uint8_t)high * 3u) ^ (uint8_t)(high >> 8);
}

static void act_insert(uint16_t low, uint16_t high, uint8_t tile)
{
	uint8_t *first = &cache.act.hash[act_hash_of(low, high)];

	cache.act.chain[tile] = *first;
	*first = tile + 1;
}

/* the sprite tile with this key + 1 (0: none). (A table of places to go on from, with 192 of its 256 taken and up to 48
   left by keys taken away, was 18 looks a search) */
static uint8_t act_find(uint16_t low, uint16_t high)
{
	uint8_t entry = cache.act.hash[act_hash_of(low, high)];

	while (entry != 0)
	{
		if (sprite_key[(uint8_t)(entry - 1)] == low && cache.act.key_high[(uint8_t)(entry - 1)] == high)
			break;
		entry = cache.act.chain[(uint8_t)(entry - 1)];
	}
	return entry;
}

static void act_forget(uint8_t tile)
{
	uint8_t *link = &cache.act.hash[act_hash_of(sprite_key[tile], cache.act.key_high[tile])];

	while (*link != 0)
	{
		if (*link == (uint8_t)(tile + 1))
		{
			*link = cache.act.chain[tile];
			break;
		}
		link = &cache.act.chain[(uint8_t)(*link - 1)];
	}
	cache.act.key_high[tile] = 0;
}

/* rom_bytes (a Pocket's tile) to tile_buffer, a Game Gear tile whose colours 1-3 are the entries of high's ACT_MAP,
   flipped by its ACT_HFLIP and ACT_VFLIP */
static uint8_t map_masks[12];                           /* colour 1's 4 bit planes (0 or FF), colour 2's, colour 3's */
static const uint8_t *draw_from;
static uint16_t draw_step;
static uint8_t draw_flip;

/* the 8 rows: in each the Pocket's 2 bit planes, from them the pixels of colours 1, 2 and 3 (B, C, D), and the GG's 4
   planes by the masks; a row with no pixel is 4 zeros */
static void draw_rows(void) __naked
{
	__asm
	ld	iy, #_map_masks
	ld	de, #_tile_buffer
	ld	a, #8
1$:
	push	af
	push	de
	ld	hl, (_draw_from)
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	ld	de, (_draw_step)
	add	hl, de
	ld	(_draw_from), hl
	ld	a, b
	or	a, c
	jp	z, 5$
	ld	hl, #_two_planes
	ld	a, l
	add	a, b
	ld	l, a
	ld	a, h
	adc	a, #0
	ld	h, a
	ld	b, (hl)
	ld	hl, #_two_planes
	ld	a, l
	add	a, c
	ld	l, a
	ld	a, h
	adc	a, #0
	ld	h, a
	ld	c, (hl)
	ld	a, b
	rlca
	rlca
	rlca
	rlca
	and	a, #0xF0
	ld	e, a
	ld	a, c
	and	a, #0x0F
	or	a, e
	ld	e, a
	ld	a, c
	rrca
	rrca
	rrca
	rrca
	and	a, #0x0F
	ld	d, a
	ld	a, b
	and	a, #0xF0
	or	a, d
	ld	d, a
	ld	a, (_draw_flip)
	or	a, a
	jr	z, 2$
	ld	hl, #_reversed
	ld	a, l
	add	a, e
	ld	l, a
	ld	a, h
	adc	a, #0
	ld	h, a
	ld	e, (hl)
	ld	hl, #_reversed
	ld	a, l
	add	a, d
	ld	l, a
	ld	a, h
	adc	a, #0
	ld	h, a
	ld	d, (hl)
2$:
	ld	a, d
	cpl
	and	a, e
	ld	b, a
	ld	a, e
	cpl
	and	a, d
	ld	c, a
	ld	a, d
	and	a, e
	ld	d, a
	pop	hl
	ld	a, b
	and	a, 0 (iy)
	ld	e, a
	ld	a, c
	and	a, 4 (iy)
	or	a, e
	ld	e, a
	ld	a, d
	and	a, 8 (iy)
	or	a, e
	ld	(hl), a
	inc	hl
	ld	a, b
	and	a, 1 (iy)
	ld	e, a
	ld	a, c
	and	a, 5 (iy)
	or	a, e
	ld	e, a
	ld	a, d
	and	a, 9 (iy)
	or	a, e
	ld	(hl), a
	inc	hl
	ld	a, b
	and	a, 2 (iy)
	ld	e, a
	ld	a, c
	and	a, 6 (iy)
	or	a, e
	ld	e, a
	ld	a, d
	and	a, 10 (iy)
	or	a, e
	ld	(hl), a
	inc	hl
	ld	a, b
	and	a, 3 (iy)
	ld	e, a
	ld	a, c
	and	a, 7 (iy)
	or	a, e
	ld	e, a
	ld	a, d
	and	a, 11 (iy)
	or	a, e
	ld	(hl), a
	inc	hl
	ex	de, hl
3$:
	pop	af
	dec	a
	jp	nz, 1$
	ret
5$:
	pop	hl
	ld	(hl), a
	inc	hl
	ld	(hl), a
	inc	hl
	ld	(hl), a
	inc	hl
	ld	(hl), a
	inc	hl
	ex	de, hl
	jr	3$
	__endasm;
}

static void draw_mapped(uint16_t high)
{
	const uint8_t first = (uint8_t)high, last = (uint8_t)(high >> 8);

	map_masks[0] = first & 0x01 ? 0xFF : 0;
	map_masks[1] = first & 0x02 ? 0xFF : 0;
	map_masks[2] = first & 0x04 ? 0xFF : 0;
	map_masks[3] = first & 0x08 ? 0xFF : 0;
	map_masks[4] = first & 0x10 ? 0xFF : 0;
	map_masks[5] = first & 0x20 ? 0xFF : 0;
	map_masks[6] = first & 0x40 ? 0xFF : 0;
	map_masks[7] = first & 0x80 ? 0xFF : 0;
	map_masks[8] = last & 0x01 ? 0xFF : 0;
	map_masks[9] = last & 0x02 ? 0xFF : 0;
	map_masks[10] = last & 0x04 ? 0xFF : 0;
	map_masks[11] = last & 0x08 ? 0xFF : 0;
	draw_flip = last & (ACT_HFLIP >> 8);
	draw_from = rom_bytes;
	draw_step = 1;                                  /* (from the row's second byte) */
	if (last & (ACT_VFLIP >> 8))
	{
		draw_from = rom_bytes + 14;
		draw_step = (uint16_t)-3;
	}
	draw_rows();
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

/* a sprite palette's key bits (ACT_VALID, ACT_ROM and its 3 entries, ACT_MAP), from its colours in spa's PaletteRAM
   (WORK_RAM_BANK paged): the last frame's entries while its colours are the same. Asked once a pass (act_map) */
uint16_t screen_act_palette(uint8_t id)
{
	const uint8_t *line = SLOT2 + PALETTE_RAM + id * 6;
	uint8_t *kept = cache.act.palette_colours[id];
	uint16_t map = cache.act.palette_map[id], colour;
	uint8_t c, e, taken = 0;

	if (map)
		for (c = 6; *line == *kept; line++, kept++)
			if (--c == 0)
				return act_map[id] = map | ACT_VALID | ACT_ROM;
	line = SLOT2 + PALETTE_RAM + id * 6;
	memcpy(cache.act.palette_colours[id], line, 6);
	map = 0;
	for (c = 0; c < 3; c++, line += 2)
	{
		colour = (line[0] | (line[1] << 8)) & 0x0FFF;
		e = entry_of(colour);
		if (e >= FIRST_FREE_ENTRY)
			taken |= bit_of[e - 8];
		map |= (uint16_t)e << (c << 2);
	}
	cache.act.palette_map[id] = map;
	cache.act.palette_taken[id] = taken;
	return act_map[id] = map | ACT_VALID | ACT_ROM;
}

/* the entries 9-15 that the palettes this frame used keep (and the level's, always); the other palettes' maps are made
   again when used (WORK_RAM_BANK paged) */
static void free_entries(void)
{
	uint8_t id, taken = level_kept_entries;

	for (id = 0; id < 16; id++)
		if (act_map[id])
			taken |= cache.act.palette_taken[id];
		else
			cache.act.palette_map[id] = 0;
	cache.act.entries_taken = taken;
}

/* the sprite tile showing the key, made and sent to VRAM when new (WORK_RAM_BANK paged, as it leaves it) */
/* a sprite slot's tile drawn in VRAM from its key (spa's ROM tile or the Pocket's char), its empty bit set */
static void act_draw(uint8_t tile)
{
	uint16_t low = sprite_key[tile], high = cache.act.key_high[tile];
	uint8_t first, bank;
	uint16_t offset;

	if (high & ACT_ROM)
	{
		/* SPRITE_TILES + low * 16, in 16 bits */
		offset = low << 4;
		bank = (uint8_t)(low >> 12) + (uint8_t)(SPRITE_TILES >> 16) - 0x20;
		offset += (uint16_t)SPRITE_TILES;
		if (offset < (uint16_t)SPRITE_TILES)
			bank++;
		bank = (bank << 2) | (uint8_t)(offset >> 14);
		offset &= 0x3FFF;
		SMS_disableSRAM();
		SMS_mapROMBank(spa_bank_gg[bank]);
		if (offset <= 0x4000 - 16)
			memcpy(rom_bytes, SLOT2 + offset, 16);
		else                                            /* across two of spa's banks */
		{
			first = (uint8_t)(0x4000 - offset);
			memcpy(rom_bytes, SLOT2 + offset, first);
			SMS_mapROMBank(spa_bank_gg[bank + 1]);
			memcpy(rom_bytes + first, SLOT2, 16 - first);
		}
	}
	else
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		memcpy(rom_bytes, SLOT2 + 0x2000 + (low << 4), 16);
	}
	SMS_enableSRAMBank(WORK_RAM_BANK);
	if (rom_bytes[0] | rom_bytes[1] | rom_bytes[2] | rom_bytes[3] | rom_bytes[4] | rom_bytes[5] | rom_bytes[6]
	    | rom_bytes[7] | rom_bytes[8] | rom_bytes[9] | rom_bytes[10] | rom_bytes[11] | rom_bytes[12] | rom_bytes[13]
	    | rom_bytes[14] | rom_bytes[15])
		cache.act.empty[tile >> 3] &= ~(bit_of[tile & 7]);
	else
		cache.act.empty[tile >> 3] |= bit_of[tile & 7];
	draw_mapped(high);
	vdp_send((256 + tile) << 5, tile_buffer, 32);
}

/* place_sprites', its pointers and counts (static: it has them in registers only while it works on them) */
static const uint8_t *place_at;                         /* spa's sprite, 4 bytes */
static const uint8_t *place_palette;                    /* its palette's number */
static struct act_shown *place_shown;
static uint8_t *place_ys, *place_xns;                   /* the SAT's next */
static uint8_t place_x, place_y, place_offset_x, place_offset_y, place_slot, place_left, place_copied;

/* whether a sprite before this one in the pass shows the slot (act_shown's up to it: one left out this time holds its
   slot too, 64 of 192 at most) */
static uint8_t slot_shown(uint8_t tile)
{
	const uint8_t *slot = &act_shown[0].slot;
	uint8_t left;

	for (left = place_copied - place_left; left; left--, slot += sizeof(struct act_shown))
		if (*slot == tile)
			return 1;
	return 0;
}

/* the slot of the sprite tile with this key, made and sent to VRAM when new; NOT_SHOWN for one with no pixel
   (WORK_RAM_BANK paged, as it leaves it) */
uint8_t screen_act_slot(uint16_t low, uint16_t high)
{
	uint8_t tile = act_find(low, high);

	if (tile)
		tile--;
	else
	{
		do                                      /* never a slot a sprite of this pass shows */
		{
			tile = sprite_next;
			sprite_next = sprite_next == SPRITE_SLOTS - 1 ? 0 : sprite_next + 1;
		} while (slot_shown(tile));
		if (cache.act.key_high[tile])
		{
			if (!(cache.act.key_high[tile] & ACT_ROM))
				act_chars--;
			act_forget(tile);
		}
		if (!(high & ACT_ROM))
			act_chars++;
		sprite_key[tile] = low;
		cache.act.key_high[tile] = high;
		act_insert(low, high, tile);
		act_draw(tile);
	}
	return TILE_BIT(cache.act.empty, tile) ? NOT_SHOWN : tile;
}

/* place_sprites' for a sprite of one of the Pocket's other chars (its tile's low byte, its flags in the high one) */
uint8_t screen_act_other(uint16_t sprite)
{
	uint16_t low = sprite & 0x1FF, high;
	uint8_t id = *place_palette & 15, slot = NOT_SHOWN;

	if (low < FIRST_COPIED && !TILE_BIT(tile_empty, low))
	{
		high = act_map[id];
		if (!high)
			high = screen_act_palette(id);
		high &= (uint16_t)~ACT_ROM;
		if (sprite & 0x8000)
			high |= ACT_HFLIP;
		if (sprite & 0x4000)
			high |= ACT_VFLIP;
		slot = screen_act_slot(low, high);
	}
	place_shown->high = 0;
	place_shown->slot = slot;
	return slot;
}

/* place_left of spa's sprites, from place_at on, to the SAT (WORK_RAM_BANK paged, as it leaves it).
   The K2GE's sprite: its tile's low 8 bits, then 80 H flip, 40 V flip, 18 the priority (0: not shown), 04 x after the
   last's, 02 y after the last's, 01 the tile's bit 8; then x and y. Its tile is spa's ROM tile of the same order
   (CopySprites numbers them from 447 on); one whose key is the last frame's and still has its slot goes straight to the
   SAT. On the GG's screen: x + 48 for x below 160; y + 20, y F8-FF being -8 to -1, shown from 16 to 167 (y below 148 or
   from FC), the SAT's y one less. In asm: the C was 2,300 cycles a sprite */
static void place_sprites(void) __naked
{
	__asm
1$:
	ld	hl, (_place_at)
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	a, (_place_offset_x)
	bit	2, d
	jr	z, 2$
	ld	a, (_place_x)
2$:
	add	a, (hl)
	ld	(_place_x), a
	ld	b, a
	inc	hl
	ld	a, (_place_offset_y)
	bit	1, d
	jr	z, 3$
	ld	a, (_place_y)
3$:
	add	a, (hl)
	ld	(_place_y), a
	ld	c, a
	inc	hl
	ld	(_place_at), hl
	ld	a, d
	and	a, #0x18
	jp	z, 20$
	ld	a, b
	cp	a, #160
	jp	nc, 20$
	ld	a, c
	cp	a, #148
	jr	c, 4$
	cp	a, #0xFC
	jp	c, 20$
4$:
	bit	0, d
	jp	z, 15$
	ld	a, e
	sub	a, #0xBF
	jp	c, 15$
	ld	hl, #_place_copied
	cp	a, (hl)
	jp	nc, 15$
	add	a, a
	add	a, #0x6E
	ld	l, a
	ld	h, #0x8C
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	ld	a, c
	and	a, b
	inc	a
	jp	z, 20$
	ld	a, d
	and	a, #0xC0
	rrca
	rrca
	ld	e, a
	ld	hl, (_place_palette)
	ld	a, (hl)
	and	a, #0x0F
	add	a, a
	add	a, #<(_act_map)
	ld	l, a
	ld	h, #>(_act_map)
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
	ld	a, h
	or	a, a
	call	z, 30$
	ld	a, h
	or	a, e
	ld	d, a
	ld	e, l
	ld	hl, (_place_shown)
	ld	a, (hl)
	cp	a, c
	jr	nz, 10$
	inc	hl
	ld	a, (hl)
	cp	a, b
	jr	nz, 10$
	inc	hl
	ld	a, (hl)
	cp	a, e
	jr	nz, 10$
	inc	hl
	ld	a, (hl)
	cp	a, d
	jr	nz, 10$
	inc	hl
	ld	a, (hl)
	cp	a, #0xFF
	jp	z, 20$
	ld	(_place_slot), a
	ld	l, a
	ld	h, #0
	add	hl, hl
	push	hl
	ld	a, l
	add	a, #<(_sprite_key)
	ld	l, a
	ld	a, h
	adc	a, #>(_sprite_key)
	ld	h, a
	ld	a, (hl)
	cp	a, c
	jr	nz, 9$
	inc	hl
	ld	a, (hl)
	cp	a, b
	jr	nz, 9$
	pop	hl
	ld	a, l
	add	a, #<(_cache)
	ld	l, a
	ld	a, h
	adc	a, #>(_cache)
	ld	h, a
	ld	a, (hl)
	cp	a, e
	jr	nz, 10$
	inc	hl
	ld	a, (hl)
	cp	a, d
	jr	nz, 10$
	jr	12$
9$:
	pop	hl
10$:
	push	bc
	push	de
	ld	l, c
	ld	h, b
	call	_screen_act_slot
	pop	de
	pop	bc
	ld	(_place_slot), a
	ld	hl, (_place_shown)
	ld	(hl), c
	inc	hl
	ld	(hl), b
	inc	hl
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	(hl), a
11$:
	inc	a
	jr	z, 20$
12$:
	ld	hl, (_place_ys)
	ld	a, (_place_y)
	add	a, #19
	ld	(hl), a
	inc	hl
	ld	(_place_ys), hl
	ld	hl, (_place_xns)
	ld	a, (_place_x)
	add	a, #48
	ld	(hl), a
	inc	hl
	ld	a, (_place_slot)
	ld	(hl), a
	inc	hl
	ld	(_place_xns), hl
20$:
	ld	hl, (_place_palette)
	inc	hl
	ld	(_place_palette), hl
	ld	hl, (_place_shown)
	ld	de, #5
	add	hl, de
	ld	(_place_shown), hl
	ld	hl, #_place_left
	dec	(hl)
	jp	nz, 1$
	ret
15$:
	ex	de, hl
	call	_screen_act_other
	ld	(_place_slot), a
	jr	11$
30$:
	push	bc
	push	de
	ld	hl, (_place_palette)
	ld	a, (hl)
	and	a, #0x0F
	call	_screen_act_palette
	ex	de, hl
	pop	de
	pop	bc
	ret
	__endasm;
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
	/* first the sprites that start in each 8 lines: a line has those of its own 8 and the 8 before at most, and
	   with 8 or fewer of them none is over (most frames; the count of each line is three times as long) */
	push	af
	ld	hl, (_screen_line_sprites)
	ld	d, h
	ld	e, l
	inc	de
	ld	bc, #24
	ld	(hl), b
	ldir
	ld	b, a
	ld	de, #_sat_y
6$:
	ld	a, (de)
	inc	de
	cp	a, #184
	jr	nc, 7$
	inc	a
	rrca
	rrca
	rrca
	and	a, #0x1F
	ld	hl, (_screen_line_sprites)
	add	a, l
	ld	l, a
	adc	a, h
	sub	a, l
	ld	h, a
	inc	(hl)
7$:
	djnz	6$
	ld	hl, (_screen_line_sprites)
	ld	b, #24
8$:
	ld	a, (hl)
	inc	hl
	add	a, (hl)
	cp	a, #9
	jr	nc, 9$
	djnz	8$
	pop	af
	xor	a, a
	ret
9$:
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
	uint8_t count;

	SMS_enableSRAMBank(VIDEO_BANK);
	place_offset_x = K(0x20);
	place_offset_y = K(0x21);
	SMS_enableSRAMBank(WORK_RAM_BANK);
	if (act_new)
	{
		memset(act_shown, 0, sizeof(act_shown));
		act_new = 0;
	}
	memset(act_map, 0, sizeof(act_map));
	place_copied = SLOT2[SPRITE_TILE_COUNT];        /* spa's CopySprites leaves 0s in the sprites after its count */
	if (place_copied > 64)
		place_copied = 64;
	place_left = place_copied;
	place_x = place_y = 0;
	place_at = SLOT2 + SPRITE_RAM;
	place_palette = SLOT2 + SPRITE_PALETTE_IDS;
	place_shown = act_shown;
	place_ys = sat_y;
	place_xns = sat_xn;
	if (place_left)
		place_sprites();
	count = (uint8_t)(place_ys - sat_y);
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
	act_chars = 0;
	act_new = 1;
	screen_line_sprites = cache.act.line_sprites;
	for (i = 1; i < 16; i++)
		if (i < FIRST_FREE_ENTRY || level_kept_entries & bit_of[i - 8])
			cache.act.entry_colour[i] = level_palette[32 + (i << 1)] | (level_palette[33 + (i << 1)] << 8);
	cache.act.entries_taken = level_kept_entries;
	sprite_next = 0;
	memset(sprite_key, 0, sizeof(sprite_key));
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
		if (mark_empty())
			screen_sprites_new = 1;
		for (tile = 0; act_chars && tile < SPRITE_SLOTS; tile++)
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
		forget_written();                               /* (all of them was most of the screens' time) */
		memset(screen_tile_dirty, 0, sizeof(screen_tile_dirty));
	}
	send_back_colour();                                 /* (8118h is no mark's) */
	if (dirty & SCREEN_PALETTES)
		colours_changed();
	if (dirty & (SCREEN_SPRITES | SCREEN_TILES | SCREEN_PALETTES))   /* the sprites first: their line is theirs */
	{
		draw_sprites();
		free_palettes(FIRST_SPRITE_PALETTE, PALETTES - 1);
	}
	if (dirty & (SCREEN_MAPS | SCREEN_TILES | SCREEN_PALETTES))
	{
		draw_planes();
		free_palettes(0, FIRST_SPRITE_PALETTE - 1);
	}
	if (repack)                                         /* drawn again now: the next frame is a step of spa away */
	{                                                   /* (on the title ~180 GG frames of the wrong colours) */
		settle_sprites();
		draw_sprites();
		draw_planes();
		pairs_stale = 0;
		screen_dirty &= ~(SCREEN_MAPS | SCREEN_SPRITES);
	}
	else if (pairs_stale)                               /* the cells of two tiles drawn before the entries changed: */
	{                                                   /* again next frame */
		pairs_stale = 0;
		forget(NO_LINE);
		screen_dirty |= SCREEN_MAPS;
	}
	screen_dirty &= ~SCREEN_PALETTES;
}
#endif
