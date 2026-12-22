/* spa-gg: the endings and the credits (spa's endings.c), and two scenes between acts, recordings of spa's: the one after Knuckles
   (boss_knuckles.c's KnuxCutscn_*: tools/convert_ruin.py) and the one before Chaotic Space (endings.c's CSIntro_*: tools/convert_chaos.py). Its pictures, streams of tiles and sprites are tools/convert_ending.py's
   (ending_bankN.bin; the formats are there). A code bank of its own. As pictures.c's screens it writes the VDP itself, in VBLANK, and counts in frames.

   The Game Gear has one background where spa has two, so the sky stands still while the credits' text goes up beside it (it moves
   before and after), and CONGRATULATIONS! comes up a cell at a time. */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "ending.h"
#include "ending_data.h"
#include "pictures.h"
#include "sound.h"

#define BLACK 0
#define WHITE 0xFF
#define STREAM_END 0xFF
#define STREAM_NEXT 0xFE
#define CELL(column, row) (0x3800 + (((row) + 3) * 32 + (column)) * 2)      /* a row of the picture; its columns are from 6 on */
#define FIRE (PORT_A_KEY_1 | PORT_A_KEY_2 | 0x80)
#define PUT(set, from) put_set(set##_BANK, set##_AT, from)
#define SPRITES(name) (sprites_bank = name##_BANK, sprites_at = (const unsigned char *)name##_AT)
#define STREAM(name) (stream_bank = name##_BANK, stream_at = (const unsigned char *)name##_AT)

/* a page of 1 KB in the acts' variables (tools/build.py's over_acts); ending_main.c's ROM has none */
#ifdef SS_RAM
#define RING_PAGE ((SS_RAM + 0x3FF) / 1024 * 4)
_Static_assert(RING_PAGE * 256u + 0x400 <= SS_RAM + SS_RAM_SIZE, "tools/build.py's over_acts: no room for the ring");
#else
#define RING_PAGE 0xD8
#endif
#define RING (RING_PAGE * 256u)

extern unsigned char SpriteTableY[64], SpriteTableXN[128];
__sfr __at 0x00 start_port;                     /* bit 7: START, 0 when it is held */

static unsigned char lines[2][64];              /* the picture's 2 lines of colours; the blast's in its other light */
static unsigned char shaded[64];
static unsigned char sprites_bank, sprite_count, sprites_due;
static const unsigned char *sprites_at;
static unsigned char stream_bank;
static const unsigned char *stream_at;          /* 0: none */
static unsigned char last_keys, pressed;
static unsigned char row_step, each;
static unsigned int set_more;                   /* a set has these bytes of other rows of cells before its tiles */

/* count bytes (0: 256) to VRAM, in VBLANK or with the screen off: 16 at a time, 17 cycles a byte */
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
		pop	af                  ; a = count
		push	hl
		ex	de, hl
		ld	c, #0xBE
		ld	d, a
		rrca
		rrca
		rrca
		rrca
		and	a, #15
		jr	NZ, 1$
		or	a, d
		jr	NZ, 3$              ; less than 16
		ld	a, #16
	1$:	ld	e, a
	2$:	outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		dec	e
		jp	NZ, 2$
		ld	a, d
	3$:	and	a, #15
		ret	Z
		ld	b, a
		otir
		ret
	__endasm;
}

/* a set's tiles (convert_ending.py's packed), to VRAM's start with the screen off; three: their fourth plane is 0 and is not there. What has
   come out last is in RING, 1 KB */
static void unpack(const unsigned char *from, unsigned char three) __naked
{
	(void)from; (void)three;
	__asm
		pop	de
		dec	sp
		pop	af                  ; a = three
		push	de
		or	a, a
		jr	Z, 1$
		ld	a, #3
	1$:	ld	(_each), a          ; the bytes between two of a plane 0 (0: none)
		.db	0x08                ; ex af, af: af has them left (no interrupt uses it)
		xor	a, a
		out	(0xBF), a
		ld	a, #0x40
		out	(0xBF), a
		ld	de, #RING_PAGE * 256
		ld	c, #1               ; the flags left, under a 1
	2$:	srl	c
		jr	NZ, 3$
		ld	c, (hl)
		inc	hl
		scf
		rr	c
	3$:	jr	NC, 4$
		ld	b, #1
		call	9$
		jr	2$
	4$:	push	bc
		ld	c, (hl)
		inc	hl
		ld	a, (hl)
		inc	hl
		ld	b, a
		and	a, #63
		jr	Z, 8$
		push	hl
		push	af
		ld	a, b
		rlca
		rlca
		and	a, #3
		ld	b, a                ; bc: how far back
		ld	l, e
		ld	h, d
		or	a, a
		sbc	hl, bc
		ld	a, h
		and	a, #3
		or	a, #RING_PAGE
		ld	h, a
		pop	af
		add	a, #2
		ld	b, a
		call	9$
		pop	hl
		pop	bc
		jr	2$
	8$:	pop	bc
		ret

	9$:	ld	a, (hl)             ; b bytes from hl on; hl goes round the ring if it is in it
		inc	hl
		ld	(de), a
		out	(0xBE), a
		inc	e
		jr	NZ, 10$
		inc	d
		ld	a, d
		and	a, #3
		or	a, #RING_PAGE
		ld	d, a
	10$:	.db	0x08
		dec	a
		jr	NZ, 11$
		ld	a, (_each)
		or	a, a
		jr	Z, 11$
		xor	a, a
		out	(0xBE), a
		ld	a, (_each)
	11$:	.db	0x08
		ld	a, h
		cp	a, #RING_PAGE + 4
		jr	NZ, 12$
		ld	h, #RING_PAGE
	12$:	djnz	9$
		ret
	__endasm;
}

/* rows of cells of wide bytes each, one under the other in the name table; in ROM they are row_step bytes apart */
static void put_block(unsigned int address, const unsigned char *from, unsigned char wide, unsigned char rows)
{
	for (; rows; rows--, address += 64, from += row_step)
		vram_out(address, from, wide);
}

/* ---- a frame ---- */

/* the stream's next VBLANK */
static void stream_out(void)
{
	unsigned char chunks, count;
	unsigned int address;
	SMS_mapROMBank(stream_bank);
	if (*stream_at == STREAM_NEXT)
	{
		SMS_mapROMBank(++stream_bank);
		stream_at = (const unsigned char *)0x8000;
	}
	chunks = *stream_at++;
	if (chunks == STREAM_END)
	{
		stream_at = 0;
		return;
	}
	for (; chunks; chunks--)
	{
		address = *(const unsigned int *)stream_at;
		count = stream_at[2];
		stream_at += 3;
		vram_out(address, stream_at, count);
		stream_at += count ? count : 256;
	}
}

static void stream_all(void)                    /* (with the screen off) */
{
	while (stream_at)
		stream_out();
}

static void sprites_out(void)
{
	if (!sprites_due)
		return;
	sprites_due = 0;
	SpriteTableY[sprite_count] = 0xD0;          /* (never 64) */
	vram_out(0x3F00, SpriteTableY, sprite_count + 1);
	if (sprite_count)
		vram_out(0x3F80, SpriteTableXN, sprite_count * 2);
}

static void read_keys(void)
{
	unsigned char keys = (unsigned char)SMS_getKeysStatus() & 0x3F;
	if (!(start_port & 0x80))
		keys |= 0x80;
	pressed = keys & ~last_keys & FIRE;
	last_keys = keys;
}

/* a VBLANK more, with the sprites and the stream's part for it */
static void frame(void)
{
	SMS_waitForVBlank();
	sprites_out();
	if (stream_at)
		stream_out();
	read_keys();
}

static void frames(unsigned char count)
{
	for (; count; count--)
		frame();
}

/* the sprites' frame number at x, y of the picture: they go in the next VBLANK */
static void sprites_begin(void)
{
	sprite_count = 0;
	sprites_due = 1;
}

static void put_sprites(unsigned char number, int x, int y)
{
	const unsigned char *at;
	unsigned char *to = SpriteTableXN + sprite_count * 2;
	unsigned char count;
	int to_x, to_y;
	SMS_mapROMBank(sprites_bank);
	at = sprites_at + ((const unsigned int *)sprites_at)[number];
	x += 48;
	y += 23;
	for (count = *at++; count; count--, at += 3)
	{
		to_x = x + at[0];
		to_y = y + at[1];
		if (to_x < 41 || to_x > 207 || to_y < 16 || to_y > 167)
			continue;                           /* out of the picture */
		SpriteTableY[sprite_count++] = (unsigned char)to_y;
		*to++ = (unsigned char)to_x;
		*to++ = at[2];
	}
}

/* ---- pictures and their light ---- */

/* the lines of colours, level fifteenths of the way from from (BLACK or WHITE) to what they are */
static void light(unsigned char which, unsigned char from, unsigned char level)
{
	unsigned char scale[16], i, c;
	const unsigned char *at = lines[which];
	for (i = 0; i < 16; i++)
		scale[i] = from ? 15 - (unsigned char)((unsigned char)(15 - i) * level) / 15 : (unsigned char)(i * level) / 15;
	for (i = 0; i < 64; i++)
	{
		c = *at++;
		shaded[i] = scale[c & 15] | scale[c >> 4] << 4;
	}
}

static void light_out(void)
{
	GG_loadBGPalette(shaded);
	GG_loadSpritePalette(shaded + 32);
}

/* the screen off, all of it from's colour, and a set's picture in; the caller sends its sprites' tiles and shows it */
static void put_set(unsigned char bank, unsigned int at, unsigned char from)
{
	const unsigned char *set = (const unsigned char *)at;
	unsigned int count;
	unsigned char blocks, line;
	SMS_waitForVBlank();
	SMS_displayOff();
	memset(shaded, from, sizeof shaded);
	light_out();
	SMS_mapROMBank(bank);
	count = *(const unsigned int *)set;
	memcpy(lines[0], set + 2, 64);
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(0);
	sprite_count = 0;
	sprites_due = 1;
	sprites_out();
	for (line = 0; line < 28; line++)           /* around the picture, its first cell: it has the backdrop's colour or does not show */
		for (blocks = 0; blocks < 32; blocks++)
			vram_out(0x3800 + line * 64 + blocks * 2, set + 66, 2);
	row_step = 40;
	put_block(CELL(6, 0), set + 66, 40, 18);
	set += 66 + 720;
	unpack(set + set_more, count >> 15);
}

static void show(void)
{
	SMS_waitForVBlank();
	light_out();
	SMS_displayOn();
}

/* the picture comes from from's colour, or goes to it, a fifteenth every so many frames */
static void fade_in(unsigned char from, unsigned char each)
{
	unsigned char level;
	for (level = 1; level < 16; level++)
	{
		light(0, from, level);
		frames(each);
		light_out();
	}
}

static void fade_out(unsigned char each)
{
	unsigned char level;
	for (level = 15; level--;)
	{
		light(0, BLACK, level);
		frames(each);
		light_out();
	}
}

/* ---- the endings' pictures ---- */

static const struct { unsigned char bank; unsigned int at; } stills[2][3] = {
	{ { STILL_BAD_0_BANK, STILL_BAD_0_AT }, { STILL_BAD_1_BANK, STILL_BAD_1_AT }, { STILL_BAD_2_BANK, STILL_BAD_2_AT } },
	{ { STILL_GOOD_0_BANK, STILL_GOOD_0_AT }, { STILL_GOOD_1_BANK, STILL_GOOD_1_AT }, { STILL_GOOD_2_BANK, STILL_GOOD_2_AT } } };

static void show_stills(unsigned char good)
{
	unsigned char n, from = WHITE;
	for (n = 0; n < 3; n++)
	{
		put_set(stills[good][n].bank, stills[good][n].at, from);
		show();
		fade_in(from, 4);
		frames(good ? 124 : 34);
		fade_out(4);
		from = BLACK;
	}
}

static const unsigned char propeller[4] = { 0, 1, 1, 2 };

/* the bad one's: the fire comes down through the night, behind Sonic and Tails's plane */
static void night(void)
{
	unsigned char t;
	int x = 160;
	PUT(NIGHT, BLACK);
	STREAM(NIGHT_SPRITES);
	stream_all();
	SPRITES(NIGHT_PLANE);
	show();
	OBJECT_SOUND(0xD5);
	fade_in(BLACK, 2);
	for (t = 0; t < 122; t++)
	{
		if (!(t & 1))
		{
			sprites_begin();
			put_sprites(propeller[t >> 1 & 3], x--, 7);
		}
		if (t == 36)
			STREAM(NIGHT_FIRE);
		if (t == 60)
			OBJECT_SOUND(0xD4);
		frame();
	}
	stream_at = 0;
}

/* and what it does where it falls: all in two lights by turns */
static void blast(void)
{
	unsigned char level = 0, wait = 0, lit = 0, from = WHITE;
	unsigned int t;
	int x = 96;
	PUT(BLAST, WHITE);
	SMS_mapROMBank(BLAST_FLASH_BANK);
	memcpy(lines[1], (const unsigned char *)BLAST_FLASH_AT, 64);
	STREAM(BLAST_SPRITES);
	stream_all();
	SPRITES(BLAST_PLANE);
	show();
	for (t = 0; t < 164 + 45; t++)              /* a step is 2 frames */
	{
		if (t < 164)
		{
			if (++wait == 3 && level < 15)
			{
				level++;
				wait = 0;
			}
		}
		else
		{
			from = BLACK;
			if (++wait >= 3)
			{
				level--;
				wait = 0;
			}
		}
		lit ^= 1;
		light(lit ^ 1, from, level);
		sprites_begin();
		if (x > -48)
			put_sprites(propeller[(unsigned char)t & 3], x--, 7);
		frame();
		light_out();
		frame();
	}
}

/* ---- the credits ---- */

static unsigned char ride_at, ride_time;        /* the propeller's step; the plane's place up and down as it flies */

/* the plane at x, y: with Sonic on it (first 0) or alone */
static void ride(unsigned char first, int x, int y)
{
	ride_at++;
	put_sprites(first + propeller[ride_at >> 1 & 3], x, y);
}

static unsigned char bob(void)                  /* 3 pixels up and down, 24 frames each way */
{
	if (++ride_time == 48)
		ride_time = 0;
	return (ride_time < 24 ? ride_time : (unsigned char)(48 - ride_time)) >> 3;
}

static void flying(int x)                       /* the plane for the next VBLANK */
{
	sprites_begin();
	ride(0, x, 46 - bob());
}

/* a column of the name table, in VBLANK: black, or the sky's own */
static void put_column(unsigned char column, unsigned char black)
{
	static const unsigned int cell = BLACK_CELL;
	const unsigned char *from = (const unsigned char *)&cell;
	unsigned char row;
	unsigned int address = CELL(column, 0);
	if (!black)
	{
		SMS_mapROMBank(SKY_CELLS_BANK);
		from = (const unsigned char *)SKY_CELLS_AT + (column - 6 & 31) * 2;
	}
	for (row = 18; row; row--, address += 64)
	{
		vram_out(address, from, 2);
		if (!black)
			from += 64;
	}
}

/* rows of the text: the 18 bytes of each, 72 apart in the ROM */
static void put_text(unsigned int address, const unsigned char *from, unsigned char rows) __naked
{
	(void)address; (void)from; (void)rows;
	__asm
		ex	de, hl              ; hl: from, de: address
		pop	bc
		dec	sp
		pop	af
		push	bc
		ld	c, #0xBE
	1$:	push	af
		ld	a, e
		out	(0xBF), a
		ld	a, d
		or	a, #0x40
		out	(0xBF), a
		.rept	18
		outi
		.endm
		ld	a, #54              ; the next row, in this place
		add	a, l
		ld	l, a
		jr	NC, 2$
		inc	h
	2$:	ld	a, #64
		add	a, e
		ld	e, a
		jr	NC, 3$
		inc	d
	3$:	pop	af
		dec	a
		jp	NZ, 1$
		ret
	__endasm;
}

/* the text goes up, 2 pixels every 3 frames: its rows are in the ROM in each of their 4 places in a cell */
static void roll(void)
{
	static unsigned char empty[TEXT_COLUMNS * 2];
	unsigned char i, place, first, count, row;
	unsigned int step;
	int top;
	for (i = 0; i < sizeof empty; i += 2)
		*(unsigned int *)(empty + i) = BLACK_CELL;
	STREAM(TEXT_TILES);
	for (step = 0; step < (TEXT_ROWS + 18) * TEXT_PLACES; step++)
	{
		const unsigned char *from;
		top = (int)(step >> 2) - 18;
		place = (unsigned char)step & 3;
		first = top < 0 ? (unsigned char)-top : 0;              /* the first row of the picture with text, and how many */
		row = top < 0 ? 0 : (unsigned char)top;
		count = 18 - first;
		if (count > TEXT_ROWS - row)
			count = TEXT_ROWS - row;
		from = (const unsigned char *)TEXT_AT + (unsigned int)row * (TEXT_COLUMNS * 2 * TEXT_PLACES) + place * (TEXT_COLUMNS * 2);
		flying(12);
		SMS_waitForVBlank();
		SMS_mapROMBank(TEXT_BANK);
		if (count)
			put_text(CELL(PANEL + 1, first), from, count);
		first += count;
		if (first < 18)
			vram_out(CELL(PANEL + 1, first), empty, sizeof empty);
		read_keys();
		if (pressed)
			break;
		frame();
		flying(12);
		frame();
	}
	stream_at = 0;
	row_step = 0;
	SMS_waitForVBlank();
	put_block(CELL(PANEL + 1, 0), empty, sizeof empty, 18);
}

static void credits(void)
{
	unsigned char t, scrolled;
	int x = 184;
	PUT(SKY, BLACK);
	SMS_mapROMBank(SKY_CELLS_BANK);
	row_step = 64;
	put_block(CELL(6, 0), (const unsigned char *)SKY_CELLS_AT, 52, 18);         /* the picture's columns 0 to 25, then the rest */
	put_block(CELL(0, 0), (const unsigned char *)SKY_CELLS_AT + 52, 12, 18);
	STREAM(RIDE_TILES);
	stream_all();
	SPRITES(RIDE);
	ride_at = ride_time = 0;
	sound_song = 0x20;
	show();
	for (t = 0; t < 128; t++)                   /* the sky goes past and the plane comes in */
	{
		if (t < 30 && !(t & 1))
			light(0, BLACK, (t >> 1) + 1);
		sprites_begin();
		ride(0, x--, 46);
		frame();
		if (t < 30 && !(t & 1))
			light_out();
		SMS_setBGScrollX((unsigned char)((unsigned int)(t + 1) * 3 >> 3));
	}
	for (t = 0; t < 80; t++)                    /* the panel comes over it, a column every 4 frames */
	{
		if (x > 12)
		{
			x--;
			sprites_begin();
			ride(0, x, 46);
		}
		else
			flying(12);
		frame();
		if (t < 40 && !(t & 3))
			put_column(19 - (t >> 2), 1);
	}
	roll();
	STREAM(SKY_TILES);                          /* what the text's were over */
	while (stream_at)
	{
		flying(12);
		frame();
	}
	for (t = 0; t < 40; t++)
	{
		flying(12);
		frame();
		if (!(t & 3))
			put_column(PANEL + (t >> 2), 0);
	}
	for (t = 1; t <= 64; t++)
	{
		flying(12);
		frame();
		scrolled = SKY_FLOWN + (t * 3 >> 3);
		SMS_setBGScrollX(scrolled);
	}
}

/* CONGRATULATIONS! comes up, the plane goes down, and he jumps off it */
static void congratulations(void)
{
	unsigned char t;
	int x = 345, y = 780, speed = -38;          /* the ball's, by 10 */
	STREAM(WORD);
	for (t = 0; t < 90; t++)
	{
		sprites_begin();
		ride(0, 12, 46 + (t < 76 ? t >> 1 : 38));
		frame();
	}
	for (t = 0; t < 29; t++)
	{
		sprites_begin();
		put_sprites(RIDE_BALLS + (t & 3), x / 10 - 10, y / 10);
		ride(RIDE_ALONE, 12, 86);
		frame();
		frame();
		x += 15;
		y += speed;
		speed += 3;
	}
}

/* how it ends: him before the sky, the word on and off, and THANKS FOR YOUR PLAYING from below */
static void pose(unsigned char good)
{
	unsigned char t, bank;
	const unsigned char *cells;
	set_more = (THANKS_ROWS + WORD_ROWS) * 40;
	if (good)
	{
		PUT(POSE_GOOD, WHITE);
		bank = POSE_GOOD_BANK;
		cells = (const unsigned char *)POSE_GOOD_AT + 66;
		STREAM(THANKS_GOOD_TILES);
		stream_all();
		SPRITES(THANKS_GOOD);
	}
	else
	{
		PUT(POSE_BAD, WHITE);
		bank = POSE_BAD_BANK;
		cells = (const unsigned char *)POSE_BAD_AT + 66;
		STREAM(THANKS_BAD_TILES);
		stream_all();
		SPRITES(THANKS_BAD);
	}
	set_more = 0;
	light(0, BLACK, 15);
	show();
	for (t = 1; t < 7; t++)
	{
		frames(20);
		SMS_mapROMBank(bank);
		row_step = 40;
		put_block(CELL(6, WORD_ROW), cells + (t & 1 ? 720 + THANKS_ROWS * 40 : WORD_ROW * 40), 40, WORD_ROWS);
	}
	frames(100);
	for (t = 0; t < (144 - THANKS_Y) * 2; t++)
	{
		sprites_begin();
		put_sprites(t & 1, THANKS_X, 144 - (t >> 1));           /* half of it each frame: it is 12 sprites wide */
		frame();
	}
	sprites_begin();
	frame();
	SMS_mapROMBank(bank);
	row_step = 40;
	put_block(CELL(6, THANKS_ROW), cells + 720, 40, THANKS_ROWS);
	for (t = 0; t < 178; t++)
	{
		frame();
		if (pressed)
			break;
	}
	fade_out(2);
}

/* GET MORE CHAOS EMERALD! */
static void get_more(void)
{
	unsigned char t;
	PUT(MORE, BLACK);
	STREAM(EGGMAN_TILES);
	stream_all();
	SPRITES(EGGMAN);
	show();
	for (t = 0; t < 210; t++)
	{
		if (t < 30 && !(t & 1))
			light(0, BLACK, (t >> 1) + 1);
		if (!(t & 7))
		{
			sprites_begin();
			put_sprites(t >> 3 & 1, 67, 38 - 4 + (t >> 3 & 1));
		}
		frame();
		if (t < 30 && !(t & 1))
			light_out();
		if (t > 90 && pressed)
			break;
	}
	fade_out(2);
}

/* ---- between Aquatic Relix and Sky Chase, and between Last Utopia and Chaotic Space ---- */

enum { IN_RUIN, IN_FLIGHT, IN_CHAOS };          /* a recording's scene */

/* rocks fall in the ruin: one every 4 steps, big or small, anywhere on the screen; by 16 */
#define ROCKS 8
static struct { unsigned char x, frame; int y, speed; } rocks[ROCKS];      /* frame 0: none */
static unsigned int chance;

static unsigned char random(void)
{
	chance = chance & 1 ? chance >> 1 ^ 0xB400 : chance >> 1;
	return (unsigned char)chance;
}

static void rocks_step(unsigned char new_one)
{
	unsigned char i;
	for (i = 0; i < ROCKS; i++)
	{
		if (!rocks[i].frame)
		{
			if (!new_one)
				continue;
			new_one = 0;
			random();
			rocks[i].x = random() & 127;
			rocks[i].x += random() & 15;
			rocks[i].frame = random() & 1 ? RUIN_ROCK : RUIN_ROCK + 1;
			rocks[i].y = -16 * 16;
			rocks[i].speed = 0;
		}
		rocks[i].speed += 24;                   /* (2 of spa's steps: 8 more each) */
		rocks[i].y += rocks[i].speed;
		if (rocks[i].y > 150 * 16)
			rocks[i].frame = 0;
		else
			put_sprites(rocks[i].frame, rocks[i].x, rocks[i].y >> 4);
	}
}

static void flight_column(unsigned char number)
{
	const unsigned char *from = (const unsigned char *)FLIGHT_CELLS_AT + number * 36u;
	unsigned int address = CELL(number + 6 & 31, 0);
	SMS_mapROMBank(FLIGHT_CELLS_BANK);
	row_step = 2;
	put_block(address, from, 2, 18);
}

/* the machine's fire (CSIntro_PalCyc): its 3 colours in the picture's lines, the next every 4 frames */
static void fire(unsigned char number)
{
	static const unsigned char places[3] = { CHAOS_FIRE };
	static const unsigned int lights[3][3] = { CHAOS_LIGHTS };
	unsigned char i;
	for (i = 0; i < 3; i++)
		*(unsigned int *)(lines[0] + places[i]) = lights[number][i];
}

/* a track of tools/convert_ruin.py's, with its stream of tiles: a step is 2 frames. A set's blocks, other rows of its picture, are after
   it: set_rows has the bank and the place of the first, the row they go to and how many rows each has */
static struct { unsigned char bank; const unsigned char *at; unsigned char row, rows; } set_rows;

static void recording(unsigned char bank, const unsigned char *at, unsigned int steps, unsigned char scene)
{
	static unsigned char places[4][3];
	unsigned char what, slot, k, lit, burns = 0, scroll = 0, column = 20;
	const unsigned char *block = 0;
	unsigned int n;
	memset(places, 0xFF, sizeof places);
	memset(rocks, 0, sizeof rocks);
	chance = 0xACE1;
	stream_out();                               /* (the first: with the screen off) */
	if (scene == IN_FLIGHT)
		while (column < 26)
			flight_column(column++);
	show();
	for (n = 0; n < steps; n++)
	{
		SMS_mapROMBank(bank);
		what = *at++;
		for (slot = 0, k = 1; slot < 4; slot++, k <<= 1)
			if (what & k)
			{
				places[slot][0] = *at++;
				places[slot][1] = *at++;
				places[slot][2] = *at++;
			}
		if (what & 16)
			scroll = *at++;
		if (what & 32)
		{
			k = *at++;
			if (k == 0xFF)
				sound_song = SOUND_NO_SONG;
			else if (k & 0x80)
				OBJECT_SOUND(k);
			else
				sound_song = k;
		}
		if (what & 64)
			block = set_rows.at + *at++ * (set_rows.rows * 40u);
		lit = 0;
		if (scene == IN_CHAOS)                  /* (FadeInFromBlack, FadeOutToBlack: 30 frames) */
		{
			if (!(n & 1))
			{
				fire(burns);
				burns = burns == 2 ? 0 : burns + 1;
			}
			if (n < 15)
				lit = (unsigned char)n + 1;
			else if (steps - n <= 15)
				lit = 0x80 | (unsigned char)(steps - n - 1);
		}
		else if (n < 30)
			lit = n & 1 ? 0 : (unsigned char)(n >> 1) + 1;
		else if (steps - n <= 60 && !(steps - n & 3))
			lit = 0x80 | (unsigned char)(steps - n - 1) >> 2;
		if (lit)
			light(0, BLACK, lit & 15);
		sprites_begin();
		for (slot = 0; slot < 4; slot++)        /* (who is before whom changes: some lines have 9) */
		{
			k = (unsigned char)n & 1 ? 3 - slot : slot;
			if (places[k][0] != 0xFF)
				put_sprites(places[k][0], places[k][1] - 48, places[k][2] - 48);
		}
		if (scene == IN_RUIN && n >= RUIN_ROCKS)
			rocks_step(!((unsigned char)n & 3));
		SMS_waitForVBlank();
		if (scene == IN_FLIGHT)
			SMS_setBGScrollX(scroll);
		else
			SMS_setBGScrollY(scroll);
		sprites_out();
		if (what & 64)                          /* Eggman on the ground is on the background */
		{
			SMS_mapROMBank(set_rows.bank);
			row_step = 40;
			put_block(CELL(6, set_rows.row), block, 40, set_rows.rows);
		}
		if (lit)
			light_out();
		else if (scene == IN_CHAOS && !(n & 1))
		{
			GG_loadBGPalette(lines[0]);
			GG_loadSpritePalette(lines[0] + 32);
		}
		if (stream_at)
			stream_out();
		SMS_waitForVBlank();
		if (stream_at)
			stream_out();
		if (scene == IN_FLIGHT && column < FLIGHT_COLUMNS && column < 26 + ((unsigned char)-scroll >> 3))
			flight_column(column++);
	}
	stream_at = 0;
}

static void begin(void)
{
	picture_shown = 1;
	last_keys = 0xFF;
	set_more = 0;
	stream_at = 0;
}

static void end(void)
{
	SMS_waitForVBlank();
	SMS_displayOff();
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(0);
	picture_shown = 0;
	memset((void *)RING, 0, 0x400);             /* the acts' variables as at the console's start, as after a special stage */
}

void ruin_scene(void) __banked
{
	begin();
	set_more = RUIN_MORE;
	PUT(RUIN, BLACK);
	set_more = 0;
	SMS_mapROMBank(RUIN_BANK);
	vram_out(CELL(6, 18), (const unsigned char *)RUIN_AT + 66 + 720, 40);
	STREAM(RUIN_TILES);
	SPRITES(RUIN_POSES);
	set_rows.bank = RUIN_BANK;
	set_rows.at = (const unsigned char *)RUIN_AT + 66 + 19 * 40;
	set_rows.row = RUIN_BLOCK;
	set_rows.rows = RUIN_BLOCK_ROWS;
	recording(RUIN_TRACK_BANK, (const unsigned char *)RUIN_TRACK_AT, RUIN_STEPS, IN_RUIN);
	sound_song = SOUND_NO_SONG;
	PUT(FLIGHT, BLACK);
	STREAM(FLIGHT_TILES);
	SPRITES(FLIGHT_POSES);
	recording(FLIGHT_TRACK_BANK, (const unsigned char *)FLIGHT_TRACK_AT, FLIGHT_STEPS, IN_FLIGHT);
	end();
}

void chaos_scene(void) __banked
{
	begin();
	set_more = CHAOS_MORE;
	PUT(CHAOS, BLACK);
	set_more = 0;
	STREAM(CHAOS_TILES);
	SPRITES(CHAOS_POSES);
	set_rows.bank = CHAOS_BANK;
	set_rows.at = (const unsigned char *)CHAOS_AT + 66 + 18 * 40;
	set_rows.row = CHAOS_BLOCK;
	set_rows.rows = CHAOS_BLOCK_ROWS;
	recording(CHAOS_TRACK_BANK, (const unsigned char *)CHAOS_TRACK_AT, CHAOS_STEPS, IN_CHAOS);
	end();
}

void ending_play(unsigned char good) __banked
{
	begin();
	sound_song = good ? 0x43 : 0x42;
	show_stills(good);
	if (!good)
	{
		night();
		blast();
	}
	frames(30);
	credits();
	congratulations();
	pose(good);
	sound_song = SOUND_NO_SONG;
	if (!good)
		get_more();
	end();
}
