/* spa-gg: the ROM's board under spa's decompiled C (src/spa/board.h, plan stage 5).

   What spa writes to its video chip is kept as it is in the cartridge's RAM, bank 1, for the port's drawing to turn
   into the Game Gear's. The I/O (80-BF) is kept as spa last wrote it, from the dump spa's game starts from (src/
   spa_play.c), but for the pad (B0), which is the Game Gear's; the TMP95C061's registers read 0 and take no write.
   A wait is the port's frame (main.c's play_frame: the Game Gear's VBlank, the flush to VRAM, spa's VBlank interrupt,
   the next screen); of spa's interrupts only the K2GE's VBlank (INT4) is taken: the HBLANKs' raster (Timer0) has no
   Game Gear counterpart and the sound CPU's (INT5) comes with the sound (stage 9). The test ROM's board
   (src/spa/test/board.c) is spa's runtime as it comes. */
#include <string.h>
#include "ngp/game.h"
#include "board.h"
#include "screen.h"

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

/* ---- the sound CPU's answers ----
   Until the sound (plan stage 9) the board answers as spa's Z80 driver does, so that spa's waits for it end: a
   command (written at BC, then the NMI at BA) comes back at BC inverted and counts in the driver's count (7007), and
   the driver's timer ticks (70C3) once a frame */
#define Z80_TRIGGER_NMI 0xBAUL
#define Z80_COMM 0xBCUL
#define Z80_CMD_COUNT 0x7007UL
#define Z80_LAST_TIMER 0x70C3UL

void board_write8(uint32_t address, uint8_t data)
{
	if (address == Z80_TRIGGER_NMI)
	{
		io[Z80_COMM - 0x80] ^= 0xFF;
		RAM8(Z80_CMD_COUNT)++;
	}
	else if (address - 0x80UL < 0x40UL)
		io[(uint8_t)address - 0x80] = data;
	else if (address - 0x8000UL < 0x4000UL)
	{
		/* a change the screens' layer shows marks what it is (screen.c) */
		const uint16_t offset = (uint16_t)address - 0x8000;

		SMS_enableSRAMBank(VIDEO_BANK);
		if (SLOT2[offset] != data)
		{
			SLOT2[offset] = data;
			if (offset >= 0x2000)
			{
				screen_dirty |= SCREEN_TILES;
				screen_tile_dirty[(offset - 0x2000) >> 7] |= 1 << ((offset >> 4) & 7);
			}
			else if (offset >= 0x1000 || (offset >= 0x30 && offset < 0x36))
				screen_dirty |= SCREEN_MAPS;
			else if (offset >= 0x200 && offset < 0x400)
				screen_dirty |= SCREEN_PALETTES;
			else if ((offset >= 0x800 && offset < 0x900) || (offset >= 0xC00 && offset < 0xC40)
			         || offset == 0x20 || offset == 0x21)
				screen_dirty |= SCREEN_SPRITES;
		}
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
static uint32_t vblank_handler;         /* the BIOS's vector of it: read once (the layer's BIOS reads search tables) */

void board_start(const uint8_t *io_bytes)
{
	memcpy(io, io_bytes, sizeof(io));
	vblank_handler = data32(0xFFFF00UL + VBLANK_VECTOR) & 0xFFFFFFUL;
}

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
	address = vblank_handler;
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
	RAM8(Z80_LAST_TIMER)++;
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
