/* spa-gg: the test ROM's main (tools/build.py --test-spa; plan stage 5).

   spa's decompiled C runs from the BIOS's hand-over on spa's runtime as it comes (src/spa_test/board.c), as spa's
   ngpref --run-decompiled runs it on the PC: the hand-over's memories (tools/make_spa_test.py, from ngpref
   --handover-state) go to the cartridge's RAM, the board takes the hand-over's time and chips (ngpref
   --handover-run), and the entry (ngp_game_entry) gets the registers the BIOS hands over. From there spa's C owns
   the run; the board checks each frame's end and stops the run (spa_stop) at the first frame not the same as spa's
   or after the last one. */
#include <string.h>
#include "ngp/game.h"
#include "board.h"
#include "spa_test.h"

#define TARGET_GG
#include "SMSlib.h"

volatile uint16_t spa_test_frame;
volatile uint64_t spa_test_time;
volatile uint32_t spa_test_steps;
spa_test_sum spa_test_have, spa_test_want;

/* The registers at the cartridge's entry, as spa's runtime's bios.c gives the BIOS's boot (ngp_bios_boot): the
   system mode with IFF 7 in the SR, XHL3 5040, XIX FF23C3, XIY FF23DF, XIZ 6480 and the stack at 6C00 */
#define ENTRY_SR    0xF842u
#define ENTRY_XHL3  0x5040u
#define ENTRY_XIX   0xFF23C3u
#define ENTRY_XIY   0xFF23DFu
#define ENTRY_XIZ   0x6480u
#define ENTRY_XSSP  0x6C00u

/* 16 KB of a ROM bank to the cartridge's RAM bank 'ram_bank', a piece at a time through the system's RAM (both
   are paged in slot 2) */
static void ram_from_rom(uint8_t ram_bank, uint8_t rom_bank)
{
	static uint8_t piece[256];
	uint16_t offset;

	for (offset = 0; offset < 0x4000; offset += sizeof(piece))
	{
		gg_rom_copy(rom_bank, offset, piece, sizeof(piece));
		SMS_enableSRAMBank(ram_bank);
		memcpy(SLOT2 + offset, piece, sizeof(piece));
	}
	SMS_enableSRAMBank(WORK_RAM_BANK);
}

void main(void)
{
	static uint32_t hand_over[20];        /* XWA, XBC, XDE, XHL of banks 0-3, then XIX, XIY, XIZ, XSSP */

	ram_from_rom(WORK_RAM_BANK, SPA_TEST_MEMORY_BANK);    /* spa's 004000-007FFF: the work RAM, the Z80's */
	ram_from_rom(VIDEO_BANK, SPA_TEST_VIDEO_BANK);        /* spa's 008000-00BFFF: the K2GE */
	spa_test_start();
	hand_over[15] = ENTRY_XHL3;
	hand_over[16] = ENTRY_XIX;
	hand_over[17] = ENTRY_XIY;
	hand_over[18] = ENTRY_XIZ;
	hand_over[19] = ENTRY_XSSP;
	/* the registers the whole program shares (spa's decompiled.hxx): XIZ, XIY, the SR but its flags, F' but its
	   flags (0: the boot leaves none), and XSP as the memory stack's pointer */
	xiz = ENTRY_XIZ;
	xiy = ENTRY_XIY;
	sr_rest = ENTRY_SR & ~0xD7u;
	f_alt_rest = 0;
	memory_sp = ENTRY_XSSP;
	ngp_game_entry(hand_over);
	spa_stop(SPA_STOP_UNREACHABLE, 0);    /* the program's first function came back */
}
