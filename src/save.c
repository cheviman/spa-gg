/* spa-gg: the save, in the cartridge's RAM (the Sega mapper's FFFC bit 3 puts it in slot 2), and the puzzle's parts, which are in it. spa's
   (save_data.c) keeps besides the high scores and the time trial's times, which the port has not. Without that RAM the sum is not right
   and nothing is taken. The endings seen came later, after the sum and with a check of their own: a save without them is still good; and
   so is one without the puzzle, which came last and is apart (PUZZLE_AT), with a sum of its own. The interrupts are off while the RAM is
   mapped: the frame's maps its banks in slot 2 */
#include <string.h>
#define TARGET_GG
#include "SMSlib.h"
#include "game.h"
#include "save.h"

uint8_t save_next = 0xFF, save_cleared, save_emeralds, save_seen;
uint8_t puzzle_parts[PUZZLE_PARTS + 2];

#define MARK 0x5A
#define SUMMED 8
#define SEEN_CHECK(seen) ((uint8_t)((seen) ^ 0xA6))
typedef struct { uint8_t mark, next, cleared, emeralds, easy, no_time_out, lives, tails, sum, seen, seen_check; } Save;

#define PUZZLE_AT (SMS_SRAM + 16)       /* puzzle_parts whole, and then its sum */

/* The check of n bytes of a save, each one xored after a turn of the bits so far to the left */
static uint8_t sum_of(const uint8_t *at, uint8_t n)
{
	uint8_t sum = 0x35;
	do
		sum = (uint8_t)(sum << 1 | sum >> 7) ^ *at++;
	while (--n);
	return sum;
}

/* With no good save everything stays as it was: nothing ended, and the options' first values */
void save_load(void) __banked
{
	Save save;
	__asm
		di
	__endasm;
	SMS_enableSRAM();
	memcpy(&save, SMS_SRAM, sizeof save);
	if (PUZZLE_AT[sizeof puzzle_parts] == sum_of(PUZZLE_AT, sizeof puzzle_parts))
		memcpy(puzzle_parts, PUZZLE_AT, sizeof puzzle_parts);
	SMS_disableSRAM();
	__asm
		ei
	__endasm;
	puzzle_keep(1);                         /* (a part that was in the hand) */
	if (save.mark != MARK || save.sum != sum_of((const uint8_t *)&save, SUMMED))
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

/* The whole save again, with its sum; the copy to the cartridge is the only part with the interrupts off */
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
	save.sum = sum_of((const uint8_t *)&save, SUMMED);
	save.seen = save_seen;
	save.seen_check = SEEN_CHECK(save_seen);
	__asm
		di
	__endasm;
	SMS_enableSRAM();
	memcpy(SMS_SRAM, &save, sizeof save);
	memcpy(PUZZLE_AT, puzzle_parts, sizeof puzzle_parts);
	PUZZLE_AT[sizeof puzzle_parts] = sum_of(puzzle_parts, sizeof puzzle_parts);
	SMS_disableSRAM();
	__asm
		ei
	__endasm;
}

/* An act has ended and next is the one after it: save_cleared never goes back, save_next does if an old act was played again */
void save_act(uint8_t next) __banked
{
	save_next = next;
	if (save_cleared < next)
		save_cleared = next;
	save_write();
}

/* ---- the puzzle's parts (spa's puzzle.c) ---- */

/* The part to the first slot of the stock with none: there is always one, the stock has more slots than there are parts */
void puzzle_stock(uint8_t part) __banked
{
	uint8_t slot = 0, n;
again:
	for (n = 0; n < PUZZLE_PARTS; n++)
		if (puzzle_parts[n] == PART_IN(slot))
		{
			slot++;
			goto again;
		}
	puzzle_parts[part] = PART_IN(slot);
}

/* What comes of the parts picked in the act: to the stock (keep), or not found again */
void puzzle_keep(uint8_t keep) __banked
{
	uint8_t part;
	for (part = 0; part < PUZZLE_PARTS; part++)
		if (puzzle_parts[part] == PART_PICKED)
		{
			if (keep)
				puzzle_stock(part);
			else
				puzzle_parts[part] = PART_NONE;
		}
}

/* No part found, no picture finished */
void puzzle_clear(void) __banked
{
	memset(puzzle_parts, 0, sizeof puzzle_parts);
}
