/* spa-gg: the empty ROM (plan stage 0). The frame loop of spa's (system.c's Gbl_FrameLoop and WaitSomeFrames): a
   step every 2 VBLANKs, 30 a second, counted in steps; the backdrop's colour changes with it. It also reads
   the last of the 256 banks, so that a 4 MB ROM is proven to bank. */
#define TARGET_GG
#include "SMSlib.h"

volatile unsigned char steps;
volatile unsigned char bank_check;          /* the first byte of bank 255, read through the mapper: 's' */

extern const unsigned char last_bank_mark[];

void main(void)
{
	SMS_mapROMBank(255);
	bank_check = last_bank_mark[0];
	SMS_displayOn();
	for (;;)
	{
		SMS_waitForVBlank();
		SMS_waitForVBlank();
		steps++;
		GG_setBGPaletteColor(0, RGB(steps & 15, 0, 8));
	}
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER(0, 1, 2026, 12, 10, "cheviman", "spa-gg", "Sonic Pocket Adventure for the Game Gear");
