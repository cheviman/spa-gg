/* spa-gg: spa's functions the act spends the most in, written by hand for the Game Gear (plan stage 5's speed,
   tools/build.py's SPA_HAND, which extract_spa_objects.py --left-out leaves out of spa's C; spa's own are kept as
   spa_Name by --renamed).

   spa's C is the TLCS-900/H's code lifted: its registers are 32-bit globals and the C made 32-bit where the PC
   computes in int (tools/widen_int.py), which SDCC turns into calls for every shift, product and compare of a long.
   Each of these does what spa's does to spa's RAM and to the registers it leaves (xwa0, xbc0, xde0, xiy, ...), in
   the Z80's 8 and 16 bits; a case it does not take on in full it hands to spa's own. tools/check_hand.py runs each
   against spa's on the PC from the act's states, and compares the RAM and the registers. */
#ifdef SPA
#include <string.h>
#include "spa_program.h"
#ifdef __SDCC
#include "board.h"
#endif

#define PAL_LINES 0x32u                 /* RefreshPalettes: PalObj_Sprite's slots, PaletteRAM's lines */

/* spa's PaletteRAM from the palettes' slots that have users, when NeedPalRefresh asks: each line the 3 colours of
   the slot's PalCollection entry (PalID's), faded by spa's FadePalLine when the slot fades. A frame of the screen's
   global fade (GblFade_ColR/G/B) is spa's own. What it leaves: xiy past the last slot, xbc0's bits 8-15 0 (its line
   count) and the rest the last line loaded's colours (Colours01, the low half Colour2), xde0's low byte 0 and xwa0
   that line's entry, when a line was loaded; the result PaletteRAM's end */
uint32_t RefreshPalettes(uint32_t xix_in) __banked
{
	/* static, the Z80's 16 bits; the registers spa's leaves at each line are only put down before a fade (spa's
	   FadePalLine reads xde0 and xhl0) and at the end */
	static const struct PalSlot *slot;
	static uint8_t lines, loaded, faded;
	static uint16_t at, id, colour2;
	static uint32_t line, entry, colours01, last_entry;

	if (NeedPalRefresh == 0u)
		return xix_in;
	if (GblFade_ColR | GblFade_ColG | GblFade_ColB)
		return spa_RefreshPalettes(xix_in);
	loaded = faded = 0;
	for (lines = PAL_LINES, at = PalObj_Sprite_ADDRESS, line = PaletteRAM_ADDRESS; lines != 0u;
	     lines--, at += 8u, line += 6u)
	{
		slot = PALSLOT(at);
		if (slot->Users == 0u)
			continue;
		id = slot->PalID;
		entry = id < 0x2AABu ? PalCollection_ADDRESS + (uint16_t)((id << 2) + (id << 1))
		                     : PalCollection_ADDRESS + (uint32_t)id * 6u;
		colours01 = DATA32(entry);
		colour2 = (uint16_t)DATA16(entry + 4u);
		RAM32(line) = colours01;
		RAM16(line + 4u) = colour2;
		faded = slot->FadeSpeed != 0u;
		if (faded)
		{
			if (loaded)
			{
				xde0 &= 0xFFFFFF00u;
				xwa0 = last_entry;          /* the line before's */
			}
			xbc0 = (colours01 & 0xFFFF0000u) | colour2;
			xiy = at;
			FadePalLine(&entry, &xbc0, &line);
		}
		last_entry = entry;
		loaded = 1;
	}
	if (loaded)
	{
		if (!faded)
			xbc0 = (colours01 & 0xFFFF0000u) | colour2;
		xde0 &= 0xFFFFFF00u;
		xwa0 = entry;
	}
	xiy = PalObj_Sprite_ADDRESS + PAL_LINES * 8u;
	xbc0 &= 0xFFFF00FFu;
	return line;
}

/* ---- the collision's tiles ---- */

/* a level's header (struct LevelHdr, in spa's ROM), copied once: spa's LEVELHDR copies all of it for each field */
static struct LevelHdr header_copy;
static uint32_t header_at = 0xFFFFFFFFu;

static const struct LevelHdr *level_header(uint32_t header)
{
	if (header != header_at)
	{
		memcpy(&header_copy, LEVELHDR(header), sizeof(header_copy));
		header_at = header;
	}
	return &header_copy;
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

/* 2 bytes of spa's memory as ngp_read16 reads them: the cartridge's (200000-3FFFFF) straight (data16), the rest by
   ngp_read16 (a point past the level's top reads past the cartridge) */
static uint16_t read16(uint32_t address)
{
	return (uint8_t)((uint8_t)(address >> 16) - 0x20u) < 0x20u ? (uint16_t)DATA16(address)
	                                                         : (uint16_t)ngp_read16(address);
}

/* GetLevelTileXY's, called in the bank (no banked call) */
static uint32_t tile_at(uint32_t xwa0_in, uint16_t pos_y, uint8_t plane, uint32_t header)
{
	static const struct LevelHdr *level;
	static uint32_t at;

	level = level_header(header);
	at = plane == 0u ? level->Blocks1 : level->Blocks2;
	at += row_offset(pos_y >> 5, (uint16_t)(level->SizeX * 2u)) + (uint16_t)(((uint16_t)xwa0_in >> 5) << 1);
	at = ((uint32_t)read16(at) << 5) + level->BlockMaps + (pos_y & 0x18u);
	return (xwa0_in & 0xFFFF0000u) | read16(at + (((uint8_t)xwa0_in & 0x18u) >> 2));
}

/* GetCollValue's, in the bank */
static uint32_t coll_value(uint32_t xwa0_in, uint16_t pos_y, uint8_t plane)
{
	static uint32_t tile, entry;
	static uint16_t index;

	xix = curLevelHdrOfs;
	tile = tile_at(xwa0_in, (uint16_t)(LevelSizeY - 1u - pos_y), plane, xix);
	index = read16(level_header(xix)->Collision + (uint16_t)(((uint16_t)tile & 0x1FFu) << 1));
	entry = index < 0x0CCDu ? (uint16_t)((index << 4) + (index << 2)) : (uint32_t)index * 0x14u;
	if ((uint16_t)tile & 0x8000u)
		entry += 0xAu;
	return entry + CollisionData_ADDRESS;
}

/* the level's tile at (xwa0, pos_y) of plane 1 or 2 (plane_select's high byte 0: Blocks1), in its block's map: the
   result's low half the tile, the rest xwa0's */
uint32_t GetLevelTileXY(uint32_t xwa0_in, uint16_t pos_y, uint16_t plane_select, uint32_t header) __banked
{
	return tile_at(xwa0_in, pos_y, (uint8_t)(plane_select >> 8), header);
}

/* the collision entry (CollisionData's, 10 bytes, the second half when the tile is flipped) of the level's tile at
   (xwa0, pos_y) counted from the level's top (GetPosY_Invert: xix the level's header) */
uint32_t GetCollValue(uint32_t xwa0_in, uint32_t pos_y, uint16_t plane_select) __banked
{
	return coll_value(xwa0_in, (uint16_t)pos_y, (uint8_t)(plane_select >> 8));
}

/* the collision of the point's tile: its entry, its floor and wall maps (xhl0 the wall's; struct CollDef is packed:
   FloorMap at 2, WallMap at 6, read straight), and in xix's low half the point's pixel in the tile (its row from
   the bottom * 8 + its column) */
static void coll_data(uint16_t point_x, uint16_t point_y, uint32_t *p_horiz_map, uint32_t *p_tile_coll)
{
	static uint32_t tile_coll;

	tile_coll = coll_value(point_x, point_y, Coll_CurPlane);
	xix = (xix & 0xFFFF0000u) | (uint8_t)(((((uint8_t)point_y ^ 0xFFu) & 7u) << 3) + ((uint8_t)point_x & 7u));
	*p_horiz_map = DATA32(tile_coll + 2u);
	xhl0 = DATA32(tile_coll + 6u);
	*p_tile_coll = tile_coll;
}

void GetCollDataPtr(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_horiz_map, uint32_t *p_tile_coll) __banked
{
	coll_data((uint16_t)*p_point_x, (uint16_t)*p_point_y, p_horiz_map, p_tile_coll);
}

/* ---- the player's sensors ---- */

/* the wall left of the point (spa's BGCollChk1): the tiles' wall maps walked a pixel at a time to the left, up to
   CollReachLeft (xhl0's low byte) pixels, pushing the point back; the angle of the wall found, or spa's
   ChkPushHbLeft when there is none. spa's reads each map byte as a struct copied from the ROM (ROMBYTE) and calls
   GetCollDataPtr in another bank; this reads the bytes straight (DATA8) and calls coll_data. What it leaves is spa's */
void BGCollChk1(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll) __banked
{
	static uint32_t point_x, point_y, coll_entry;
	static uint8_t old_reach, prev_reach, tile_pixel;

	point_x = *p_point_x;
	point_y = *p_point_y;
	coll_entry = 0;
	CollPointX = point_x;
	CollPointY = point_y;
	Coll_CurPlane = (uint16_t)*p_angle >> 8;
	CollPushDist = 0u;
	CollReachLeft = xhl0;
	for (;;)
	{
		coll_data((uint16_t)point_x, (uint16_t)point_y, &coll_entry, p_tile_coll);
		coll_entry += (int16_t)xix;
		xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)(uint8_t)point_x << 8);
		xhl0 = xhl0 & ~0xF800u;
		if (DATA8(coll_entry) == 0x7Fu)
		{
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 >> 8);
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + 1u);
			old_reach = CollReachLeft;
			CollReachLeft = old_reach - xhl0;
			if ((int8_t)old_reach <= (int8_t)xhl0)
				break;
			CollPushDist -= xhl0;
			point_x = (uint16_t)(point_x - (xhl0 & ~0xFF00u));
			continue;
		}
		do
		{
			xhl0 = (xhl0 & ~0xFFu) | DATA8(coll_entry);
			if ((int8_t)xhl0 < 0)
			{
				xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + CollPushDist);
				xhl0 = (xhl0 & ~0xFFFFu) | (uint16_t)(int8_t)xhl0;
				coll_entry = IN_PAGE(coll_entry, DATA8(*p_tile_coll));
				*p_point_x = (*p_point_x & 0xFFFF0000u) | (point_x & 0xFFFFu);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
				*p_angle = coll_entry;
				return;
			}
			prev_reach = CollReachLeft;
			CollReachLeft = prev_reach - 1u;
			if (prev_reach == 1u)
			{
				point_x = CollPointX;
				point_y = CollPointY;
				ChkPushHbLeft((uint16_t)point_x, (uint16_t)point_y, &coll_entry, &xhl0, &xix);
				*p_point_x = (*p_point_x & 0xFFFF0000u) | (point_x & 0xFFFFu);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
				*p_angle = coll_entry;
				return;
			}
			point_x = (uint16_t)(point_x - 1u);
			CollPushDist--;
			tile_pixel = (xhl0 >> 8) - 1u;
			xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)tile_pixel << 8);
			coll_entry--;
		} while ((int8_t)tile_pixel >= 0);
	}
	point_x = CollPointX;
	point_y = CollPointY;
	ChkPushHbLeft((uint16_t)point_x, (uint16_t)point_y, &coll_entry, &xhl0, &xix);
	*p_point_x = (*p_point_x & 0xFFFF0000u) | (point_x & 0xFFFFu);
	*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
	*p_angle = coll_entry;
}

/* the wall right of the point, the floor and the ceiling (spa's BGCollChk2, 3 and 4): as BGCollChk1, each map byte
   read straight (DATA8) and the tile's collision by coll_data in the bank */
void BGCollChk2(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll) __banked
{
	static uint32_t point_x, point_y, coll_entry;
	static uint16_t plane;
	static uint8_t old_reach, prev_reach, tile_pixel;

	point_x = *p_point_x;
	point_y = *p_point_y;
	plane = (uint16_t)*p_angle;
	coll_entry = 0;
	old_reach = 0;
	prev_reach = 0;
	tile_pixel = 0;

	CollPointX = point_x;
	CollPointY = point_y;
	Coll_CurPlane = plane >> 8;
	CollPushDist = 0u;
	CollReachLeft = xhl0;
	for (;;)
	{
		coll_data((uint16_t)point_x, (uint16_t)point_y, &coll_entry, p_tile_coll);
		coll_entry += (int16_t)xix;
		xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)(uint8_t)point_x << 8);
		xhl0 = xhl0 ^ 0xFF00u;
		xhl0 = xhl0 & ~0xF800u;
		if (DATA8(coll_entry) == 0x7Fu)
		{
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 >> 8);
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + 1u);
			old_reach = CollReachLeft;
			CollReachLeft = old_reach - xhl0;
			if ((int8_t)old_reach <= (int8_t)xhl0)
				break;
			CollPushDist += xhl0;
			point_x = (uint16_t)(point_x + (xhl0 & ~0xFF00u));
			continue;
		}
		do
		{
			xhl0 = (xhl0 & ~0xFFu) | DATA8(coll_entry);
			coll_entry++;
			if ((int8_t)xhl0 > 0)
			{
				xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + CollPushDist);
				xhl0 = (xhl0 & ~0xFFFFu) | (uint16_t)(int8_t)xhl0;
				coll_entry = IN_PAGE(coll_entry, DATA8(*p_tile_coll));
				*p_point_x = (*p_point_x & 0xFFFF0000u) | (point_x & 0xFFFFu);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
				*p_angle = coll_entry;
				return;
			}
			prev_reach = CollReachLeft;
			CollReachLeft = prev_reach - 1u;
			if (prev_reach == 1u)
			{
				point_x = CollPointX;
				point_y = CollPointY;
				ChkPushHbRight((uint16_t)point_x, (uint16_t)point_y, &coll_entry, &xhl0, &xix);
				*p_point_x = (*p_point_x & 0xFFFF0000u) | (point_x & 0xFFFFu);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
				*p_angle = coll_entry;
				return;
			}
			point_x = (uint16_t)(point_x + 1u);
			CollPushDist++;
			tile_pixel = (xhl0 >> 8) - 1u;
			xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)tile_pixel << 8);
		} while ((int8_t)tile_pixel >= 0);
	}
	point_x = CollPointX;
	point_y = CollPointY;
	ChkPushHbRight((uint16_t)point_x, (uint16_t)point_y, &coll_entry, &xhl0, &xix);
	*p_point_x = (*p_point_x & 0xFFFF0000u) | (point_x & 0xFFFFu);
	*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
	*p_angle = coll_entry;
}

void BGCollChk3(uint32_t point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll) __banked
{
	static uint32_t point_y, ignored, coll_entry, xde0_2;
	static uint16_t plane, start_y, start_x;
	static uint8_t old_reach, prev_reach, tile_pixel;

	point_y = *p_point_y;
	plane = (uint16_t)*p_angle;
	start_y = 0;
	start_x = 0;
	ignored = 0;
	coll_entry = 0;
	xde0_2 = 0;
	old_reach = 0;
	prev_reach = 0;
	tile_pixel = 0;

	CollPointX = point_x;
	CollPointY = point_y;
	Coll_CurPlane = plane >> 8;
	CollPushDist = 0u;
	CollReachLeft = xhl0;
	for (;;)
	{
		coll_data((uint16_t)point_x, (uint16_t)point_y, &ignored, p_tile_coll);
		coll_entry = xhl0 + (int16_t)xix;
		xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)(uint8_t)point_y << 8);
		xhl0 = xhl0 & ~0xF800u;
		if (DATA8(coll_entry) == 0x7Fu)
		{
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 >> 8);
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + 1u);
			old_reach = CollReachLeft;
			CollReachLeft = old_reach - xhl0;
			if ((int8_t)old_reach <= (int8_t)xhl0)
				break;
			CollPushDist -= xhl0;
			point_y = (uint16_t)(point_y - (xhl0 & ~0xFF00u));
			continue;
		}
		do
		{
			xhl0 = (xhl0 & ~0xFFu) | DATA8(coll_entry);
			if ((int8_t)xhl0 < 0)
			{
				xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + CollPushDist);
				xhl0 = (xhl0 & ~0xFFFFu) | (uint16_t)(int8_t)xhl0;
				xde0_2 = IN_PAGE(coll_entry, DATA8(*p_tile_coll + 1u));
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (point_y & 0xFFFFu);
				*p_angle = xde0_2;
				return;
			}
			prev_reach = CollReachLeft;
			CollReachLeft = prev_reach - 1u;
			if (prev_reach == 1u)
			{
				start_x = CollPointX;
				start_y = CollPointY;
				ChkPushHbBottom(start_x, start_y, &coll_entry, &xhl0, &xix);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | start_y;
				*p_angle = coll_entry;
				return;
			}
			point_y = (uint16_t)(point_y - 1u);
			CollPushDist--;
			tile_pixel = (xhl0 >> 8) - 1u;
			xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)tile_pixel << 8);
			coll_entry += 8u;
		} while ((int8_t)tile_pixel >= 0);
	}
	start_x = CollPointX;
	start_y = CollPointY;
	ChkPushHbBottom(start_x, start_y, &coll_entry, &xhl0, &xix);
	*p_point_y = (*p_point_y & 0xFFFF0000u) | start_y;
	*p_angle = coll_entry;
}

void BGCollChk4(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll) __banked
{
	static uint16_t point_x, point_y;
	static uint32_t ignored, scan_y, scan_x;
	static uint8_t old_reach, prev_reach, tile_pixel;

	point_x = (uint16_t)*p_point_x;
	point_y = (uint16_t)*p_point_y;
	ignored = 0;
	scan_y = 0;
	scan_x = 0;
	old_reach = 0;
	prev_reach = 0;
	tile_pixel = 0;

	CollPointX = point_x;
	CollPointY = point_y;
	Coll_CurPlane = *p_angle >> 8;
	CollPushDist = 0u;
	CollReachLeft = xhl0;
	scan_x = CollPointX;
	scan_y = CollPointY;
	ChkPushHbTop((uint16_t)scan_x, (uint16_t)scan_y, p_angle, &xhl0, &xix, p_tile_coll);
	if ((uint16_t)xhl0 != 0u)
	{
		*p_point_x = (*p_point_x & 0xFFFF0000u) | (scan_x & 0xFFFFu);
		*p_point_y = (*p_point_y & 0xFFFF0000u) | (scan_y & 0xFFFFu);
		return;
	}
	scan_x = CollPointX;
	scan_y = CollPointY;
	for (;;)
	{
		coll_data((uint16_t)scan_x, (uint16_t)scan_y, &ignored, p_tile_coll);
		*p_angle = xhl0 + (int16_t)xix;
		xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)(uint8_t)scan_y << 8);
		xhl0 = xhl0 ^ 0xFF00u;
		xhl0 = xhl0 & ~0xF800u;
		if (DATA8(*p_angle) == 0x7Fu)
		{
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 >> 8);
			xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + 1u);
			old_reach = CollReachLeft;
			CollReachLeft = old_reach - xhl0;
			if ((int8_t)old_reach <= (int8_t)xhl0)
				break;
			CollPushDist += xhl0;
			scan_y = (uint16_t)(scan_y + (xhl0 & ~0xFF00u));
			continue;
		}
		do
		{
			xhl0 = (xhl0 & ~0xFFu) | DATA8(*p_angle);
			if ((int8_t)xhl0 > 0)
			{
				xhl0 = (xhl0 & ~0xFFu) | (uint8_t)(xhl0 + CollPushDist);
				xhl0 = (xhl0 & ~0xFFFFu) | (uint16_t)(int8_t)xhl0;
				*p_angle = IN_PAGE(*p_angle, DATA8(*p_tile_coll + 1u));
				*p_point_x = (*p_point_x & 0xFFFF0000u) | (scan_x & 0xFFFFu);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (scan_y & 0xFFFFu);
				return;
			}
			prev_reach = CollReachLeft;
			CollReachLeft = prev_reach - 1u;
			if (prev_reach == 1u)
			{
				xhl0 &= ~0xFFFFu;
				*p_point_x = (*p_point_x & 0xFFFF0000u) | (scan_x & 0xFFFFu);
				*p_point_y = (*p_point_y & 0xFFFF0000u) | (scan_y & 0xFFFFu);
				return;
			}
			scan_y = (uint16_t)(scan_y + 1u);
			CollPushDist++;
			tile_pixel = (xhl0 >> 8) - 1u;
			xhl0 = (xhl0 & ~0xFF00u) | ((uint32_t)tile_pixel << 8);
			*p_angle -= 8u;
		} while ((int8_t)tile_pixel >= 0);
	}
	xhl0 &= ~0xFFFFu;
	*p_point_x = (*p_point_x & 0xFFFF0000u) | (scan_x & 0xFFFFu);
	*p_point_y = (*p_point_y & 0xFFFF0000u) | (scan_y & 0xFFFFu);
}

/* ---- the frame's sprites ---- */

#define SPRITE_PAGE 0x200000UL          /* CopySprites: SpriteCollectn's 64K page, xiz's high half all through */
#define SPRITES 0x40u                   /* the K2GE's sprites */
#define SPRITE_X_LAST 0xA6u             /* a tile's x + 7 past it is off the screen */
#define SPRITE_Y_LAST 0x9Eu             /* the same for y (ram_word's high half in spa's) */
#define FIRST_SPRITE_TILE 0x1BFu        /* the char of the first tile CopySprToVDP copies */

/* one of SpriteCollectn's pieces: a tile and its offsets, or (Tile FFFF) a run's head */
static union
{
	uint32_t whole;
	struct
	{
		uint16_t tile;
		uint8_t ofs_x;
		uint8_t ofs_y;
	} part;
} piece;

/* spa's SpriteRAM, SpriteTileIDs and SpritePalIDs from the sprite objects (SprObjRAM's list): each object's pieces
   (its Layout in SpriteCollectn) mirrored and placed, those off the screen left out, the sprites after the last
   cleared. spa's reads each piece's fields from the ROM one at a time (a copy of the struct each); this reads each
   piece once, and keeps the registers' halves apart: count is xbc0's bits 16-23, top its 24-31, de_high xde0's
   flags (16-23 the vertical mirror, 24-31 the horizontal), hl ram_word's low half (its high half is 9E). What it
   leaves in the registers is spa's (tools/check_hand.py) */
void CopySprites(uint32_t *p_xwa0, uint32_t *p_xbc0, uint32_t *p_xde0, uint32_t *p_xhl0, uint32_t *p_xix,
                 uint32_t *p_xiy) __banked
{
	/* static: SDCC's locals are IX's */
	static struct SprEntry *entry;
	static uint16_t object, z, saved_z, bc, de, de_high, hl, at, tiles, scroll_x, scroll_y, pos_x, pos_y, run;
	static uint8_t count, top, flags, palette, left, unused;
	static uint32_t palettes;

	top = (uint8_t)(*p_xbc0 >> 24);
	de = (uint16_t)*p_xde0;
	de_high = (uint16_t)(*p_xde0 >> 16);
	hl = (uint16_t)*p_xhl0;
	count = 0;
	curScrScrollX = (int8_t)ngp_read8(VDPSprScrollX);
	curScrScrollY = (int8_t)(0u - CamShakeOfsY);
	scroll_x = curScrScrollX + 7u;
	scroll_y = curScrScrollY + 7u;
	NextSprPalID = SpritePalIDs_ADDRESS;
	at = SpriteRAM_ADDRESS;
	tiles = SpriteTileIDs_ADDRESS;
	z = (uint16_t)SpriteCollectn_ADDRESS;
	object = SprObjRAM_ADDRESS;
	for (;;)
	{
		object = SPRENTRY(object)->Next;
		if (object == 0xFFFFu)
			break;
		entry = SPRENTRY(object);
		z = entry->Layout;
		bc = (uint16_t)DATA16(SPRITE_PAGE | z);
		z += 2u;
		if (bc == 0u)
			continue;
		bc = (uint8_t)bc | (uint16_t)(uint8_t)(count + (uint8_t)bc) << 8;
		if ((bc >> 8) > SPRITES)
			continue;
		RemSpriteTiles = (uint8_t)bc;
		flags = entry->SprFlags;
		palette = entry->SprPal;
		de_high = (flags & 0x80u ? 0x100u : 0u) | (flags & 0x40u ? 1u : 0u);
		pos_x = entry->PosX;
		pos_y = entry->PosY;
		for (;;)
		{
			piece.whole = DATA32(SPRITE_PAGE | z);
			if (piece.part.tile == 0xFFFFu)         /* a run of tiles: their count, then the first's piece */
			{
				top = piece.part.ofs_x;
				RemSpriteTiles -= top;
				z += 4u;
				saved_z = z;
				piece.whole = DATA32(SPRITE_PAGE | z);
				bc = (int8_t)piece.part.ofs_x;
				if (de_high & 0x100u)
					bc = 0u - (bc + 8u);
				bc += pos_x;
				de = bc + scroll_x;
				if (de <= SPRITE_X_LAST)
				{
					de = (int8_t)piece.part.ofs_y;
					if (de_high & 0xFFu)
						de = 0u - (de + 8u);
					de += pos_y;
					bc = (uint8_t)bc | (uint16_t)(uint8_t)de << 8;
					de += scroll_y;
					z = piece.part.tile;
					run = (((uint16_t)flags << 8) | count) + FIRST_SPRITE_TILE;
					hl = de_high & 0xFFu ? 0xFFF8u : 8u;
					do
					{
						if (de <= SPRITE_Y_LAST)
						{
							RAM16(at) = run;
							RAM16(at + 2u) = bc;
							RAM16(tiles) = z;
							at += 4u;
							tiles += 2u;
							RAM8(NextSprPalLo) = palette;
							NextSprPalLo++;
							run++;
							count++;
						}
						z++;
						de += hl;
						bc += (uint16_t)(uint8_t)hl << 8;
					} while (--top != 0u);
				}
				z = saved_z + 4u;
				if (RemSpriteTiles == 0u)
					break;
				continue;
			}
			bc = (int8_t)piece.part.ofs_x;
			if (de_high & 0x100u)
				bc = 0u - (bc + 8u);
			bc += pos_x;
			de = bc + scroll_x;
			if (de <= SPRITE_X_LAST)
			{
				hl = (int8_t)piece.part.ofs_y;
				if (de_high & 0xFFu)
					hl = 0u - (hl + 8u);
				hl += pos_y;
				de = hl + scroll_y;
				if (de <= SPRITE_Y_LAST)
				{
					bc = (uint8_t)bc | (uint16_t)(uint8_t)hl << 8;
					hl = ((uint16_t)count + FIRST_SPRITE_TILE) | (uint16_t)flags << 8;
					count++;
					RAM16(at) = hl;
					RAM16(at + 2u) = bc;
					at += 4u;
					bc = at;
					RAM8(NextSprPalLo) = palette;
					NextSprPalLo++;
					de = piece.part.tile;
					RAM16(tiles) = de;
					tiles += 2u;
				}
			}
			z += 4u;
			left = RemSpriteTiles;
			RemSpriteTiles = left - 1u;
			if (left == 1u)
				break;
		}
	}
	xiz = SPRITE_PAGE | z;
	SprTileCount = count;
	unused = (uint8_t)(SPRITES - count);
	*p_xbc0 = (uint32_t)top << 24 | (uint32_t)count << 16;
	if (unused == 0u)
	{
		*p_xwa0 = tiles;
		*p_xde0 = (uint32_t)de_high << 16 | de;
		*p_xhl0 = (uint32_t)SPRITE_Y_LAST << 16 | hl;
		*p_xix = 0xFFFFu;
		*p_xiy = at;
		return;
	}
	/* the sprites after the last: spa's copies the 0s it writes over the rest, a word or byte at a time */
	palettes = NextSprPalID;
	RAM32(at) = 0u;
	RAM8(palettes) = 0u;
	unused--;
	memset(ram_at(at + 4u), 0, (uint16_t)unused * 4u);
	memset(ram_at(palettes + 1u), 0, unused);
	*p_xwa0 = unused;
	*p_xde0 = at + 4u + (uint16_t)unused * 4u;
	*p_xhl0 = at + (uint16_t)unused * 4u;
	*p_xix = palettes + 1u + unused;
	*p_xiy = palettes + unused;
}

/* a sprite object for SprObjRAM's list (CopySprites draws them), sorted by spr_key, when the place (xix, xiy) is
   near the screen and spr_attr shows it; spa's walks the list in longs. What it leaves is spa's: spr_attr's low half
   the next object's, xbc0 the one before it (or the place's checks), xix's high half xiy, xiy the new object */
void AddSpriteObject(uint16_t spr_key, uint16_t spr_frame, uint32_t *p_spr_attr, uint32_t *p_xbc0, uint32_t *p_xix,
                     uint32_t *p_xiy) __banked
{
	static uint16_t attr, check, before, next, added;

	if (RemSpriteObjs == 0u)
		return;
	check = (uint16_t)*p_xix + 0x40u;
	if (check <= 0x120u)
	{
		check = (uint16_t)*p_xiy + 0x40u;
		if (check <= 0x118u)
		{
			attr = (uint16_t)*p_spr_attr;
			check = (check & 0xFF00u) | ((uint8_t)attr & 0x18u);
			if ((uint8_t)check != 0u && (attr & 2u) == 0u)
			{
				RemSpriteObjs--;
				next = SprObjRAM_ADDRESS;
				do
				{
					before = next;
					next = SPRENTRY(next)->Next;
				} while (next != 0xFFFFu && spr_key <= SPRENTRY(next)->SortKey);
				added = NextSprObj;
				NextSprObj += 0xCu;
				SPRENTRY(added)->SortKey = spr_key;
				SPRENTRY(added)->PosX = (uint16_t)*p_xix;
				SPRENTRY(added)->PosY = (uint16_t)*p_xiy;
				SPRENTRY(added)->Attr = attr & ~0xF000u;
				SPRENTRY(added)->Layout = spr_frame;
				next = SPRENTRY(before)->Next;
				SPRENTRY(added)->Next = next;
				SPRENTRY(before)->Next = added;
				*p_spr_attr = (*p_spr_attr & 0xFFFF0000u) | next;
				*p_xbc0 = before;
				*p_xix = (*p_xix & 0xFFFFu) | (uint32_t)(uint16_t)*p_xiy << 16;
				*p_xiy = added;
				return;
			}
		}
	}
	*p_xbc0 = (*p_xbc0 & 0xFFFF0000u) | check;
}
#endif

#ifdef __SDCC
/* spa's frame loop's wait (spa's WaitSomeFrames, its logic as it is): FrameWaitCnt of spa's VBlanks, then one more.
   Only the first is the port's whole frame (the Game Gear's VBlank, the act drawn from spa's RAM); between the rest
   spa runs nothing but FrameInc = 0, so they are spa's VBlank interrupt alone (board_vblank): its RAM the same, the
   Game Gear's screen the same, without waiting for the GG's VBlank and drawing it again (11% of a step) */
void WaitSomeFrames(void) __banked
{
	static uint8_t waited;

	waited = 0;
	xwa0 = (xwa0 & ~0xFF00u) | ((uint32_t)FrameWaitCnt << 8);
	while (FrameInc < (uint8_t)(xwa0 >> 8))
	{
		if (waited)
			board_vblank();
		else
			ngp_frame_wait();
		waited = 1;
	}
	FrameInc = 0u;
	while (FrameInc == 0u)
	{
		if (waited)
			board_vblank();
		else
			ngp_frame_wait();
		waited = 1;
	}
}
#endif
