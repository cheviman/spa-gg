/* spa-gg: spa's copies to the K2GE left out of the playable ROM (plan stage 5, tools/build.py --spa).

   The Game Gear draws the level and the sprites itself (main.c's play_frame), and nothing of spa reads the K2GE's
   memory back, so the copies of spa's functions that only fill it were 45% of the game's time for nothing. These
   take the place of the 10 of them (tools/build.py's SPA_VIDEO, which extract_spa_objects.py --left-out leaves out of
   spa's C): each leaves spa's RAM and registers (its result, its p_ arguments, xiz) as spa's does, without the
   copy (DrawLvlBlock, the level's blocks to the planes, joined them later: 4% of the act's time). Out of the act
   they call spa's own (kept as spa_Name by extract_spa_objects.py --renamed), as the screens
   (the SEGA logo, the title, the menus) are drawn from the K2GE's memory. The test ROM (build.py --test-spa) keeps
   spa's own: its K2GE is checked with the rest of the console. */
#ifdef SPA
#include "spa_program.h"

/* main.c's play_frame: 1 out of the act the ROM has the level of, where spa's own copies run (the K2GE's memory is
   what the port's screen layer turns into the Game Gear's, src/screen.c); 0 in the act, where the port draws */
extern uint8_t screen_k2ge;
extern uint8_t screen_sprites_new;     /* screen.c: spa has a new frame's sprites */

#define WINDOW_WORDS 2u                 /* ApplyWindow: curWindowDef's words, to the window's registers at 8002h */
#define SPRITE_WORDS 0x80u              /* CopySprToVDP: SpriteRAM's words, to 8800h */
#define SPRITE_PALETTE_WORDS 0x20u      /* and on a Color system SpritePalIDs', to 8C00h */
#define PALETTE_LINES 0x30u             /* ApplyPalettes: PaletteRAM's lines of 3 colours, from 8202h a word apart */
#define MAP_TILES 0x15u                 /* DrawMapColumn, DrawMapRow: the tiles of a column or a row */

/* the window's place and size to its registers */
void ApplyWindow(uint32_t *p_xbc0, uint32_t *p_xde0, uint32_t *p_xhl0) __banked
{
	if (screen_k2ge)
	{
		spa_ApplyWindow(p_xbc0, p_xde0, p_xhl0);
		return;
	}
	*p_xbc0 &= 0xFFFF0000u;
	*p_xde0 = 0x8002u + WINDOW_WORDS * 2u;
	*p_xhl0 = curWindowDef_ADDRESS + WINDOW_WORDS * 2u;
}

/* the frame's sprite tiles (with xiz's low half as each tile's 8 words), the sprites and their palettes; the result
   is the end of the last block copied. In the act screen.c's screen_act_frame reads them from spa's RAM and ROM:
   only the sprites' vertical offset goes to the K2GE */
uint32_t CopySprToVDP(void) __banked
{
	if (screen_k2ge)
		return spa_CopySprToVDP();
	ngp_write8(VDPSprScrollY, 0u - CamShakeOfsY);
	screen_sprites_new = 1;
	if (SprTileCount != 0u)
		xiz = (xiz & ~0xFFFFu) | 8u;
	if (NgpColorMode == 0u)
		return SpriteRAM_ADDRESS + SPRITE_WORDS * 2u;
	return SpritePalIDs_ADDRESS + SPRITE_PALETTE_WORDS * 2u;
}

/* a plane's camera to its 2 scroll registers: the result is the second's address */
uint32_t RefreshScrReg(uint32_t scroll_reg, uint32_t camera) __banked
{
	if (screen_k2ge)
		return spa_RefreshScrReg(scroll_reg, camera);
	(void)camera;
	return scroll_reg + 1u;
}

/* on a Color system the palettes, when they changed (NeedPalRefresh, which it sets again) */
void ApplyPalettes(uint32_t *p_xwa0, uint32_t *p_xbc0, uint32_t *p_xde0, uint32_t *p_xhl0, uint32_t *p_xiy) __banked
{
	uint8_t refresh = NeedPalRefresh;

	if (screen_k2ge)
	{
		spa_ApplyPalettes(p_xwa0, p_xbc0, p_xde0, p_xhl0, p_xiy);
		return;
	}
	NeedPalRefresh = 1u;
	if (refresh != 0u && NgpColorMode != 0u)
	{
		refresh = 0u;                   /* the lines' count, down to 0 */
		*p_xbc0 &= 0xFFFF0000u;
		*p_xde0 = 0x8200u + PALETTE_LINES * 8u;
		*p_xhl0 = PaletteRAM_ADDRESS + PALETTE_LINES * 6u;
		*p_xiy = (*p_xiy & 0xFFFF0000u) | 3u;
	}
	*p_xwa0 = (*p_xwa0 & 0xFFFFFF00u) | refresh;
}

/* the tiles the scroll planes asked for (SSTiles1, SSTiles2) */
void CopyReqTiles(void) __banked
{
	if (screen_k2ge)
	{
		spa_CopyReqTiles();
		return;
	}
}

/* the first plane's map, built at 9500h, to its visible part at 9000h: 19 rows of 20 tiles, the rows 64 bytes apart */
void CopyScr1Buf(uint32_t *p_xde0, uint32_t *p_xhl0, uint32_t *p_xix) __banked
{
	if (screen_k2ge)
	{
		spa_CopyScr1Buf(p_xde0, p_xhl0, p_xix);
		return;
	}
	*p_xde0 = 0x9000u + 19u * 64u;
	*p_xhl0 = 0x9500u + 19u * 40u;
	*p_xix = (*p_xix & 0xFFFF0000u) | 0x14u;
}

/* the second plane's, from 9D00h to 9800h: 16 rows */
void CopyScr2Buf(uint32_t *p_xde0, uint32_t *p_xhl0, uint32_t *p_xix) __banked
{
	if (screen_k2ge)
	{
		spa_CopyScr2Buf(p_xde0, p_xhl0, p_xix);
		return;
	}
	*p_xde0 = 0x9800u + 16u * 64u;
	*p_xhl0 = 0x9D00u + 16u * 40u;
	*p_xix = (*p_xix & 0xFFFF0000u) | 0x14u;
}

/* the high half of a map tile's offset, which spa's DrawMapColumn and DrawMapRow leave in xde0 */
static uint16_t tile_offset_high(const struct TileMap *map, uint16_t row)
{
	return (uint16_t)(((uint32_t)(uint16_t)(map->Width * 2u) * row) >> 16);
}

/* a column of 21 tiles of a map, from the bottom up, into the plane at dest: the result is xde0, its high half the
   last tile's offset (the one it came with when no tile is in the map), its low half dest's row bits as it ends */
uint32_t DrawMapColumn(uint16_t column, uint32_t xde0, uint32_t map_record, uint32_t dest) __banked
{
	const struct TileMap *map = TILEMAP(map_record);
	uint16_t high = (uint16_t)(xde0 >> 16), low = 0;
	uint16_t row = (uint16_t)(((int16_t)(uint16_t)(MapDrawY + 0x98u) >> 3) - (int16_t)map->OfsY);
	uint8_t tiles = MAP_TILES;

	if (screen_k2ge)
		return spa_DrawMapColumn(column, xde0, map_record, dest);
	do
	{
		if ((int16_t)column >= 0 && (uint8_t)column < map->Width && (int16_t)row >= 0
		    && (uint8_t)row < map->Height)
			high = tile_offset_high(map, row);
		low = (uint16_t)(dest + 0x40u) & 0x0700u;
		dest = (dest & 0xFFFFF83Fu) | ((uint16_t)(dest + 0x40u) & 0x07C0u);
		row--;
	} while (--tiles != 0u);
	return ((uint32_t)high << 16) | low;
}

/* a row of 21 tiles, left to right: the result is xde0, its high half the last tile's offset, its low half 0 */
uint32_t DrawMapRow(uint16_t column, uint16_t row, uint32_t xde0, uint32_t map_record, uint32_t dest) __banked
{
	const struct TileMap *map = TILEMAP(map_record);
	uint16_t high = (uint16_t)(xde0 >> 16);
	uint8_t tiles = MAP_TILES;

	if (screen_k2ge)
		return spa_DrawMapRow(column, row, xde0, map_record, dest);
	(void)dest;
	if ((int16_t)row >= 0 && (uint8_t)row < map->Height)
		do
		{
			if ((int16_t)column >= 0 && (uint8_t)column < map->Width)
			{
				high = tile_offset_high(map, row);
				break;
			}
			column++;
		} while (--tiles != 0u);
	return (uint32_t)high << 16;
}

/* a level block's 4x4 tiles to a plane's map: plane 1's (below 9800h) with the cells of the foreground's blocks
   gone (FGGoneMap's bits) left out. What spa keeps of it: LvlDrawCellX, and xde0 and xhl0 as its last write leaves
   them (plane 1's: xhl0 the gone bits' byte of the block's second row, with its address's high byte; xde0 the last
   row's right half or 0); plane 2's leaves them as they came */
void DrawLvlBlock(uint32_t dest, uint32_t src, uint32_t *p_xde0, uint32_t *p_xhl0) __banked
{
	uint16_t row_byte;
	uint8_t bits;

	if (screen_k2ge)
	{
		spa_DrawLvlBlock(dest, src, p_xde0, p_xhl0);
		return;
	}
	if ((uint16_t)dest >= 0x9800u)
		return;
	LvlDrawCellX = LvlDrawTileX >> 1;
	row_byte = (uint16_t)((uint32_t)(LvlDrawTileY >> 1) * FGGoneRowLen) + 0x509Au + (LvlDrawCellX >> 3);
	row_byte += FGGoneRowLen;
	bits = RAMBYTE(row_byte)->Value;
	*p_xhl0 = (row_byte & 0xFF00u) | bits;
	*p_xde0 = (bits >> ((LvlDrawCellX + 1u) & 7u)) & 1u ? 0u : TILEROWS(src + 0x1Cu)->Rows;
}
#endif
