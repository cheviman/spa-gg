/* spa-gg: the endings and the credits (spa's endings.c), and two scenes between acts, recordings of spa's: the one after Knuckles
   (boss_knuckles.c's KnuxCutscn_*: tools/convert_ruin.py) and the one before Chaotic Space (endings.c's CSIntro_*: tools/convert_chaos.py). Its pictures, streams of tiles and sprites are tools/convert_ending.py's
   (ending_bankN.bin; the formats are there). A code bank of its own. As pictures.c's screens it writes the VDP itself, in VBLANK, and counts in frames.

   The Game Gear has one background where spa has two. The sky goes on by the scroll as the credits' text goes up beside it, and the text's
   tiles are made again for each picture (picture()); under CONGRATULATIONS!, which comes up a cell at a time, it stands still. */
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
#define SS_RAM 0xCE00
#define SS_RAM_SIZE 0xA00
#define SS_RAM_2 0xC400
#define SS_RAM_2_SIZE 0xA00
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
		di                      ; (the interrupt reads the port, and the next byte would be the first again)
		out	(0xBF), a
		ld	a, h
		or	a, #0x40
		out	(0xBF), a
		ei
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

static int put_x, put_y;                        /* put_pieces': the frame's place, as the sprites' */

/* at: how many, then each one's x, y and tile. The end of to_y's goes to put_x */
static void put_pieces(const unsigned char *at, unsigned char *to_x, unsigned char *to_y) __naked
{
	(void)at; (void)to_x; (void)to_y;
	__asm
		pop	bc
		pop	iy
		push	bc
		ld	b, (hl)
		inc	hl
	1$:	ld	a, (_put_x)
		add	a, (hl)
		inc	hl
		ld	c, a
		ld	a, (_put_x + 1)
		adc	a, #0
		jr	NZ, 2$
		ld	a, c
		sub	a, #41              ; x 41 to 207, y 16 to 167: in the picture
		cp	a, #167
		jr	NC, 2$
		ld	a, (_put_y)
		add	a, (hl)
		ld	0 (iy), a
		ld	a, (_put_y + 1)
		adc	a, #0
		jr	NZ, 2$
		ld	a, 0 (iy)
		sub	a, #16
		cp	a, #152
		jr	NC, 2$
		inc	iy
		inc	hl
		ld	a, c
		ld	(de), a
		inc	de
		ld	a, (hl)
		ld	(de), a
		inc	de
		inc	hl
		djnz	1$
		jr	3$
	2$:	inc	hl
		inc	hl
		djnz	1$
	3$:	ld	(_put_x), iy
		ret
	__endasm;
}

static void put_sprites(unsigned char number, int x, int y)
{
	SMS_mapROMBank(sprites_bank);
	put_x = x + 48;
	put_y = y + 23;
	put_pieces(sprites_at + ((const unsigned int *)sprites_at)[number], SpriteTableXN + sprite_count * 2, SpriteTableY + sprite_count);
	sprite_count = put_x - (unsigned int)SpriteTableY;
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
	if (++ride_time >= 48)
		ride_time -= 48;
	return (ride_time < 24 ? ride_time : (unsigned char)(48 - ride_time)) >> 3;
}

static void flying(int x)                       /* the plane for the next VBLANK */
{
	sprites_begin();
	ride(0, x, 46 - bob());
}

/* What a picture of the credits takes, over the acts' variables. The text's rows of letters that are seen are in strips, one for each of the
   10 columns of cells, moved right as the panel is in its cells: a tile of the text is 8 bytes of one, from the line it has come to. The
   four letters in a cell have a slot (convert_ending.py's credits), and a slot a tile, in one of two places by turns */
_Static_assert(TEXT_COLUMNS == 9 && BLACK_CELL == 149, "row_cells has them");
#define CELLS_WIDE (TEXT_COLUMNS + 2)
typedef struct
{
	const unsigned char *where[TEXT_SLOTS];     /* (the first: list_out) each slot's in the strips */
	struct { unsigned int to; const unsigned char *from; } list[TEXT_SLOTS];    /* the tiles to send: a write's address, the 8 bytes */
	unsigned char edge[18 * 32];                /* the tiles the panel's edge is in: the sky's to its left */
	unsigned int cells[18 * CELLS_WIDE];        /* of the edge's column and the text's 10 */
	unsigned char used[TEXT_SLOTS];
} Credits;
static Credits __at(SS_RAM) roll;
static unsigned char __at(SS_RAM_2) strips[10 * STRIP_SIZE];
#define OVER_SIZE 45                            /* and the variables of the credits alone, after them */
#define OVER(at) (SS_RAM_2 + 10 * STRIP_SIZE + (at))
_Static_assert(sizeof(Credits) <= SS_RAM_SIZE && sizeof strips + OVER_SIZE <= SS_RAM_2_SIZE, "tools/build.py's over_acts: no room for the credits");

__sfr __at 0x7E line_port;
extern volatile unsigned char VDPBlank;         /* SMSlib's: the frame interrupt sets it */
/* the lines 168 to 23 are over and under the Game Gear's screen: with the display off all of them are as the VBLANK. To line 5: time left for
   any of picture()'s pieces of work */
#define UNSEEN ((unsigned char)(line_port - 6) >= 162)
#define EARLY ((unsigned char)(line_port - 236) >= 188)        /* 168 to 235: time left for the longest of them */

static unsigned int __at(OVER(0)) sky;                        /* how far right it has gone, by 16 */
static unsigned char __at(OVER(2)) used_count;          /* the slots used; which of their two places the next picture's have */
static unsigned char __at(OVER(3)) turn;
static unsigned char __at(OVER(4)) text_top;                  /* the first row of letters of the 18 */
static const unsigned char __at(OVER(5)) *text_events;
static unsigned char __at(OVER(7)) edge_column;     /* the panel's edge on the screen, the last column of the sky sent */
static unsigned char __at(OVER(8)) edge_pixels;
static unsigned char __at(OVER(9)) sent_column;
static const unsigned char __at(OVER(10)) *sky_cells;          /* the sky's now: SKY_BEFORE, SKY_BESIDE (only what is beside the text), SKY_AFTER */

static const unsigned char __at(OVER(12)) *left_at; /* the letters moved to a cell's left, to its right */
static const unsigned char __at(OVER(14)) *right_at;
static const unsigned char __at(OVER(16)) *halves_at;          /* halves_out's next: its place in the strips, its two letters */
static unsigned char __at(OVER(18)) strip_pixels;              /* how far right the strips' letters are */
static unsigned char __at(OVER(19)) fine;
static const unsigned int __at(OVER(20)) *places_at;           /* in the bank of TEXT: the slots' tiles; in GLYPHS': their addresses */
static const unsigned int __at(OVER(22)) *glyph_places;
static const unsigned char __at(OVER(24)) *list_from;
static unsigned char __at(OVER(26)) *list_to;
static unsigned char __at(OVER(28)) *sent_from;
static unsigned char __at(OVER(30)) sent_left;

/* count of a row's cells to the strips: the right of a letter and the left of the next */
static void halves_out(unsigned char count) __naked
{
	(void)count;
	__asm
		ld	iy, (_halves_at)
	1$:	push	af
		ld	l, 0 (iy)
		ld	h, 1 (iy)
		ld	bc, #_strips
		add	hl, bc
		ld	c, l
		ld	b, h
		ld	l, 2 (iy)
		ld	h, 3 (iy)
		ld	de, (_left_at)
		add	hl, de
		push	hl
		ld	l, 4 (iy)
		ld	h, 5 (iy)
		ld	de, (_right_at)
		add	hl, de
		pop	de
		.rept	8                   ; (the letters are at even eights)
		ld	a, (de)
		or	a, (hl)
		ld	(bc), a
		inc	e
		inc	l
		inc	bc
		.endm
		ld	de, #6
		add	iy, de
		pop	af
		dec	a
		jr	NZ, 1$
		ld	(_halves_at), iy
		ret
	__endasm;
}

/* count of the slots used, to the list */
static void list_out(unsigned char count) __naked
{
	(void)count;
	__asm
		ld	hl, (_list_from)
		ld	de, (_list_to)
	1$:	push	af
		ld	a, (hl)
		inc	hl
		push	hl
		add	a, a
		ld	c, a
		ld	b, #0
		ld	hl, (_glyph_places)
		add	hl, bc
		ld	a, (hl)
		ld	(de), a
		inc	hl
		inc	de
		ld	a, (hl)
		ld	(de), a
		inc	de
		ld	hl, #_roll
		add	hl, bc
		ld	a, (_fine)
		add	a, (hl)
		ld	(de), a
		inc	hl
		inc	de
		ld	a, (hl)
		adc	a, #0
		ld	(de), a
		inc	de
		pop	hl
		pop	af
		dec	a
		jr	NZ, 1$
		ld	(_list_from), hl
		ld	(_list_to), de
		ret
	__endasm;
}

/* the list's tiles go to VRAM until there are no more (31 at most) or the lines unseen are over: colour 3 on 2 */
static void send_text(unsigned char count) __naked
{
	(void)count;
	__asm
		add	a, a
		add	a, a
		add	a, a
		ld	b, a                ; (each outi takes one)
		ld	c, #0xBE
		ld	hl, (_sent_from)
	1$:	in	a, (0x7E)
		sub	a, #18
		cp	a, #150
		jr	C, 2$
		ld	a, (hl)
		inc	hl
		di
		out	(0xBF), a
		ld	a, (hl)
		out	(0xBF), a
		ei
		inc	hl
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		inc	hl
		ex	de, hl
		push	de
		ld	d, #0xFF
		xor	a, a
		.rept	8
		outi
		out	(c), d
		out	(c), a
		out	(c), a
		.endm
		pop	hl
		or	a, b
		jp	NZ, 1$
	2$:	ld	(_sent_from), hl
		ld	a, b
		rrca
		rrca
		rrca
		ld	(_sent_left), a
		ret
	__endasm;
}

/* a tile of the sky's to the left of the panel, whose black is colour 2: keep has the bits that are the sky's */
static void edge_tile(const unsigned char *from, unsigned char *to, unsigned char keep) __naked
{
	(void)from; (void)to; (void)keep;
	__asm
		pop	bc
		dec	sp
		pop	af
		push	bc
		ld	c, a
		cpl
		ld	b, a
		.rept	8
		ld	a, (hl)
		and	a, c
		ld	(de), a
		inc	hl
		inc	de
		ld	a, (hl)
		and	a, c
		or	a, b
		ld	(de), a
		inc	hl
		inc	de
		ld	a, (hl)
		and	a, c
		ld	(de), a
		inc	hl
		inc	de
		ld	a, (hl)
		and	a, c
		ld	(de), a
		inc	hl
		inc	de
		.endm
		ret
	__endasm;
}

/* columns of the name table, with the lines unseen: the sky's own (sky_cells), black, the edge's tiles, turned as the sky's there */
static void sky_column(unsigned char column)
{
	const unsigned char *from = sky_cells + (column - 6 & 31) * 2;
	unsigned int address = 0x3800 + (3 * 32 + column) * 2;
	unsigned char row;
	SMS_mapROMBank(SKY_ROLL_BANK);
	for (row = 18; row; row--, address += 64, from += 64)
		vram_out(address, from, 2);
}

static void black_column(unsigned char column)
{
	static const unsigned int cell = BLACK_CELL;
	unsigned int address = 0x3800 + (3 * 32 + column) * 2;
	unsigned char row;
	for (row = 18; row; row--, address += 64)
		vram_out(address, (const unsigned char *)&cell, 2);
}

/* 18 rows of cells, to columns of the name table; from's are CELLS_WIDE wide, and pairs of them go: cells_at is where in the outis */
static unsigned int __at(OVER(31)) cells_at;
static unsigned char __at(OVER(33)) cells_skip;
static void cells_out(unsigned int address, const unsigned char *from) __naked
{
	(void)address; (void)from;
	__asm
		ex	de, hl
		set	6, d
		ld	iy, (_cells_at)
		ld	a, #18
	1$:	push	af
		ld	c, #0xBF
		di
		out	(c), e
		out	(c), d
		ei
		dec	c
		jp	(iy)
		_cell_bytes == .
		.rept	22
		outi
		.endm
		ld	a, (_cells_skip)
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
extern void cell_bytes(void);

static void cells_wide(unsigned char column, unsigned char first, unsigned char wide)
{
	cells_at = (unsigned int)cell_bytes + (CELLS_WIDE - wide) * 4;
	cells_skip = (CELLS_WIDE - wide) * 2;
	cells_out(0x3800 + (3 * 32 + column) * 2, (const unsigned char *)(roll.cells + first));
}

/* the edge's tiles are in one of two places: the second, the rows of the name table that are out of the screen */
static const struct { unsigned int at; unsigned char first, count; } edge_places[2][3] = {
	{ { EDGE_TILES * 32u, 0, 0 }, { EDGE_TILES * 32u + 256, 8, 0 }, { EDGE_TILES * 32u + 512, 16, 64 } },
	{ { 0x3D40, 0, 0 }, { 0x3D40 + 256, 8, 192 }, { 0x3800, 14, 128 } } };
static unsigned char __at(OVER(34)) edge_turn;

static const unsigned char __at(OVER(35)) *edge_from;          /* SKY_NUMBERS' next */
static const unsigned char __at(OVER(37)) *edge_bits;          /* SKY_BESIDE's */
static unsigned char __at(OVER(39)) *edge_to;
static unsigned int __at(OVER(41)) *edge_cell;
static unsigned int __at(OVER(43)) edge_number;                /* the next cell */
static void edge_row(void)
{
	unsigned char bits;
	SMS_mapROMBank(SKY_ROLL_BANK);
	bits = *edge_bits & 0xFE;
	*edge_cell = edge_number | bits << 8;
	edge_tile((const unsigned char *)SKY_TILES + *edge_from * 32u, edge_to,
	          bits & 2 ? (unsigned char)(1 << edge_pixels) - 1 : (unsigned char)~(0xFF >> edge_pixels));
	edge_bits += 64;
	edge_from += 32;
	edge_to += 32;
	edge_cell += CELLS_WIDE;
	if (++edge_number == 504)                   /* (edge_places: the second place is in two) */
		edge_number = 448;
}

static void edge_begin(void)
{
	const unsigned char column = edge_column - 6 & 31;
	edge_from = (const unsigned char *)SKY_NUMBERS + column;
	edge_bits = (const unsigned char *)SKY_BESIDE + column * 2 + 1;
	edge_to = roll.edge;
	edge_cell = roll.cells;
	edge_number = edge_turn ? 490 : EDGE_TILES;
}

/* what is new as the text goes to the next row: the slots whose letters are gone, the ones of the new letters or of others that come again */
static void text_event(void)
{
	unsigned char n, slot, *at;
	SMS_mapROMBank(TEXT_BANK);
	for (n = *text_events++; n; n--)
	{
		slot = *text_events++;
		for (at = roll.used; *at != slot; at++)
			;
		*at = roll.used[--used_count];
	}
	for (n = *text_events++; n; n--)
	{
		slot = *text_events++;
		if (slot & 0x80)
		{
			slot &= 0x7F;
			roll.used[used_count++] = slot;
		}
		roll.where[slot] = strips + *(const unsigned int *)text_events;
		text_events += 2;
	}
}

/* a row of letters: its cells in the strips are to be made (GLYPHS' bank): how many */
static unsigned char halves_of(unsigned char row)
{
	SMS_mapROMBank(GLYPHS_BANK);
	halves_at = (const unsigned char *)HALVES + ((const unsigned int *)HALVES)[row];
	return *halves_at++;
}

static void strip_clear(unsigned char row)      /* what was in the strips where it goes */
{
	unsigned char n, *at;
	row %= STRIP_ROWS;
	for (n = 10, at = strips + row * 8; n; n--, at += STRIP_SIZE)
	{
		memset(at, 0, 8);
		if (!row)
			memset(at + STRIP_ROWS * 8, 0, 8);
	}
}

/* a row of the picture's cells, with TEXT's bank in: 0xFF is black, bit 7 the orange line */
static void row_cells(const unsigned char *from, unsigned int *to) __naked
{
	(void)from; (void)to;
	__asm
		ld	b, #10
	1$:	ld	a, (hl)
		inc	hl
		push	hl
		cp	a, #0xFF
		jr	Z, 3$
		add	a, a
		push	af
		ld	hl, (_places_at)
		add	a, l
		ld	l, a
		jr	NC, 2$
		inc	h
	2$:	ld	a, (hl)
		ld	(de), a
		inc	hl
		inc	de
		pop	af
		sbc	a, a
		and	a, #8
		or	a, (hl)
		ld	(de), a
		inc	de
		pop	hl
		djnz	1$
		ret
	3$:	ld	a, #149
		ld	(de), a
		inc	de
		xor	a, a
		ld	(de), a
		inc	de
		pop	hl
		djnz	1$
		ret
	__endasm;
}

static void text_row(unsigned char row)
{
	row_cells((const unsigned char *)TEXT_CELLS + (unsigned int)(unsigned char)(text_top + row) * (TEXT_COLUMNS + 1), roll.cells + row * CELLS_WIDE + 1);
}

/* The next picture: the sky at next_sky, the panel's edge at panel of the screen, the text at line text of its own (NO_TEXT: none, the panel
   is black), the plane at x. It is made while the one before is seen; the text's tiles go to the places that one does not use, and the rest
   all together, as soon as least frames are over. How many it was */
#define NO_TEXT 0xFFFF
#define LAST_TILES 16                           /* the text's that can go with all the rest */
#define TEXT_LATE 14                            /* its first letters are so many lines under the picture as the panel stops */
static unsigned char picture(unsigned int next_sky, unsigned char panel, unsigned int text, int x, unsigned char least)
{
	const unsigned char edge = panel + 48 - (unsigned char)(next_sky >> 4), was = edge_column;
	const unsigned char coming = ((unsigned char)(48 - (unsigned char)(sky >> 4)) >> 3) - 1 & 31;
	const unsigned char *comes = 0;
	unsigned char took = 0, fresh = 0, off = 0, listed = 0, rows = 0, edges, edges_left = 0, left = 0, halves = 0, row = 0, row_end = 0, passed = 0, n;

	sprites_begin();
	ride_at += least - 1;
	ride_time += least - 1;
	ride(0, x, 46 - (x == 12 ? bob() : 0));
	edges = 18;
	if (edge != (unsigned char)(was << 3 | edge_pixels))
	{
		edges = 0;
		edges_left = 3;
		edge_turn ^= 1;
	}
	edge_column = edge >> 3;
	edge_pixels = edge & 7;
	edge_begin();
	if (sky_cells == (const unsigned char *)SKY_BESIDE && coming != sent_column)
	{
		sent_column = coming;
		SMS_mapROMBank(SKY_ROLL_BANK);
		comes = (const unsigned char *)SKY_COMES;
		comes += ((const unsigned int *)comes)[coming - 6 & 31];
		left = *comes++;
	}
	if (text != NO_TEXT)
	{
		while (text_top < (unsigned char)(text >> 3))
		{
			text_top++;
			text_event();
			if (!UNSEEN)
				fresh = 1;
			strip_clear(text_top + 18);
			row = text_top + 18;
			row_end = row + 1;
		}
		if (strip_pixels != edge_pixels)
		{
			strip_pixels = edge_pixels;
			row = text_top;
			row_end = row + 19;
		}
		fine = (unsigned char)text & 7;
		turn ^= 1;
		places_at = (const unsigned int *)TEXT_AT + (turn ? TEXT_SLOTS : 0);
		glyph_places = (const unsigned int *)(GLYPHS_AT + 16 * GLYPHS_SIZE) + (turn ? TEXT_SLOTS : 0);
		right_at = (const unsigned char *)GLYPHS_AT + edge_pixels * (unsigned int)GLYPHS_SIZE;
		left_at = right_at + 8u * GLYPHS_SIZE;
		list_from = roll.used;
		list_to = sent_from = (unsigned char *)roll.list;
		n = used_count;                         /* the text's tiles to send */
	}
	else
	{
		rows = 18;
		n = 0;
	}
	sent_left = 0;
	for (;;)
	{
		if (VDPBlank)                           /* (picture()'s own count of them, took, may miss one) */
		{
			VDPBlank = 0;
			passed++;
		}
		if (!UNSEEN)
		{
			if (off)
			{
				SMS_displayOn();
				off = 0;
			}
			fresh = 1;
		}
		else if (fresh)
		{
			fresh = 0;
			took++;
			SMS_displayOff();
			off = 1;
			if (took >= least && rows == 18 && edges == 18 && !edges_left && !comes && n <= LAST_TILES)
			{
				if (n)
					send_text(n);
				break;
			}
			if (stream_at)
			{
				stream_out();
				continue;
			}
		}
		if (off)
		{
			if (comes)
			{
				if (left)
				{
					left--;
					SMS_mapROMBank(SKY_ROLL_BANK);
					vram_out(comes[0] * 32u, (const unsigned char *)SKY_TILES + comes[1] * 32u, 32);
					comes += 2;
				}
				else if (EARLY)
				{
					sky_column(coming);
					comes = 0;
				}
				else
					goto ram;
				continue;
			}
			if (edges == 18 && edges_left && EARLY)
			{
				edges_left--;
				vram_out(edge_places[edge_turn][edges_left].at, roll.edge + edge_places[edge_turn][edges_left].first * 32u, edge_places[edge_turn][edges_left].count);
				continue;
			}
			if (n && sent_from != list_to)
			{
				unsigned char ready = n - (used_count - listed);
				if (ready > 31)
					ready = 31;
				send_text(ready);
				n -= ready - sent_left;
				continue;
			}
		}
	ram:
		if (halves || row != row_end)
		{
			unsigned char some;
			if (!halves)
			{
				halves = halves_of(row++);
				continue;
			}
			SMS_mapROMBank(GLYPHS_BANK);
			some = halves > 5 ? 5 : halves;
			halves_out(some);
			halves -= some;
		}
		else if (rows != 18 && listed != used_count)
		{
			unsigned char some = used_count - listed;
			some = some > 12 ? 12 : some;
			SMS_mapROMBank(GLYPHS_BANK);
			list_out(some);
			listed += some;
		}
		else if (edges < 18)
		{
			edge_row();
			edges++;
		}
		else if (rows < 18)
		{
			SMS_mapROMBank(TEXT_BANK);
			text_row(rows++);
		}
	}
	sprites_out();
	SMS_setBGScrollX((unsigned char)(next_sky >> 4));
	if (text != NO_TEXT)
	{
		n = edge_column > 32 - CELLS_WIDE ? 32 - edge_column : CELLS_WIDE;     /* they may go round to the table's first columns */
		cells_wide(edge_column, 0, n);
		if (n < CELLS_WIDE)
			cells_wide(0, n, CELLS_WIDE - n);
	}
	else
	{
		cells_wide(edge_column, 0, 1);
		if (edge_column == (was - 1 & 31))
			black_column(was);
		else if (edge_column != was)
			sky_column(was);
	}
	SMS_displayOn();
	read_keys();
	return passed;
}

/* the panel comes over the sky (way -1) or goes back (1), a pixel or more a frame */
static void panel_goes(signed char way, int x)
{
	unsigned char at = way < 0 ? 0 : 80, took;
	unsigned char gone = 0;
	for (;;)
	{
		took = way < 0 ? 164 - gone - 2 : 80 + gone + way * 2;
		if (gone + 2 * (way < 0 ? 1 : way) >= PANEL_FRAMES)
			took = way < 0 ? 80 : 164;
		at = took;
		if (x > 12)
			x = x > 14 ? x - 2 : 12;
		took = picture(sky + 6, at, NO_TEXT, x, 2);
		sky += took * 3;
		if (at == (way < 0 ? 80 : 164))
			return;
		gone += took * (way < 0 ? 1 : way);
	}
}

static void credits(void)
{
	unsigned char t, took;
	unsigned int gone = 0, line, left;
	int x = 184;
	PUT(SKY, BLACK);
	memset(strips, 0, sizeof strips + OVER_SIZE);
	SMS_mapROMBank(SKY_ROLL_BANK);
	row_step = 64;
	put_block(CELL(6, 0), (const unsigned char *)SKY_BEFORE, 52, 18);           /* the picture's columns 0 to 25, then the rest */
	put_block(CELL(0, 0), (const unsigned char *)SKY_BEFORE + 52, 12, 18);
	STREAM(RIDE_TILES);
	stream_all();
	SPRITES(RIDE);
	ride_at = ride_time = 0;
	sound_song = 0x20;
	show();
	for (t = 0; t < PANEL_IN; t++)              /* the sky goes past and the plane comes in */
	{
		if (t < 30 && !(t & 1))
			light(0, BLACK, (t >> 1) + 1);
		sprites_begin();
		ride(0, x--, 46);
		frame();
		if (t < 30 && !(t & 1))
			light_out();
		SMS_setBGScrollX((unsigned char)((unsigned int)(t + 1) * 3 >> 4));
	}
	sky = PANEL_IN * 3;
	sky_cells = (const unsigned char *)SKY_BEFORE;
	edge_column = (164 + 48 - (PANEL_IN * 3 >> 4)) / 8;
	edge_pixels = 0xFF;
	panel_goes(-1, x);

	sky_cells = (const unsigned char *)SKY_BESIDE;
	sent_column = 0xFF;
	used_count = text_top = 0;
	strip_pixels = 0xFF;
	text_events = (const unsigned char *)TEXT_EVENTS;
	text_event();
	pressed = 0;
	while (gone < REST_FRAMES && !pressed)
	{
		took = used_count > 100 ? 6 : used_count > 62 ? 5 : used_count > 40 ? 4 : 3;       /* what they take, so that they go steadily */
		line = (gone + took) * 11 >> 5;         /* (spa's speed) */
		line = line > TEXT_LATE ? line - TEXT_LATE : 0;
		took = picture(sky + took * 3, 80, line < (TEXT_TOPS - 1) * 8 ? line : (TEXT_TOPS - 1) * 8, 12, took);
		gone += took;
		sky += took * 3;
	}
	t = 1;
	if (gone < REST_FRAMES)                     /* the text goes, and the sky goes on faster to where it would be */
	{
		t = 4;
		used_count = 0;
		text_top = (unsigned char)(TEXT_TOPS - 1);
		picture(sky, 80, (TEXT_TOPS - 1) * 8, 12, 2);
		while ((left = (PANEL_IN + PANEL_FRAMES + REST_FRAMES) * 3 - sky & 0xFFF) != 0)
		{
			left = left > 96 ? 96 : left;
			picture(sky + left, 80, NO_TEXT, 12, 2);
			sky += left;
		}
		sky = (PANEL_IN + PANEL_FRAMES + REST_FRAMES) * 3;
	}
	do                                          /* the last column beside the panel, then the sky's other tiles */
	{
		picture(sky + 6, 80, NO_TEXT, 12, 2);
		sky += 6;
		if (sent_column != 0xFE)
		{
			sent_column = 0xFE;
			sky_cells = (const unsigned char *)SKY_AFTER;
			STREAM(SKY_REST);
		}
	} while (stream_at);
	left = edge_column + 32;                    /* and the columns that are out of the screen, the next to come first */
	for (took = 21; took > 10; took--)
	{
		picture(sky + 6, 80, NO_TEXT, 12, 2);
		sky += 6;
		sky_column(left + took & 31);           /* (it is still VBLANK) */
	}
	panel_goes(t == 1 ? 1 : 2, 12);             /* (more would be over a column a picture) */
	while (sky < SKY_END * 16)
	{
		took = picture(sky + 6 * t > SKY_END * 16 ? SKY_END * 16 : sky + 6 * t, 164, NO_TEXT, 12, 2);
		sky += took * 3 * t;
	}
	SMS_waitForVBlank();
	SMS_setBGScrollX((unsigned char)SKY_END);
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

/* whether it was left by START: spa's have to be seen to their end. There is silence then, and the rest is as at the end */
static unsigned char recording(unsigned char bank, const unsigned char *at, unsigned int steps, unsigned char scene)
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
		if (what & 64)                          /* who is still is on the background */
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
		read_keys();
		if (pressed & 0x80)
		{
			sound_stop();
			stream_at = 0;
			return 1;
		}
	}
	stream_at = 0;
	return 0;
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
	memset(&roll, 0, sizeof roll);
	memset(strips, 0, sizeof strips + OVER_SIZE);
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
	if (!recording(RUIN_TRACK_BANK, (const unsigned char *)RUIN_TRACK_AT, RUIN_STEPS, IN_RUIN))
	{
		sound_song = SOUND_NO_SONG;
		PUT(FLIGHT, BLACK);
		STREAM(FLIGHT_TILES);
		SPRITES(FLIGHT_POSES);
		recording(FLIGHT_TRACK_BANK, (const unsigned char *)FLIGHT_TRACK_AT, FLIGHT_STEPS, IN_FLIGHT);
	}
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
