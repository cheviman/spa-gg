/* spa-gg: the save, in the cartridge's RAM (the Sega mapper's FFFC bit 3 puts it in slot 2). spa's (save_data.c) keeps besides the
   high scores, the time trial's times and the puzzle, which the port has not. Without that RAM the sum is not right and nothing is
   taken. The endings seen came later, after the sum and with a check of their own: a save without them is still good. The interrupts are off meanwhile: the frame's maps its banks in slot 2 */
#include <string.h>
#define TARGET_GG
#include "SMSlib.h"
#include "game.h"
#include "save.h"

uint8_t save_next = 0xFF, save_cleared, save_emeralds, save_seen;

#define MARK 0x5A
#define SUMMED 8
#define SEEN_CHECK(seen) ((uint8_t)((seen) ^ 0xA6))
typedef struct { uint8_t mark, next, cleared, emeralds, easy, no_time_out, lives, tails, sum, seen, seen_check; } Save;

static uint8_t sum_of(const uint8_t *at)
{
	uint8_t sum = 0x35, n = SUMMED;
	do
		sum = (uint8_t)(sum << 1 | sum >> 7) ^ *at++;
	while (--n);
	return sum;
}

void save_load(void) __banked
{
	Save save;
	__asm
		di
	__endasm;
	SMS_enableSRAM();
	memcpy(&save, SMS_SRAM, sizeof save);
	SMS_disableSRAM();
	__asm
		ei
	__endasm;
	if (save.mark != MARK || save.sum != sum_of((const uint8_t *)&save))
		return;
	save_next = save.next;
	save_cleared = save.cleared;
	save_emeralds = save.emeralds;
	option_easy = save.easy;
	option_no_time_out = save.no_time_out;
	option_lives = save.lives;
	option_tails = save.tails;
	if (save.seen_check == SEEN_CHECK(save.seen))
		save_seen = save.seen;
}

void save_write(void) __banked
{
	Save save;
	save.mark = MARK;
	save.next = save_next;
	save.cleared = save_cleared;
	save.emeralds = save_emeralds;
	save.easy = option_easy;
	save.no_time_out = option_no_time_out;
	save.lives = option_lives;
	save.tails = option_tails;
	save.sum = sum_of((const uint8_t *)&save);
	save.seen = save_seen;
	save.seen_check = SEEN_CHECK(save_seen);
	__asm
		di
	__endasm;
	SMS_enableSRAM();
	memcpy(SMS_SRAM, &save, sizeof save);
	SMS_disableSRAM();
	__asm
		ei
	__endasm;
}

void save_act(uint8_t next) __banked
{
	save_next = next;
	if (save_cleared < next)
		save_cleared = next;
	save_write();
}
