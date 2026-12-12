/* spa-gg: the ROM's board under spa's decompiled C (src/board.h, plan stage 5).

   What spa writes to its video chip is kept as it is in the cartridge's RAM, bank 1, for the port's drawing to turn
   into the Game Gear's (the video layer, to come); the TMP95C061's registers and the I/O read 0 and take no write,
   the waits are the Game Gear's VBlank and spa's interrupts are not taken yet. The test ROM's board
   (src/spa_test/board.c) is spa's runtime as it comes. */
#include "ngp/game.h"
#include "board.h"

#define TARGET_GG
#include "SMSlib.h"

/* ---- the bus ---- */

uint8_t board_read8(uint32_t address)
{
	uint8_t value;

	if (address - 0x8000UL < 0x4000UL)
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		value = SLOT2[(uint16_t)address - 0x8000];
		SMS_enableSRAMBank(WORK_RAM_BANK);
		return value;
	}
	return 0;
}

void board_write8(uint32_t address, uint8_t data)
{
	if (address - 0x8000UL < 0x4000UL)
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		SLOT2[(uint16_t)address - 0x8000] = data;
		SMS_enableSRAMBank(WORK_RAM_BANK);
	}
}

/* the TMP95C061's control registers (its DMA's): none taken yet */
void ngp_control_write16(unsigned number, uint32_t value)
{
	(void)number;
	(void)value;
}

/* ---- the time and the interrupts (the video layer's, to come) ---- */

/* a frame's wait: the Game Gear's VBlank (spa's interrupts, the K2GE's VBlank first, to come) */
void ngp_frame_wait(void)
{
	SMS_waitForVBlank();
}

void ngp_halt(void)
{
	SMS_waitForVBlank();
}

/* the points where spa's runtime checks the interrupts: the Game Gear takes its own */
void ngp_ei(unsigned level)
{
	(void)level;
}

void ngp_check(void)
{
}

void ngp_reti(void)
{
}

void ngp_sr_written(void)
{
}

/* a system call (SWI): the BIOS's, none taken yet */
void ngp_swi(unsigned number, uint32_t next)
{
	(void)number;
	(void)next;
}

/* the flash: the ROM as it is, its commands lost (the save, to come) */
uint8_t board_flash_read(uint32_t offset, uint8_t *byte) __banked
{
	(void)offset;
	(void)byte;
	return 0;
}

void board_flash_write(uint32_t offset, uint8_t data) __banked
{
	(void)offset;
	(void)data;
}
