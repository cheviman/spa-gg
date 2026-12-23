/* spa-gg: the special stage in a ROM of its own (tools/build_special.py), to work on it: the stage SPECIAL_FIRST, then the
   others; what it returned is left in special_last */
#define TARGET_GG
#include "SMSlib.h"
#include "special_stage.h"
#include "sound.h"
#include "game.h"

volatile unsigned char vblanks, special_last, special_number, special_emeralds;
uint8_t score_digits[8];

void game_score(uint8_t digit, uint8_t count)   /* game.c's */
{
	uint8_t *at = score_digits + digit;
	*at += count;
	while (*at > 9)
	{
		*at -= 10;
		(*--at)++;
	}
}

/* the frame interrupt: what the stage and its results need of main.c's */
static void count_vblank(void)
{
	vblanks++;
	sound_frame();
}

/* the 8 stages by turns, each with its results; in those the odd ones are Tails's */
void main(void)
{
	sound_stop();
	SMS_setFrameInterruptHandler(count_vblank);
	__asm__("ei");
	special_number = SPECIAL_FIRST;
	for (;;)
	{
		special_last = special_stage(special_number);
		if (special_last & SPECIAL_CLEARED && special_number < 6)
			special_emeralds |= 1 << special_number;
		special_result(special_last, special_emeralds, special_number & 1);
		special_number = (special_number + 1) & 7;
	}
}

SMS_EMBED_SEGA_ROM_HEADER_16KB(9999, 0);
