/* spa-gg: spa's copies to the K2GE left out of the playable ROM (plan stage 5, tools/build.py --spa).

   The Game Gear draws the level and the sprites itself (main.c's play_frame), and nothing of spa reads the K2GE's
   memory back, so the copies of spa's functions that only fill it were 45% of the game's time for nothing. These
   take the place of the 10 of them (tools/build.py's SPA_VIDEO, which extract_spa_objects.py --left-out leaves out of
   spa's C): each leaves spa's RAM (and its result) as spa's does, without the
   copy (DrawLvlBlock, the level's blocks to the planes, joined them later: 4% of the act's time). Out of the act
   they call spa's own (kept as spa_Name by extract_spa_objects.py --renamed), as the screens
   (the SEGA logo, the title, the menus) are drawn from the K2GE's memory. The test ROM (build.py --test-spa) keeps
   spa's own: its K2GE is checked with the rest of the console. */
#ifdef SPA
#include "spa_program.h"

/* main.c's play_frame: 1 out of the act the ROM has the level of, where spa's own copies run (the K2GE's memory is
   what the port's screen layer turns into the Game Gear's, src/spa/screen.c); 0 in the act, where the port draws */
extern uint8_t screen_k2ge;
extern uint8_t screen_sprites_new;     /* screen.c: spa has a new frame's sprites */

/* (spa-decomp's typed C, 15-12-2026: these hand back nothing in registers now, so leaving the copy out leaves
   nothing to put back but ApplyPalettes' result, CopySprToVDP's sprite offset and DrawLvlBlock's LvlDrawCellX) */
#define PALETTE_COLOURS (0x30u * 3u)    /* ApplyPalettes: PaletteRAM's colours, 3 to a line */

/* the window's place and size to its registers */
void ApplyWindow(void) __banked
{
	if (screen_k2ge)
		spa_ApplyWindow();
}

/* the frame's sprite tiles, the sprites and their palettes. In the act screen.c's screen_act_frame reads them from
   spa's RAM and ROM: only the sprites' vertical offset goes to the K2GE */
void CopySprToVDP(void) __banked
{
	if (screen_k2ge)
	{
		spa_CopySprToVDP();
		return;
	}
	ngp_write8(VDPSprScrollY, 0u - CamShakeOfsY);
	screen_sprites_new = 1;
}

/* a plane's camera to its 2 scroll registers */
void RefreshScrReg(uint16_t scroll_reg, struct PlaneCam *camera) __banked
{
	if (screen_k2ge)
		spa_RefreshScrReg(scroll_reg, camera);
}

/* on a Color system the palettes, when they changed (NeedPalRefresh, which it sets again): the result is the
   address past the last colour copied, or src when none was */
uint32_t ApplyPalettes(uint32_t src) __banked
{
	uint8_t refresh = NeedPalRefresh;

	if (screen_k2ge)
		return spa_ApplyPalettes(src);
	NeedPalRefresh = 1u;
	if (refresh == 0u || NgpColorMode == 0u)
		return src;
	return rec_addr(&PaletteRAM_rec[PALETTE_COLOURS]);
}

/* the tiles the scroll planes asked for (SSTiles1, SSTiles2) */
void CopyReqTiles(void) __banked
{
	if (screen_k2ge)
		spa_CopyReqTiles();
}

/* the first plane's map, built at 9500h, to its visible part at 9000h */
void CopyScr1Buf(void) __banked
{
	if (screen_k2ge)
		spa_CopyScr1Buf();
}

/* the second plane's, from 9D00h to 9800h */
void CopyScr2Buf(void) __banked
{
	if (screen_k2ge)
		spa_CopyScr2Buf();
}

/* a column of 21 tiles of a map, from the bottom up, into the plane at dest */
void DrawMapColumn(uint16_t column, uint32_t map_record, uint32_t dest) __banked
{
	if (screen_k2ge)
		spa_DrawMapColumn(column, map_record, dest);
}

/* a row of 21 tiles, left to right */
void DrawMapRow(uint16_t column, uint16_t row, uint32_t map_record, uint32_t dest) __banked
{
	if (screen_k2ge)
		spa_DrawMapRow(column, row, map_record, dest);
}

/* a level block's 4x4 tiles to a plane's map: what spa keeps of it is LvlDrawCellX (plane 1's) */
void DrawLvlBlock(uint32_t dest, uint32_t src) __banked
{
	if (screen_k2ge)
	{
		spa_DrawLvlBlock(dest, src);
		return;
	}
	if ((uint16_t)dest < 0x9800u)
		LvlDrawCellX = LvlDrawTileX >> 1;
}
#endif
