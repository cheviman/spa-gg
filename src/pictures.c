/* spa-gg: the screens out of the acts, whole pictures of spa's (tools/convert_pictures.py: a bank a set, its place in VRAM
   the level's and the objects'). They are put with the screen off; what then changes (the ring's steps, the title's hand and
   text, the options) goes by rows of the name table, in VBLANK. */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "pictures.h"
#include "pictures_data.h"
#include "game.h"
#include "sound.h"

extern const unsigned char picture_first_bank;
extern volatile unsigned char vblanks;

volatile unsigned char picture_shown;

#define SEGA 0
#define SPLASH 1                                /* ChevimanPorts */
#define TITLE 2
#define RING 3                                  /* and its steps' bank */
#define OPTIONS 5
#define CARDS 6
#define LINES ((const unsigned char *)0x8004)
#define MAPS ((const unsigned int *)0x8044)
#define PICTURE_CELLS (20 * 18)
#define FIRE (PORT_A_KEY_1 | PORT_A_KEY_2 | START)
#define START 0x80                              /* wait_frame's: the Game Gear's START */

__sfr __at 0x00 start_port;                     /* bit 7: START, 0 when it is held */
static unsigned char last_keys, pressed;
static unsigned char dark[64];                  /* the 2 lines of colours, darker */

/* count bytes (0: 256) to VRAM, in VBLANK or with the screen off */
static void vram_out(unsigned int address, const unsigned char *from, unsigned char count) __naked
{
	(void)address; (void)from; (void)count;
	__asm
		ld	a, l
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
		pop	hl
		dec	sp
		pop	bc                  ; b = count
		push	hl
		ex	de, hl
		ld	c, #0xBE
		otir
		ret
	__endasm;
}

/* rows of cells on the screen, 20 a row (the GG's is 6 columns and 3 rows in the display) */
static void put_rows(const unsigned int *from, unsigned char row, unsigned char rows)
{
	for (; rows; rows--, row++, from += 20)
		vram_out(0x3800 + ((row + 3) * 32 + 6) * 2, (const unsigned char *)from, 40);
}

/* a set's first picture, with the lines of colours at lines and the scroll; around it, its first cell */
static void put_picture(unsigned char set, const unsigned char *lines, unsigned char scroll)
{
	const unsigned char *tiles;
	unsigned int count;
	picture_shown = 1;
	SMS_waitForVBlank();
	SMS_displayOff();
	SMS_mapROMBank(picture_first_bank + set);
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(scroll);
	SMS_initSprites();
	SMS_copySpritestoSAT();
	memset(dark, 0, sizeof dark);               /* black until it is there */
	GG_loadBGPalette(dark);
	GG_loadSpritePalette(dark);
	tiles = *(const unsigned char **)0x8002;
	for (count = 0; count < *(const unsigned int *)0x8000; count += 8, tiles += 256)
		vram_out(count * 32, tiles, 0);
	SMS_setNextTileatXY(0, 0);
	for (count = 32 * 28; count; count--)
		SMS_setTile(MAPS[0]);
	put_rows(MAPS, 0, 18);
	SMS_waitForVBlank();
	GG_loadBGPalette(lines);
	GG_loadSpritePalette(lines + 32);
	SMS_displayOn();
}

/* a VBLANK more; not 0 when a button has just been pressed (pressed has the pad's directions too) */
static unsigned char wait_frame(void)
{
	unsigned char keys;
	SMS_waitForVBlank();
	keys = (unsigned char)SMS_getKeysStatus() & 0x3F;
	if (!(start_port & 0x80))
		keys |= START;
	pressed = keys & ~last_keys;
	last_keys = keys;
	return pressed & FIRE;
}

static unsigned char wait_frames(unsigned char frames)
{
	for (; frames; frames--)
		if (wait_frame())
			return 1;
	return 0;
}

/* the mapped set's colours down to black, a fifth every 6 frames, as spa's */
static void fade_out(void)
{
	unsigned char scale[16], level, i, c;
	for (level = 5; level--;)
	{
		for (i = 0; i < 16; i++)
			scale[i] = i * level / 5;
		for (i = 0; i < 64; i++)
		{
			c = LINES[i];
			dark[i] = scale[c & 15] | scale[c >> 4] << 4;
		}
		wait_frames(6);
		GG_loadBGPalette(dark);
		GG_loadSpritePalette(dark + 32);
	}
}

/* The ring's steps (tools/convert_pictures.py's ring: for each, the VBLANKs since the last, the scroll, its chunks); a button ends them */
static void ring_steps(void)
{
	const unsigned char *at = (const unsigned char *)0x8000;
	unsigned char chunks, count;
	unsigned int address;
	SMS_mapROMBank(picture_first_bank + RING + 1);
	while (*at)
	{
		if (wait_frames(*at++))
			return;
		SMS_setBGScrollY(*at++);
		for (chunks = *at++; chunks; chunks--)
		{
			address = *(const unsigned int *)at;
			count = at[2];
			at += 3;
			vram_out(address, at, count);
			at += count ? count : 256;
		}
	}
}

/* the title's text: 0 none, 1 the copyright, 2 PRESS 1 too, 3 the menu on START, 4 on OPTIONS */
static void title_text(unsigned char text)
{
	put_rows(MAPS + TITLE_TEXTS + text * 80, 14, 4);
}

static unsigned char title_frame, title_hand;

static unsigned char title_wait(void)          /* a frame of the title, its hand moving; as wait_frame */
{
	static const unsigned char hands[4] = { 1, 0, 2, 0 };
	const unsigned char fire = wait_frame();
	if ((++title_frame & 15) == 8)
	{
		title_hand = (title_hand + 1) & 3;
		put_rows(MAPS + TITLE_HANDS + hands[title_hand] * 140, 1, 7);
	}
	return fire;
}

#define OPTION_COUNT 5
#define EXIT 4

/* GAME OPTION: up and down, left, right or 1 to change one; 2, or 1 on EXIT, to leave. Its strips: each option's values without the
   cursor, then with it */
static void show_option(unsigned char option, unsigned char on)
{
	static const unsigned char rows[OPTION_COUNT] = { 3, 5, 7, 9, 15 }, first[OPTION_COUNT] = { 0, 4, 8, 14, 18 },
		values[OPTION_COUNT] = { 2, 2, 3, 2, 1 };
	unsigned char strip = first[option];
	if (on)
		strip += values[option];
	if (option == 0)
		strip += option_easy;
	else if (option == 1)
		strip += option_no_time_out;
	else if (option == 2)
		strip += option_lives >> 1;
	else if (option == 3)
		strip += option_tails;
	put_rows(MAPS + PICTURE_CELLS + strip * 40, rows[option], 2);
}

static void options(void)
{
	unsigned char at = 0, was, i;
	put_picture(OPTIONS, LINES, 0);
	for (i = 0; i < OPTION_COUNT; i++)
	{
		wait_frame();
		show_option(i, i == at);
	}
	for (;;)
	{
		wait_frame();
		was = at;
		if (pressed & PORT_A_KEY_2 || at == EXIT && pressed & FIRE)
		{
			OBJECT_SOUND(0x81);
			return;
		}
		if (pressed & PORT_A_KEY_UP)
			at = at ? at - 1 : EXIT;
		else if (pressed & PORT_A_KEY_DOWN)
			at = at == EXIT ? 0 : at + 1;
		else if (pressed & (PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT | PORT_A_KEY_1))
		{
			if (at == 0)
				option_easy ^= 1;
			else if (at == 1)
				option_no_time_out ^= 1;
			else if (at == 3)
				option_tails ^= 1;
			else if (at == 2)
			{
				if (pressed & PORT_A_KEY_LEFT)
					option_lives = option_lives == 1 ? 5 : option_lives - 2;
				else
					option_lives = option_lives == 5 ? 1 : option_lives + 2;
			}
		}
		else
			continue;
		OBJECT_SOUND(0x82);
		if (was != at)
			show_option(was, 0);
		show_option(at, 1);
	}
}

void pictures_opening(void)
{
	unsigned char i, at;
	last_keys = 0xFF;
	sound_stop();
	put_picture(SEGA, LINES, 0);
	if (!wait_frames(20))
	{
		sound_sega();
		wait_frames(20);
	}
	fade_out();
	put_picture(SPLASH, LINES, 0);
	wait_frames(150);
	fade_out();
	put_picture(RING, LINES, RING_SCROLL);
	OBJECT_SOUND(0x83);
	ring_steps();
	title_frame = title_hand = 0;
	put_picture(TITLE, (const unsigned char *)TITLE_FADE, 0);
	for (i = 1; i < TITLE_FADES; i++)
	{
		wait_frames(2);
		GG_loadBGPalette((const unsigned char *)TITLE_FADE + i * 64);
		GG_loadSpritePalette((const unsigned char *)TITLE_FADE + i * 64 + 32);
	}
	wait_frame();
	GG_loadBGPalette(LINES);
	GG_loadSpritePalette(LINES + 32);
	title_text(1);
	sound_song = 0x21;
	while (!title_wait())
		if (!(title_frame & 15))                /* the text: 32 frames on, 16 off; the hand on the other half */
			title_text((title_frame & 0x30) == 0x30 ? 1 : 2);
	OBJECT_SOUND(0x80);
	at = 0;
	for (;;)
	{
		title_text(3 + at);
		for (;;)
		{
			title_wait();
			if (pressed)
				break;
		}
		if (pressed & (PORT_A_KEY_UP | PORT_A_KEY_DOWN))
		{
			OBJECT_SOUND(0x82);
			at ^= 1;
		}
		else if (pressed & (PORT_A_KEY_1 | START))
		{
			OBJECT_SOUND(0x80);
			if (!at)
			{
				sound_song = SOUND_NO_SONG;
				break;
			}
			sound_song = 0x31;
			options();
			sound_song = 0x21;
			put_picture(TITLE, LINES, 0);
			title_hand = 1;                     /* (the picture's) */
		}
	}
	SMS_waitForVBlank();
	SMS_displayOff();
	picture_shown = 0;
}

void pictures_card(unsigned char act)
{
	last_keys = 0xFF;
	put_picture(CARDS + act, LINES, 0);
	wait_frames(100);
	SMS_waitForVBlank();
	SMS_displayOff();
	picture_shown = 0;
}
