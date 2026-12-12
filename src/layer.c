/* spa-gg: the layer under spa's decompiled C (ngp/game.h), the Game Gear's way (plan stage 5).

   spa's memories, by spa's addresses:
   - The work RAM, 004000-007FFF (with the system's area at 6Fxx and the sound CPU's RAM at 7000), is the
     cartridge's RAM, bank 0, in slot 2 (the Sega mapper's FFFC bit 3): byte for byte spa's, at 0x8000 + (address -
     0x4000). It stays paged in while spa's C runs; whatever pages slot 2 to something else puts it back.
   - The K2GE's space, 008000-00BFFF (its registers, the sprites, the palettes, the tiles), is the cartridge's RAM,
     bank 1: what spa writes to its video chip is kept there as it is, for the port's drawing to turn into the Game
     Gear's (the video layer, to come).
   - The cartridge's ROM, 200000-3FFFFF, is spa's ROM in the Game Gear's banks (tools/pack_spa_rom.py, spa_bank_gg):
     a read pages the bank in slot 2, reads, and puts the RAM back. A struct read through a pointer (program.h's
     macros over data_at) is copied to a buffer of the system's RAM, so that no pointer into the ROM is left while
     spa's RAM is written (an expression may take both).
   - Anything else (the TMP95C061's registers, the BIOS) reads 0 and takes no write, for now.
   TO IMPROVE (plan stage 5): two mapper writes on every read of the ROM, and the copies.

   The object loop: call_code runs the routine at an address (tools/extract_spa_objects.py's ngp_game_call) under a
   setjmp, and an object's end (ngp_object_end) comes back out of it, as spa's runtime does. */
#include <setjmp.h>
#include <string.h>
#include "ngp/game.h"
#include "spa_rom_map.h"

#define TARGET_GG
#include "SMSlib.h"

static void stop(void);

/* the cartridge's RAM in slot 2 */
#define SLOT2 ((uint8_t *)0x8000)
#define WORK_RAM_BANK 0                 /* spa's 004000-007FFF */
#define VIDEO_BANK 1                    /* spa's 008000-00BFFF */

/* ---- the work RAM ---- */

/* spa's work RAM: the byte at spa's address in the cartridge's RAM (paged in while spa's C runs). An address
   outside it gives a scratch byte, as spa's runtime's ngp_ram_outside */
uint8_t *ram_at(uint32_t address)
{
	static uint8_t outside;

	if (address - 0x4000UL < 0x4000UL)
		return SLOT2 + ((uint16_t)address - 0x4000);
	outside = 0;
	return &outside;
}

/* ---- the ROM ---- */

/* spa's ROM byte, the work RAM paged back after it */
static uint8_t rom8(uint32_t address)
{
	uint8_t value;

	SMS_disableSRAM();
	SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
	value = SLOT2[(uint16_t)address & 0x3FFF];
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return value;
}

uint32_t data8(uint32_t address)
{
	return rom8(address);
}

uint32_t data16(uint32_t address)
{
	return rom8(address) | (uint16_t)rom8(address + 1) << 8;
}

uint32_t data32(uint32_t address)
{
	return data16(address) | data16(address + 2) << 16;
}

/* A struct of spa's ROM by its address (program.h's macros, tools/extract_spa_objects.py): copied to one of COPIES
   buffers in turn (an expression may hold a few). COPY_SIZE is the largest but one of program.h's ROM structs
   (LevelHdr, 34 bytes); the largest, SaveBlock (3,040 bytes), is spa's flash, the save's, which the port keeps
   elsewhere (to come): reading it stops */
#define COPIES 4
#define COPY_SIZE 34
const void *data_copy(uint32_t address, uint16_t size)
{
	static uint8_t copies[COPIES][COPY_SIZE];
	static uint8_t next;
	uint8_t *copy = copies[next++ & (COPIES - 1)];
	uint16_t offset = (uint16_t)address & 0x3FFF;
	uint8_t i;

	if (size > COPY_SIZE)
		stop();
	if (offset + size <= 0x4000)            /* in one bank: paged once */
	{
		SMS_disableSRAM();
		SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
		memcpy(copy, SLOT2 + offset, size);
		SMS_enableSRAMBank(WORK_RAM_BANK);
	}
	else
		for (i = 0; i < size; i++)
			copy[i] = rom8(address + i);
	return copy;
}

/* spa's data_at, for anything but program.h's macros (none in the C today): the struct's copy, as large as any */
const uint8_t *data_at(uint32_t address)
{
	return data_copy(address, COPY_SIZE);
}

/* ---- the bus ---- */

uint32_t ngp_read8(uint32_t address)
{
	uint8_t value;

	if (address - 0x4000UL < 0x4000UL)
		return SLOT2[(uint16_t)address - 0x4000];
	if (address - 0x8000UL < 0x4000UL)
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		value = SLOT2[(uint16_t)address - 0x8000];
		SMS_enableSRAMBank(WORK_RAM_BANK);
		return value;
	}
	if (address - 0x200000UL < 0x200000UL)
		return rom8(address);
	return 0;
}

void ngp_write8(uint32_t address, uint32_t data)
{
	if (address - 0x4000UL < 0x4000UL)
		SLOT2[(uint16_t)address - 0x4000] = (uint8_t)data;
	else if (address - 0x8000UL < 0x4000UL)
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		SLOT2[(uint16_t)address - 0x8000] = (uint8_t)data;
		SMS_enableSRAMBank(WORK_RAM_BANK);
	}
}

uint32_t ngp_read16(uint32_t address)
{
	return ngp_read8(address) | (uint16_t)ngp_read8(address + 1) << 8;
}

uint32_t ngp_read32(uint32_t address)
{
	return ngp_read16(address) | ngp_read16(address + 2) << 16;
}

void ngp_write16(uint32_t address, uint32_t data)
{
	ngp_write8(address, (uint8_t)data);
	ngp_write8(address + 1, (uint8_t)(data >> 8));
}

void ngp_write32(uint32_t address, uint32_t data)
{
	ngp_write16(address, (uint16_t)data);
	ngp_write16(address + 2, (uint16_t)(data >> 16));
}

/* the TMP95C061's control registers (its DMA's): none taken yet */
void ngp_control_write16(unsigned number, uint32_t value)
{
	(void)number;
	(void)value;
}

/* where spa copies a piece of its code to the work RAM: the C has that code as functions; zeros at 'to', as
   spa's runtime leaves */
void ngp_code_copied(uint32_t to, uint32_t length)
{
	while (length--)
		*ram_at(to++) = 0;
}

/* ---- the object loop and the program's flow ---- */

static jmp_buf object_loop;
static uint8_t in_object;

/* the program stops where it left its path: the screen's border red, for good */
static void stop(void)
{
	GG_setBGPaletteColor(0, 0x00F);        /* the Game Gear's 12-bit colour: red */
	for (;;)
		;
}

void call_code(uint32_t address)
{
	if (in_object)
		stop();                             /* the object loop's call inside an object's routine */
	in_object = 1;
	if (!setjmp(object_loop))
		if (!ngp_game_call(address))
			stop();                         /* no routine starts at the address */
	in_object = 0;
}

void ngp_object_end(void)
{
	if (!in_object)
		stop();
	longjmp(object_loop, 1);
}

jmp_buf ngp_restart_point;
static uint8_t restart_marked;

void ngp_restart_marked(void)
{
	restart_marked = 1;
}

void ngp_restart(void)
{
	if (!restart_marked)
		stop();
	in_object = 0;
	longjmp(ngp_restart_point, 1);
}

void ngp_unknown_call(uint32_t address, uint32_t at)
{
	(void)address;
	(void)at;
	stop();
}

void ngp_invalid_jump(uint32_t address)
{
	(void)address;
	stop();
}

void ngp_unreachable(void)
{
	stop();
}

void ngp_power_off(void)
{
	stop();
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
