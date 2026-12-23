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
   - Anything else (the TMP95C061's registers, the I/O, the K2GE's space) is the board's (src/spa/board.h).
   TO IMPROVE (plan stage 5): two mapper writes on every read of the ROM.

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
/* 'size' bytes of the BIOS's tables at address, when one table has them all: their place, else 0 */
static const uint8_t *bios_bytes(uint32_t address, uint8_t size)
{
	static const ngp_code_table *last;      /* the table the last read found, and its bytes (a product of longs
	                                           costs SDCC's long multiply) */
	static uint32_t last_bytes;
	static uint8_t last_page;               /* the last table's 64K page and its place and bytes in it, when it is
	                                           all in one (the check in 16 bits) */
	static uint16_t last_low, last_short;
	const ngp_code_table *table = ngp_code_tables;
	uint8_t index;
	uint32_t bytes;

	if (last_page && (uint8_t)(address >> 16) == last_page && last_short >= size
	    && (uint16_t)address - last_low <= last_short - size)
		return (const uint8_t *)last->values + ((uint16_t)address - last_low);
	if (last && last_bytes >= size && address - last->address <= last_bytes - size)
		return (const uint8_t *)last->values + (uint16_t)(address - last->address);
	for (index = 0; index < ngp_code_table_count; index++, table++)
		if ((bytes = (uint32_t)table->size * table->count) >= size && address - table->address <= bytes - size)
		{
			last = table;
			last_bytes = bytes;
			last_page = 0;
			if (bytes <= 0xFFFFu && (uint8_t)(table->address >> 16) == (uint8_t)((table->address + bytes - 1) >> 16))
			{
				last_page = (uint8_t)(table->address >> 16);
				last_low = (uint16_t)table->address;
				last_short = (uint16_t)bytes;
			}
			return (const uint8_t *)table->values + (uint16_t)(address - table->address);
		}
	return 0;
}

static uint8_t bios8(uint32_t address)
{
	const uint8_t *bytes = bios_bytes(address, 1);

	if (!bytes)
		spa_stop(SPA_STOP_BIOS, address);
	return *bytes;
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

/* spa's ROM at an address of 200000-3F7FFF (before the save area), 'size' bytes in one of its banks, the flash
   reading: the bank paged in slot 2 (the work RAM out: SMS_enableSRAMBank puts it back) and the bytes' place there;
   else 0, for read_far (the mirror at 800000, the save area, the BIOS, the board). In bytes, as SDCC's tests and
   shifts of a long cost several times a byte's (plan stage 5: the ROM's reads were a third of the game's time) */
static const uint8_t *rom_paged(uint32_t address, uint8_t size)
{
	uint8_t high = (uint8_t)(address >> 16), middle = (uint8_t)((uint16_t)address >> 8);
	uint16_t offset = (uint16_t)address & 0x3FFF;

	if ((uint8_t)(high - 0x20u) >= 0x20u || (high == 0x3Fu && middle >= 0x80u) || offset > 0x4000u - size
	    || !board_flash_reading)
		return 0;
	SMS_disableSRAM();
	SMS_mapROMBank(spa_bank_gg[(uint8_t)((uint8_t)(high << 2) | (middle >> 6)) - 0x80u]);
	return SLOT2 + offset;
}

/* (spa's references, ref.h's ref_read8/16/32, come to data8, data16 and data32 too: its work RAM is read here) */
#define IN_WORK_RAM(address, size) ((uint8_t)((address) >> 16) == 0 \
                                    && (uint16_t)(address) - 0x4000u <= 0x4000u - (size))

static uint32_t data8_c(uint32_t address)
{
	const uint8_t *paged;
	uint8_t value;

	if (IN_WORK_RAM(address, 1))
		return SLOT2[(uint16_t)address - 0x4000];
	paged = rom_paged(address, 1);
	if (!paged)
		return read_far(address & 0xFFFFFFUL);
	value = *paged;
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return value;
}

static uint32_t data16_c(uint32_t address)
{
	const uint8_t *paged;
	uint16_t value;

	if (IN_WORK_RAM(address, 2))
		return *(const uint16_t *)(SLOT2 + ((uint16_t)address - 0x4000));
	paged = rom_paged(address, 2);
	if (!paged)
	{
		if ((uint8_t)(address >> 16) == 0xFFu && (paged = bios_bytes(address & 0xFFFFFFUL, 2)))  /* the BIOS's tables */
			return *(const uint16_t *)paged;
		return data8(address) | (uint16_t)data8(address + 1) << 8;
	}
	value = *(const uint16_t *)paged;
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return value;
}

static uint32_t data32_c(uint32_t address)
{
	const uint8_t *paged;
	uint32_t value;

	if (IN_WORK_RAM(address, 4))
		return *(const uint32_t *)(SLOT2 + ((uint16_t)address - 0x4000));
	paged = rom_paged(address, 4);
	if (!paged)
	{
		if ((uint8_t)(address >> 16) == 0xFFu && (paged = bios_bytes(address & 0xFFFFFFUL, 4)))
			return *(const uint32_t *)paged;
		return data16(address) | data16(address + 2) << 16;
	}
	value = *(const uint32_t *)paged;
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return value;
}


/* a sprite layout of spa's (a word, its pieces' count, and 4 bytes a piece) for spa_sprites.c's copy_sprites, in
   assembly: HL its offset in its 64 KB of the ROM, A those's first bank in spa_bank_gg, DE where its pieces go (not in
   slot 2). The count comes back in BC, and the pieces copied for 1 to 48 of them; BC FF00 when they are not all in one
   bank, or the flash is not reading */
void gg_rom_layout(void) __naked
{
	__asm
	ld	c, a
	ld	a, (_board_flash_reading)
	or	a, a
	jr	z, 3$
	ld	a, h
	rlca
	rlca
	and	a, #0x03
	add	a, c
	ld	c, a
	ld	b, #0
	push	hl
	ld	hl, #_spa_bank_gg
	add	hl, bc
	xor	a, a
	ld	(_SRAM_bank_to_be_mapped_on_slot2), a
	ld	a, (hl)
	ld	(_ROM_bank_to_be_mapped_on_slot2), a
	pop	hl
	ld	a, h
	and	a, #0x3F
	or	a, #0x80
	ld	h, a
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	inc	hl
	ld	a, b
	or	a, a
	jr	nz, 2$
	ld	a, c
	dec	a
	cp	a, #48
	jr	nc, 2$
	ld	a, c
	add	a, a
	add	a, a
	push	bc
	ld	c, a
	add	a, l
	ld	a, h
	adc	a, #0
	cp	a, #0xC0
	jr	nc, 1$
	ldir
	pop	bc
	jr	2$
1$:
	pop	bc
	ld	bc, #0xFF00
2$:
	ld	a, #0x08
	ld	(_SRAM_bank_to_be_mapped_on_slot2), a
	ret
3$:
	ld	bc, #0xFF00
	ret
	__endasm;
}

/* data8, data16 and data32: spa's ROM in one of its banks, the flash reading, in assembly (the C above for the rest:
   the bank's end, the save area, the mirror, the BIOS, the board). The address comes in HL:DE (L its bits 16-23,
   SDCC's convention), the value goes back in HL:DE. ROM_FAST checks the address (spa's 200000-3F7FFF, `last` the
   largest offset in the bank that leaves the read in it) and pages the bank in slot 2: HL its place there */
#define ROM_FAST(slow, last) \
	__asm__("ld a, l"); __asm__("sub a, #0x20"); __asm__("cp a, #0x20"); __asm__("jr nc, " slow); \
	__asm__("ld c, a"); __asm__("cp a, #0x1F"); __asm__("jr nz, 1$"); __asm__("bit 7, d"); __asm__("jr nz, " slow); \
	__asm__("1$: ld a, d"); __asm__("and a, #0x3F"); __asm__("cp a, #0x3F"); __asm__("jr nz, 2$"); \
	__asm__("ld a, e"); __asm__("cp a, #" last); __asm__("jr nc, " slow); \
	__asm__("2$: ld a, (_board_flash_reading)"); __asm__("or a, a"); __asm__("jr z, " slow); \
	__asm__("ld a, d"); __asm__("rlca"); __asm__("rlca"); __asm__("and a, #0x03"); __asm__("sla c"); __asm__("sla c"); \
	__asm__("or a, c"); __asm__("ld c, a"); __asm__("ld b, #0"); __asm__("ld hl, #_spa_bank_gg"); __asm__("add hl, bc"); \
	__asm__("xor a, a"); __asm__("ld (_SRAM_bank_to_be_mapped_on_slot2), a"); \
	__asm__("ld a, (hl)"); __asm__("ld (_ROM_bank_to_be_mapped_on_slot2), a"); \
	__asm__("ld a, d"); __asm__("and a, #0x3F"); __asm__("or a, #0x80"); __asm__("ld h, a"); __asm__("ld l, e")
/* the work RAM back in slot 2 (SMS_enableSRAMBank(WORK_RAM_BANK)) */
#define WORK_RAM_BACK __asm__("ld a, #0x08"); __asm__("ld (_SRAM_bank_to_be_mapped_on_slot2), a")

uint32_t data8(uint32_t address) __naked
{
	ROM_FAST("3$", "0xFF");                 /* (3FFF to the C, as the others: it never leaves the bank) */
	__asm__("ld e, (hl)");
	__asm__("ld d, #0");
	WORK_RAM_BACK;
	__asm__("ld hl, #0");
	__asm__("ret");
	__asm__("3$: jp _data8_c");
}

uint32_t data16(uint32_t address) __naked
{
	ROM_FAST("3$", "0xFF");
	__asm__("ld e, (hl)");
	__asm__("inc hl");
	__asm__("ld d, (hl)");
	WORK_RAM_BACK;
	__asm__("ld hl, #0");
	__asm__("ret");
	__asm__("3$: jp _data16_c");
}

uint32_t data32(uint32_t address) __naked
{
	ROM_FAST("3$", "0xFD");
	__asm__("ld e, (hl)");
	__asm__("inc hl");
	__asm__("ld d, (hl)");
	__asm__("inc hl");
	__asm__("ld a, (hl)");
	__asm__("inc hl");
	__asm__("ld h, (hl)");
	__asm__("ld l, a");
	WORK_RAM_BACK;
	__asm__("ret");
	__asm__("3$: jp _data32_c");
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
	const uint8_t *paged;
	uint8_t i;

	if (size > COPY_SIZE)
		spa_stop(SPA_STOP_COPY_SIZE, address);
	if ((paged = rom_paged(address, (uint8_t)size)))      /* paged once (rom_paged's bytes: no long shift) */
	{
		memcpy(copy, paged, size);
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

/* the TMP95C061's bus (24 bits): the work RAM here, the rest as data8 (the ROM, then read_far); a word or a long
   whole in the work RAM or in a bank of the ROM in one read (IN_WORK_RAM, above) */
uint32_t ngp_read8(uint32_t address)
{
	if (IN_WORK_RAM(address, 1))
		return SLOT2[(uint16_t)address - 0x4000];
	return data8(address);
}

/* a write to spa's ROM is a command of its flash, the board's */
void ngp_write8(uint32_t address, uint32_t data)
{
	address &= 0xFFFFFFUL;
#ifdef SPA
	/* the playable ROM keeps the flash's save and the port's tables at 7100-7FFF (flash.c), where spa copies its
	   sound driver's program and data for the Z80, which nothing runs (board.c): those writes are lost */
	if ((uint16_t)address >= 0x7100u && address < 0x8000UL)
		return;
#endif
	if (address - 0x4000UL < 0x4000UL)
		SLOT2[(uint16_t)address - 0x4000] = (uint8_t)data;
	else if (address < 0x200000UL)
		board_write8(address, (uint8_t)data);
	else if (address < 0x400000UL)
		board_flash_write(address - 0x200000UL, (uint8_t)data);
}

/* from the ROM on (200000), data16's and data32's (the same reads: the ROM in a bank, else a byte at a time); below
   it a byte at a time, as a word across the work RAM's ends is */
uint32_t ngp_read16(uint32_t address)
{
	if (IN_WORK_RAM(address, 2))
		return *(const uint16_t *)(SLOT2 + ((uint16_t)address - 0x4000));
	if ((uint8_t)(address >> 16) >= 0x20u)
		return data16(address);
	return ngp_read8(address) | (uint16_t)ngp_read8(address + 1) << 8;
}

uint32_t ngp_read32(uint32_t address)
{
	if (IN_WORK_RAM(address, 4))
		return *(const uint32_t *)(SLOT2 + ((uint16_t)address - 0x4000));
	if ((uint8_t)(address >> 16) >= 0x20u)
		return data32(address);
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
