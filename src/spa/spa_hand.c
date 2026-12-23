/* spa-gg: spa's functions the act spends the most in, written by hand for the Game Gear (plan stage 5's speed,
   tools/build.py's SPA_HAND, which extract_spa_objects.py --left-out leaves out of spa's C; spa's own of those the
   port calls are kept as spa_Name by --renamed).

   spa-decomp's typed C (2adc6ad) takes its arguments and gives its results as C values, but computes much of it in
   32 bits, reads the ROM's structs a whole copy at a time and calls across banks for each piece, which SDCC turns
   into calls for every shift, product and compare of a long. Each of these gives the same result and leaves spa's RAM
   (and the registers it still keeps, left_iy) as spa's does, in the Z80's 8 and 16 bits; a case it does not take on
   in full it hands to spa's own. tools/check_hand.py runs each against spa's on the PC from the act's states and
   compares the RAM, the result and those registers.

   The sprites, the HUD and the animations are src/spa/spa_sprites.c's.

   (Written again for the typed C on 15-12-2026: the one before it, for the C whose functions took and gave back the
   TLCS-900's registers, is in the history.) */
#ifdef SPA
#include "spa_hand.h"

#define PAL_LINES 0x32u                 /* RefreshPalettes: PalObj_Sprite's slots, PaletteRAM's lines */

struct cell_kept                        /* chk_tile: a cell of the level (8 by 8 pixels) last looked up: its place, its
                                           collision entry and the entry's two maps */
{
	uint16_t x;                     /* & FFF8 (1: none) */
	uint16_t y;                     /* from the level's bottom, & FFF8, + 1 on plane 2 */
	uint32_t entry, floor_map, wall_map;
};
#define CELLS 32u                       /* 4 across by 8 down (of 20 points a step, 84 to 89% are in them) */

struct pal_kept                         /* RefreshPalettes: a line's palette last read from the ROM, and its 3 colours */
{
	uint32_t Col12;
	uint16_t Col3;
	uint16_t pal;                   /* (PAL_NONE: none yet) */
};
#define PAL_NONE 0xFFFFu

static HAND_RAM(0x00) struct PalSlot *pal_slot;
static HAND_RAM(0x04) uint8_t pal_lines;
static HAND_RAM(0x05) uint16_t pal_id;
static HAND_RAM(0x0B) uint16_t pal_at;
static HAND_RAM(0x0D) uint32_t pal_entry;
static HAND_RAM(0x15) uint32_t pal_split;
static HAND_RAM(0x02) struct pal_kept *pal_kept;
static HAND_RAM(0x07) struct pal_kept *pal_last;
static HAND_RAM(0x41) uint32_t coll_tile_at;
static HAND_RAM(0x49) uint32_t coll_entry;
static HAND_RAM(0x4D) uint32_t coll_tile_coll;
static HAND_RAM(0x51) uint32_t coll_map;
static HAND_RAM(0x55) uint16_t coll_tile;
static HAND_RAM(0x57) uint16_t coll_index;
static HAND_RAM(0x63) uint32_t chk_at;
static HAND_RAM(0x67) uint32_t chk_entry;
static HAND_RAM(0x6B) uint32_t chk_floor_map;    /* (after chk_entry: cell_kept's last 12 bytes) */
static HAND_RAM(0x6F) uint32_t chk_wall_map;
static HAND_RAM(0x73) struct cell_kept *cell_place_kept;
static HAND_RAM(0x75) uint8_t cell_outside;     /* a cell read past the cartridge's ROM */
static HAND_RAM(0x77) uint16_t chk_x;
static HAND_RAM(0x79) uint16_t chk_y;
static HAND_RAM(0x7B) uint16_t chk_edge;
static HAND_RAM(0x7D) uint16_t chk_distance;
static HAND_RAM(0x7F) uint16_t chk_owner;
static HAND_RAM(0x81) struct PushBox *chk_box;
static HAND_RAM(0x83) uint8_t chk_boxes;
static HAND_RAM(0x84) uint8_t chk_pixels;
static HAND_RAM(0x85) uint8_t chk_reach;
static HAND_RAM(0x86) uint8_t chk_push;
static HAND_RAM(0x87) uint8_t chk_value;
static HAND_RAM(0x88) uint8_t chk_pixel;
static HAND_RAM(0x89) uint8_t chk_plane;
static HAND_RAM(0x8A) uint16_t chk_angle;
static HAND_RAM(0x8C) uint16_t two_push;
static HAND_RAM(0x8E) uint16_t two_angle;
static HAND_RAM(0x90) uint16_t sens_x;
static HAND_RAM(0x92) uint16_t sens_y;
static HAND_RAM(0x94) uint16_t sens_offset;
static HAND_RAM(0x96) uint16_t floor_push;
static HAND_RAM(0x98) uint8_t floor_angle;
static HAND_RAM(0x99) uint8_t ground_angle;
static HAND_RAM(0x9A) uint8_t ground_side;
static HAND_RAM(0x9B) struct Object *body;
static HAND_RAM(0x9D) uint16_t cell_at_x;
static HAND_RAM(0x9F) uint16_t cell_at_y;
static HAND_RAM(0xA1) uint16_t cell_place;
static HAND_RAM(0xA3) uint8_t cell_probe;
static HAND_RAM(0xA4) uint16_t range_camera_x;
static HAND_RAM(0xA6) uint16_t range_camera_y;
static HAND_RAM(0xA8) uint8_t range_block_x;
static HAND_RAM(0xA9) uint8_t range_block_y;
static HAND_RAM(0xAA) uint16_t range_at;
static HAND_RAM(0xAC) uint8_t sens_reach;
static HAND_RAM(0xB0) uint8_t box_read[4];
static HAND_RAM(0xB4) uint16_t box_top;
static HAND_RAM(0xB6) uint16_t box_right;
static HAND_RAM(0xB8) uint16_t box_bottom;
static HAND_RAM(0xBA) uint16_t box_left;
static HAND_RAM(0xBC) uint16_t one_top;
static HAND_RAM(0xBE) uint16_t one_right;
static HAND_RAM(0xC0) uint16_t one_bottom;
static HAND_RAM(0xC2) uint16_t one_left;
static HAND_RAM(0xC4) uint16_t other_x;
static HAND_RAM(0xC6) uint16_t other_y;
static HAND_RAM(0xC8) uint32_t other_box;
static HAND_RAM(0xCC) uint8_t other_flags;
static HAND_RAM(0xCD) uint8_t box_hit;
#ifdef __SDCC
static __at(0xB200) struct cell_kept cell_kept_rec[CELLS];      /* (the Pocket's 7200-73FF, free as HAND_RAM's: flash.c;
                                                                   chk_tile's asm takes them page-aligned) */
static __at(0xBB10) struct pal_kept pal_kept_rec[PAL_LINES];    /* (its 7B10-7C9F) */
#else
static struct cell_kept cell_kept_rec[CELLS];
static struct pal_kept pal_kept_rec[PAL_LINES];
#endif
static uint8_t pal_kept_ready;          /* (in the GG's RAM, which starts at 0) */

#ifdef __SDCC
/* RefreshPalettes' lines from pal_lines, slot, at and pal_kept on, those with a palette kept and no fade: 0 at the end; 1 at
   a line for the C, those four at it. HL the slot, B the lines left, HL' the line's pal_kept, DE' its place in
   PaletteRAM (a slot and a pal_kept, 8 bytes each and in place, are never across two pages) */
static uint8_t pal_lines_kept(void) __naked
{
	__asm
	ld	a, (_pal_lines)
	or	a, a
	ret	z
	ld	b, a
	ld	hl, (_pal_slot)
	exx
	ld	hl, (_pal_kept)
	ld	de, (_pal_at)
	exx
	ld	de, #8
1$:
	ld	a, l
	add	a, #6
	ld	l, a
	ld	a, (hl)                         ; Users
	dec	l
	dec	l
	dec	l
	or	a, a
	jr	z, 3$
	ld	a, (hl)                         ; FadeSpeed
	or	a, a
	jr	nz, 5$
	dec	l
	dec	l
	ld	a, (hl)                         ; PalID, against the kept one
	exx
	ld	c, a
	ld	a, l
	add	a, #7
	ld	l, a
	ld	a, c
	cp	a, (hl)
	jr	nz, 6$
	exx
	dec	l
	ld	a, (hl)
	exx
	dec	l
	cp	a, (hl)
	jr	nz, 7$
	and	a, c
	inc	a
	jr	z, 7$
	ld	a, l
	sub	a, #6
	ld	l, a
	ld	(_pal_last), hl
	ldi
	ldi
	ldi
	ldi
	ldi
	ldi
	inc	l
	inc	hl
	exx
	add	hl, de
	djnz	1$
	xor	a, a
	ret
3$:                                             ; no users
	dec	l
	dec	l
	dec	l
	add	hl, de
	exx
	ld	bc, #8
	add	hl, bc
	ld	a, e
	add	a, #6
	ld	e, a
	jr	nc, 4$
	inc	d
4$:
	exx
	djnz	1$
	xor	a, a
	ret
5$:                                             ; a fade: HL at the slot + 3
	exx
	jr	8$
6$:                                             ; another palette: HL the slot + 0 or 1, the other HL the kept + 6 or 7
7$:
8$:
	ld	a, l
	and	a, #0xF8
	ld	l, a
	ld	(_pal_kept), hl
	ld	(_pal_at), de
	exx
	ld	a, l
	and	a, #0xF8
	ld	l, a
	ld	(_pal_slot), hl
	ld	a, b
	ld	(_pal_lines), a
	ld	a, #1
	ret
	__endasm;
}
#endif

/* spa's PaletteRAM from the palettes' slots that have users, when NeedPalRefresh asks: each line the 3 colours of
   the slot's PalCollection entry, faded by spa's FadePalLine when the slot fades. A frame of the screen's global
   fade (GblFade_ColR/G/B) is spa's own. The result: the last line loaded's colour 2 (its low byte) and colour 1 (the
   high half, both as FadePalLine left them), or c0 and qbc0 when none was; b0 is 0. left_iy is past the last slot */
uint32_t RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0) __banked
{
#define slot pal_slot
#define lines pal_lines
#define id pal_id
#define at pal_at
#define entry pal_entry
#define split pal_split
	if (NeedPalRefresh == 0u)
		return (uint32_t)qbc0 << 16 | (uint16_t)(b0 << 8 | c0);
	if (GblFade_ColR | GblFade_ColG | GblFade_ColB)
		return spa_RefreshPalettes(c0, b0, qbc0);
	if (!pal_kept_ready)
	{
		for (lines = 0u; lines != PAL_LINES; lines++)
			pal_kept_rec[lines].pal = PAL_NONE;
		pal_kept_ready = 1u;
	}
	slot = PALSLOT(PalObj_Sprite_ADDRESS);
	pal_kept = pal_kept_rec;
	pal_last = 0;
	for (lines = PAL_LINES, at = PaletteRAM_ADDRESS; lines != 0u; lines--, at += 6u, slot++, pal_kept++)
	{
#ifdef __SDCC
		at += 0x4000u;                          /* (the GG's address) */
		if (!pal_lines_kept())
			break;
		at -= 0x4000u;
#endif
		if (slot->Users == 0u)
			continue;
		id = slot->PalID;
		if (pal_kept->pal != id || id == PAL_NONE)
		{
			entry = PalCollection_ADDRESS + (id < 0x2AABu ? (uint16_t)((id << 2) + (id << 1)) : (uint32_t)id * 6u);
			pal_kept->Col12 = DATA32(entry);
			pal_kept->Col3 = DATA16(entry + 4u);
			pal_kept->pal = id;
		}
		memcpy(PALLINE3(at), &pal_kept->Col12, 6u);
		pal_last = pal_kept;
		if (slot->FadeSpeed != 0u)
		{
			entry = PalCollection_ADDRESS + (uint32_t)id * 6u;
			split = FadePalLine(entry, pal_kept->Col3, (uint16_t)(pal_kept->Col12 >> 16), at, 0u, slot);
			c0 = (uint8_t)split;
			qbc0 = (uint16_t)(split >> 16);
			pal_last = 0;
		}
	}
	if (pal_last)
	{
		c0 = (uint8_t)pal_last->Col3;
		qbc0 = (uint16_t)(pal_last->Col12 >> 16);
	}
	left_iy = PalObj_Sprite_ADDRESS + PAL_LINES * 8u;
	return (uint32_t)qbc0 << 16 | c0;
#undef slot
#undef lines
#undef id
#undef at
#undef entry
#undef split
}

/* ---- the collision's tiles ---- */

/* the fields of a level's header (struct LevelHdr, in spa's ROM) these read, copied once: spa's reads them a field
   at a time (18 bytes, not the struct's 34: the GG's RAM is short; apart, not a struct, as SDCC copies a
   field of one whole) */
static uint16_t header_row_bytes;
static RomRef header_collision, header_blocks2, header_block_maps, header_blocks1;
static uint32_t header_at = 0xFFFFFFFFu;

static void header_copy_of(uint32_t header)
{
	const struct LevelHdr *level;
	uint8_t cell;

	level = LEVELHDR(header);
	header_row_bytes = level->SizeX * 2u;
	header_collision = level->Collision;
	header_blocks2 = level->Blocks2;
	header_block_maps = level->BlockMaps;
	header_blocks1 = level->Blocks1;
	header_at = header;
	for (cell = 0u; cell != CELLS; cell++)          /* the cells kept are another level's */
		cell_kept_rec[cell].x = 1u;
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

/* GetLevelTileXY's, called in the bank (no banked call), of the header copied */
static uint16_t tile_at(uint16_t x, uint16_t pos_y, uint8_t plane)
{
#define at coll_tile_at
	at = plane == 0u ? header_blocks1 : header_blocks2;
	at += row_offset(pos_y >> 5, header_row_bytes) + (uint16_t)((x >> 5) << 1);
	if (!IN_ROM(at))
		cell_outside = 1u;
	at = ((uint32_t)read16(at) << 5) + header_block_maps + (uint8_t)(pos_y & 0x18u);
	at += ((uint8_t)x & 0x18u) >> 2;
	if (!IN_ROM(at))
		cell_outside = 1u;
	return read16(at);
#undef at
}

/* GetCollValue's, in the bank */
static uint32_t coll_value(uint16_t x, uint16_t pos_y, uint8_t plane)
{
#define entry coll_entry
#define tile coll_tile
#define index coll_index
	if (curLevelHdrOfs != header_at)
		header_copy_of(curLevelHdrOfs);
	tile = tile_at(x, (uint16_t)(LevelSizeY - 1u - pos_y), plane);
	index = read16(header_collision + (uint16_t)((tile & 0x1FFu) << 1));
	entry = index < 0x0CCDu ? (uint16_t)((index << 4) + (index << 2)) : (uint32_t)index * 0x14u;
	if (tile & 0x8000u)
		entry += 0xAu;
	return entry + CollisionData_ADDRESS;
#undef entry
#undef tile
#undef index
}

/* the level's tile at (level_tile_xy, pos_y) of plane 1 or 2 (plane_select's high byte 0: Blocks1), in its block's
   map */
uint16_t GetLevelTileXY(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select, uint32_t header) __banked
{
	if (header != header_at)
		header_copy_of(header);
	return tile_at(level_tile_xy, pos_y, (uint8_t)(plane_select >> 8));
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

/* ---- the player's sensors ---- */

/* a solid object's box whose left side (ChkPushHbLeft) the point (chk_x, chk_y) is just inside:
   chk_distance to push it, chk_edge the angle; else 0, and chk_edge the last edge looked at, or as it was */
static void push_left(void)
{
	chk_distance = 0u;
	chk_boxes = PushHbCount;
	for (chk_box = &PushHitboxes_rec[0]; chk_boxes != 0u; chk_boxes--, chk_box++)
	{
		if (!(chk_box->Sides & 4u) || chk_box->Bottom > (int16_t)chk_y || (int16_t)chk_y > chk_box->Top)
			continue;
		chk_edge = (uint16_t)chk_box->Left;
		if (!((int16_t)chk_edge <= (int16_t)chk_x))
			continue;
		chk_edge += 0x10u;
		if ((int16_t)chk_x < (int16_t)chk_edge)
		{
			chk_distance = (uint16_t)chk_box->Left - chk_x - 1u;
			chk_edge = 0x40u;
			return;
		}
	}
}

/* a solid object's box whose right side (ChkPushHbRight) the point (chk_x, chk_y) is just inside:
   chk_distance to push it, chk_edge the angle; else 0, and chk_edge the last edge looked at, or as it was */
static void push_right(void)
{
	chk_distance = 0u;
	chk_boxes = PushHbCount;
	for (chk_box = &PushHitboxes_rec[0]; chk_boxes != 0u; chk_boxes--, chk_box++)
	{
		if (!(chk_box->Sides & 8u) || chk_box->Bottom > (int16_t)chk_y || (int16_t)chk_y > chk_box->Top)
			continue;
		chk_edge = (uint16_t)chk_box->Right;
		if (!((int16_t)chk_x <= (int16_t)chk_edge))
			continue;
		chk_edge -= 0x10u;
		if ((int16_t)chk_edge < (int16_t)chk_x)
		{
			chk_distance = (uint16_t)chk_box->Right - chk_x + 1u;
			chk_edge = 0xC0u;
			return;
		}
	}
}

/* a solid object's box whose bottom (ChkPushHbBottom) the point (chk_x, chk_y) is just inside:
   chk_distance to push it, chk_edge the angle; else 0, and chk_edge the last edge looked at, or as it was */
static void push_bottom(void)
{
	chk_distance = 0u;
	chk_boxes = PushHbCount;
	for (chk_box = &PushHitboxes_rec[0]; chk_boxes != 0u; chk_boxes--, chk_box++)
	{
		if (!(chk_box->Sides & 2u) || chk_box->Left > (int16_t)chk_x || (int16_t)chk_x > chk_box->Right)
			continue;
		chk_edge = (uint16_t)chk_box->Bottom;
		if (!((int16_t)chk_edge <= (int16_t)chk_y))
			continue;
		chk_edge += 0x10u;
		if ((int16_t)chk_y < (int16_t)chk_edge)
		{
			chk_distance = (uint16_t)chk_box->Bottom - chk_y - 1u;
			chk_edge = 0x80u;
			return;
		}
	}
}

/* a solid object's box whose top (ChkPushHbTop), and whose the box is the point (chk_x, chk_y) is just inside:
   chk_distance to push it, chk_edge the angle; else 0, and chk_edge the last edge looked at, or as it was */
static void push_top(void)
{
	chk_distance = 0u;
	chk_boxes = PushHbCount;
	for (chk_box = &PushHitboxes_rec[0]; chk_boxes != 0u; chk_boxes--, chk_box++)
	{
		if (!(chk_box->Sides & 1u) || chk_box->Left > (int16_t)chk_x || (int16_t)chk_x > chk_box->Right)
			continue;
		chk_edge = (uint16_t)chk_box->Top;
		if (!((int16_t)chk_y <= (int16_t)chk_edge))
			continue;
		chk_edge -= 0x10u;
		if ((int16_t)chk_edge < (int16_t)chk_y)
		{
			chk_distance = (uint16_t)chk_box->Top - chk_y + 1u;
			chk_owner = (uint16_t)AS32(chk_box->Owner);
			chk_edge = 0u;
			return;
		}
	}
}

/* chk_tile's cell looked up, into cell_place_kept too (not one read past the cartridge's ROM, where the RAM may be) */
static void cell_look_up(void)
{
	struct cell_kept *cell = cell_place_kept;

	cell_outside = 0u;
	chk_entry = coll_value(chk_x, chk_y, Coll_CurPlane);
	chk_floor_map = DATA32(chk_entry + 2u);
	chk_wall_map = DATA32(chk_entry + 6u);
	cell->x = 1u;
	if (cell_outside)
		return;
	cell->y = ((uint16_t)(LevelSizeY - 1u - chk_y) & 0xFFF8u) | (Coll_CurPlane != 0u);
	cell->entry = chk_entry;
	cell->floor_map = chk_floor_map;
	cell->wall_map = chk_wall_map;
	cell->x = chk_x & 0xFFF8u;
}

/* GetCollDataPtr's, in the bank: the point's tile's entry (chk_entry), its two maps and the point's pixel in it. The
   last cells looked up are kept (cell_kept_rec, by the low bits of their place): the probes of a step, and of the
   next ones, look at the same few */
#ifdef __SDCC
static void chk_tile(void) __naked
{
	__asm
	ld	hl, (_LevelSizeY)
	dec	hl
	ld	de, (_chk_y)
	or	a, a
	sbc	hl, de
	ld	b, h                            ; BC the y of the key, DE the x
	ld	a, l
	and	a, #0xF8
	ld	c, a
	ld	a, (_Coll_CurPlane)
	or	a, a
	jr	z, 1$
	inc	c
1$:
	ld	de, (_chk_x)
	ld	a, e
	and	a, #0xF8
	ld	e, a
	and	a, #0x18                        ; the cell of the 32: y bits 3-5 over x bits 3-4, 16 bytes each
	add	a, a
	ld	l, a
	ld	a, c
	and	a, #0x18
	add	a, a
	add	a, a
	add	a, a
	or	a, l
	ld	l, a
	ld	h, #>(_cell_kept_rec)
	bit	5, c
	jr	z, 2$
	inc	h
2$:
	ld	(_cell_place_kept), hl
	ld	a, (hl)
	cp	a, e
	jr	nz, 3$
	inc	l
	ld	a, (hl)
	cp	a, d
	jr	nz, 3$
	inc	l
	ld	a, (hl)
	cp	a, c
	jr	nz, 3$
	inc	l
	ld	a, (hl)
	cp	a, b
	jr	nz, 3$
	inc	l
	ex	de, hl
	ld	hl, (_curLevelHdrOfs_rec)       ; the level the cells are of
	ld	bc, (_header_at)
	or	a, a
	sbc	hl, bc
	jr	nz, 3$
	ld	a, (_curLevelHdrOfs_rec + 2)
	ld	hl, #_header_at + 2
	cp	a, (hl)
	jr	nz, 3$
	ex	de, hl
	ld	de, #_chk_entry
	ld	bc, #12
	ldir
	jr	4$
3$:
	call	_cell_look_up
4$:
	ld	a, (_chk_y)
	cpl
	and	a, #7
	add	a, a
	add	a, a
	add	a, a
	ld	c, a
	ld	a, (_chk_x)
	and	a, #7
	or	a, c
	ld	(_chk_pixel), a
	ret
	__endasm;
}
#else
static void chk_tile(void)
{
	uint16_t y = LevelSizeY - 1u - chk_y;
	struct cell_kept *cell = &cell_kept_rec[(y >> 1 & 0x1Cu) | (chk_x >> 3 & 3u)];

	cell_place_kept = cell;
	if (cell->x == (chk_x & 0xFFF8u) && cell->y == ((y & 0xFFF8u) | (Coll_CurPlane != 0u))
	    && curLevelHdrOfs == header_at)
	{
		chk_entry = cell->entry;
		chk_floor_map = cell->floor_map;
		chk_wall_map = cell->wall_map;
	}
	else
		cell_look_up();
	chk_pixel = (uint8_t)(((((uint8_t)chk_y ^ 0xFFu) & 7u) << 3) + ((uint8_t)chk_x & 7u));
}
#endif

/* The four probes (spa's BGCollChk1 to 4), in the bank: from (chk_x, chk_y) on chk_plane, chk_reach pixels at most.
   They give chk_distance, how far to push (0 nothing found), chk_angle and chk_entry, the last tile's entry, and leave
   in spa's RAM what spa's do */
static void chk_start(void)
{
	CollPointX = chk_x;
	CollPointY = chk_y;
	Coll_CurPlane = chk_plane;
	chk_push = 0u;
}

static void chk_end(void)
{
	CollPushDist = chk_push;
	CollReachLeft = chk_reach;
}

/* the wall left of the point: the tiles' maps walked a pixel at a time, up to chk_reach pixels; how far to push and the
   angle of the wall found, or a solid object's side */
static void probe_left(void)
{
	chk_start();
	for (;;)
	{
		chk_tile();
		chk_at = chk_floor_map + chk_pixel;
		chk_pixels = (uint8_t)chk_x & 7u;
		chk_value = DATA8(chk_at);
		if (chk_value == 0x7Fu)                 /* nothing in the tile's row or column: past it at once */
		{
			chk_pixels++;
			chk_value = chk_reach;
			chk_reach -= chk_pixels;
			if ((int8_t)chk_value <= (int8_t)chk_pixels)
				goto none;
			chk_push -= chk_pixels;
			chk_x -= chk_pixels;
			continue;
		}
		for (;;)
		{
			if (chk_value & 0x80u)
				goto found;
			if (--chk_reach == 0u)
				goto none;
			chk_x--;
			chk_push--;
			chk_at--;
			if (chk_pixels == 0u)
				break;
			chk_pixels--;
			chk_value = DATA8(chk_at);
		}
	}
found:
	chk_distance = (uint16_t)(int8_t)(uint8_t)(chk_value + chk_push);
	chk_angle = DATA8(chk_entry);
	chk_end();
	return;
none:
	chk_x = CollPointX;
	chk_y = CollPointY;
	chk_edge = (uint16_t)chk_at;
	push_left();
	chk_angle = (uint8_t)chk_edge;
	chk_end();
}

/* the wall right of the point */
static void probe_right(void)
{
	chk_start();
	for (;;)
	{
		chk_tile();
		chk_at = chk_floor_map + chk_pixel;
		chk_pixels = ~(uint8_t)chk_x & 7u;
		chk_value = DATA8(chk_at);
		if (chk_value == 0x7Fu)                 /* nothing in the tile's row or column: past it at once */
		{
			chk_pixels++;
			chk_value = chk_reach;
			chk_reach -= chk_pixels;
			if ((int8_t)chk_value <= (int8_t)chk_pixels)
				goto none;
			chk_push += chk_pixels;
			chk_x += chk_pixels;
			continue;
		}
		for (;;)
		{
			chk_at++;
			if (chk_value && !(chk_value & 0x80u))
				goto found;
			if (--chk_reach == 0u)
				goto none;
			chk_x++;
			chk_push++;
			if (chk_pixels == 0u)
				break;
			chk_pixels--;
			chk_value = DATA8(chk_at);
		}
	}
found:
	chk_distance = (uint16_t)(int8_t)(uint8_t)(chk_value + chk_push);
	chk_angle = DATA8(chk_entry);
	chk_end();
	return;
none:
	chk_x = CollPointX;
	chk_y = CollPointY;
	chk_edge = (uint16_t)chk_at;
	push_right();
	chk_angle = (uint8_t)chk_edge;
	chk_end();
}

/* the ceiling, down the tiles' columns */
static void probe_ceiling(void)
{
	chk_start();
	for (;;)
	{
		chk_tile();
		chk_at = chk_wall_map + chk_pixel;
		chk_pixels = (uint8_t)chk_y & 7u;
		chk_value = DATA8(chk_at);
		if (chk_value == 0x7Fu)                 /* nothing in the tile's row or column: past it at once */
		{
			chk_pixels++;
			chk_value = chk_reach;
			chk_reach -= chk_pixels;
			if ((int8_t)chk_value <= (int8_t)chk_pixels)
				goto none;
			chk_push -= chk_pixels;
			chk_y -= chk_pixels;
			continue;
		}
		for (;;)
		{
			if (chk_value & 0x80u)
				goto found;
			if (--chk_reach == 0u)
				goto none;
			chk_y--;
			chk_push--;
			chk_at += 8u;
			if (chk_pixels == 0u)
				break;
			chk_pixels--;
			chk_value = DATA8(chk_at);
		}
	}
found:
	chk_distance = (uint16_t)(int8_t)(uint8_t)(chk_value + chk_push);
	chk_angle = DATA8(chk_entry + 1u);
	chk_end();
	return;
none:
	chk_x = CollPointX;
	chk_y = CollPointY;
	chk_edge = (uint16_t)chk_at;
	push_bottom();
	chk_angle = (uint8_t)chk_edge;
	chk_end();
}

/* the floor: a solid object's top first (chk_entry whose the box is), then the level */
static void probe_floor(void)
{
	chk_start();
	push_top();
	if (chk_distance != 0u)
	{
		chk_angle = 0u;
		chk_entry = chk_owner;
		chk_end();
		return;
	}
	for (;;)
	{
		chk_tile();
		chk_at = chk_wall_map + chk_pixel;
		chk_pixels = ~(uint8_t)chk_y & 7u;
		chk_value = DATA8(chk_at);
		if (chk_value == 0x7Fu)                 /* nothing in the tile's row or column: past it at once */
		{
			chk_pixels++;
			chk_value = chk_reach;
			chk_reach -= chk_pixels;
			if ((int8_t)chk_value <= (int8_t)chk_pixels)
				goto none;
			chk_push += chk_pixels;
			chk_y += chk_pixels;
			continue;
		}
		for (;;)
		{
			if (chk_value && !(chk_value & 0x80u))
				goto found;
			if (--chk_reach == 0u)
				goto none;
			chk_y++;
			chk_push++;
			chk_at -= 8u;
			if (chk_pixels == 0u)
				break;
			chk_pixels--;
			chk_value = DATA8(chk_at);
		}
	}
found:
	chk_distance = (uint16_t)(int8_t)(uint8_t)(chk_value + chk_push);
	chk_angle = DATA8(chk_entry + 1u);
	chk_end();
	return;
none:
	chk_distance = 0u;
	chk_angle = (uint16_t)chk_at;
	chk_end();
}

/* spa's own, for the rest of its C (the high half of 1's and 2's result is its leftover, the wall map's address) */
void BGCollChk1(struct BGCollChk1_Result *result_out, uint16_t point_x, uint16_t point_y, uint8_t coll_reach_left,
                uint8_t angle_b0, uint8_t angle_b1) __banked
{
	(void)angle_b0;
	chk_x = point_x;
	chk_y = point_y;
	chk_plane = angle_b1;
	chk_reach = coll_reach_left;
	probe_left();
	result_out->ret = (chk_wall_map & 0xFFFF0000u) | chk_distance;
	result_out->angle_b0 = (uint8_t)chk_angle;
	result_out->tile_coll = chk_entry;
}

void BGCollChk2(struct BGCollChk1_Result *result_out, uint16_t point_x, uint16_t point_y, uint8_t coll_reach_left,
                uint8_t angle_b0, uint8_t angle_b1) __banked
{
	(void)angle_b0;
	chk_x = point_x;
	chk_y = point_y;
	chk_plane = angle_b1;
	chk_reach = coll_reach_left;
	probe_right();
	result_out->ret = (chk_wall_map & 0xFFFF0000u) | chk_distance;
	result_out->angle_b0 = (uint8_t)chk_angle;
	result_out->tile_coll = chk_entry;
}

void BGCollChk3(struct BGCollChk3_Result *result_out, uint16_t point_x, uint16_t point_y, uint8_t coll_reach_left,
                uint8_t angle_b0, uint8_t angle_b1) __banked
{
	(void)angle_b0;
	chk_x = point_x;
	chk_y = point_y;
	chk_plane = angle_b1;
	chk_reach = coll_reach_left;
	probe_ceiling();
	result_out->ret = chk_distance;
	result_out->angle_b0 = (uint8_t)chk_angle;
	result_out->tile_coll = chk_entry;
}

void BGCollChk4(struct BGCollChk4_Result *result_out, uint16_t point_x, uint16_t point_y, uint16_t reach_left,
                uint8_t angle_b0, uint8_t angle_b1, uint32_t tile_coll) __banked
{
	(void)angle_b0;
	(void)tile_coll;
	chk_x = point_x;
	chk_y = point_y;
	chk_plane = angle_b1;
	chk_reach = (uint8_t)reach_left;
	probe_floor();
	result_out->ret = chk_distance;
	result_out->angle_b0 = (uint8_t)chk_angle;
	result_out->angle_b1 = (uint8_t)(chk_angle >> 8);
	result_out->tile_coll = chk_entry;
}

/* two probes of a side, the first's push and angle kept: the first's stand when its push is the smaller (the walls left,
   the ceilings) or the larger (the walls right, the floors), as spa's compare them, signed */
#define FIRST_IF_LESS()    if ((int16_t)two_push < (int16_t)chk_distance) first_stands()
#define FIRST_IF_GREATER() if ((int16_t)chk_distance < (int16_t)two_push) first_stands()

static void first_kept(void)
{
	two_push = chk_distance;
	two_angle = chk_angle;
}

static void first_stands(void)
{
	chk_distance = two_push;
	chk_angle = (uint8_t)two_angle;
}

/* the floor under both feet and the ceiling over both sides of the head: at sens_x +- the radius, sens_y */

static void two_floors(void)
{
	chk_x = sens_x + CollRadiusX;
	chk_y = sens_y;
	chk_reach = sens_reach;
	probe_floor();
	first_kept();
	chk_x = sens_x - CollRadiusX;
	chk_y = sens_y;
	chk_reach = sens_reach;
	probe_floor();
}

static void two_ceilings(void)
{
	chk_x = sens_x + CollRadiusX;
	chk_y = sens_y;
	chk_reach = sens_reach;
	probe_ceiling();
	first_kept();
	chk_x = sens_x - CollRadiusX;
	chk_y = sens_y;
	chk_reach = sens_reach;
	probe_ceiling();
	FIRST_IF_LESS();
}

/* the walls at sens_x, at the y the caller gives first and then the other: sens_y less the radius and plus it */
static void two_lefts(uint16_t first_y, uint16_t second_y)
{
	chk_x = sens_x;
	chk_y = first_y;
	chk_reach = sens_reach;
	probe_left();
	first_kept();
	chk_x = sens_x;
	chk_y = second_y;
	chk_reach = sens_reach;
	probe_left();
	FIRST_IF_LESS();
}

static void two_rights(uint16_t first_y, uint16_t second_y)
{
	chk_x = sens_x;
	chk_y = first_y;
	chk_reach = sens_reach;
	probe_right();
	first_kept();
	chk_x = sens_x;
	chk_y = second_y;
	chk_reach = sens_reach;
	probe_right();
	FIRST_IF_GREATER();
}

/* the floor under self, reach pixels deep: the push and the angle (spa's ChkFloorSens) */
void ChkFloorSens(struct ChkFloorSens_Result *result_out, uint16_t input_sensor_offset, uint16_t sensor_offset) __banked
{
	(void)sensor_offset;
	chk_plane = self->CollPlane;
	sens_x = (uint16_t)self->PosX;
	sens_y = (uint16_t)self->PosY - CollRadiusY;
	sens_reach = (uint8_t)input_sensor_offset;
	two_floors();
	FIRST_IF_GREATER();
	result_out->ret = chk_distance;
	result_out->xde0 = chk_angle;
}

/* the player on the ground against the level, by the quadrant he runs in (spa's Plr_GroundColl, with its ChkFloorSens,
   Plr_ChkCeilSens and Plr_ChkFloorAt in the bank). The result is what the last probe stood on */
uint16_t Plr_GroundColl(void) __banked
{
	body = self;
	CollRadiusX = body->RadiusX;
	CollRadiusY = body->RadiusY;
	CalcPlrMoveSpd();
	chk_plane = body->CollPlane;
	ground_angle = body->Angle;
	ground_side = ground_angle;
	if (body->SprFlags & 0x80u)
		ground_side -= 0x80u;
	if (body->Plr.GndSpeed < 0)
		ground_side -= 0x80u;
	ground_side = (uint8_t)(ground_side + 0x20u) & 0xC0u;
	if (!(ground_side & 0x40u))                     /* the floor (0) or the ceiling (80h) */
	{
		sens_offset = CollRadiusX;
		if (ground_side ? !ground_angle || ground_angle & 0x80u : ground_angle > 0x80u)
			sens_offset = 0u - sens_offset;
		GroundSnsOfs = sens_offset;
		sens_x = (uint16_t)body->PosX;
		sens_y = (uint16_t)body->PosY - CollRadiusY;
		sens_reach = 9u;
		two_floors();
		FIRST_IF_GREATER();
		floor_push = chk_distance;
		floor_angle = (uint8_t)chk_angle;
		sens_y = (uint16_t)body->PosY + CollRadiusY;
		two_ceilings();
		if ((chk_distance == 0u) != (floor_push == 0u))
		{
			if (chk_distance == 0u)
			{
				chk_distance = floor_push;
				chk_angle = floor_angle;
			}
			if ((uint8_t)chk_angle != 0u)
			{
				floor_angle = (uint8_t)chk_angle - body->Angle;
				if (floor_angle & 0x80u)
					floor_angle = 0u - floor_angle;
				if (floor_angle < 0x40u)
				{
					body->PosY += chk_distance;
					body->Angle = (uint8_t)chk_angle;
					return (uint16_t)chk_entry;
				}
			}
		}
		sens_x = (uint16_t)body->PosX + GroundSnsOfs;
		sens_y = (uint16_t)body->PosY;
		sens_reach = CollReachX;
		if (ground_side)
			two_rights(sens_y - CollRadiusY, sens_y + CollRadiusY);
		else
			two_lefts(sens_y - CollRadiusY, sens_y + CollRadiusY);
		if (chk_distance != 0u)
		{
			body->PosX += chk_distance;
			body->PosXfct8 = 0u;
			if ((uint8_t)chk_angle == (ground_side ? 0xC0u : 0x40u))
				body->Flags |= 0x10u;
			else
				body->Angle = (uint8_t)chk_angle;
			return (uint16_t)chk_entry;
		}
		if (PushHbCount == 0u)                  /* the solid objects' sides behind him */
			return (uint16_t)chk_entry;
		chk_x = (uint16_t)body->PosX - GroundSnsOfs;
		chk_y = sens_y - CollRadiusY;
		if (ground_side)
			push_left();
		else
			push_right();
		two_push = chk_distance;
		chk_y = sens_y + CollRadiusY;
		if (ground_side)
		{
			push_left();
			if ((int16_t)two_push < (int16_t)chk_distance)
				chk_distance = two_push;
		}
		else
		{
			push_right();
			if ((int16_t)chk_distance < (int16_t)two_push)
				chk_distance = two_push;
		}
		if (chk_distance != 0u)
			body->PosX += chk_distance;
		return (uint16_t)chk_entry;
	}
	/* a wall: right (40h) or left (C0h) */
	sens_offset = CollRadiusY;
	if (ground_side & 0x80u ? (uint8_t)(ground_angle + 0x40u) <= 0x80u : (uint8_t)(ground_angle - 0x40u) > 0x80u)
		sens_offset = 0u - sens_offset;
	CollSensorOfs = (int16_t)sens_offset;
	sens_x = (uint16_t)body->PosX;
	sens_y = (uint16_t)body->PosY + sens_offset;
	sens_reach = 0x10u;
	chk_x = sens_x - CollRadiusX;
	chk_y = sens_y;
	chk_reach = 0x10u;
	probe_right();
	if (chk_distance == 0u)
	{
		chk_x = sens_x + CollRadiusX;
		chk_y = sens_y;
		chk_reach = 0x10u;
		probe_left();
	}
	if (chk_distance != 0u)
	{
		body->PosX += chk_distance;
		body->PosXfct8 = 0u;
		body->Angle = (uint8_t)chk_angle;
		return (uint16_t)chk_entry;
	}
	if (!(ground_side & 0x80u))
	{
		chk_x = sens_x - CollRadiusX;           /* (the left first here) */
		chk_y = sens_y;
		chk_reach = 0x10u;
		probe_ceiling();
		first_kept();
		chk_x = sens_x + CollRadiusX;
		chk_y = sens_y;
		chk_reach = 0x10u;
		probe_ceiling();
		FIRST_IF_LESS();
		if (chk_distance == 0u)
			return (uint16_t)chk_entry;
		body->PosY += chk_distance;
		if ((uint8_t)chk_angle == 0x80u)
			body->Plr.GndSpeed = 0;
		else
			body->Angle = (uint8_t)chk_angle;
		return (uint16_t)chk_entry;
	}
	two_floors();
	FIRST_IF_GREATER();
	if (chk_distance != 0u)
	{
		body->PosY += chk_distance;
		body->Angle = (uint8_t)chk_angle;
	}
	return (uint16_t)chk_entry;
}

/* the ground still under the player, by the way he stands: he is put on it, or true, he leaves it (spa's
   Plr_ProbeGround) */
bool Plr_ProbeGround(uint8_t e0, uint8_t d0, uint8_t qde0) __banked
{
	(void)e0;
	(void)d0;
	(void)qde0;
	body = self;
	CollRadiusX = body->RadiusX;
	CollRadiusY = body->RadiusY;
	chk_plane = body->CollPlane;
	sens_x = (uint16_t)body->PosX;
	sens_y = (uint16_t)body->PosY;
	ground_side = body->Angle + 0x20u;
	if (ground_side <= 0x40u)
	{
		sens_y = sens_y - CollRadiusY - 8u;
		sens_reach = 8u;
		two_floors();
		if ((int16_t)chk_distance <= (int16_t)two_push
		    && (chk_distance != two_push || (uint8_t)chk_angle != body->Angle))
			first_stands();
		if (chk_distance == 0u)
		{
			chk_x = sens_x;
			chk_y = sens_y;
			chk_reach = 8u;
			probe_floor();
			if (chk_distance == 0u)
				return true;
		}
		body->PosY += chk_distance - 8u;
		body->Angle = (uint8_t)chk_angle;
		return false;
	}
	if (ground_side <= 0x80u)
	{
		sens_x = sens_x + CollRadiusX + 8u;
		sens_reach = 0x10u;
		two_lefts(sens_y + CollRadiusY, sens_y - CollRadiusY);
		if (chk_distance == 0u)
			return true;
		body->PosX += chk_distance + 8u;
	}
	else if (ground_side <= 0xC0u)
	{
		sens_y = sens_y + CollRadiusY + 8u;
		sens_reach = 8u;
		two_ceilings();
		if (chk_distance == 0u)
			return true;
		body->PosY += chk_distance + 8u;
	}
	else
	{
		sens_x = sens_x - CollRadiusX - 8u;
		sens_reach = 0x10u;
		two_rights(sens_y + CollRadiusY, sens_y - CollRadiusY);
		if (chk_distance == 0u)
			return true;
		body->PosX += chk_distance - 8u;
	}
	body->Angle = (uint8_t)chk_angle;
	return false;
}

/* the player crushed between two walls (spa's CheckBG1), or a floor and a ceiling (CheckBG2) */
bool CheckBG1(void) __banked
{
	chk_plane = CurrentPath;
	sens_x = (uint16_t)PlayerPosX + CollRadiusX + 1u;
	sens_y = (uint16_t)PlayerPosY;
	sens_reach = 8u;
	two_lefts(sens_y + CollRadiusY, sens_y - CollRadiusY);
	if (chk_distance == 0u)
		return false;
	floor_push = chk_distance;
	sens_x = (uint16_t)PlayerPosX - CollRadiusX - 1u;
	two_rights(sens_y + CollRadiusY, sens_y - CollRadiusY);
	return chk_distance != 0u && (uint16_t)(chk_distance + floor_push) != 0u;
}

bool CheckBG2(void) __banked
{
	chk_plane = CurrentPath;
	sens_x = (uint16_t)PlayerPosX;
	sens_y = (uint16_t)PlayerPosY + CollRadiusY + 1u;
	sens_reach = 8u;
	two_ceilings();
	if (chk_distance == 0u)
		return false;
	floor_push = chk_distance;
	sens_y = (uint16_t)PlayerPosY - CollRadiusY - 1u;
	two_floors();
	FIRST_IF_GREATER();
	return chk_distance != 0u && (uint16_t)(chk_distance + floor_push) != 0u;
}

/* the rings in the level's tiles at the player's four corners (spa's SomePlrCollChk): a cell already taken or that shows
   no ring is left here; one that does goes to spa's Plr_GetTileRing, which looks again and takes it */
void SomePlrCollChk(void) __banked
{
	if (self->BodyBox == 0u)
		return;
	for (cell_probe = 0u; cell_probe != 4u; cell_probe++)
	{
		cell_at_y = (uint16_t)self->PosY + (cell_probe & 2u ? 0xFFFCu : 8u);
		if (LevelSizeY <= cell_at_y)
			continue;
		cell_at_x = (uint16_t)self->PosX + (cell_probe & 1u ? 0xFFF9u : 7u);
		cell_place = (uint16_t)(((uint16_t)(LevelSizeY - 1u - cell_at_y) >> 4) * FGGoneRowLen)
		             + (uint16_t)rec_addr(&SRAMWorkData) + (cell_at_x >> 7);
		if (RAMBYTE(cell_place)->Value & (uint8_t)(1u << ((uint8_t)(cell_at_x >> 4) & 7u)))
			continue;
		cell_place = 0x9000u | ((0x440u - (((uint8_t)cell_at_y & 0xF0u) << 3)) & 0x7FFu)
		             | (((uint8_t)cell_at_x & 0xF0u) >> 2);
		cell_place = (uint16_t)video_map_get(cell_place) & 0x1FFu;
		if (cell_place != 0u && cell_place <= 4u)
			Plr_GetTileRing(cell_probe & 1u ? 0xFFF9u : 7u, 0u, cell_probe & 2u ? 0xFFFCu : 8u);
	}
}

/* ---- the objects' range ---- */

/* n / 3 for a byte: a place / 0C0h (the level's blocks) is its bits 6-13 / 3 */
static const uint8_t third[256] = {
	0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5,
	5, 5, 6, 6, 6, 7, 7, 7, 8, 8, 8, 9, 9, 9, 10, 10,
	10, 11, 11, 11, 12, 12, 12, 13, 13, 13, 14, 14, 14, 15, 15, 15,
	16, 16, 16, 17, 17, 17, 18, 18, 18, 19, 19, 19, 20, 20, 20, 21,
	21, 21, 22, 22, 22, 23, 23, 23, 24, 24, 24, 25, 25, 25, 26, 26,
	26, 27, 27, 27, 28, 28, 28, 29, 29, 29, 30, 30, 30, 31, 31, 31,
	32, 32, 32, 33, 33, 33, 34, 34, 34, 35, 35, 35, 36, 36, 36, 37,
	37, 37, 38, 38, 38, 39, 39, 39, 40, 40, 40, 41, 41, 41, 42, 42,
	42, 43, 43, 43, 44, 44, 44, 45, 45, 45, 46, 46, 46, 47, 47, 47,
	48, 48, 48, 49, 49, 49, 50, 50, 50, 51, 51, 51, 52, 52, 52, 53,
	53, 53, 54, 54, 54, 55, 55, 55, 56, 56, 56, 57, 57, 57, 58, 58,
	58, 59, 59, 59, 60, 60, 60, 61, 61, 61, 62, 62, 62, 63, 63, 63,
	64, 64, 64, 65, 65, 65, 66, 66, 66, 67, 67, 67, 68, 68, 68, 69,
	69, 69, 70, 70, 70, 71, 71, 71, 72, 72, 72, 73, 73, 73, 74, 74,
	74, 75, 75, 75, 76, 76, 76, 77, 77, 77, 78, 78, 78, 79, 79, 79,
	80, 80, 80, 81, 81, 81, 82, 82, 82, 83, 83, 83, 84, 84, 84, 85,
};

static uint8_t block_of(uint16_t place)
{
	if (place >= 0x4000u)
		return (uint8_t)(place / 0xC0u);
	return third[(uint8_t)(place >> 6)];
}

uint16_t PixPos2LvlBlock(uint16_t block, uint16_t pos_x, uint16_t pos_y) __banked
{
	(void)block;
	return (uint16_t)block_of(pos_x) << 8 | block_of(pos_y);
}

/* true: self is out of the 3 by 3 blocks about the screen's middle (spa's IsInObjectRange) */
bool IsInObjectRange(void) __banked
{
	range_camera_x = (uint16_t)Plane2_PosX + 0x50u;
	range_camera_y = (uint16_t)Plane2_PosY + 0x4Cu;
	range_at = (uint16_t)self->PosX;
	range_block_x = block_of(range_at) - block_of(range_camera_x) + 1u;
	if (range_block_x >= 3u)
		return true;
	range_at = (uint16_t)self->PosY;
	range_block_y = block_of(range_at) - block_of(range_camera_y) + 1u;
	return range_block_y >= 3u;
}

/* ---- the sines ---- */

/* a value of the sines' table by scale, its low half the product / 256 and its high one the product's: at 100h, what the
   slopes ask, without the product */
static uint32_t scaled(uint16_t value, uint16_t scale)
{
	uint32_t product;

	if (scale == 0x100u)
		return (uint32_t)(uint16_t)((int16_t)value >> 8) << 16 | value;
	product = (uint32_t)((int32_t)(int16_t)value * (int16_t)scale);
	return (product & 0xFFFF0000u) | (uint16_t)(product >> 8);
}

/* the sine and the cosine of an angle */
void DoSineLookup(struct DoSineLookup_Result *result_out, uint16_t scale, uint32_t passed32) __banked
{
	uint16_t at = (uint16_t)(uint8_t)passed32 << 1;

	result_out->ret = scaled(DATA16(SineVals_ADDRESS + at), scale);
	result_out->xwa0 = scaled(DATA16(SineVals_ADDRESS + 0x80u + at), scale);
}

/* ---- the objects' boxes ---- */

/* 4 bytes of spa's memory as its ref_read32 reads them: the cartridge's straight */
static uint32_t read32(uint32_t address)
{
	return (uint8_t)((uint8_t)(address >> 16) - 0x20u) < 0x20u ? DATA32(address) : ref_read32(address);
}

/* box_read (a hitbox: its two offsets and two sizes) of an object at (x, y), turned by its flags, to box_* */
static void box_place(uint16_t x, uint16_t y, uint8_t flags)
{
	if (flags & 0x40u)
	{
		box_right = y + 1u - (uint16_t)(int8_t)box_read[1];
		box_left = box_right - (uint8_t)(box_read[3] - 1u);
	}
	else
	{
		box_left = y + (uint16_t)(int8_t)box_read[1];
		box_right = box_left + (uint8_t)(box_read[3] - 1u);
	}
	if (flags & 0x80u)
	{
		box_bottom = x - 1u - (uint16_t)(int8_t)box_read[0];
		box_top = box_bottom - (uint8_t)(box_read[2] - 1u);
	}
	else
	{
		box_top = x + (uint16_t)(int8_t)box_read[0];
		box_bottom = box_top + (uint8_t)(box_read[2] - 1u);
	}
}

void GetHitBoxCoords(struct GetHitBoxCoords_Result *result_out, uint16_t hitbox_x, uint16_t qwa0, uint8_t flip_flags,
                     uint32_t box) __banked
{
	*(uint32_t *)box_read = read32(box);
	box_place(qwa0, hitbox_x, flip_flags);
	result_out->ret = (uint32_t)box_right << 16 | box_top;
	result_out->bottom_left_lo = box_bottom;
	result_out->bottom_left_hi = box_left;
}

/* whether a box of one object's list and one of another's (8080h ends each) overlap: spa's CheckCollision with its
   ChkHitBoxList and ChkBoxOverlap in the bank. As spa's, a box of the second list that misses only across leaves its
   coordinate in the first box's other one (one_top, one_bottom) for the rest of the list */
void CheckCollision(struct CheckCollision_Result *result_out, uint32_t pos1, uint32_t pos2, RomRef hitbox1,
                    uint32_t hitbox2, uint16_t bottom_left_lo_2_2, uint16_t qbc0, uint32_t passed32) __banked
{
	result_out->ret = 0u;
	result_out->bc0 = bottom_left_lo_2_2;
	result_out->qbc0 = qbc0;
	result_out->xde0 = passed32;
	if (hitbox1 == 0u || hitbox2 == 0u)
		return;
	other_y = (uint16_t)pos2;
	other_x = (uint16_t)(pos2 >> 16);
	other_flags = (uint8_t)(bottom_left_lo_2_2 >> 8);
	box_hit = 0u;
	*(uint32_t *)box_read = read32(hitbox1);
	do
	{
		box_place((uint16_t)(pos1 >> 16), (uint16_t)pos1, (uint8_t)bottom_left_lo_2_2);
		one_top = box_top;
		one_right = box_right;
		one_bottom = box_bottom;
		one_left = box_left;
		other_box = hitbox2;
		*(uint32_t *)box_read = read32(other_box);
		do
		{
			box_place(other_x, other_y, other_flags);
			if ((int16_t)box_bottom >= (int16_t)one_top && (int16_t)one_bottom >= (int16_t)box_top)
			{
				one_top = one_right;
				if ((int16_t)one_right >= (int16_t)box_left)
				{
					one_bottom = one_left;
					if ((int16_t)box_right >= (int16_t)one_left)
					{
						box_hit = 1u;
						break;
					}
				}
			}
			other_box += 4u;
			*(uint32_t *)box_read = read32(other_box);
		} while (box_read[0] != 0x80u || box_read[1] != 0x80u);
		if (box_hit)
			break;
		hitbox1 += 4u;
		*(uint32_t *)box_read = read32(hitbox1);
	} while (box_read[0] != 0x80u || box_read[1] != 0x80u);
	result_out->ret = box_hit;
	result_out->bc0 = one_bottom;
	result_out->qbc0 = one_left;
	result_out->xde0 = (uint32_t)box_right << 16 | bottom_left_lo_2_2;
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
