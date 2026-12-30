/* spa-gg: the act cleared (spa's DoActClear, Game_ClearPose and LoadTitleCard): the camera goes to the act's end, the
   player takes his pose, SONIC GOT THROUGH ACT n comes with the time's and the rings' bonus, they are counted into the
   score and the screen fades out.

   Spa has the text on plane 1. Here each of its cells is laid over the level's tile that is there, once the camera is
   still: the tile is read back from VRAM (a taken ring or the open capsule is then as it is seen), the text's pixels go
   over it (tools/convert_tally.py has them ready) and the result goes to a slot that screen does not use (level_text_...).
   A number's digit is laid again over the same tile each time it changes. In the boss's code bank. */
#include "tally.h"
#include "sound.h"
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "acts.h"
#include "anim.h"
#include "camera.h"
#include "game.h"
#include "goal.h"
#include "level.h"
#include "objects.h"
#include "player.h"
#include "sprites.h"
#include "object_sprites.h"
#include "tally_data.h"

enum { BEGIN, SETTLE, TEXT, WAIT, COUNT, END, FADE, CLEAR };       /* (tally.h has CLEAR's) */
uint8_t tally_phase, tally_then;

#define TEXT_CELLS 4                /* the text's cells a step */
#define NUMBERS 3
enum { TIME_BONUS, RING_BONUS, TOTAL };
#define NUMBER_X 10
#define DIGITS 8
#define HUNDREDS 5                  /* the digit of the hundreds: all of them are multiples of 100 */
#define BLANK 10
#define SETTLE_MOST 90              /* the steps SETTLE waits at most for all of it to be still: then, with the camera stopped, it goes on */

static uint8_t timer, posed, still, cell, sound_count, next_slot, first_row, first_column;
static uint16_t time_left, rings_left;          /* in hundreds */
static uint16_t song_left;                      /* LvlCS_ClearWait: Chaotic Space goes on after its song (ClearTmr) */
static uint8_t time_step;
static uint16_t card;                          /* where the glyphs of its card start (ACT 1, ACT 2 ...) */
static uint8_t entries[3 * TALLY_COLOURS];     /* each colour of the text in line 0 and in line 1 (Sonic's, Tails') */
static uint8_t digits[TOTAL][DIGITS];           /* the bonuses'; the score has its own (game.c) */
static uint8_t shown[NUMBERS][DIGITS], slots[NUMBERS][DIGITS];
static uint16_t under[NUMBERS][DIGITS];         /* the level's entry where a digit went, FFFFh: not read yet */
static uint16_t under_text[TALLY_CELLS];        /* and where its words did */
static const uint8_t number_y[NUMBERS] = { 10, 12, 15 };

/* TCard_TimeLims, TCard_TimeBonus: up to so many steps, so much, counted by so much */
static const struct { uint16_t limit, bonus; uint8_t step; } time_bonuses[] = {
	{ 0x384, 500, 3 }, { 0x546, 100, 2 }, { 0x708, 50, 1 }, { 0xA8C, 40, 1 }, { 0xE10, 30, 1 }, { 0x1518, 20, 1 },
	{ 0x1C20, 10, 1 }, { 0x2328, 5, 1 }, { 0xFFFF, 0, 1 }
};

static uint8_t read_count;                      /* read_vram's bytes */

/* read_count bytes from VRAM's address. The frame interrupt writes the VDP's address too: held off (~1,300 cycles for a tile) */
static void read_vram(uint16_t address, void *to) __naked
{
	(void)address;
	(void)to;
	__asm
		; at the entry HL: the address in VRAM; DE: where the bytes go
		ld	a, (_read_count)
		ld	b, a                        ; B: the bytes left
		di
		ld	a, l                        ; the address to the VDP: its low byte, then the high one
		out	(0xBF), a
		ld	a, h                        ; (its two top bits at 0: to read)
		out	(0xBF), a
		ex	de, hl                      ; HL: where the bytes go
		nop                             ; a wait before the first one
		nop
		nop
	00001$:
		in	a, (0xBE)                   ; a byte; the VDP goes on to the next by itself
		ld	(hl), a
		inc	hl
		djnz	00001$
		ei
		ret
	__endasm;
}

/* A tile mirrored left to right, by the table at TALLY_MIRROR_PAGE: each byte's bits the other way round */
static void mirror(uint8_t *tile) __naked
{
	(void)tile;
	__asm
		ex	de, hl                      ; DE: the tile (HL at the entry)
		ld	h, #TALLY_MIRROR_PAGE       ; HL: the table, L the byte looked for
		ld	b, #32                      ; B: the bytes left of the tile
	00011$:
		ld	a, (de)
		ld	l, a
		ld	a, (hl)                     ; the byte mirrored, in its place
		ld	(de), a
		inc	de
		djnz	00011$
		ret
	__endasm;
}

static uint8_t lay_entry;                       /* lay's: the colour's entry in its line, 0 to 15 */

/* The pixels of one colour of a glyph (8 rows) over the tile, in the entry lay_entry: each of its 4 bits is a plane; ~2,000 cycles */
static void lay(uint8_t *tile, const uint8_t *rows) __naked
{
	(void)tile;
	(void)rows;
	__asm
		; at the entry HL: the tile, 4 bytes a row, one for each plane; DE: the 8 rows of the glyph
		ld	b, #8                       ; B: the rows left
	00021$:
		push	bc
		ld	a, (de)
		inc	de
		ld	c, a                        ; C: the pixels of the row that take the colour
		cpl                             ; (B: the others, which nothing below uses)
		ld	b, a
		push	de
		ld	a, (_lay_entry)
		ld	e, a                        ; E: the entry, its next bit the lowest
		.rept	4                       ; the 4 planes of the row
		ld	a, (hl)
		or	a, c                        ; those pixels at 1 in the plane
		rrc	e                           ; the bit of the entry for this plane
		jr	C, .+3                      ; 1: they stay so (the next instruction is jumped over)
		xor	a, c                        ; 0: they go to 0
		ld	(hl), a
		inc	hl
		.endm
		pop	de
		pop	bc
		djnz	00021$
		ret
	__endasm;
}

/* The next slot no cell of the screen has (FFh: there is no other) */
static uint8_t take_slot(void)
{
	uint8_t slot;
	SMS_mapROMBank(act_bank);
	slot = ((const uint8_t *)TALLY_SLOTS_AT)[next_slot++];
	SMS_mapROMBank(TALLY_BANK);
	return slot;
}

/* A cell of the Pocket's screen in the name table */
static uint16_t place_of(uint8_t x, uint8_t y)
{
	uint8_t row = first_row + y;
	while (row >= 28)
		row -= 28;
	return row * 32 + ((first_column + x) & 31);
}

/* The level's entry again in the cell; the slot is not used any more: an act that goes on has its own tile to bring there again */
extern unsigned char variant_in[];              /* level.c's: FFh, none */
static void take_away(uint8_t x, uint8_t y, uint8_t slot, uint16_t entry)
{
	variant_in[slot] = 0xFF;
	level_text_slots[level_text_count] = slot;
	level_text_places[level_text_count] = place_of(x, y);
	level_text_entries[level_text_count] = entry;
	level_text_count++;
}

/* The glyph over the cell (x, y) of the Pocket's screen, in the slot; *entry: the level's there, FFFFh to read it. The
   tile is read as it is seen, flips and all, so what is made needs none; it goes to level_text_... for the next VBLANK */
static void put(uint8_t x, uint8_t y, uint8_t glyph, uint8_t slot, uint16_t *entry)
{
	const uint8_t made = level_text_count;
	uint8_t *tile = level_text_tiles + made * 32;
	const uint8_t *from, *in_line = entries;
	uint8_t line, k;
	uint16_t number = glyph;
	uint16_t cell_entry, swap, *top, *bottom;
	const uint16_t place = place_of(x, y);

	if (*entry == 0xFFFF)
	{
		read_count = 2;
		read_vram(0x3800 + place * 2, entry);
	}
	cell_entry = *entry;
	line = (cell_entry >> 8) & 8;
	read_count = 32;
	read_vram((cell_entry & 0x1FF) * 32, tile);
	if (cell_entry & 0x200)
		mirror(tile);
	if (cell_entry & 0x400)
		for (top = (uint16_t *)tile, bottom = top + 14, k = 4; k; k--, bottom -= 4)
		{
			swap = *top;
			*top++ = *bottom;
			*bottom++ = swap;
			swap = *top;
			*top++ = *bottom;
			*bottom++ = swap;
		}
	if (line)
		in_line += cur_player_chr ? 2 * TALLY_COLOURS : TALLY_COLOURS;
	if (glyph >= TALLY_CELLS)
		number += TALLY_DIGITS - TALLY_CELLS;
	else
	{
		if (cur_player_chr)
			number += TALLY_CELLS;
		number += card;
	}
	from = ((const uint8_t *const *)TALLY_GLYPHS_AT)[number];
	for (k = *from++; k; k--, from += 9)
	{
		lay_entry = in_line[*from];
		lay(tile, from + 1);
	}
	level_text_slots[made] = slot;
	level_text_places[made] = place;
	level_text_entries[made] = slot | line << 8;
	level_text_count = made + 1;
}

/* A bonus's digits, from its hundreds (up to 999) */
static void set_number(uint8_t *to, uint16_t hundreds)
{
	memset(to, 0, DIGITS);
	while (hundreds >= 100)
	{
		hundreds -= 100;
		to[HUNDREDS - 2]++;
	}
	while (hundreds >= 10)
	{
		hundreds -= 10;
		to[HUNDREDS - 1]++;
	}
	to[HUNDREDS] = (uint8_t)hundreds;
}

/* So many hundreds (up to 9) less in a number's digits, which has as many or more */
static void take_from(uint8_t *number, uint8_t hundreds)
{
	uint8_t *digit = number + HUNDREDS;
	if (*digit >= hundreds)
	{
		*digit -= hundreds;
		return;
	}
	*digit += 10 - hundreds;
	while (!*--digit)
		*digit = 9;
	(*digit)--;
}

/* TCard_ShowNums: the digits that changed; 1 when all of them are in */
static uint8_t show_numbers(void)
{
	uint8_t n, k, digit, leading;
	const uint8_t *number;
	for (n = 0; n < NUMBERS; n++)
	{
		number = n == TOTAL ? score_digits : digits[n];
		leading = 1;
		for (k = 0; k < DIGITS; k++)
		{
			digit = *number++;
			if (digit || k == DIGITS - 1)
				leading = 0;
			if (leading)
				digit = BLANK;
			if (digit == shown[n][k])
				continue;
			if (level_text_count == TEXT_TILES)
				return 0;
			if (!slots[n][k])
			{
				slots[n][k] = take_slot();
			}
			shown[n][k] = digit;
			put(NUMBER_X + k, number_y[n], TALLY_CELLS + digit, slots[n][k], &under[n][k]);
		}
	}
	return 1;
}

/* The tally's first step: its song and the two bonuses, by the time and the rings; no digit is on the screen yet */
static void begin(void)
{
	uint8_t n = 0;
	sound_fast = 0;
	sound_song = 0x24;
	song_left = 0;
	if (cur_level == 0x0D)
	{
		sound_song = 0x25;
		song_left = 300;
	}
	while (level_time >= time_bonuses[n].limit)
		n++;
	time_left = time_bonuses[n].bonus;
	time_step = time_bonuses[n].step;
	rings_left = ring_count;
	set_number(digits[TIME_BONUS], time_left);
	set_number(digits[RING_BONUS], rings_left);
	memset(shown, BLANK, sizeof shown);
	memset(slots, 0, sizeof slots);
	memset(under, 0xFF, sizeof under);
	posed = still = cell = 0;
	timer = SETTLE_MOST;
}

/* The two lines of colours: the text's (or the act's), and the sprites' as they are */
static void colours(uint8_t text)
{
	SMS_mapROMBank(act_bank);
	memcpy(level_text_colours + 16, (const void *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32), 32);
	memcpy(level_text_colours, (const void *)PALETTE_AT, 32);
	if (text)
	{
		memcpy(level_text_colours, (const void *)TALLY_LINE_AT, 32);
		memcpy(entries, (const void *)TALLY_ENTRIES_AT, sizeof entries);
		next_slot = 0;
		card = *(const uint8_t *)TALLY_CARD_AT * (2u * TALLY_CELLS);
	}
	if (goal_state && !act.zone)                /* (goal.c changes it only there: in the others it is a colour of the act's) */
		level_text_colours[16 + 9] = level_patch_colours[1];    /* the capsule's yellow */
	level_text_colours_on = 1;
}

/* A step of the fade out: the red, the green and the blue of the 32 colours 2 less each (of 15): black after 8 */
static void darker(void)
{
	uint16_t *colour = level_text_colours, c;
	uint8_t n, k, low;
	for (n = 32; n; n--)
	{
		c = *colour;
		low = (uint8_t)c;
		if (low & 0x0F)
			low -= low & 0x0E ? 2 : 1;
		if (low & 0xF0)
			low -= low & 0xE0 ? 0x20 : 0x10;
		k = c >> 8;
		if (k)
			k -= k & 0x0E ? 2 : 1;
		*colour++ = low | k << 8;
	}
	level_text_colours_on = 1;
}

/* TCard_Tally: a step of the count; 1 when both bonuses are spent */
static uint8_t count(void)
{
	uint8_t step, k, sum, carry;
	uint8_t *number;
	if (pad_hold & (PAD_A | PAD_B))             /* TCard_TallyAll */
	{
		for (step = 0; step < TOTAL; step++)
		{
			carry = 0;
			number = digits[step];
			for (k = HUNDREDS + 1; k--;)
			{
				sum = score_digits[k] + number[k] + carry;
				carry = sum >= 10;
				score_digits[k] = carry ? sum - 10 : sum;
				number[k] = 0;
			}
		}
		time_left = rings_left = 0;
		return 1;
	}
	if (!time_left && !rings_left)
		return 1;
	if (time_left)
	{
		step = time_left < time_step ? (uint8_t)time_left : time_step;
		time_left -= step;
		take_from(digits[TIME_BONUS], step);
		game_score(HUNDREDS, step);
	}
	if (rings_left)                             /* (GetCountStep always says one ring) */
	{
		rings_left--;
		take_from(digits[RING_BONUS], 1);
		game_score(HUNDREDS, 1);
	}
	if (++sound_count == 3)                     /* TallySnd_Main */
	{
		sound_count = 0;
		OBJECT_SOUND(0xA8);
	}
	return 0;
}

/* Game_InitOvrTxt to Game_FadeOut: the words come from the right, 4 pixels a step, stay D2h steps (1Eh TIME OVER; any button
   ends it) and the screen goes dark. The phases are the tally's: no act ends once he is dead */
#define OVER_X 0x50
#define OVER_Y 0x4C
static uint8_t over_text, over_held;
static int16_t over_x;

/* 1 when the screen is dark. A death with no words goes straight to the fade; its 8 steps darker are 3 steps apart */
uint8_t over_step(void) __banked
{
	if (tally_phase == BEGIN)
	{
		over_text = life_count <= 1 ? FRAME_GameOver : death_mode == 2 ? FRAME_TimeOver : 0;
		over_held = SPRITE_NONE;
		over_x = 0xF0;
		timer = life_count <= 1 ? 0xD2 : 0x1E;
		tally_phase = over_text ? TEXT : END;
		if (life_count <= 1)
		{
			sound_fast = 0;
			sound_song = 0x30;
		}
	}
#ifdef DIRECT                                   /* (the checks' ROM goes on at once) */
	if (!over_text)
		return 1;
#endif
	if (over_text)
		sprites_draw(over_text * 4, over_x, OVER_Y, &over_held);
	switch (tally_phase)
	{
	case TEXT:
		over_x -= 4;
		if (over_x <= OVER_X)
			tally_phase = WAIT;
		break;
	case WAIT:
		if (pad_press & (PAD_A | PAD_B))
			sound_song = SOUND_FADE;
		else if (--timer)
			break;
		/* fallthrough */
	case END:
		while (level_text_on)
			__asm__("halt");
		tally_phase = FADE;
		cell = 8;
		timer = 1;
		level_text_count = 0;
		colours(0);
		level_text_on = 1;
		break;
	case FADE:
		if (--timer)
			break;
		if (!cell--)
			return 1;
		while (level_text_on)
			__asm__("halt");
		timer = 3;
		darker();
		level_text_on = 1;
		break;
	}
	return 0;
}

/* The act's end, a step: with act_cleared 1 only the camera goes to the act's end. With 2 the phases, tally_phase: his pose and the camera
   still for 4 steps (SETTLE), the words and the numbers over the level (TEXT), 60 steps (WAIT), the count into the score (COUNT), 30 steps and
   what is left of Chaotic Space's song (END), and the fade (FADE) or, when the act goes on (tally_then), the text away (CLEAR). 1: over */
uint8_t tally_step(void) __banked
{
	const uint8_t *place;
	uint8_t places[TEXT_CELLS * 2], count_cells;
	uint16_t entry;
	uint8_t n;

	/* DoActClear: the camera stays at the act's end (4 pixels a step to it) */
	if (cam.min_x < cam.max_x)
		cam.min_x = cam.pos_x + 4 < cam.max_x ? cam.pos_x + 4 : cam.max_x;
	if (act_cleared < 2)
		return 0;
	if (tally_then == TALLY_OVER)
		return 1;
	if (tally_phase == BEGIN && tally_then == TALLY_END)
	{
		while (level_text_on)
			__asm__("halt");
		level_text_count = 0;
		colours(0);
		level_text_on = 1;
		tally_phase = FADE;
		cell = 8;
		timer = 1;
		tally_then = 0;
		return 0;
	}
	if (tally_phase == BEGIN)
	{
		begin();
		tally_phase = SETTLE;
	}
	if (song_left)
		song_left--;
	if (!posed)
		posed = player_clear_pose();
	if (tally_phase == SETTLE)
	{
		if (posed && cam.pos_x == cam.last_x && cam.pos_y == cam.last_y && !(cam.speed_x | cam.speed_y)
		    && queue_head == queue_end && tile_queue_head == tile_queue_end)
			still++;
		else
			still = 0;
		if (timer)
			timer--;
		if (still < 4 && (timer || !posed || cam.pos_x != cam.last_x || cam.pos_y != cam.last_y))
			return 0;
		tally_phase = TEXT;
		first_column = (uint8_t)((camera_x + 4) >> 3);
		entry = camera_y >> 3;
		while (entry >= 28)
			entry -= 28;
		first_row = (uint8_t)entry;
		colours(1);
		return 0;
	}
	while (level_text_on)                       /* the last step's go in the next VBLANK */
		__asm__("halt");
	SMS_mapROMBank(TALLY_BANK);
	level_text_count = 0;
	switch (tally_phase)
	{
	case TEXT:
		SMS_mapROMBank(act_bank);
		count_cells = *(const uint8_t *)TALLY_COUNT_AT;
		memcpy(places, (const uint8_t *)TALLY_CELLS_AT + cell * 2, sizeof places);
		SMS_mapROMBank(TALLY_BANK);
		place = places;
		for (n = TEXT_CELLS; n && cell < count_cells; n--, cell++, place += 2)
		{
			entry = 0xFFFF;
			put(place[0], place[1], cell, take_slot(), &entry);
			under_text[cell] = entry;
		}
		if (n && show_numbers())
		{
			tally_phase = WAIT;
			timer = 0x3C;
			sound_count = 2;
		}
		break;
	case WAIT:
		if (!--timer)
			tally_phase = COUNT;
		break;
	case COUNT:
		n = count();
		if (show_numbers() && n)
		{
			OBJECT_SOUND(0xA6);
			tally_phase = END;
			timer = 0x1E;
		}
		break;
	case END:
		if (timer)
			timer--;
		if (!timer && !song_left)
		{
			tally_phase = tally_then ? CLEAR : FADE;
			cell = tally_then ? 0 : 8;
			next_slot = 0;
			timer = 1;
		}
		break;
	case CLEAR:                                 /* the words go away as they came, then each number in a step */
		SMS_mapROMBank(act_bank);
		count_cells = *(const uint8_t *)TALLY_COUNT_AT;
		memcpy(places, (const uint8_t *)TALLY_CELLS_AT + cell * 2, sizeof places);
		SMS_mapROMBank(TALLY_BANK);
		if (cell < count_cells)
		{
			place = places;
			for (n = TEXT_CELLS; n && cell < count_cells; n--, cell++, place += 2)
				take_away(place[0], place[1], take_slot(), under_text[cell]);
			break;
		}
		if (timer <= NUMBERS)
		{
			for (n = 0; n < DIGITS; n++)
				if (slots[timer - 1][n])
					take_away(NUMBER_X + n, number_y[timer - 1], slots[timer - 1][n], under[timer - 1][n]);
			timer++;
			break;
		}
		if (cur_level == 0x0D)                  /* LvlCS_AfterClr: what follows is ending.c's */
		{
			tally_then = 0;
			return 1;
		}
		colours(0);
		tally_phase = BEGIN;
		tally_then = TALLY_GONE;
		act_cleared = 1;
		break;
	case FADE:
		if (--timer)
			break;
		if (!cell--)
			return 1;
		timer = 3;
		darker();
		break;
	}
	if (level_text_count | level_text_colours_on)
		level_text_on = 1;
	return 0;
}
