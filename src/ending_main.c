/* spa-gg: the endings in a ROM of their own (tools/build_ending.py), to work on them: ENDING_FIRST, then the other, for good */
#define TARGET_GG
#include "SMSlib.h"
#include "ending.h"
#include "sound.h"

volatile unsigned char vblanks, picture_shown, ending_number;

static void count_vblank(void)
{
	vblanks++;
	sound_frame();
}

void main(void)
{
	sound_stop();
	SMS_setFrameInterruptHandler(count_vblank);
	__asm__("ei");
	ending_number = ENDING_FIRST;
	for (;;)
	{
#if ENDING_FIRST == 2
		ruin_scene();
#elif ENDING_FIRST == 3
		chaos_scene();
#endif
		ending_number &= 1;
		ending_play(ending_number);
		ending_number ^= 1;
	}
}

SMS_EMBED_SEGA_ROM_HEADER_16KB(9999, 0);
