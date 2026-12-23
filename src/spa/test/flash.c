/* spa-gg: the test ROM's flash cartridge, MAME's flash_w as spa's runtime has it (ngp/runtime machine.c: id_places,
   id_index, erase_bounds, erase_block, flash_write, the ID read), for spa's one chip (Toshiba 98, device 2F, 2 MB).
   The board keeps only the parts of the save area the program writes in the frames checked (SPA_TEST_SAVE_KEPT,
   tools/make_spa_test.py: SaveBlock1 and SaveBlock2's 3 KB each), in the Game Gear's RAM; the rest of the save area
   is the ROM's (all FF there). A program or an erase that would change a byte the board does not keep stops the
   run (SPA_STOP_FLASH), so nothing goes wrong unseen. The layer reads the cartridge through board_flash_read first
   and writes it through board_flash_write (src/spa/layer.c). It has a code bank of its own (tools/build.py), its
   tables with it. First draft by the local worker, reviewed. */
#include <stdint.h>
#include "board.h"
#include "spa_test.h"
#include "spa_test_data.h"

uint8_t gg_cartridge_rom8(uint32_t offset);   /* the ROM's byte (src/spa/layer.c) */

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

/* The parts of the save area the board keeps, from spa_test_data.h */
static const struct { uint32_t first; uint16_t size; } kept_parts[SPA_TEST_SAVE_PARTS] = SPA_TEST_SAVE_KEPT;

/* The kept parts one after the other, all 0xFF until flash_start */
static uint8_t kept[SPA_TEST_SAVE_BYTES];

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

/* The place of that offset in kept[], or 0 if no part has it */
static uint8_t *kept_byte(uint32_t offset)
{
	int i;
	uint32_t acc = 0;

	for (i = 0; i < SPA_TEST_SAVE_PARTS; i++)
	{
		if (offset >= kept_parts[i].first && offset - kept_parts[i].first < kept_parts[i].size)
			return &kept[acc + (offset - kept_parts[i].first)];
		acc += kept_parts[i].size;
	}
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

	/* The kept bytes that lie in the block read FF */
	{
		uint32_t lo = block_start > SPA_TEST_SAVE_FIRST ? block_start : SPA_TEST_SAVE_FIRST;
		uint32_t hi = block_end < SPA_TEST_SAVE_LAST + 1ul ? block_end : SPA_TEST_SAVE_LAST + 1ul;

		if (lo < hi)
		{
			uint32_t o;

			for (o = lo; o < hi; o++)
			{
				uint8_t *p = kept_byte(o);

				if (p)
					*p = 0xFF;
			}
		}
	}

	/* A block that reaches outside the save area the board keeps: MAME's flash would have changed bytes the board
	   does not keep, so the board stops */
	if (block_start < SPA_TEST_SAVE_FIRST || block_end > SPA_TEST_SAVE_LAST + 1ul)
		spa_stop(SPA_STOP_FLASH, 0x200000ul + start);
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
			else
			{
				const uint8_t current = gg_cartridge_rom8(o);

				if ((current & data) != current)
					spa_stop(SPA_STOP_FLASH, 0x200000ul + o);
			}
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

/* Fills kept[] with 0xFF, reads the ID bytes from the ROM, and puts the chip in reading (spa_test_start) */
void flash_start(void) __banked
{
	int i;

	for (i = 0; i < SPA_TEST_SAVE_BYTES; i++)
		kept[i] = 0xFF;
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

	if (!started)                         /* (kept[] is not the save's until flash_start) */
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