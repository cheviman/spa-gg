/* spa-gg: spa's ROM at spa's addresses (tools/pack_spa_rom.py carries the banks the objects read). A read maps the
   bank in slot 2 and leaves it there: every routine that reads a bank maps its own first (collision.c, level.c,
   anim.c), and the frame interrupt gives back the bank it found. On the PC the banks are arrays; a read of a bank
   the build does not carry stops the check (spa_rom_missing). */
#include "spa_rom.h"
#include "spa_rom_map.h"

#ifdef __SDCC
#define TARGET_GG
#include "SMSlib.h"

uint8_t spa_rom8(uint32_t address)
{
	SMS_mapROMBank(spa_bank_gg[(uint8_t)(address >> 14) - 0x80]);
	return *(const uint8_t *)(0x8000 | ((uint16_t)address & 0x3FFF));
}
#else
#include <stdio.h>
#include <stdlib.h>

uint8_t spa_rom8(uint32_t address)
{
	const unsigned char *bank = address >= 0x200000UL && address < 0x400000UL
	                            ? spa_bank_data[(address >> 14) - 0x80] : NULL;
	if (!bank)
	{
		fprintf(stderr, "spa_rom: %06lX is in no bank the build carries\n", (unsigned long)address);
		exit(3);
	}
	return bank[address & 0x3FFF];
}
#endif

uint16_t spa_rom16(uint32_t address)
{
	return spa_rom8(address) | (uint16_t)spa_rom8(address + 1) << 8;
}

uint32_t spa_rom32(uint32_t address)
{
	return spa_rom16(address) | (uint32_t)spa_rom16(address + 2) << 16;
}
