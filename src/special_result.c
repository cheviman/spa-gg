/* spa-gg: the special stage's results (spa's SSRes_, special_stage_messages.c): the emerald's title or the stage's, the emeralds
   got so far, the rings' and the clear bonus counted into the score, the flower's continue. All of it is cells of the name table
   (tools/convert_special.py's sr_ data, out of the Pocket's screen); its rows come in by 2 cells a step instead of 18 pixels. */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "special_data.h"
#include "special_stage.h"
#include "game.h"
#include "sound.h"

#define ROM_BANK (*(volatile uint8_t *)0xFFFF)
#define WORDS(at) ((const uint16_t *)(at))
#define PAD_ANY (PORT_A_KEY_1 | PORT_A_KEY_2)
#define BLANK (*WORDS(SR_MAP))                  /* the screen's first cell: white */
#define NUMBER_X 11
#define EMERALD_ROW 7
#define EMERALD_X 4
#define CONTINUE_ROW 15
#define IN 10                                   /* the steps a row takes to come in */
#define SLIDE 40                                /* and all of them */

enum { TITLE, TITLE_2, EMERALDS, RING_ROW, CLEAR_ROW, TOTAL_ROW, STRIPS };
static const struct { uint8_t row, rows, left, step; } strips[STRIPS] =     /* left: from there; step: its first one */
	{ { 0, 3, 1, 0 }, { 3, 3, 0, 7 }, { EMERALD_ROW, 2, 1, 14 }, { 10, 1, 0, 26 }, { 11, 1, 0, 27 }, { 13, 1, 0, 29 } };

static uint8_t number[8];
static uint16_t cells[40];                      /* the emeralds' rows */
static uint16_t numbers[24];
static uint8_t shown[64];

/* 40 bytes at most, 16 cycles each: two strips fit in a VBLANK */
static void vram_out(uint16_t address, const void *from, uint8_t count) __naked
{
	(void)address; (void)from; (void)count;
	__asm
		; hl: the address, de: from; the count is on the stack, after the return address
		ld	a, l
		out	(0xBF), a
		ld	a, h
		or	a, #0x40            ; a write
		out	(0xBF), a
		pop	hl
		dec	sp
		pop	af                  ; a: count
		push	hl
		push	de
		add	a, a                ; an OUTI is 2 bytes: hl: so many before 1$
		ld	e, a
		ld	d, #0
		ld	hl, #1$
		or	a, a
		sbc	hl, de
		ex	(sp), hl            ; from; the first OUTI
		ld	c, #0xBE
		ret                         ; to that OUTI; the return address is under it
		outi                        ; 40 from here on
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi                        ; 30
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi                        ; 20
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi                        ; 10
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
	1$:
		ret
	__endasm;
}

/* a step is 2 VBLANKs */
static void wait_step(void)
{
	SMS_waitForVBlank();
	SMS_waitForVBlank();
}

#define CELL(row, x) (0x3800 + (((row) + 3) * 32 + 6 + (x)) * 2)

static const uint16_t *blank_row;               /* 20 white cells */

/* a strip so many cells from its place */
static void put_strip(const uint16_t *from, uint8_t row, uint8_t rows, uint8_t left, uint8_t off)
{
	const uint8_t width = (20 - off) * 2;
	for (; rows; rows--, row++, from += 20)
	{
		if (left)
		{
			vram_out(CELL(row, 0), from + off, width);
			vram_out(CELL(row, 20 - off), blank_row, off * 2);
		}
		else
		{
			vram_out(CELL(row, 0), blank_row, off * 2);
			vram_out(CELL(row, off), from, width);
		}
	}
}

/* 8 digits from column 11, with no 0s before; the hundreds in the sixth */
static void set_number(uint16_t *to, const uint8_t *digits)
{
	uint8_t n, seen = 0;
	for (n = 0; n < 8; n++)
	{
		if (digits[n] || n == 7)
			seen = 1;
		*to++ = seen ? WORDS(SR_DIGITS)[digits[n]] : BLANK;
	}
}

/* the same for a count of hundreds */
static void set_hundreds(uint16_t *to, uint8_t hundreds)
{
	number[5] = hundreds % 10;
	hundreds /= 10;
	number[4] = hundreds % 10;
	number[3] = hundreds / 10;
	set_number(to, number);
}

/* the three numbers, a step later: made first, sent in the VBLANK */
static void put_numbers(uint8_t rings, uint8_t clear)
{
	set_hundreds(numbers, rings);
	set_hundreds(numbers + 8, clear);
	set_number(numbers + 16, score_digits);
	wait_step();
	vram_out(CELL(10, NUMBER_X), numbers, 16);
	vram_out(CELL(11, NUMBER_X), numbers + 8, 16);
	vram_out(CELL(13, NUMBER_X), numbers + 16, 16);
}

/* the rest of a count into the score at once, 9 hundreds at a time at most */
static void add_hundreds(uint8_t hundreds)
{
	for (; hundreds > 9; hundreds -= 9)
		game_score(5, 9);
	game_score(5, hundreds);
}

/* (special_stage.h) The tiles and a white screen; the strips come in; the counts go to the score, a part a step or all with a button; the
   continue, if there is one; to black */
void special_result(uint8_t flags, uint8_t emeralds, uint8_t tails) __banked
{
	const uint8_t bank = ROM_BANK;
	const uint16_t *at;
	uint8_t n, k, off, left, clear, count, sound = 2;
	uint8_t *colour;

	SMS_displayOff();
	ROM_BANK = SS_SIDE_BANK;
	SMS_loadTiles((void *)SR_TILES_2, SR_TILES_COUNT, SR_TILES_2_COUNT * 32);
	ROM_BANK = SS_LEVEL_BANK;
	SMS_loadTiles((void *)SR_TILES, 0, SR_TILES_COUNT * 32);
	GG_loadBGPalette((void *)SR_LINES);
	GG_loadSpritePalette((void *)(SR_LINES + 32));
	blank_row = WORDS(SR_MAP) + 9 * 20;
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(0);
	SMS_initSprites();
	SMS_copySpritestoSAT();
	for (n = 0; n < 18; n++)
		vram_out(CELL(n, 0), blank_row, 40);
	memset(number, 0, sizeof number);
	memcpy(cells, WORDS(SR_MAP) + EMERALD_ROW * 20, 80);
	for (n = 0; n < 6; n++, emeralds >>= 1)
		if (!(emeralds & 1))
		{
			k = EMERALD_X + n * 2;
			cells[k] = cells[k + 1] = cells[k + 20] = cells[k + 21] = BLANK;
		}
	left = special_rings;
	clear = flags & SPECIAL_CLEARED ? 200 : 0;
	count = left < 100 ? 1 : left < 250 ? 2 : 3;
	sound_song = 0x24;
	SMS_waitForVBlank();
	SMS_displayOn();

	for (k = 0; k < SLIDE; k++)
	{
		wait_step();
		for (n = 0; n < STRIPS; n++)
		{
			off = k - strips[n].step;
			if (off >= IN)
				continue;
			off = (IN - 1 - off) * 2;
			at = WORDS(SR_MAP) + (uint16_t)strips[n].row * 20;
			if (n == EMERALDS)
				at = cells;
			else if (n <= TITLE_2 && !(flags & SPECIAL_CLEARED))
			{
				if (n == TITLE)
					continue;
				at = WORDS(SR_FAILED);
				put_strip(at, 2, 3, 1, off);    /* (from the left, and a row higher) */
				continue;
			}
			else if (n == TITLE && tails)
				at = WORDS(SR_TAILS);
			put_strip(at, strips[n].row, strips[n].rows, strips[n].left, off);
		}
	}
	put_numbers(left, clear);
	for (n = 60; n; n--)
		wait_step();
	while (left || clear)
	{
		if ((uint8_t)SMS_getKeysStatus() & PAD_ANY)
		{
			add_hundreds(left);
			add_hundreds(clear);
			left = clear = 0;
		}
		if (left)
		{
			k = left < count ? left : count;
			left -= k;
			game_score(5, k);
		}
		if (clear)
		{
			clear -= 2;
			game_score(5, 2);
		}
		if (++sound == 3)                       /* TallySnd_Main */
		{
			sound = 0;
			OBJECT_SOUND(0xA8);
		}
		put_numbers(left, clear);
	}
	OBJECT_SOUND(0xA6);
	for (n = 45; n; n--)
		wait_step();
	if (flags & SPECIAL_CONTINUE)
	{
		OBJECT_SOUND(0xC6);
		for (n = 0; n < 120; n++)
		{
			wait_step();
			k = n % 30;
			if (!k || k == 15)
				vram_out(CELL(CONTINUE_ROW, 0), k ? blank_row : WORDS(SR_CONTINUE), 40);
		}
	}
	else
		for (n = 10; n; n--)
			wait_step();
	sound_song = SOUND_NO_SONG;
	memcpy(shown, (const void *)SR_LINES, 64);
	for (k = 0; k < 8; k++)
	{
		for (n = 64, colour = shown; n; n--, colour++)
		{
			if (*colour & 0x0F)
				*colour -= *colour & 0x0E ? 2 : 1;
			if (*colour & 0xF0)
				*colour -= *colour & 0xE0 ? 0x20 : 0x10;
		}
		wait_step();
		GG_loadBGPalette(shown);
		GG_loadSpritePalette(shown + 32);
	}
	SMS_displayOff();
	ROM_BANK = bank;
}
