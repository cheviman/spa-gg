/* spa-gg: the playable ROM's flash cartridge (tools/build.py --spa), the test ROM's (src/spa_test/flash.c: MAME's
   flash_w as spa's runtime has it, for spa's one chip, Toshiba 98, device 2F, 2 MB) with the save kept where it lasts:
   the cartridge's battery RAM, bank 0, at spa's 7400-7FFF (the Z80's RAM, which nothing runs while the sound is the
   board's answers, board.c; layer.c's ngp_write8 keeps spa's copies of the sound driver out of it). spa writes the
   same data to its two blocks, SaveBlock1 (3F8000) and SaveBlock2 (3FA000), one after the other and checks each
   right after it: both are these 3 KB. The rest of the save area is the ROM's; a program or an erase outside them
   is lost. The layer reads the cartridge through board_flash_read first and writes it through board_flash_write
   (src/layer.c), with the work RAM paged in slot 2. */
#include <stdint.h>
#include "board.h"

uint8_t gg_cartridge_rom8(uint32_t offset);   /* the ROM's byte (src/layer.c) */

#define SAVE_FIRST 0x1F8000ul                   /* SaveBlock1's offset in the cartridge, SaveBlock2's 2000h later */
#define SAVE_BLOCK 0x0C00u                      /* what spa writes of a block (12 pages of 256 bytes) */
#define KEPT (SLOT2 + 0x3400)                   /* spa's 7400h: the kept block */

/* The four places in a chip where the flash ID bytes live (MAME's flash_w overwrites these 16 bytes) */
static const uint32_t id_places[4] = { 0x000000ul, 0x07C000ul, 0x0FC000ul, 0x1FC000ul };

/* MAME's ngp.cpp, lines 122-133: the flash chip's command states */
enum
{
	NGP_FLASH_READ,                 /* xxxx F0 or 5555 AA 2AAA 55 5555 F0 */
	NGP_FLASH_PROG1,
	NGP_FLASH_PROG2,
	NGP_FLASH_COMMAND,
	NGP_FLASH_ID_READ,              /* 5555 AA 2AAA 55 5555 90 */
	NGP_FLASH_AUTO_PROGRAM,         /* 5555 AA 2AAA 55 5555 A0 address data */
	NGP_FLASH_AUTO_CHIP_ERASE,      /* 5555 AA 2AAA 55 5555 80 5555 AA 2AAA 55 5555 10 (never entered) */
	NGP_FLASH_AUTO_BLOCK_ERASE,     /* 5555 AA 2AAA 55 5555 80 5555 AA 2AAA 55 block_address 30 */
	NGP_FLASH_BLOCK_PROTECT         /* 5555 AA 2AAA 55 5555 9A 5555 AA 2AAA 55 5555 9A */
};

/* Whether the chip reads as the ROM outside the save area (board.h): in its reading state, the ID bytes put back */
uint8_t board_flash_reading = 1;

/* The chip's state, command, ID bytes, and whether flash_start has run */
static uint8_t state;
static uint8_t command;
static uint8_t org_data[16];
static uint8_t id_data[16];
static uint8_t started;

/* The index of a chip's offset among its 16 ID bytes, or -1. The four places are multiples of 0x4000, so an
   offset whose bits 2-13 are not all 0 is none of them: a quick answer for every read of the cartridge */
static int id_index(uint32_t o)
{
	int i;

	if (o & 0x3FFCul)
		return -1;
	for (i = 0; i < 16; i++)
	{
		if (o == id_places[i >> 2] + (i & 3))
			return i;
	}
	return -1;
}

/* The place of that offset in the kept block (either save block's), or 0 */
static uint8_t *kept_byte(uint32_t offset)
{
	const uint32_t inside = offset - SAVE_FIRST;

	if (inside < 0x2000ul + SAVE_BLOCK && (uint16_t)inside % 0x2000u < SAVE_BLOCK)
		return KEPT + (uint16_t)inside % 0x2000u;
	return 0;
}

/* The block bounds for the device's erase command, as MAME's flash_w computes them (device 0x2F) */
static void erase_bounds(uint32_t o, uint32_t *start, uint32_t *size)
{
	if (o < 0x1F0000ul)
		*start = o & 0x1F0000ul;
	else
	{
		if (o & 0x8000ul)
		{
			if (o & 0x4000ul)
			{
				*start = o & 0x1FC000ul;
				*size = 0x4000ul;
			}
			else
			{
				*start = o & 0x1FE000ul;
				*size = 0x2000ul;
			}
		}
		else
		{
			*start = o & 0x1F8000ul;
			*size = 0x8000ul;
		}
	}
}

/* MAME's block erase (flash_w's memset of FF) on what the board keeps: the ID bytes and the kept save bytes */
static void erase_block(uint32_t start, uint32_t size)
{
	const uint32_t block_start = start;
	const uint32_t block_end = start + size;
	int i;

	/* MAME's erase sets the ID bytes in the block to FF; they read so until the chip returns to reading, when
	   they are put back */
	for (i = 0; i < 16; i++)
	{
		uint32_t o = id_places[i >> 2] + (i & 3);

		if (o >= start && o - start < size)
			id_data[i] = 0xFF;
	}

	/* the kept block reads FF when the erase takes either save block */
	if (block_start <= SAVE_FIRST + 0x2000ul && block_end > SAVE_FIRST)
	{
		uint16_t i;

		for (i = 0; i < SAVE_BLOCK; i++)
			KEPT[i] = 0xFF;
	}
}

/* MAME's flash_w: the command sequence, the program, the erase, and the ID bytes (chip 0, device 0x2F) */
static void flash_write(uint32_t o, uint8_t data)
{
	switch (state)
	{
	case NGP_FLASH_READ:
		if (o == 0x5555ul && data == 0xAA)
			state = NGP_FLASH_PROG1;
		command = 0;
		break;
	case NGP_FLASH_PROG1:
		if (o == 0x2AAAul && data == 0x55)
			state = NGP_FLASH_PROG2;
		else
			state = NGP_FLASH_READ;
		break;
	case NGP_FLASH_PROG2:
		if (data == 0x30)
		{
			if (command == 0x80)
			{
				uint32_t size = 0x10000ul;
				uint32_t start = 0;

				state = NGP_FLASH_AUTO_BLOCK_ERASE;
				erase_bounds(o, &start, &size);
				erase_block(start, size);
			}
			else
				state = NGP_FLASH_READ;
		}
		else if (o == 0x5555ul)
		{
			switch (data)
			{
			case 0x80:
				command = 0x80;
				state = NGP_FLASH_COMMAND;
				break;
			case 0x90:
			{
				int i;

				for (i = 0; i < 16; i++)
				{
					id_data[i] = (i & 3) == 0 ? 0x98
						: (i & 3) == 1 ? 0x2F
						: (i & 3) == 2 ? 0x02
						: 0x80;
				}
				state = NGP_FLASH_ID_READ;
				break;
			}
			case 0x9A:
				if (command == 0x9A)
					state = NGP_FLASH_BLOCK_PROTECT;
				else
				{
					command = 0x9A;
					state = NGP_FLASH_COMMAND;
				}
				break;
			case 0xA0:
				state = NGP_FLASH_AUTO_PROGRAM;
				break;
			case 0xF0:
			default:
				state = NGP_FLASH_READ;
				break;
			}
		}
		else
			state = NGP_FLASH_READ;
		break;
	case NGP_FLASH_COMMAND:
		if (o == 0x5555ul && data == 0xAA)
			state = NGP_FLASH_PROG1;
		else
			state = NGP_FLASH_READ;
		break;
	case NGP_FLASH_ID_READ:
		if (o == 0x5555ul && data == 0xAA)
			state = NGP_FLASH_PROG1;
		else
			state = NGP_FLASH_READ;
		command = 0;
		break;
	case NGP_FLASH_AUTO_PROGRAM:
	{
		int idx = id_index(o);

		if (idx >= 0)
			id_data[idx] &= data;
		else
		{
			uint8_t *p = kept_byte(o);

			if (p)
				*p &= data;
		}
		state = NGP_FLASH_READ;
		break;
	}
	case NGP_FLASH_AUTO_CHIP_ERASE:
		state = NGP_FLASH_READ;
		break;
	case NGP_FLASH_AUTO_BLOCK_ERASE:
		state = NGP_FLASH_READ;
		break;
	case NGP_FLASH_BLOCK_PROTECT:
		state = NGP_FLASH_READ;
		break;
	}

	if (state == NGP_FLASH_READ)
	{
		int i;

		for (i = 0; i < 16; i++)
			id_data[i] = org_data[i];
		command = 0;
	}
	board_flash_reading = state == NGP_FLASH_READ;
}

/* Reads the ID bytes from the ROM and puts the chip in reading; the kept block is the battery RAM's as it is */
void flash_start(void) __banked
{
	int i;

	for (i = 0; i < 16; i++)
	{
		org_data[i] = gg_cartridge_rom8(id_places[i >> 2] + (i & 3));
		id_data[i] = org_data[i];
	}
	state = NGP_FLASH_READ;
	command = 0;
	started = 1;
}

/* Reads the cartridge: the ID bytes in reading mode, else a kept save byte, else 0 for no answer */
uint8_t board_flash_read(uint32_t offset, uint8_t *byte) __banked
{
	int idx;
	uint8_t *p;

	if (!started)                         /* (the ID bytes are not read until flash_start) */
		return 0;
	idx = id_index(offset);
	if (idx >= 0)
	{
		*byte = id_data[idx];
		return 1;
	}
	p = kept_byte(offset);
	if (p)
	{
		*byte = *p;
		return 1;
	}
	return 0;
}

/* Writes the cartridge: the command sequence, the program, and the erase, for offsets below 0x200000 */
void board_flash_write(uint32_t offset, uint8_t data) __banked
{
	if (offset >= 0x200000ul)
		return;
	if (!started)
		flash_start();
	flash_write(offset & 0x1FFFFFul, data);
}
