/* spa-gg: the screens out of the acts, whole pictures of spa's (tools/convert_pictures.py: a bank a set, its place in VRAM
   the level's and the objects'). They are put with the screen off; what then changes (the ring's steps, the title's hand and
   text, the options, the continue's time) goes by rows of the name table, in VBLANK, or is sprites (the continue's Sonic). In the
   third code bank. */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "acts.h"
#include "pictures.h"
#include "save.h"
#include "pictures_data.h"
#include "game.h"
#include "player.h"
#include "sound.h"
#include "anim.h"
#include "level.h"
#include "sprites.h"
#include "screens.h"
#define FADE_STEPS 16

extern const unsigned char picture_first_bank;
extern volatile unsigned char vblanks;

volatile unsigned char picture_shown;

#define SEGA 0
#define SPLASH 1                                /* ChevimanPorts */
#define TITLE 2
#define RING 3                                  /* and its steps' bank */
#define OPTIONS 5
#define CONTINUE 6                              /* and its poses' two banks */
#define LEVELS 9
#define CARDS 10
#define LINES (set_at + 4)                      /* the set's, in the mapped bank */
#define MAPS ((const unsigned int *)(set_at + 0x44))
#define PICTURE_CELLS (20 * 18)

__sfr __at 0x00 start_port;                     /* bit 7: START, 0 when it is held */
unsigned char last_keys, pressed;
unsigned char screen_buffer[SCREEN_BUFFER];

/* Sonic 3's cheat, from the port's splash (the pad is not read while SEGA sounds) until PRESS 1: up, up, down, down, up, up, up, up.
   Until the console is off OPTIONS has LEVEL SELECT, and START with button 2 held the acts' cards (pictures_select) */
#define CHEAT_KEYS 8
unsigned char cheat_on;
static unsigned char cheat_at;                  /* how many of them are in, from 1; 0: nobody looks */
static const unsigned char *set_at;
static const struct { unsigned char bank; unsigned int at; unsigned char number; } card_places[] = { CARD_PLACES };
extern unsigned char screens_ram[3][64];        /* ending.c's, lent: they are never on at once */
#define dark screens_ram[2]                     /* the 2 lines of colours, darker */
unsigned char song_late;
typedef struct { unsigned char bank; unsigned int at, tiles; } Run;            /* some of a picture's tiles; its bank, from the first set's */
typedef struct { unsigned char column, row, columns, rows; } Cells;

/* count bytes (0: 256) to VRAM, 28 cycles each: the console's VDP loses what comes less than some 26 after the byte before while it draws,
   and the menus' rows go on past the VBLANK sometimes */
void vram_out(unsigned int address, const unsigned char *from, unsigned char count) __naked
{
	(void)address; (void)from; (void)count;
	__asm
		; at the entry HL: the address in VRAM; DE: the bytes; count, one byte, on the stack after the return
		ld	a, l                ; the address to the VDP: its low byte, then the high one with the bit that says to write
		di                          ; (the interrupt reads this port, and the high one would be taken as a low one)
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
		ei
		pop	hl                  ; the return, put back once count is off the stack
		dec	sp
		pop	bc                  ; b = count
		push	hl
		ex	de, hl
		ld	c, #0xBE            ; the data port: the B bytes at HL go out to it
	1$:	outi
		jr	NZ, 1$
		ret
	__endasm;
}

/* rows of cells on the screen, 20 a row (the GG's is 6 columns and 3 rows in the display) */
static void put_rows(const unsigned int *from, unsigned char row, unsigned char rows)
{
	for (; rows; rows--, row++, from += 20)
		vram_out(0x3800 + ((row + 3) * 32 + 6) * 2, (const unsigned char *)from, 40);
}

/* some of them: a strip of at's cells */
static void put_cells(const unsigned int *from, const Cells *at)
{
	unsigned int address = 0x3800 + ((at->row + 3) * 32 + 6 + at->column) * 2;
	const unsigned char columns = at->columns;
	unsigned char rows;
	for (rows = at->rows; rows; rows--, address += 64, from += columns)
		vram_out(address, (const unsigned char *)from, columns * 2);
}

/* Tiles to VRAM from the tile number on, with the screen off. They go 8 at a time: up to 7 more than count are written */
void put_tiles(unsigned int number, const unsigned char *tiles, unsigned int count)
{
	const unsigned int end = number + count;
	for (; number < end; number += 8, tiles += 256)
		vram_out(number * 32, tiles, 0);
}

/* A picture's tiles from tile 0 on, each run of them out of its bank, which stays mapped */
static void put_runs(const Run *run, unsigned char runs)
{
	unsigned int number = 0;
	for (; runs; runs--, number += run->tiles, run++)
	{
		SMS_mapROMBank(picture_first_bank + run->bank);
		put_tiles(number, (const unsigned char *)run->at, run->tiles);
	}
}

/* the screen off and black, with no sprites; scroll: its Y */
void screen_off(unsigned char scroll)
{
	picture_shown = 1;
	SMS_waitForVBlank();
	SMS_displayOff();
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(scroll);
	SMS_initSprites();
	SMS_copySpritestoSAT();
	memset(dark, 0, sizeof dark);               /* black until it is there */
	GG_loadBGPalette(dark);
	GG_loadSpritePalette(dark);
}

/* the screen off, and a set's bank */
static void hide(unsigned char set, unsigned int at, unsigned char scroll)
{
	set_at = (const unsigned char *)at;
	screen_off(scroll);
	SMS_mapROMBank(picture_first_bank + set);
}

/* a set's first picture, the screen off, and the scroll; around it, its first cell */
static void put_hidden(unsigned char set, unsigned int at, unsigned char scroll)
{
	unsigned int count;
	hide(set, at, scroll);
	put_tiles(0, *(const unsigned char **)(set_at + 2), *(const unsigned int *)set_at);
	SMS_setNextTileatXY(0, 0);
	for (count = 32 * 28; count; count--)
		SMS_setTile(MAPS[0]);
	put_rows(MAPS, 0, 18);
}

/* the screen on, with the lines of colours at lines */
void show_picture(const unsigned char *lines)
{
	SMS_waitForVBlank();
	GG_loadBGPalette(lines);
	GG_loadSpritePalette(lines + 32);
	SMS_displayOn();
}

/* A set's first picture, on the screen, with the lines of colours at lines */
static void put_picture_at(unsigned char set, unsigned int at, const unsigned char *lines, unsigned char scroll)
{
	put_hidden(set, at, scroll);
	show_picture(lines);
}

#define put_picture(set, lines, scroll) put_picture_at(set, 0x8000, lines, scroll)
#define FIRST_LINES ((const unsigned char *)0x8004)     /* put_picture's lines: the set is not set yet */

/* A frame of the cheat: the direction just pressed against the one that comes next */
static void cheat_step(void)
{
	const unsigned char key = pressed & (PORT_A_KEY_UP | PORT_A_KEY_DOWN | PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT);
	if (!cheat_at || !key)
		return;
	if (key == (cheat_at == 3 || cheat_at == 4 ? PORT_A_KEY_DOWN : PORT_A_KEY_UP))
	{
		if (++cheat_at > CHEAT_KEYS)
		{
			cheat_at = 0;
			cheat_on = 1;
			OBJECT_SOUND(0x9A);
		}
	}
	else if (key != PORT_A_KEY_UP)
		cheat_at = 1;
	else if (cheat_at != 3)                     /* (a third up: the last two count) */
		cheat_at = 2;
}

/* a VBLANK more; not 0 when a button has just been pressed (pressed has the pad's directions too) */
unsigned char wait_frame(void)
{
	unsigned char keys;
	SMS_waitForVBlank();
	keys = (unsigned char)SMS_getKeysStatus() & 0x3F;
	if (!(start_port & 0x80))
		keys |= START;
	pressed = keys & ~last_keys;
	last_keys = keys;
	cheat_step();
	if (song_late && !--song_late)
		sound_song = 0x31;
	return pressed & FIRE;
}

/* So many frames, or until a button is pressed: 1 then */
unsigned char wait_frames(unsigned char frames)
{
	for (; frames; frames--)
		if (wait_frame())
			return 1;
	return 0;
}

/* 64 bytes of colours, level fifteenths of the way from to (0: black, 15: white), to dark */
void shade(const unsigned char *lines, unsigned char level, unsigned char to)
{
	unsigned char scale[16], i, c;
	for (i = 0; i < 16; i++)
		scale[i] = to ? 15 - (15 - i) * level / 15 : i * level / 15;
	for (i = 0; i < 64; i++)
	{
		c = lines[i];
		dark[i] = scale[c & 15] | scale[c >> 4] << 4;
	}
}

/* dark on the screen */
void show_shade(void)
{
	GG_loadBGPalette(dark);
	GG_loadSpritePalette(dark + 32);
}

/* down to black, or up to white (15), a fifth every 6 frames, as spa's */
void fade_out(const unsigned char *lines, unsigned char to)
{
	unsigned char level;
	for (level = 5; level--;)
	{
		shade(lines, level * 3, to);
		wait_frames(6);
		show_shade();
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

/* the title's strips are after the SEGA logo: its own bank is full */
static void title_strip(unsigned int at, unsigned char row, unsigned char rows)
{
	SMS_mapROMBank(picture_first_bank + SEGA);
	put_rows((const unsigned int *)TITLE_STRIPS + at, row, rows);
	SMS_mapROMBank(picture_first_bank + TITLE);
}

/* the title's text: 0 none, 1 the copyright, 2 PRESS 1 too, 3 the menu, 4 the one with CONTINUE */
static void title_text(unsigned char text)
{
	title_strip(TITLE_TEXTS + text * 100, 13, 5);
}

static unsigned char title_frame, title_hand;
static unsigned int title_still;               /* the frames since a key, down (TitleScr.DemoTmr) */
#define STILL 1800

static unsigned char title_wait(void)          /* a frame of the title, its hand moving; as wait_frame */
{
	static const unsigned char hands[4] = { 1, 0, 2, 0 };
	const unsigned char fire = wait_frame();
	if (pressed)
		title_still = STILL;
	else if (title_still)
		title_still--;
	if ((++title_frame & 15) == 8)
	{
		title_hand = (title_hand + 1) & 3;
		title_strip(hands[title_hand] * 140, 1, 7);
	}
	return fire;
}

/* the menu's arrow at a line, two sprites; its tiles are the title's first two */
static void title_arrow(unsigned char y)
{
	SMS_initSprites();
	SMS_addSprite(48 + 40, 24 + y - 1, 0);
	SMS_addSprite(48 + 40, 24 + 8 + y - 1, 1);
	wait_frame();
	SMS_copySpritestoSAT();
}

#define OPTION_COUNT 7
#define PLAY_AS 3
#define SOUND_TEST 4
#define LEVEL_SELECT 5
#define EXIT 6

/* LEVEL SELECT's or CONTINUE's: the act from 1, or PICKED_SPECIAL and the special stage from 0; 0: none */
static unsigned char picked;
static unsigned char level_at;                  /* its cursor */

/* a level's row, with the cursor or as its page has it */
static void show_level(unsigned char on)
{
	const unsigned char second = level_at >= LEVEL_ACTS, row = 3 + (second ? (level_at - LEVEL_ACTS) * 2 : level_at);
	put_rows(on ? MAPS + 2 * PICTURE_CELLS + level_at * 20 : (second ? MAPS + PICTURE_CELLS : MAPS) + row * 20, row, 1);
}

/* LEVEL SELECT: up and down, left and right from the acts to the special stages; 1 or START goes in (1), 2 goes back (0) */
static unsigned char levels(void)
{
	unsigned char to, page = 0;
	put_hidden(LEVELS, 0x8000, 0);
	show_picture(LINES);
	for (;;)
	{
		if ((level_at >= LEVEL_ACTS) != page)
		{
			page ^= 1;
			wait_frame();
			put_rows(MAPS + (page ? PICTURE_CELLS : 0) + 9 * 20, 9, 9);
			SMS_waitForVBlank();
			put_rows(MAPS + (page ? PICTURE_CELLS : 0) + 2 * 20, 2, 7);
		}
		wait_frame();
		show_level(1);
		do
			wait_frame();
		while (!pressed);
		if (pressed & PORT_A_KEY_2)
		{
			OBJECT_SOUND(0x81);
			return 0;
		}
		if (pressed & FIRE)
		{
			OBJECT_SOUND(0x80);
			picked = level_at < LEVEL_ACTS ? level_at + 1 : PICKED_SPECIAL | level_at - LEVEL_ACTS;
			return 1;
		}
		if (pressed & PORT_A_KEY_UP)
			to = level_at ? level_at - 1 : LEVEL_COUNT - 1;
		else if (pressed & PORT_A_KEY_DOWN)
			to = level_at == LEVEL_COUNT - 1 ? 0 : level_at + 1;
		else
			to = page ? 0 : LEVEL_ACTS;
		OBJECT_SOUND(0x82);
		show_level(0);
		level_at = to;
	}
}

/* ---- SOUND TEST (spa's sound_test.c, SndTest): Sonic and his turntables, five buttons and a hand on one. A step is 2 frames ---- */

#define SONG_COUNT 33
#define NO_TIME 0xFFFF
#define NO_BUTTON 0xFF
enum { TO_REW, TO_FF, TO_PLAY, TO_STOP, TO_EJECT, BUTTONS };
#define BUTTON_LIT 1
#define BUTTON_DOWN 2
#define GREEN 0x0B0
#define ORANGE 0x0AF

/* the steps until Sonic scratches again: by the song, and faster at the end of two of them (SndTest_CharRun) */
static unsigned char scratch_steps(unsigned char song, unsigned int left)
{
	static const unsigned char steps[SONG_COUNT] = { 6, 17, 6, 13, 13, 7, 13, 7, 16, 17, 6, 11, 13, 14, 9, 9, 12, 12, 5, 17, 6, 6, 12, 11,
		5, 25, 9, 27, 7, 12, 12, 6, 10 };       /* MusRoom_Chars */
	if (song == 27 && left <= 0xBF)
		return left > 0x49 ? 13 : 5;
	if (song == 23 && left <= 0x106)
		return left > 0xAE ? 8 : 5;
	return steps[song];
}

/* The SOUND TEST until EJECT (button 2 presses it). at: the hand's button, down: the one that is down, for press steps more, lit: the
   one that stays lit; left: the steps to the end of the song played, if it ends; move: the step of Sonic's scratch, FFh: none */
static void sound_test(void)
{
	static const Run runs[] = { SOUND_RUNS };
	static const struct { unsigned char bank; unsigned int at; } set = SOUND_SET;
	static const Cells title_cells = { 5, 1, 8, 2 }, pose_cells = SOUND_POSE, buttons[BUTTONS] = { SOUND_BUTTON_PLACES };
	static const unsigned char hand_x[BUTTONS] = { 0x16, 0x32, 0x50, 0x6E, 0x8E };              /* MusRoom_CurX */
	static const unsigned char songs[SONG_COUNT] = { 0x21, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x40,
		0x2C, 0x24, 0x2D, 0x3E, 0x27, 0x29, 0x2B, 0x2A, 0x2E, 0x23, 0x22, 0x2F, 0x30, 0x42, 0x20, 0x3F, 0x25, 0x43 };      /* SndTestSongs */
	static const struct { unsigned char song; unsigned int steps; } lengths[] = { { 0, 0x1A4 }, { 16, 0x90 }, { 17, 0x54 }, { 23, 0x156 },
		{ 25, 0x64 }, { 27, 0x110 }, { 28, 0xE0 }, { 29, 0xA80 }, { 31, 0x100 }, { 32, 0x15E } };       /* MusRoom_Frames: the ones that end */
	unsigned char at = TO_PLAY, song = 0, played = 0, lit = NO_BUTTON, down = NO_BUTTON, press = 0, scratch = 0, move = 0xFF, keys, n, state;
	unsigned char shown_song = 0, shown_pose = 0, pose, shown_buttons[BUTTONS];
	unsigned int left = NO_TIME, back = GREEN, cell;
	const signed char *piece;

	hide(set.bank, set.at, 0);
	put_runs(runs, sizeof runs / sizeof runs[0]);
	SMS_mapROMBank(picture_first_bank + set.bank);
	put_rows(MAPS, 0, 18);
	piece = (const signed char *)MAPS + SOUND_HAND;
	put_tiles(SOUND_HAND_TILE, (const unsigned char *)piece + SOUND_HAND_COUNT * 2, SOUND_HAND_COUNT);
	memset(shown_buttons, 0, sizeof shown_buttons);
	show_picture(LINES);
	for (;;)
	{
		wait_frame();
		keys = pressed;
		GG_setBGPaletteColor(0, back);
		GG_setSpritePaletteColor(0, back);
		if (song != shown_song)
		{
			shown_song = song;
			put_cells(MAPS + SOUND_TITLES + song * 16, &title_cells);
		}
		pose = move < 3 || move == 0xFF ? 0 : move == 3 || move > 8 ? 1 : 2;       /* SndTest_AniRun */
		if (pose != shown_pose)
		{
			shown_pose = pose;
			put_cells(MAPS + SOUND_POSES + pose * (pose_cells.columns * pose_cells.rows), &pose_cells);
		}
		SMS_initSprites();
		for (n = 0; n < SOUND_HAND_COUNT; n++)
			SMS_addSprite((unsigned char)(48 + hand_x[at] + piece[n * 2]), (unsigned char)(24 + 0x84 + piece[n * 2 + 1]), (unsigned char)(SOUND_HAND_TILE + n));
		wait_frame();
		SMS_copySpritestoSAT();
		keys |= pressed;
		cell = SOUND_BUTTONS;
		for (n = 0; n < BUTTONS; n++)
		{
			const unsigned char size = buttons[n].columns * buttons[n].rows;
			state = n == down ? BUTTON_DOWN : n == lit ? BUTTON_LIT : 0;
			if (state != shown_buttons[n])
			{
				shown_buttons[n] = state;
				put_cells(MAPS + cell + state * size, &buttons[n]);
			}
			cell += size * 3;
		}

		if (move != 0xFF && move < 9)
			move++;
		if (scratch && !--scratch)
		{
			move = 0;
			scratch = scratch_steps(played, left);
		}
		if (press)
		{
			if (--press)
				continue;
			if (down == TO_EJECT)
				break;
			lit = down;
			down = NO_BUTTON;
			continue;
		}
		if (left != NO_TIME && !--left)         /* the song has ended */
		{
			left = NO_TIME;
			lit = NO_BUTTON;
			back = GREEN;
			scratch = 0;
			move = 0xFF;
			continue;
		}
		if (keys & PORT_A_KEY_LEFT && at)
			at--;
		if (keys & PORT_A_KEY_RIGHT && at != TO_EJECT)
			at++;
		if (keys & PORT_A_KEY_2)
			at = TO_EJECT;
		else if (!(keys & (PORT_A_KEY_1 | START)))
			continue;
		down = at;
		press = 3;
		if (at == TO_EJECT)
			continue;
		if (at == TO_REW)
			song = song ? song - 1 : SONG_COUNT - 1;
		else if (at == TO_FF)
			song = song == SONG_COUNT - 1 ? 0 : song + 1;
		left = NO_TIME;
		if (at == TO_PLAY)
		{
			played = song;
			for (n = 0; n < sizeof lengths / sizeof lengths[0]; n++)
				if (lengths[n].song == song)
					left = lengths[n].steps;
			sound_song = songs[song];
			back = ORANGE;
			scratch = 1;
		}
		else
		{
			sound_song = SOUND_NO_SONG;
			back = GREEN;
			scratch = 0;
		}
		move = 0xFF;
	}
}

/* GAME OPTION: up and down, left, right or 1 to change one (PLAY AS, not with 1); 2, or 1 on EXIT, to leave. Its strips: each option's
   values without the cursor, then with it. Without the cheat there is no LEVEL SELECT, and EXIT is in its rows */
static void show_option(unsigned char option, unsigned char on)
{
	static const unsigned char rows[OPTION_COUNT] = { 3, 5, 7, 9, 11, 13, 15 }, first[OPTION_COUNT] = { 0, 4, 8, 14, 20, 22, 18 },
		values[OPTION_COUNT] = { 2, 2, 3, 2, 1, 1, 1 };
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
	option = rows[option];
	if (option == 15 && !cheat_on)
	{
		strip += 24 - 18;
		option = 13;
	}
	put_rows(MAPS + PICTURE_CELLS + strip * 40, option, 2);
}

/* The options' screen until it is left; START works as button 1. 1: LEVEL SELECT picked an act or a special stage */
static unsigned char options(void)
{
	unsigned char at = 0, was, i;
again:
	put_picture(OPTIONS, FIRST_LINES, 0);
	for (i = 0; i < OPTION_COUNT; i++)
	{
		wait_frame();
		if (cheat_on || i != LEVEL_SELECT)
			show_option(i, i == at);
	}
	for (;;)
	{
		wait_frame();
		was = at;
		if (pressed & PORT_A_KEY_2 || at == EXIT && pressed & FIRE)
		{
			OBJECT_SOUND(pressed & PORT_A_KEY_2 ? 0x81 : 0x80);
			return 0;
		}
		if (at == SOUND_TEST && pressed & FIRE)
		{
			OBJECT_SOUND(0x80);
			song_late = 0;
			sound_song = SOUND_FADE;
			sound_test();
			song_late = OPTION_COUNT + 2;   /* (once the rows are there: a song's start takes most of a VBLANK) */
			at = 0;
			goto again;
		}
		if (at == LEVEL_SELECT && pressed & FIRE)
		{
			OBJECT_SOUND(0x80);
			if (levels())
				return 1;
			goto again;
		}
		if (at == PLAY_AS && pressed & FIRE)    /* (it takes who is there: changing him, as spa's options do, gave the other one to who confirmed) */
		{
			OBJECT_SOUND(0x80);
			continue;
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
			else if (at == PLAY_AS)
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
		if (at == LEVEL_SELECT && !cheat_on)
			at = pressed & PORT_A_KEY_UP ? SOUND_TEST : EXIT;
		OBJECT_SOUND(0x82);
		if (was != at)
			show_option(was, 0);
		show_option(at, 1);
	}
}

/* ---- CONTINUE's choice (spa's continue.c, ContSel): the zone's picture, its acts' lines and a cursor. A step is 2 frames ---- */

#define ZONE_FLASH 20                           /* the steps the act taken flashes, before the screen goes dark */
#define ZONE_BLINK 5
#define ONE_ACT(act) ((act) == 8 || (act) == 9 || (act) >= 12)

static const struct { unsigned char bank; unsigned int at; } zone_set = ZONE_SET, zone_places[] = { ZONE_PLACES };

/* act's picture, in black; its set stays mapped */
static void put_zone(unsigned char act)
{
	static const Run runs[] = { ZONE_RUNS };
	static const unsigned char pictures[] = { ZONE_PICTURES };
	static const Cells box = { 1, 4, 9, 14 };
	const unsigned char n = pictures[act];
	hide(zone_set.bank, zone_set.at, 4);
	put_runs(runs, sizeof runs / sizeof runs[0]);
	SMS_mapROMBank(picture_first_bank + zone_set.bank);
	put_rows(MAPS, 0, 19);
	if (save_cleared == 1)
		put_rows(MAPS + ZONE_ONLY, 0, 3);
	SMS_mapROMBank(picture_first_bank + zone_places[n].bank);
	set_at = (const unsigned char *)zone_places[n].at;
	put_tiles(ZONE_TILES, *(const unsigned char **)(set_at + 2), *(const unsigned int *)set_at);
	put_cells(MAPS, &box);
	SMS_waitForVBlank();
	SMS_displayOn();
}

/* a strip of the zones' set: they are not in the zone's own, the mapped one */
static void put_zone_cells(unsigned int strip, const Cells *at)
{
	const unsigned char bank = SMS_getROMBank();
	SMS_mapROMBank(picture_first_bank + zone_set.bank);
	put_cells((const unsigned int *)(zone_set.at + 0x44) + strip, at);
	SMS_mapROMBank(bank);
}

/* the lines of act's zone, the chosen one's lit or not */
static void put_act_1(unsigned char act, unsigned char lit)
{
	static const Cells line = { 12, 4, 8, 2 };
	put_zone_cells(ZONE_ACT1 + (ONE_ACT(act) ? 2 : act & 1 ? 0 : lit) * 16, &line);
}

/* ACT 2's line; its third strip when the zone has one act or the save has not come to its second */
static void put_act_2(unsigned char act, unsigned char lit)
{
	static const Cells line = { 12, 6, 8, 3 };
	put_zone_cells(ZONE_ACT2 + (ONE_ACT(act) || (act | 1) > save_cleared ? 2 : act & 1 ? lit : 0) * 24, &line);
}

/* the cursor at act's line, in its colour 0 or 1 */
static void put_cursor(unsigned char act, unsigned char colour)
{
	static const Cells before = { 10, 4, 2, 5 };
	put_zone_cells(ZONE_CURSOR + (ONE_ACT(act) ? 0 : 1 + (act & 1) * 2 + colour) * 10, &before);
}

/* The first act of the zone after act's; the first zone again after the last one the save has come to */
static unsigned char next_zone(unsigned char act)
{
	const unsigned char next = act == 8 || act >= 12 ? act + 1 : (act & 0xFE) + 2;     /* (9: 10) */
	return next > save_cleared || next > 13 ? 0 : next;
}

/* The first act of the zone before act's; from the first zone, the last one the save has come to */
static unsigned char zone_before(unsigned char act)
{
	if (act < 2)
		act = save_cleared > 13 ? 13 : save_cleared;
	else if (act == 13 || act == 9)
		return act - 1;
	else if ((act & 0xFE) == 10)
		return 9;
	else
		return (act & 0xFE) - 2;
	return act == 9 || act == 13 ? act : act & 0xFE;
}

/* CONTINUE's screen, on the save's next act. Not 0: an act was picked, picked; 0: button 2, back to the title */
static unsigned char zones(void)
{
	enum { COMES, CHOOSES, FLASHES, GOES } state;
	unsigned char act = save_next < 13 ? save_next : 13, level, lit, dim, blink, timer = ZONE_FLASH, keys, line, shown_line, cursor, shown_cursor;

	song_late = 16;
	picked = 0;
again:
	put_zone(act);
	state = COMES;
	level = dim = 0;
	cursor = act << 1;
	shown_line = shown_cursor = 0xFF;
	lit = 1;
	blink = ZONE_BLINK;
	for (;;)
	{
		if (state == COMES)
			level++;
		else if (state == GOES)
			level--;
		shade(LINES, level, 0);
		line = act << 1 | lit;
		wait_frame();
		keys = pressed;
		if (line != shown_line)
			put_act_2(act, lit);
		wait_frame();
		keys |= pressed;
		if (state != CHOOSES)
		{
			GG_loadBGPalette(dark);
			GG_loadSpritePalette(dark + 32);
		}
		if (line != shown_line)
			put_act_1(act, lit);
		if (cursor != shown_cursor)
			put_cursor(cursor >> 1, cursor & 1);
		shown_line = line;
		shown_cursor = cursor;
		cursor = act << 1 | dim;                /* (it goes a step after the line) */

		if (picked)                             /* ContSel_Flash */
		{
			dim ^= 1;
			lit = !(--timer & 1);
			if (!timer)
				state = GOES;
		}
		else if (!--blink)                      /* ContSel_BlnkRun, ContSel_CurRun */
		{
			blink = ZONE_BLINK;
			dim ^= 1;
			lit = !dim;
		}
		if (state == COMES && level == 15)
			state = CHOOSES;
		if (state == GOES && !level)
			return picked;
		if (state != CHOOSES)
			continue;
		if (keys & (act & 1 ? PORT_A_KEY_UP : PORT_A_KEY_DOWN) && !ONE_ACT(act) && (act ^ 1) <= save_cleared)
		{
			OBJECT_SOUND(0x82);
			act ^= 1;
			lit = 1;
		}
		if (save_cleared > 1 && keys & (PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT))
		{
			OBJECT_SOUND(0x82);
			act = keys & PORT_A_KEY_RIGHT ? next_zone(act) : zone_before(act);
			goto again;
		}
		if (keys & (PORT_A_KEY_1 | START))
		{
			OBJECT_SOUND(0x80);
			picked = act + 1;
			state = FLASHES;
		}
		else if (keys & PORT_A_KEY_2)
		{
			OBJECT_SOUND(0x81);
			state = GOES;
		}
	}
}

/* the demos' pads (Demo_NSI1Keys, Demo_CCZ1Keys): steps, keys. The first ones wait in spa for the act's card too: that is taken off */
#define DEMO_STEPS 561                         /* DemoTmr's 630, without the card's */
static const unsigned char demo_keys[PICTURES_DEMOS][65] = { {
	6, 0, 114, PAD_RIGHT, 14, 0, 15, PAD_RIGHT, 29, PAD_RIGHT | PAD_A, 52, PAD_RIGHT, 24, PAD_RIGHT | PAD_A,
	45, PAD_RIGHT, 2, 0, 7, PAD_LEFT, 13, 0, 3, PAD_DOWN, 2, PAD_DOWN | PAD_A, 16, 0, 3, PAD_RIGHT, 3, 0, 4, PAD_DOWN,
	1, PAD_DOWN | PAD_A, 2, PAD_A, 1, 0, 205, PAD_RIGHT, 0 }, {
	11, 0, 53, PAD_RIGHT, 13, PAD_RIGHT | PAD_A, 33, PAD_RIGHT, 17, 0, 46, PAD_RIGHT, 4, 0, 5, PAD_RIGHT,
	6, PAD_RIGHT | PAD_A, 7, PAD_RIGHT, 6, 0, 18, PAD_LEFT, 5, 0, 5, PAD_LEFT, 5, 0, 4, PAD_LEFT, 4, 0, 8, PAD_LEFT, 3, 0,
	3, PAD_RIGHT, 25, 0, 3, PAD_LEFT, 7, 0, 5, PAD_LEFT, 109, 0, 7, PAD_RIGHT, 3, 0, 10, PAD_LEFT, 7, 0, 28, PAD_RIGHT,
	24, 0, 76, PAD_RIGHT, 0 } };
static unsigned char demo, demo_left;
static const unsigned char *demo_at;
static unsigned int demo_steps;

/* The demos in turn, the first one first: the next one's pad from its start. Its number, 1 or 2 */
static unsigned char demo_start(void)
{
	demo = demo == 1 ? 2 : 1;
	demo_at = demo_keys[demo - 1];
	demo_left = *demo_at++;
	demo_steps = DEMO_STEPS;
	return demo;
}

/* The pad (PAD_...) the demo holds in this step of the act; FFh once its steps are over */
unsigned char pictures_demo(void) __banked
{
	const unsigned char keys = *demo_at;
	if (!--demo_steps)
		return 0xFF;
	if (demo_left && !--demo_left)
	{
		demo_left = *++demo_at;
		if (demo_left)
			demo_at++;
		else
			demo_at--;                          /* (it stays on the last) */
	}
	return keys;
}

/* The logo, the splash, the ring, the title and its menu, with what the menu opens. 0: into the game, by START or with an act in picked
   (pictures_select tells which), the screen off; 1 or 2: the demo to play, after 30 seconds with no key in the title */
unsigned char pictures_opening(unsigned char title) __banked
{
	unsigned char i, at;
	static const unsigned char tops[2][4] = { MENU_TOPS };
	const unsigned char saved = save_next != 0xFF, lines = saved ? 4 : 3;       /* START, CONTINUE with a save, PUZZLE, OPTIONS */
	picked = 0;
	last_keys = 0xFF;
	cheat_at = !cheat_on;
	sound_stop();
	if (!title)
	{
		put_picture(SEGA, FIRST_LINES, 0);
		if (!wait_frames(20))
		{
			sound_sega();
			wait_frames(20);
		}
		fade_out(LINES, 0);
		put_picture(SPLASH, FIRST_LINES, 0);
		wait_frames(150);
		fade_out(LINES, 0);
	}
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
	title_still = STILL;
	while (!title_wait())
	{
		if (!(title_frame & 15))                /* the text: 32 frames on, 16 off; the hand on the other half */
			title_text((title_frame & 0x30) == 0x30 ? 1 : 2);
		if (!title_still)
			goto demo;
	}
	cheat_at = 0;
	OBJECT_SOUND(0x80);
	at = saved;                                 /* (CONTINUE, when there is) */
	SMS_useFirstHalfTilesforSprites(1);
	for (;;)
	{
		title_text(3 + saved);
		title_arrow(tops[saved][at]);
		for (;;)
		{
			title_wait();
			if (pressed)
				break;
			if (!title_still)
				goto demo;
		}
		if (pressed & (PORT_A_KEY_UP | PORT_A_KEY_DOWN))
		{
			i = at;
			if (pressed & PORT_A_KEY_UP)
				at = at ? at - 1 : 0;
			else if (at + 1 != lines)
				at++;
			if (at != i)
				OBJECT_SOUND(0x82);
		}
		else if (pressed & (PORT_A_KEY_1 | START))
		{
			OBJECT_SOUND(0x80);
			if (at == lines - 1)
			{
				sound_song = SOUND_FADE;
				song_late = 32;                 /* (while the screen is there already) */
				i = options();
				save_write();
			}
			else if (at == lines - 2)
			{
				sound_song = SOUND_FADE;
				song_late = 32;
				puzzle_room();
				i = 0;
			}
			else                                /* START; or CONTINUE, which with no act ended is the same */
				i = !at || !save_cleared || zones();
			song_late = 0;
			if (i)
			{
				sound_song = SOUND_NO_SONG;
				break;
			}
			sound_song = 0x21;
			put_picture(TITLE, FIRST_LINES, 0);
			title_hand = 1;                     /* (the picture's) */
			title_still = STILL;
		}
	}
	SMS_waitForVBlank();
	SMS_displayOff();
	SMS_useFirstHalfTilesforSprites(0);
	picture_shown = 0;
	return 0;

demo:
	SMS_useFirstHalfTilesforSprites(0);
	sound_song = SOUND_NO_SONG;
	fade_out(LINES, 0);
	return demo_start();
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
static unsigned char shown_count;
#define next_pieces screens_ram[0]              /* (80 bytes: some of [1] too) */
#define shown_pieces screen_buffer

/* Another pose for Sonic: send_pose is to bring its tiles to the buffer that is not shown. The same as the last asked for: nothing */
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

/* Three rows of the continue's cells for the screen's row: continue_step sends them in its next VBLANK, before any tiles */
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

/* The continue screen: nine numbers of 32 steps each, one less for each press of 2. Sonic taps his foot, then worries; with 1
   or START he runs off and it is 1; when the time is out he lies down and it is 0 */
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
		shade(LINES, level * 3, 0);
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
	fade_out(LINES, 0);
	SMS_waitForVBlank();
	SMS_displayOff();
	picture_shown = 0;
	return digit == 0xFF;
}

/* ---- the acts' cards (spa's title_cards.c): the zone's name is the background, which its scroll slides; Sonic and ACT 1 or 2
   are sprites. A step is 2 frames ---- */

#define CARD_SONIC_X 0x14
#define CARD_ACT_X 0x38
#define CARD_ROWS 5                             /* the name's first row and rows, with ZONE's */
#define CARD_ROWS_HIGH 7

static unsigned char card_bank, card_number, card_pose, card_x, sonic_card_x, act_card_x;   /* (card_x: how far to the right the name is) */

/* A picture of the cards' sprites at the screen's (x, y), y down, into the SAT: its pieces are X, Y and tile. Their bank is mapped */
static void card_image(unsigned char image, unsigned char x, unsigned char y)
{
	const unsigned char *piece = (const unsigned char *)CARD_SPRITES + 4 + image * 3;
	unsigned char count = *piece;
	piece = *(const unsigned char **)(piece + 1);
	for (; count; count--, piece += 3)
		SMS_addSprite((unsigned char)(48 + x + piece[0]), (unsigned char)(24 - 4 + y + piece[1]), piece[2]);
}

/* the sprites at their places, for the next VBLANK */
static void card_sprites(void)
{
	SMS_mapROMBank(picture_first_bank + CARDS + CARD_SPRITES_BANK);
	SMS_initSprites();
	card_image(card_pose, sonic_card_x, 0x60);
	if (card_number < 2)
		card_image(3 + card_number, act_card_x, 0x62);
	SMS_mapROMBank(card_bank);
}

/* the picture's last 4 columns, or nothing there: while the name is far to the right they would be seen at the left */
static void card_columns(unsigned char there)
{
	unsigned char row;
	for (row = CARD_ROWS; row < CARD_ROWS + CARD_ROWS_HIGH; row++)
		vram_out(0x3800 + ((row + 3) * 32 + 6 + 16) * 2, (const unsigned char *)(MAPS + (there ? row * 20 + 16 : 0)), 8);
}

/* act's card, in its place or (coming) before anything of it but Sonic is on the screen */
static void put_card(unsigned char act, unsigned char coming)
{
	const unsigned char *tiles;
	unsigned int count;

	card_number = card_places[act].number;
	card_pose = coming ? 0 : 2;
	card_x = coming ? 0x80 : 0;
	sonic_card_x = coming ? 0x50 : CARD_SONIC_X;
	act_card_x = coming ? (unsigned char)-0x1C : CARD_ACT_X;
	card_bank = picture_first_bank + CARDS + card_places[act].bank;
	put_hidden(CARDS + card_places[act].bank, card_places[act].at, 0);
	if (coming)
		card_columns(0);
	SMS_mapROMBank(picture_first_bank + CARDS + CARD_SPRITES_BANK);
	tiles = *(const unsigned char **)(CARD_SPRITES + 2);
	for (count = 0; count < *(const unsigned int *)CARD_SPRITES; count += 8, tiles += 256)
		vram_out(0x2000 + count * 32, tiles, 0);
	card_sprites();
	SMS_copySpritestoSAT();
	SMS_setBGScrollX(card_x);
	show_picture(LINES);
}

/* The act START goes to (pictures.h): what was picked in the menu; or, the cheat in and 2 held, the acts' cards one by one; or the first act */
unsigned char pictures_select(void) __banked
{
	unsigned char act = 0, was = 0xFF, now;
	const unsigned char last = acts_count - 1;

	if (picked)
		return picked & PICKED_SPECIAL ? picked : picked - 1;
	if (!cheat_on || !(SMS_getKeysStatus() & PORT_A_KEY_2))
		return 0;
	for (;;)
	{
		put_card(act, 0);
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
			act = act == last ? 0 : act + 1;
		else
			act = act ? act - 1 : last;
	}
}

static unsigned char act_song_number(void)      /* (pictures_card's act is a number) */
{
	return act.song;
}

/* An act's card, 67 steps: the name slides in, the song starts, ACT n comes, Sonic takes his pose and all goes out. The screen is left off, and
   act_fade set: the act comes in from white */
void pictures_card(unsigned char act) __banked
{
	unsigned char step;

	put_card(act, 1);
	for (step = 0; step < 67; step++)
	{
		if (step == 22)                         /* Game_DelayBGM, 25 steps after the load */
		{
			sound_song = act_song_number();
			game_song_on = 1;
		}
		if (step >= 10 && step < 17)            /* TitleCard_Slide */
		{
			card_x = step == 16 ? 0 : card_x - 0x14;
			if (step >= 13)
				sonic_card_x = card_x + CARD_SONIC_X;
		}
		else if (step >= 21 && step < 26)       /* TCardAct_In */
			act_card_x = step == 25 ? CARD_ACT_X : act_card_x + 0x14;
		else if (step == 27 || step == 28)      /* TitleCard_Anim2 */
			card_pose++;
		else if (step >= 61)                    /* TitleCard_Out, TCardAct_Out */
		{
			card_x += 0x16;
			if (step < 63)
				sonic_card_x -= 0x16;
			else
				act_card_x -= 0x16;
		}
		card_sprites();
		wait_frame();
		SMS_setBGScrollX(card_x);
		SMS_copySpritestoSAT();
		wait_frame();
		if (step == 13)
			card_columns(1);
		else if (step == 64)
			card_columns(0);
	}
	SMS_waitForVBlank();
	act_fade = FADE_STEPS;
	SMS_displayOff();
	GG_setSpritePaletteColor(0, 0xFFF);
	SMS_setBGScrollX(0);
	SMS_initSprites();
	SMS_copySpritestoSAT();
	picture_shown = 0;
}

/* A step of the fade from white: act_fade less one, and the act's 32 colours that much of the way to white, through the text's colours
   (level.h). If the VBLANK has not taken the last ones it waits for the next step */
void pictures_fade(void) __banked
{
	unsigned char part[16], n;
	const unsigned int *from = (const unsigned int *)PALETTE_AT;
	unsigned int c;

	if (level_text_on)
		return;
	act_fade--;
	for (n = 0; n < 16; n++)
		part[n] = n + (((unsigned int)(unsigned char)(15 - n) * (unsigned char)(act_fade * 16) + 128) >> 8);
	SMS_mapROMBank(act_bank);
	for (n = 0; n < 32; n++, from++)
	{
		if (n == 16 && cur_player_chr)
			from = (const unsigned int *)PALETTE_TAILS_AT;
		c = *from;
		level_text_colours[n] = part[c & 15] | part[(unsigned char)c >> 4] << 4 | part[c >> 8] << 8;
	}
	level_text_count = 0;
	level_text_colours_on = 1;
	level_text_on = 1;
}

/* A row of the name table (64 bytes) from VRAM's address, and to it. The console's VDP loses what comes less than some 26 cycles after the
   byte before while it draws (the emulators do not): here it is 32, so no matter when the VBLANK ends */
static void row_from_vram(unsigned int address, unsigned int *to) __naked
{
	(void)address;
	(void)to;
	__asm
		ld	a, l                    ; HL: the address, its low byte first
		out	(0xBF), a
		ld	a, h                    ; (its two top bits at 0: to read)
		out	(0xBF), a
		ex	de, hl                  ; HL: where the bytes go
		ld	bc, #0x40BE             ; B: the bytes left, C: the VDP's data
		nop
		nop
	1$:	ini
		nop
		jr	NZ, 1$
		ret
	__endasm;
}

static void row_to_vram(unsigned int address, const unsigned int *from) __naked
{
	(void)address;
	(void)from;
	__asm
		ld	a, l
		out	(0xBF), a
		ld	a, h
		or	a, #0x40                ; to write
		out	(0xBF), a
		ex	de, hl
		ld	bc, #0x40BE
		nop
		nop
	1$:	outi
		nop
		jr	NZ, 1$
		ret
	__endasm;
}

/* The pause's band: on, three rows of the name table are kept in level_text_tiles and written over, with PAUSE in the middle of the screen;
   off, they are put back. It waits for a VBLANK and holds the interrupts off meanwhile (~13,000 cycles) */
void pictures_pause(unsigned char on) __banked
{
	static unsigned char first_row, letters;
	unsigned int *const kept = (unsigned int *)level_text_tiles;        /* (nobody's while the game stands) */
	unsigned int *const band = kept + 96;       /* the band's row to write (the buffer ends with it) */
	unsigned int *cell = kept;
	unsigned int address;
	unsigned char row, n;

	if (on)
	{
		first_row = (unsigned char)(((unsigned int)scroll_y + 24 + 60 + 4) >> 3);
		letters = (unsigned char)(48 + 60 + 4 - scroll_x) >> 3;
		for (n = 0; n < 32; n++)
			band[n] = 0x1800 + BAND_SLOT;   /* (over the sprites, in their colours) */
	}
	__asm__("halt");
	__asm__("di");
	for (row = 0; row < 3; row++)
	{
		address = 0x3800 + ((unsigned char)(first_row + row) % 28) * 64;
		if (on)
		{
			row_from_vram(address, cell);
			if (row)                            /* the word, in the middle row only */
				for (n = 0; n < 5; n++)
					band[(letters + n) & 31] = row == 1 ? 0x1900 + HUD_PAUSE_TILE + n : 0x1800 + BAND_SLOT;
			row_to_vram(address, band);
		}
		else
			row_to_vram(address, cell);
		cell += 32;
	}
	__asm__("ei");
}
