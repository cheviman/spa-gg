/* spa-gg: stage 2's ROM. The act's camera moves with the pad, 8 pixels a step (a debug mode), and the game steps
   every 2 VBLANKs as spa does (system.c's Gbl_FrameLoop and WaitSomeFrames): VRAM is sent at the first VBLANK, the
   step runs after the second. It also reads the last of the 256 banks, so that a 4 MB ROM is proven to bank. */
#define TARGET_GG
#include "SMSlib.h"
#include "level.h"

volatile unsigned char steps;
volatile unsigned char bank_check;          /* the first byte of bank 255, read through the mapper: 's' */

extern const unsigned char last_bank_mark[];

void main(void)
{
	unsigned int keys;
	SMS_mapROMBank(255);
	bank_check = last_bank_mark[0];
	level_start(0, 648);
	SMS_displayOn();
	for (;;)
	{
		SMS_waitForVBlank();
		level_flush();
		SMS_waitForVBlank();
		keys = SMS_getKeysStatus();
		level_scroll((keys & PORT_A_KEY_RIGHT ? 8 : 0) - (keys & PORT_A_KEY_LEFT ? 8 : 0),
		             (keys & PORT_A_KEY_DOWN ? 8 : 0) - (keys & PORT_A_KEY_UP ? 8 : 0));
		steps++;
	}
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER(0, 2, 2026, 12, 10, "cheviman", "spa-gg", "Sonic Pocket Adventure for the Game Gear");
