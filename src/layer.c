/* spa-gg: the layer under spa's decompiled C (ngp/game.h), the Game Gear's way (plan stage 5).

   spa's memories, by spa's addresses:
   - The work RAM, 004000-007FFF (with the system's area at 6Fxx and the sound CPU's RAM at 7000), is the
     cartridge's RAM, bank 0, in slot 2 (the Sega mapper's FFFC bit 3): byte for byte spa's, at 0x8000 + (address -
     0x4000). It stays paged in while spa's C runs; whatever pages slot 2 to something else puts it back.
   - The K2GE's space, 008000-00BFFF (its registers, the sprites, the palettes, the tiles), is the cartridge's RAM,
     bank 1: what spa writes to its video chip is kept there as it is, for the port's drawing to turn into the Game
     Gear's (the video layer, to come).
   - The cartridge's ROM, 200000-3FFFFF (and its mirror at 800000), is spa's ROM in the Game Gear's banks
     (tools/pack_spa_rom.py, spa_bank_gg): a read pages the bank in slot 2, reads, and puts the RAM back. A struct
     read through a pointer (program.h's macros over data_at) is copied to a buffer of the system's RAM, so that no
     pointer into the ROM is left while spa's RAM is written (an expression may take both).
   - The BIOS's space, FF0000-FFFFFF, is the BIOS's tables spa's table.c gives (ngp_code_tables: its vectors, its
     calls' table, ...); a read anywhere else there stops.
   - Anything else (the TMP95C061's registers, the I/O, the K2GE's space) is the board's (src/board.h).
   TO IMPROVE (plan stage 5): two mapper writes on every read of the ROM, and the copies.

   The object loop: call_code runs the routine at an address (tools/extract_spa_objects.py's ngp_game_call) under a
   setjmp, and an object's end (ngp_object_end) comes back out of it, as spa's runtime does. */
#include <setjmp.h>
#include <string.h>
#include "ngp/game.h"
#include "board.h"
#include "spa_rom_map.h"

#define TARGET_GG
#include "SMSlib.h"

/* ---- the work RAM ---- */

/* spa's work RAM is ngp/game.h's ram_at, a macro */

/* ---- the ROM ---- */

/* spa's ROM byte (200000-3FFFFF), the work RAM paged back after it */
static uint8_t rom8(uint32_t address)
{
	uint8_t value;

	SMS_disableSRAM();
	SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
	value = SLOT2[(uint16_t)address & 0x3FFF];
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return value;
}

/* the ROM's byte at an offset of the cartridge's space (the board's flash takes the ROM from here) */
uint8_t gg_cartridge_rom8(uint32_t offset)
{
	return rom8(0x200000UL + offset);
}

/* the cartridge's byte as spa's program reads it: the board's flash first (its ID bytes, the save it keeps), then
   the ROM; with the flash reading, nothing before the save area is the flash's */
#define SAVE_AREA 0x3F8000UL                    /* the flash's save area, the board's */
static uint8_t cartridge8(uint32_t address)
{
	uint8_t byte;

	if (address < SAVE_AREA && board_flash_reading)
		return rom8(address);
	if (board_flash_read(address - 0x200000UL, &byte))
		return byte;
	return rom8(address);
}

void gg_rom_copy(uint8_t bank, uint16_t offset, void *to, uint16_t size)
{
	SMS_disableSRAM();
	SMS_mapROMBank(bank);
	memcpy(to, SLOT2 + offset, size);
	SMS_enableSRAMBank(WORK_RAM_BANK);
}

/* the BIOS's byte at an address of FF0000-FFFFFF from spa's table.c's tables (the values' bytes are the BIOS's,
   the Z80 being little-endian as the TMP95C061); anywhere else spa's C stops */
static uint8_t bios8(uint32_t address)
{
	const ngp_code_table *table = ngp_code_tables;
	uint8_t index;

	for (index = 0; index < ngp_code_table_count; index++, table++)
		if (address - table->address < (uint32_t)table->size * table->count)
			return ((const uint8_t *)table->values)[(uint16_t)(address - table->address)];
	spa_stop(SPA_STOP_BIOS, address);
	return 0;
}

/* a byte of spa's ROM or of the BIOS's space, or the board's */
static uint8_t read_far(uint32_t address)
{
	if (address - 0x200000UL < 0x200000UL)
		return cartridge8(address);
	if (address - 0x800000UL < 0x200000UL)
		return cartridge8(address - 0x600000UL);
	if (address >= 0xFF0000UL)
		return bios8(address);
	return board_read8(address);
}

/* 'size' bytes of spa's ROM before the save area, in one of its banks, the flash reading: the bank paged in once
   (1 if so, the bytes at 'to') */
static uint8_t rom_span(uint32_t address, uint8_t size, void *to)
{
	if (address - 0x200000UL >= SAVE_AREA - 0x200000UL || ((uint16_t)address & 0x3FFF) > 0x4000 - size
	    || !board_flash_reading)
		return 0;
	SMS_disableSRAM();
	SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
	memcpy(to, SLOT2 + ((uint16_t)address & 0x3FFF), size);
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return 1;
}

uint32_t data8(uint32_t address)
{
	return read_far(address & 0xFFFFFFUL);
}

uint32_t data16(uint32_t address)
{
	uint16_t value;

	if (rom_span(address & 0xFFFFFFUL, 2, &value))
		return value;
	return data8(address) | (uint16_t)data8(address + 1) << 8;
}

uint32_t data32(uint32_t address)
{
	uint32_t value;

	if (rom_span(address & 0xFFFFFFUL, 4, &value))
		return value;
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
		spa_stop(SPA_STOP_COPY_SIZE, address);
	if (offset + size <= 0x4000 && address + size <= SAVE_AREA && board_flash_reading)   /* paged once */
	{
		SMS_disableSRAM();
		SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
		memcpy(copy, SLOT2 + offset, size);
		SMS_enableSRAMBank(WORK_RAM_BANK);
	}
	else
		for (i = 0; i < size; i++)
			copy[i] = cartridge8(address + i);
	return copy;
}

/* spa's data_at, for anything but program.h's macros (none in the C today): the struct's copy, as large as any */
const uint8_t *data_at(uint32_t address)
{
	return data_copy(address, COPY_SIZE);
}

/* ---- the bus ---- */

/* the TMP95C061's bus (24 bits): the work RAM here, the rest by read_far */
uint32_t ngp_read8(uint32_t address)
{
	address &= 0xFFFFFFUL;
	if (address - 0x4000UL < 0x4000UL)
		return SLOT2[(uint16_t)address - 0x4000];
	return read_far(address);
}

/* a write to spa's ROM is a command of its flash, the board's */
void ngp_write8(uint32_t address, uint32_t data)
{
	address &= 0xFFFFFFUL;
	if (address - 0x4000UL < 0x4000UL)
		SLOT2[(uint16_t)address - 0x4000] = (uint8_t)data;
	else if (address < 0x200000UL)
		board_write8(address, (uint8_t)data);
	else if (address < 0x400000UL)
		board_flash_write(address - 0x200000UL, (uint8_t)data);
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

/* where spa copies a piece of its code to the work RAM: the C has that code as functions; zeros at 'to', as
   spa's runtime leaves (its game.c's make_copy) */
void ngp_code_copied(uint32_t to, uint32_t length)
{
	to &= 0xFFFFFFUL;
	if (to < 0x4000UL || length == 0 || length > 0x3000UL || to - 0x4000UL > 0x3000UL - length)
		spa_stop(SPA_STOP_CODE_COPY, to);
	memset(SLOT2 + ((uint16_t)to - 0x4000), 0, (uint16_t)length);
}

/* ---- the object loop and the program's flow ---- */

volatile uint8_t spa_stopped;
volatile uint32_t spa_stopped_at;

/* the program stops: why and where kept for the test's runner, the screen's border red (green when the test
   passed), for good */
void spa_stop(uint8_t why, uint32_t address)
{
	spa_stopped_at = address;
	spa_stopped = why;
	GG_setBGPaletteColor(0, why == SPA_STOP_PASSED ? 0x0F0 : 0x00F);     /* the Game Gear's 12-bit colours */
	for (;;)
		;
}

static jmp_buf object_loop;
static uint8_t in_object;

/* the code bank in slot 1, as devkitSMS's banked calls keep it (crt0's get_bank and set_bank: the mapper's
   register, which the RAM under it mirrors) */
#define SLOT1_BANK (*(volatile uint8_t *)0xFFFE)

/* An object's end comes back here by longjmp, past the returns of the banked calls it was in, which would have put
   each caller's bank back: the bank the loop runs in is put back by hand */
void call_code(uint32_t address)
{
	static uint8_t loop_bank;

	if (in_object)
		spa_stop(SPA_STOP_NESTED_OBJECT, address);
	in_object = 1;
	loop_bank = SLOT1_BANK;
	if (!setjmp(object_loop))
	{
		if (!ngp_game_call(address))
			spa_stop(SPA_STOP_NO_ROUTINE, address);
	}
	else
		SLOT1_BANK = loop_bank;
	in_object = 0;
}

void ngp_object_end(void)
{
	if (!in_object)
		spa_stop(SPA_STOP_OBJECT_END, 0);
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
		spa_stop(SPA_STOP_RESTART, 0);
	in_object = 0;
	longjmp(ngp_restart_point, 1);
}

void ngp_unknown_call(uint32_t address, uint32_t at)
{
	(void)at;
	spa_stop(SPA_STOP_UNKNOWN_CALL, address);
}

void ngp_invalid_jump(uint32_t address)
{
	spa_stop(SPA_STOP_INVALID_JUMP, address);
}

void ngp_unreachable(void)
{
	spa_stop(SPA_STOP_UNREACHABLE, 0);
}

void ngp_power_off(void)
{
	spa_stop(SPA_STOP_POWER_OFF, 0);
}
