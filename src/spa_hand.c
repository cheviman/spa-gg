/* spa-gg: spa's functions the act spends the most in, written by hand for the Game Gear (plan stage 5's speed,
   tools/build.py's SPA_HAND, which extract_spa_objects.py --left-out leaves out of spa's C; spa's own are kept as
   spa_Name by --renamed).

   spa-decomp's typed C (2adc6ad) takes its arguments and gives its results as C values, but computes much of it in
   32 bits, reads the ROM's structs a whole copy at a time and calls across banks for each piece, which SDCC turns
   into calls for every shift, product and compare of a long. Each of these gives the same result and leaves spa's RAM
   (and the registers it still keeps, left_iy) as spa's does, in the Z80's 8 and 16 bits; a case it does not take on
   in full it hands to spa's own. tools/check_hand.py runs each against spa's on the PC from the act's states and
   compares the RAM, the result and those registers.

   (Written again for the typed C on 15-12-2026: the one before it, for the C whose functions took and gave back the
   TLCS-900's registers, is in the history; its CopySprites, AddSpriteObject and BGCollChk1-4 are not here yet.) */
#ifdef SPA
#include <string.h>
#include "spa_program.h"
#ifdef __SDCC
#include "board.h"
#endif

#define PAL_LINES 0x32u                 /* RefreshPalettes: PalObj_Sprite's slots, PaletteRAM's lines */

/* the hand functions' variables. Static: SDCC reaches a static at its address, a local through IX (half as slow
   again), and a field of a struct or union by copying it whole (ldir). On the Game Gear they are in the cartridge's
   RAM, not the GG's (whose last bytes the stack needs): at the Pocket's 7F00-7FFF, the Z80's RAM past its sound
   driver (7000-79F4), which nothing reaches here, as the Z80 does not run (spa's C reaches none of 7A00-7FFF, and
   the cartridge's RAM is paged in wherever spa's variables are) */
#ifdef __SDCC
#define HAND_RAM(offset) __at(0xBF00u + (offset))
#else
#define HAND_RAM(offset)
#endif

union hand_piece                        /* one of SpriteCollectn's pieces: a tile and its offsets, or (Tile FFFF) a
                                           run's head (OfsX the run's count) */
{
	uint32_t whole;
	struct
	{
		uint16_t tile;
		uint8_t ofs_x;
		uint8_t ofs_y;
	} part;
};

static HAND_RAM(0x00) struct PalSlot *pal_slot;
static HAND_RAM(0x02) struct PalLine3 *pal_line;
static HAND_RAM(0x04) uint8_t pal_lines;
static HAND_RAM(0x05) uint16_t pal_id;
static HAND_RAM(0x07) uint16_t pal_colour3;
static HAND_RAM(0x09) uint16_t pal_high;
static HAND_RAM(0x0B) uint16_t pal_at;
static HAND_RAM(0x0D) uint32_t pal_entry;
static HAND_RAM(0x11) uint32_t pal_colours;
static HAND_RAM(0x15) uint32_t pal_split;
static HAND_RAM(0x19) struct SprEntry *spr_entry;
static HAND_RAM(0x1B) struct TileWord *spr_tile_word;
static HAND_RAM(0x1D) uint16_t spr_object;
static HAND_RAM(0x1F) uint16_t spr_z;
static HAND_RAM(0x21) uint16_t spr_saved_z;
static HAND_RAM(0x23) uint16_t spr_x;
static HAND_RAM(0x25) uint16_t spr_y;
static HAND_RAM(0x27) uint16_t spr_scroll_x;
static HAND_RAM(0x29) uint16_t spr_scroll_y;
static HAND_RAM(0x2B) uint16_t spr_step;
static HAND_RAM(0x2D) uint16_t spr_hl;
static HAND_RAM(0x2F) uint16_t spr_at;
static HAND_RAM(0x31) uint16_t spr_run;
static HAND_RAM(0x33) uint16_t spr_pal_at;
static HAND_RAM(0x35) uint8_t spr_count;
static HAND_RAM(0x36) uint8_t spr_top;
static HAND_RAM(0x37) uint8_t spr_flags;
static HAND_RAM(0x38) uint8_t spr_palette;
static HAND_RAM(0x39) uint8_t spr_hflip;
static HAND_RAM(0x3A) uint8_t spr_vflip;
static HAND_RAM(0x3B) uint8_t spr_left;
static HAND_RAM(0x3C) uint8_t spr_unused;
static HAND_RAM(0x3D) union hand_piece spr_piece;
static HAND_RAM(0x41) uint32_t coll_tile_at;
static HAND_RAM(0x45) uint32_t coll_header;
static HAND_RAM(0x49) uint32_t coll_entry;
static HAND_RAM(0x4D) uint32_t coll_tile_coll;
static HAND_RAM(0x51) uint32_t coll_map;
static HAND_RAM(0x55) uint16_t coll_tile;
static HAND_RAM(0x57) uint16_t coll_index;
static HAND_RAM(0x59) uint16_t aso_check;
static HAND_RAM(0x5B) uint16_t aso_next;
static HAND_RAM(0x5D) uint16_t aso_before;
static HAND_RAM(0x5F) uint16_t aso_added;
static HAND_RAM(0x61) struct SprEntry *aso_entry;
/* (0x63 of the 0x100 bytes) */


/* spa's PaletteRAM from the palettes' slots that have users, when NeedPalRefresh asks: each line the 3 colours of
   the slot's PalCollection entry, faded by spa's FadePalLine when the slot fades. A frame of the screen's global
   fade (GblFade_ColR/G/B) is spa's own. The result: the last line loaded's colour 2 (its low byte) and colour 1 (the
   high half, both as FadePalLine left them), or c0 and qbc0 when none was; b0 is 0. left_iy is past the last slot */
uint32_t RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0) __banked
{
#define slot pal_slot
#define line pal_line
#define lines pal_lines
#define id pal_id
#define colour3 pal_colour3
#define high pal_high
#define at pal_at
#define entry pal_entry
#define colours pal_colours
#define split pal_split
	if (NeedPalRefresh == 0u)
		return (uint32_t)qbc0 << 16 | (uint16_t)(b0 << 8 | c0);
	if (GblFade_ColR | GblFade_ColG | GblFade_ColB)
		return spa_RefreshPalettes(c0, b0, qbc0);
	slot = PALSLOT(PalObj_Sprite_ADDRESS);
	for (lines = PAL_LINES, at = PaletteRAM_ADDRESS; lines != 0u; lines--, at += 6u, slot++)
	{
		if (slot->Users == 0u)
			continue;
		id = slot->PalID;
		entry = id < 0x2AABu ? PalCollection_ADDRESS + (uint16_t)((id << 2) + (id << 1))
		                     : PalCollection_ADDRESS + (uint32_t)id * 6u;
		colours = DATA32(entry);
		colour3 = DATA16(entry + 4u);
		line = PALLINE3(at);
		line->Col12 = colours;
		line->Col3 = colour3;
		high = (uint16_t)(colours >> 16);
		if (slot->FadeSpeed != 0u)
		{
			split = FadePalLine(entry, colour3, high, at, 0u, slot);
			colour3 = (uint16_t)split;
			high = (uint16_t)(split >> 16);
		}
		c0 = (uint8_t)colour3;
		qbc0 = high;
	}
	left_iy = rec_addr(slot);
	return (uint32_t)qbc0 << 16 | c0;
#undef slot
#undef line
#undef lines
#undef id
#undef colour3
#undef high
#undef at
#undef entry
#undef colours
#undef split
}

/* ---- the collision's tiles ---- */

/* the fields of a level's header (struct LevelHdr, in spa's ROM) these read, copied once: spa's reads them a field
   at a time (18 bytes, not the struct's 34: the GG's RAM is short; apart, not a struct, as SDCC copies a
   field of one whole) */
static uint16_t header_size_x;
static RomRef header_collision, header_blocks2, header_block_maps, header_blocks1;
static uint32_t header_at = 0xFFFFFFFFu;

static void header_copy_of(uint32_t header)
{
	const struct LevelHdr *level;

	if (header == header_at)
		return;
	level = LEVELHDR(header);
	header_size_x = level->SizeX;
	header_collision = level->Collision;
	header_blocks2 = level->Blocks2;
	header_block_maps = level->BlockMaps;
	header_blocks1 = level->Blocks1;
	header_at = header;
}

/* row * row_bytes, from the last one when the row is the same or next to it (the probes of a frame are close) */
static uint16_t last_row = 0xFFFFu, last_row_bytes;
static uint32_t last_offset;

static uint32_t row_offset(uint16_t row, uint16_t row_bytes)
{
	if (row_bytes != last_row_bytes || (uint16_t)(row - last_row + 1u) > 2u)
		last_offset = (uint32_t)row * row_bytes;
	else if (row == last_row + 1u)
		last_offset += row_bytes;
	else if (row == last_row - 1u)
		last_offset -= row_bytes;
	last_row = row;
	last_row_bytes = row_bytes;
	return last_offset;
}

/* 2 bytes of spa's memory as ref_read16 reads them: the cartridge's (200000-3FFFFF) straight (DATA16), the rest by
   ref_read16 (a point past the level's top reads past the cartridge) */
static uint16_t read16(uint32_t address)
{
	return (uint8_t)((uint8_t)(address >> 16) - 0x20u) < 0x20u ? DATA16(address) : (uint16_t)ref_read16(address);
}

/* GetLevelTileXY's, called in the bank (no banked call) */
static uint16_t tile_at(uint16_t x, uint16_t pos_y, uint8_t plane, uint32_t header)
{
#define at coll_tile_at
	header_copy_of(header);
	at = plane == 0u ? header_blocks1 : header_blocks2;
	at += row_offset(pos_y >> 5, (uint16_t)(header_size_x * 2u)) + (uint16_t)((x >> 5) << 1);
	at = ((uint32_t)read16(at) << 5) + header_block_maps + (uint8_t)(pos_y & 0x18u);
	return read16(at + (((uint8_t)x & 0x18u) >> 2));
#undef at
}

/* GetCollValue's, in the bank */
static uint32_t coll_value(uint16_t x, uint16_t pos_y, uint8_t plane)
{
#define header coll_header
#define entry coll_entry
#define tile coll_tile
#define index coll_index
	header = curLevelHdrOfs;
	tile = tile_at(x, (uint16_t)(LevelSizeY - 1u - pos_y), plane, header);
	header_copy_of(header);
	index = read16(header_collision + (uint16_t)((tile & 0x1FFu) << 1));
	entry = index < 0x0CCDu ? (uint16_t)((index << 4) + (index << 2)) : (uint32_t)index * 0x14u;
	if (tile & 0x8000u)
		entry += 0xAu;
	return entry + CollisionData_ADDRESS;
#undef header
#undef entry
#undef tile
#undef index
}

/* the level's tile at (level_tile_xy, pos_y) of plane 1 or 2 (plane_select's high byte 0: Blocks1), in its block's
   map */
uint16_t GetLevelTileXY(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select, uint32_t header) __banked
{
	return tile_at(level_tile_xy, pos_y, (uint8_t)(plane_select >> 8), header);
}

/* the collision entry (CollisionData's, 10 bytes, the second half when the tile is flipped) of the level's tile at
   (level_tile_xy, pos_y) counted from the level's top */
uint32_t GetCollValue(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select) __banked
{
	return coll_value(level_tile_xy, pos_y, (uint8_t)(plane_select >> 8));
}

/* the collision of the point's tile (Coll_CurPlane's): its entry, its floor and wall maps (struct CollDef is packed:
   FloorMap at 2, WallMap at 6, read straight), and the point's pixel in the tile (its row from the bottom * 8 + its
   column) */
void GetCollDataPtr(struct GetCollDataPtr_Result *result_out, uint16_t point_x, uint16_t point_y_in) __banked
{
#define tile_coll coll_tile_coll
#define map coll_map
	tile_coll = coll_value(point_x, point_y_in, Coll_CurPlane);
	result_out->ret = point_x;
	result_out->point_y_in = point_y_in;
	map = DATA32(tile_coll + 2u);
	result_out->horiz_map_lo = (uint16_t)map;
	result_out->horiz_map_hi = (uint16_t)(map >> 16);
	map = DATA32(tile_coll + 6u);
	result_out->wall_map_lo = (uint16_t)map;
	result_out->wall_map_hi = (uint16_t)(map >> 16);
	result_out->xix = (uint8_t)(((((uint8_t)point_y_in ^ 0xFFu) & 7u) << 3) + ((uint8_t)point_x & 7u));
	result_out->tile_coll_in = tile_coll;
#undef tile_coll
#undef map
}

/* ---- the sprites ---- */

#define SPRITES 0x40u                   /* CopySprites: SpriteRAM's sprites */
#define SPRITE_X_LAST 0xA6u             /* a piece's x + the scroll + 7 at most this, or it is left out */
#define SPRITE_Y_LAST 0x9Eu             /* and its y */
#define FIRST_SPRITE_TILE 0x1BFu        /* SpriteRAM's first word: the tile (this + the sprite's number), the flags */

/* spa's SpriteRAM, SpriteTileIDs and SpritePalIDs from the sprite objects (SprObjRAM's list): each object's pieces
   (its Layout in SpriteCollectn) mirrored and placed, those off the screen left out, the sprites after the last
   cleared. spa's reads each piece's fields from the ROM one at a time (a copy of the struct each) and keeps its
   counts in the halves of 32-bit values; this reads each piece once. The result is spa's: the count of the last run
   left out (or qbc0's high byte) and the sprites' count, its low half 0; xhl0_in what spa's leaves in its pointer
   (the clearing's last word, or 9E0000h and the last piece's y or tile word when all 64 are used). (A Layout whose
   pieces cross a 64 KB block of the ROM, which none does, is read in the block of SpriteCollectn) */
void CopySprites(struct CopySprites_Result *result_out, uint16_t rem_sprite_tiles, uint16_t qbc0, uint16_t palette_lo,
                 uint16_t palette_hi) __banked
{
#define entry spr_entry
#define tile_word spr_tile_word
#define object spr_object
#define z spr_z
#define saved_z spr_saved_z
#define x spr_x
#define y spr_y
#define scroll_x spr_scroll_x
#define scroll_y spr_scroll_y
#define step spr_step
#define hl spr_hl
#define at spr_at
#define run spr_run
#define pal_at spr_pal_at
#define count spr_count
#define top spr_top
#define flags spr_flags
#define palette spr_palette
#define hflip spr_hflip
#define vflip spr_vflip
#define left spr_left
#define unused spr_unused
#define piece spr_piece

	(void)rem_sprite_tiles;
	(void)palette_lo;
	(void)palette_hi;
	top = (uint8_t)(qbc0 >> 8);
	hl = 0u;
	count = 0u;
	curScrScrollX = (int8_t)video_sprite_offset_x();
	curScrScrollY = (int8_t)(0u - CamShakeOfsY);
	scroll_x = curScrScrollX + 7u;
	scroll_y = curScrScrollY + 7u;
	NextSprPalID = SpritePalIDs_ADDRESS;
	at = SpriteRAM_ADDRESS;
	tile_word = &SpriteTileIDs_rec[0];
	object = SprObjRAM_ADDRESS;
	for (;;)
	{
		object = SPRENTRY(object)->Next;
		if (object == 0xFFFFu)
			break;
		entry = SPRENTRY(object);
		z = entry->Layout;
		run = DATA16((SpriteCollectn_ADDRESS & 0xFFFF0000u) | z);
		z += 2u;
		if (run == 0u)
			continue;
		if ((uint8_t)(count + (uint8_t)run) > SPRITES)
			continue;
		RemSpriteTiles = (uint8_t)run;
		flags = entry->SprFlags;
		palette = entry->SprPal;
		hflip = flags & 0x80u;
		vflip = flags & 0x40u;
		for (;;)
		{
			piece.whole = DATA32((SpriteCollectn_ADDRESS & 0xFFFF0000u) | z);
			if (piece.part.tile == 0xFFFFu)         /* a run of tiles: their count, then the first's piece */
			{
				top = piece.part.ofs_x;
				RemSpriteTiles -= top;
				z += 4u;
				saved_z = z;
				piece.whole = DATA32((SpriteCollectn_ADDRESS & 0xFFFF0000u) | z);
				x = (int8_t)piece.part.ofs_x;
				if (hflip)
					x = 0u - (x + 8u);
				x += entry->PosX;
				if ((uint16_t)(x + scroll_x) <= SPRITE_X_LAST)
				{
					y = (int8_t)piece.part.ofs_y;
					if (vflip)
						y = 0u - (y + 8u);
					y += entry->PosY;
					x = (uint8_t)x | (uint16_t)(uint8_t)y << 8;
					y += scroll_y;
					z = piece.part.tile;
					run = (((uint16_t)flags << 8) | count) + FIRST_SPRITE_TILE;
					hl = vflip ? 0xFFF8u : 8u;
					step = (uint16_t)(uint8_t)hl << 8;
					do
					{
						if (y <= SPRITE_Y_LAST)
						{
							RAMWORD(at)->Value = run;
							RAMWORD(at + 2u)->Value = x;
							tile_word->TileNum = z;
							tile_word++;
							at += 4u;
							RAMBYTE(NextSprPalLo)->Value = palette;
							NextSprPalLo++;
							run++;
							count++;
						}
						z++;
						y += hl;
						x += step;
					} while (--top != 0u);
				}
				z = saved_z + 4u;
				if (RemSpriteTiles == 0u)
					break;
				continue;
			}
			x = (int8_t)piece.part.ofs_x;
			if (hflip)
				x = 0u - (x + 8u);
			x += entry->PosX;
			if ((uint16_t)(x + scroll_x) <= SPRITE_X_LAST)
			{
				hl = (int8_t)piece.part.ofs_y;
				if (vflip)
					hl = 0u - (hl + 8u);
				hl += entry->PosY;
				if ((uint16_t)(hl + scroll_y) <= SPRITE_Y_LAST)
				{
					x = (uint8_t)x | (uint16_t)(uint8_t)hl << 8;
					hl = ((uint16_t)count + FIRST_SPRITE_TILE) | (uint16_t)flags << 8;
					count++;
					RAMWORD(at)->Value = hl;
					RAMWORD(at + 2u)->Value = x;
					at += 4u;
					RAMBYTE(NextSprPalLo)->Value = palette;
					NextSprPalLo++;
					tile_word->TileNum = piece.part.tile;
					tile_word++;
				}
			}
			z += 4u;
			left = RemSpriteTiles;
			RemSpriteTiles = left - 1u;
			if (left == 1u)
				break;
		}
	}
	SprTileCount = count;
	unused = (uint8_t)(SPRITES - count);
	result_out->ret = (uint32_t)top << 24 | (uint32_t)count << 16;
	if (unused == 0u)
	{
		result_out->xhl0_in = (uint32_t)SPRITE_Y_LAST << 16 | hl;
		return;
	}
	/* the sprites after the last: spa's copies the 0s it writes over the rest, a word or byte at a time */
	pal_at = (uint16_t)NextSprPalID;
	RAMLONG(at)->Value = 0u;
	RAMBYTE(pal_at)->Value = 0u;
	for (unused--, left = unused; left != 0u; left--)
	{
		at += 4u;
		RAMLONG(at)->Value = 0u;
		pal_at++;
		RAMBYTE(pal_at)->Value = 0u;
	}
	result_out->xhl0_in = at;
#undef entry
#undef tile_word
#undef object
#undef z
#undef saved_z
#undef x
#undef y
#undef scroll_x
#undef scroll_y
#undef step
#undef hl
#undef at
#undef run
#undef pal_at
#undef count
#undef top
#undef flags
#undef palette
#undef hflip
#undef vflip
#undef left
#undef unused
#undef piece
}

/* a sprite object for SprObjRAM's list (CopySprites draws them), sorted by spr_key, when the place (ix, pos_y) is
   near the screen and spr_attr_lo shows it. The result is spa's: the object it went after (or the place's checks in
   spr_entry_2's low half) and the one after it (or spr_attr_lo). On the Game Gear this is where the stack is deepest
   (from the objects' AddSprObjFromIZ): spa's keeps 20 bytes of locals on it, this none */
void AddSpriteObject(struct AddSpriteObject_Result *result_out, uint32_t spr_entry_2, uint16_t spr_key,
                     uint16_t spr_frame, uint16_t ix, uint16_t qix, uint16_t pos_y, uint16_t spr_attr_lo,
                     uint16_t spr_attr_hi) __banked
{
	(void)qix;
	result_out->spr_attr_lo = spr_attr_lo;
	result_out->spr_attr_hi = spr_attr_hi;
	if (RemSpriteObjs == 0u)
	{
		result_out->ret = spr_entry_2;
		return;
	}
	aso_check = (uint16_t)(ix + 0x40u);
	if (aso_check <= 0x120u)
	{
		aso_check = (uint16_t)(pos_y + 0x40u);
		if (aso_check <= 0x118u)
		{
			aso_check = (aso_check & 0xFF00u) | ((uint8_t)spr_attr_lo & 0x18u);
			if ((uint8_t)aso_check != 0u && (spr_attr_lo & 2u) == 0u)
			{
				RemSpriteObjs--;
				aso_next = SprObjRAM_ADDRESS;
				do
				{
					aso_before = aso_next;
					aso_next = SPRENTRY(aso_next)->Next;
				} while (aso_next != 0xFFFFu && spr_key <= SPRENTRY(aso_next)->SortKey);
				aso_added = NextSprObj;
				NextSprObj += 0xCu;
				aso_entry = SPRENTRY(aso_added);
				aso_entry->SortKey = spr_key;
				aso_entry->PosX = (int16_t)ix;
				aso_entry->PosY = (int16_t)pos_y;
				aso_entry->Attr = spr_attr_lo & ~0xF000u;
				aso_entry->Layout = spr_frame;
				aso_next = SPRENTRY(aso_before)->Next;
				aso_entry->Next = aso_next;
				SPRENTRY(aso_before)->Next = aso_added;
				result_out->ret = aso_before;
				result_out->spr_attr_lo = aso_next;
				return;
			}
		}
	}
	result_out->ret = (spr_entry_2 & 0xFFFF0000u) | aso_check;
}

#ifdef __SDCC
/* spa's frame loop's wait (spa's WaitSomeFrames, its logic as it is): FrameWaitCnt of spa's VBlanks, then one more.
   Only the first is the port's whole frame (the Game Gear's VBlank, the act drawn from spa's RAM); between the rest
   spa runs nothing but FrameInc = 0, so they are spa's VBlank interrupt alone (board_vblank): its RAM the same, the
   Game Gear's screen the same, without waiting for the GG's VBlank and drawing it again */
void WaitSomeFrames(void) __banked
{
	static uint8_t waited, target;

	waited = 0;
	target = FrameWaitCnt;
	while (FrameInc < target)
	{
		if (waited)
			board_vblank();
		else
			frame_wait();
		waited = 1;
	}
	FrameInc = 0u;
	while (FrameInc == 0u)
	{
		if (waited)
			board_vblank();
		else
			frame_wait();
		waited = 1;
	}
}
#endif
#endif
