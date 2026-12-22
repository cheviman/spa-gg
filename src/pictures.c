/* spa-gg: the screens out of the acts, whole pictures of spa's (tools/convert_pictures.py: a bank a set, its place in VRAM
   the level's and the objects'). They are put with the screen off; what then changes (the ring's steps, the title's hand and
   text, the options, the continue's time) goes by rows of the name table, in VBLANK, or is sprites (the continue's Sonic). In the
   third code bank. */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "acts.h"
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
#define CONTINUE 6                              /* and its poses' two banks */
#define CARDS 9
#define LINES (set_at + 4)                      /* the set's, in the mapped bank */
#define MAPS ((const unsigned int *)(set_at + 0x44))
#define PICTURE_CELLS (20 * 18)
#define FIRE (PORT_A_KEY_1 | PORT_A_KEY_2 | START)
#define START 0x80                              /* wait_frame's: the Game Gear's START */

__sfr __at 0x00 start_port;                     /* bit 7: START, 0 when it is held */
static unsigned char last_keys, pressed;
static const unsigned char *set_at;
static const struct { unsigned char bank; unsigned int at; } card_places[] = { CARD_PLACES };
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
static void put_picture_at(unsigned char set, unsigned int at, const unsigned char *lines, unsigned char scroll)
{
	const unsigned char *tiles;
	unsigned int count;
	picture_shown = 1;
	set_at = (const unsigned char *)at;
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
	tiles = *(const unsigned char **)(set_at + 2);
	for (count = 0; count < *(const unsigned int *)set_at; count += 8, tiles += 256)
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

#define put_picture(set, lines, scroll) put_picture_at(set, 0x8000, lines, scroll)
#define FIRST_LINES ((const unsigned char *)0x8004)     /* put_picture's lines: the set is not set yet */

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

/* the mapped set's colours, level fifths of them, to dark */
static void darken(unsigned char level)
{
	unsigned char scale[16], i, c;
	for (i = 0; i < 16; i++)
		scale[i] = i * level / 5;
	for (i = 0; i < 64; i++)
	{
		c = LINES[i];
		dark[i] = scale[c & 15] | scale[c >> 4] << 4;
	}
}

/* down to black, a fifth every 6 frames, as spa's */
static void fade_out(void)
{
	unsigned char level;
	for (level = 5; level--;)
	{
		darken(level);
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
	put_picture(OPTIONS, FIRST_LINES, 0);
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

void pictures_opening(void) __banked
{
	unsigned char i, at;
	last_keys = 0xFF;
	sound_stop();
	put_picture(SEGA, FIRST_LINES, 0);
	if (!wait_frames(20))
	{
		sound_sega();
		wait_frames(20);
	}
	fade_out();
	put_picture(SPLASH, FIRST_LINES, 0);
	wait_frames(150);
	fade_out();
	put_picture(RING, FIRST_LINES, RING_SCROLL);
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
			put_picture(TITLE, FIRST_LINES, 0);
			title_hand = 1;                     /* (the picture's) */
		}
	}
	SMS_waitForVBlank();
	SMS_displayOff();
	picture_shown = 0;
}

/* ---- the continue screen (spa's continue.c): a step is 2 frames ---- */

#define POSE_TILE 64                            /* the poses' two buffers of sprite tiles: 0 and this */
#define POSE_WORRIED 6
#define POSE_RUN 10
#define SONIC_X 0x4A
#define SONIC_GONE 0xC8

static unsigned char pose_shown, pose_sent, pose_buffer, pose_chunks, pose_count, pose_bank;
static const unsigned char *pose_from;          /* what is left to send of pose_sent's tiles, then its pieces */
static unsigned int pose_to, sonic_x;           /* (his X by 16) */
static unsigned char sonic_y, strip_row, strip_due;
static const unsigned int *strip_from;
static unsigned char shown_pieces[80], shown_count, next_pieces[80];

static void ask_pose(unsigned char pose)
{
	const unsigned char *entry;
	if (pose == pose_sent)
		return;
	pose_sent = pose;
	pose_bank = picture_first_bank + CONTINUE + 1;
	SMS_mapROMBank(pose_bank);
	entry = (const unsigned char *)0x8000 + pose * 3;
	pose_from = *(const unsigned char **)entry;
	pose_count = entry[2] & 0x7F;
	if (entry[2] & 0x80)
		pose_bank++;
	SMS_mapROMBank(pose_bank);
	memcpy(next_pieces, pose_from + pose_count * 32, pose_count * 2);
	pose_to = 0x2000 + (pose_buffer ? 0 : POSE_TILE * 32);
	pose_chunks = (pose_count + 7) >> 3;
}

/* some of the pose's tiles, 8 at a time (5,400 cycles); with the last its buffer is the one shown */
static void send_pose(unsigned char chunks)
{
	if (!pose_chunks)
		return;
	SMS_mapROMBank(pose_bank);
	for (; chunks && pose_chunks; chunks--, pose_chunks--)
	{
		vram_out(pose_to, pose_from, 0);
		pose_to += 256;
		pose_from += 256;
	}
	if (!pose_chunks)
	{
		pose_shown = pose_sent;
		pose_buffer ^= 1;
		shown_count = pose_count;
		memcpy(shown_pieces, next_pieces, shown_count * 2);
	}
}

static void put_strip(unsigned int at, unsigned char row)
{
	strip_from = MAPS + at;
	strip_row = row;
	strip_due = 1;
}

/* a step of the screen; what has been pressed in it */
static unsigned char continue_step(void)
{
	const signed char *piece = (const signed char *)shown_pieces;
	unsigned char n, keys;
	int x;
	SMS_initSprites();
	for (n = 0; n < shown_count; n++, piece += 2)
	{
		x = (int)(sonic_x >> 4) + piece[0];
		if (x < 160)
			SMS_addSprite((unsigned char)(48 + x), (unsigned char)(24 - 4 + sonic_y + piece[1]), (pose_buffer ? POSE_TILE : 0) + n);
	}
	wait_frame();
	keys = pressed;
	SMS_copySpritestoSAT();
	if (strip_due)
	{
		strip_due = 0;
		SMS_mapROMBank(picture_first_bank + CONTINUE);
		put_rows(strip_from, strip_row, 3);
	}
	else
		send_pose(1);
	wait_frame();
	send_pose(2);
	return keys | pressed;
}

unsigned char pictures_continue(unsigned char left) __banked
{
	static const unsigned char feet_steps[4] = { 6, 3, 6, 3 }, feet[4] = { 0, 1, 2, 1 };
	static const unsigned char worried_steps[6] = { 6, 2, 2, 4, 1, 1 }, worried[6] = { 0, 1, 2, 3, 2, 1 };
	static const unsigned char run_steps[3] = { 6, 4, 4 }, run[8] = { 3, 4, 5, 6, 7, 0, 1, 2 };
	static const unsigned int speeds[3] = { 0x15, 0x20, 0x20 };        /* 155h, 200h, 200h, then 400h */
	unsigned int countdown = 0x140;
	unsigned char digit = 0xFF, at = 0, timer = 0, body = 0, body_timer = 30, keys, now, level;

	last_keys = 0xFF;
	memset(dark, 0, sizeof dark);
	put_picture(CONTINUE, dark, 0);
	put_rows(MAPS + CONTINUE_LEFTS + left * 60, 15, 3);
	put_rows(MAPS + CONTINUE_TIMES, 4, 3);
	pose_sent = 0xFF;
	pose_buffer = shown_count = strip_due = pose_chunks = 0;
	sonic_x = SONIC_X << 4;
	sonic_y = 0x7E;
	sound_song = 0x2F;
	for (level = 1; level <= 5; level++)
	{
		ask_pose(0);
		SMS_mapROMBank(picture_first_bank + CONTINUE);
		darken(level);
		continue_step();
		continue_step();
		GG_loadBGPalette(dark);
		GG_loadSpritePalette(dark + 32);
	}
	for (;;)                                    /* ContScr_Count */
	{
		countdown--;
		if (keys = continue_step(), keys & PORT_A_KEY_2)
			countdown = countdown > 0x1F ? countdown - 0x1F : 0;
		if (countdown < 0x20)
			break;
		now = 9 - (unsigned char)(countdown >> 5);
		if (now != digit && now < 10)
		{
			digit = now;
			put_strip(CONTINUE_TIMES + digit * 60, 4);
		}
		if (countdown < 0xA0)
		{
			if (sonic_y != 0x7C)
			{
				at = 5;
				timer = 0;
				sonic_y = 0x7C;
			}
			if (!timer)
			{
				if (++at == 6)
					at = 0;
				timer = worried_steps[at];
			}
			timer--;
			ask_pose(POSE_WORRIED + worried[at]);
		}
		else
		{
			if (!timer)
			{
				at = (at + 1) & 3;
				timer = feet_steps[at];
			}
			timer--;
			if (!--body_timer)
			{
				body_timer = 30;
				body ^= 3;
			}
			ask_pose(body + feet[at]);
		}
		if (keys & (PORT_A_KEY_1 | START))
		{
			digit = 0xFF;
			break;
		}
	}
	if (digit == 0xFF)                          /* ContScr_RunOff */
	{
		OBJECT_SOUND(0x80);
		put_strip(4 * 20, 4);                   /* (OK is the picture's) */
		sonic_y = 0x7E;
		for (at = 0; at < 3; at++)
			for (timer = run_steps[at]; timer; timer--)
			{
				ask_pose(POSE_RUN + at);
				sonic_x += speeds[at];
				continue_step();
				if (!at && timer == 5)
					put_strip(CONTINUE_LEFTS + (left - 1) * 60, 15);
			}
		for (at = 0; sonic_x < SONIC_GONE << 4; at = (at + 1) & 15)
		{
			ask_pose(POSE_RUN + run[at >> 1]);
			sonic_x += 0x40;
			continue_step();
		}
	}
	else                                        /* ContScr_TimeOut */
	{
		put_strip(CONTINUE_TIMES + 9 * 60, 4);
		continue_step();
		shown_count = pose_chunks = 0;
		continue_step();
		SMS_mapROMBank(picture_first_bank + CONTINUE);
		wait_frame();
		put_rows(MAPS + CONTINUE_LAID, 8, 4);
		wait_frame();
		put_rows(MAPS + CONTINUE_LAID + 80, 12, 3);     /* (its last row has the number left of the picture it is from) */
		wait_frames(56);
	}
	shown_count = 0;
	continue_step();
	sound_song = SOUND_NO_SONG;
	SMS_mapROMBank(picture_first_bank + CONTINUE);
	fade_out();
	SMS_waitForVBlank();
	SMS_displayOff();
	picture_shown = 0;
	return digit == 0xFF;
}

static void put_card(unsigned char act)
{
	put_picture_at(CARDS + card_places[act].bank, card_places[act].at, (const unsigned char *)card_places[act].at + 4, 0);
}

unsigned char pictures_select(void) __banked
{
	unsigned char act = 0, was = 0xFF, now;

	if (!(SMS_getKeysStatus() & PORT_A_KEY_2))
		return 0;
	for (;;)
	{
		put_card(act);
		do
		{
			SMS_waitForVBlank();
			now = (unsigned char)SMS_getKeysStatus();
			pressed = now & ~was;
			was = now;
		} while (!(pressed & (PORT_A_KEY_1 | PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT)));
		if (pressed & PORT_A_KEY_1)
			return act;
		if (pressed & PORT_A_KEY_RIGHT)
			act = act + 1 == acts_count ? 0 : act + 1;
		else
			act = act ? act - 1 : acts_count - 1;
	}
}

void pictures_card(unsigned char act) __banked
{
	last_keys = 0xFF;
	put_card(act);
	wait_frames(100);
	SMS_waitForVBlank();
	SMS_displayOff();
	picture_shown = 0;
}
