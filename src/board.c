/* spa-gg: the ROM's board under spa's decompiled C (src/board.h, plan stage 5).

   What spa writes to its video chip is kept as it is in the cartridge's RAM, bank 1, for the port's drawing to turn
   into the Game Gear's. The I/O (80-BF) is kept as spa last wrote it, from the dump spa's game starts from (src/
   spa_play.c), but for the pad (B0), which is the Game Gear's; the TMP95C061's registers read 0 and take no write.
   A wait is the port's frame (main.c's play_frame: the Game Gear's VBlank, the flush to VRAM, spa's VBlank interrupt,
   the next screen); of spa's interrupts only the K2GE's VBlank (INT4) is taken: the HBLANKs' raster (Timer0) has no
   Game Gear counterpart and the sound CPU's (INT5) comes with the sound (stage 9). The test ROM's board
   (src/spa_test/board.c) is spa's runtime as it comes. */
#include <string.h>
#include "ngp/game.h"
#include "board.h"

#define TARGET_GG
#include "SMSlib.h"

/* ---- the I/O and the pad ---- */

/* spa's I/O (80-BF) as it last wrote it */
static uint8_t io[64];

/* the pad's byte (B0) from the Game Gear's keys: the Pocket's up 01, down 02, left 04, right 08, A 10, B 20 and
   option 40; the Game Gear's 1 and 2 are A and B, START is option */
static uint8_t pad_read(void)
{
	const unsigned int keys = SMS_getKeysStatus();

	return (keys & PORT_A_KEY_UP ? 0x01 : 0) | (keys & PORT_A_KEY_DOWN ? 0x02 : 0)
	       | (keys & PORT_A_KEY_LEFT ? 0x04 : 0) | (keys & PORT_A_KEY_RIGHT ? 0x08 : 0)
	       | (keys & PORT_A_KEY_1 ? 0x10 : 0) | (keys & PORT_A_KEY_2 ? 0x20 : 0) | (keys & GG_KEY_START ? 0x40 : 0);
}

void board_start(const uint8_t *io_bytes)
{
	memcpy(io, io_bytes, sizeof(io));
}

/* ---- the bus ---- */

uint8_t board_read8(uint32_t address)
{
	uint8_t value;

	if (address - 0x80UL < 0x40UL)
		return address == 0xB0UL ? pad_read() : io[(uint8_t)address - 0x80];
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
	if (address - 0x80UL < 0x40UL)
		io[(uint8_t)address - 0x80] = data;
	else if (address - 0x8000UL < 0x4000UL)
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

/* ---- the time and the interrupts ---- */

#define VBLANK_VECTOR 0x2C              /* INT4's vector (the TMP95C061's), the K2GE's VBlank */
#define VBLANK_PRIORITY 4               /* its priority, INTE45's low bits as spa sets them (the hand-over's 54h) */

static uint8_t vblank_pending;          /* the VBlank came while spa's SR masked it */

/* spa's VBlank interrupt, as the CPU takes it (the test board's run_handler and take_interrupts for one source): when
   the SR's mask lets priority 4 through, the handler at the BIOS's vector runs with the mask at 5, the SR put back
   when it returns, and the registers the objects' routines share kept around it */
static void take_vblank(void)
{
	uint32_t saved, address;
	uint32_t kept[6];
	uint8_t index;

	if (!vblank_pending || ((sr_rest >> 12) & 7) > VBLANK_PRIORITY)
		return;
	vblank_pending = 0;
	saved = sr_rest;
	address = data32(0xFFFF00UL + VBLANK_VECTOR) & 0xFFFFFFUL;
	for (index = 0; index < ngp_game_scratch_count && index < 6; index++)
		kept[index] = *ngp_game_scratch[index];
	sr_rest = (sr_rest & 0x8FFFu) | ((uint32_t)(VBLANK_PRIORITY + 1) << 12);
	if (!ngp_game_call(address))
		spa_stop(SPA_STOP_HANDLER, address);
	for (index = 0; index < ngp_game_scratch_count && index < 6; index++)
		*ngp_game_scratch[index] = kept[index];
	sr_rest = saved;                    /* RETI */
}

/* the K2GE's VBlank, from the port's frame (main.c's play_frame, after the flush to VRAM) */
void board_vblank(void)
{
	vblank_pending = 1;
	take_vblank();
}

/* a frame's wait, and the HALT spa waits for an interrupt with: the port's frame */
void ngp_frame_wait(void)
{
	play_frame();
}

void ngp_halt(void)
{
	play_frame();
}

/* the points where spa's runtime checks the interrupts: a VBlank the SR held back is taken there */
void ngp_ei(unsigned level)
{
	(void)level;
	take_vblank();
}

void ngp_check(void)
{
	take_vblank();
}

void ngp_reti(void)
{
	take_vblank();
}

void ngp_sr_written(void)
{
	take_vblank();
}

/* a system call (SWI): the BIOS's, none taken yet */
void ngp_swi(unsigned number, uint32_t next)
{
	(void)number;
	(void)next;
}

/* the flash: the ROM as it is, its commands lost (the save, to come) */
uint8_t board_flash_reading = 1;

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
