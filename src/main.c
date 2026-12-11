/* spa-gg: stage 2's ROM. The act's camera moves with the pad, 8 pixels a step (a debug mode), and the game steps
   every 2 VBLANKs as spa does (system.c's Gbl_FrameLoop and WaitSomeFrames): VRAM is sent at a step's VBLANK, then
   the step runs, with 2 frames for it; the next flush waits for the second VBLANK since this one. A step that takes
   longer waits for the next VBLANK (the game slows down; spa's WaitSomeFrames would go on at once, and the flush
   would come in the middle of a screen, where the VDP loses writes). It also reads the last of the 256 banks, so that a 4 MB ROM is proven to bank. */
#define TARGET_GG
#include "SMSlib.h"
#include "level.h"
#include "player.h"
#include "collision.h"

volatile unsigned char steps;
volatile unsigned char vblanks;             /* counted by the frame interrupt */
volatile unsigned char bank_check;          /* the first byte of bank 255, read through the mapper: 's' */

extern const unsigned char last_bank_mark[];

#ifdef TEST
/* tools/make_test.py's (a stretch of the reference) or tools/make_chain_test.py's (the dual check's fuzz chains):
   the player's record at each chain's start, then each step's pad, spa's camera X and GlobalTimerLo;
   tools/compare_steps.py compares test_shot_steps and test_shot with the reference's */
extern const unsigned char test_chains;
extern const unsigned int test_chain_start[];
extern const unsigned char test_record[][76];
extern const unsigned char test_pad[][2];
extern const short test_camera_x[];
extern const unsigned char test_timer[];
extern const unsigned int test_steps;
extern int16_t spa_camera_x;
extern uint8_t player_timer;
static unsigned int test_step;
static unsigned char test_chain;
/* the record as each step left it, with the step's number: a step can take more than a frame, and the next one
   starts at once, so the runner's watch reads these (test_shot_steps first, then test_shot) */
volatile uint8_t test_shot_steps;
Player test_shot;
#endif

static void count_vblank(void)
{
	vblanks++;
}

void main(void)
{
#ifndef TEST
	unsigned int keys;
#endif
	unsigned char flushed = 0;
	SMS_mapROMBank(255);
	bank_check = last_bank_mark[0];
	level_start(START_X, START_Y);              /* tools/build.py --start */
	coll_start();
	SMS_setFrameInterruptHandler(count_vblank);
	SMS_displayOn();
	for (;;)
	{
		do
			SMS_waitForVBlank();
		while ((unsigned char)(vblanks - flushed) < 2);
		flushed = vblanks;
		level_flush();
#ifdef TEST
		if (test_step < test_steps)
		{
			if (test_chain < test_chains && test_step == test_chain_start[test_chain])
			{
				unsigned char i;
				for (i = 0; i < sizeof player; i++)
					((unsigned char *)&player)[i] = test_record[test_chain][i];
				test_chain++;
			}
			pad_hold = test_pad[test_step][0];
			pad_press = test_pad[test_step][1];
			spa_camera_x = test_camera_x[test_step];
			player_timer = test_timer[test_step];
			player_step();
			test_step++;
			test_shot = player;
			test_shot_steps = player_steps;
		}
#else
		keys = SMS_getKeysStatus();
		level_scroll((keys & PORT_A_KEY_RIGHT ? 8 : 0) - (keys & PORT_A_KEY_LEFT ? 8 : 0),
		             (keys & PORT_A_KEY_DOWN ? 8 : 0) - (keys & PORT_A_KEY_UP ? 8 : 0));
#endif
		steps++;
	}
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER(0, 2, 2026, 12, 10, "cheviman", "spa-gg", "Sonic Pocket Adventure for the Game Gear");
