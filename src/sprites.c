/* spa-gg: the sprites. The player's frame of the step (anim.c's anim_draws, spa's sprite list) becomes Game Gear
   sprites: its tiles go to VRAM, its pieces to the SAT.

   The frames are in the ROM's banks as tools/convert_player.py wrote them, each flip apart (the Game Gear's sprites
   do not flip): a frame's tiles, then its pieces (two signed bytes each, from the point spa draws at). VRAM's tiles
   256 to 447 are the sprites' (the level's slots stop at 254: tools/slots.py); the player has two buffers of 16
   tiles there, 384 and 400 (sprite tiles 128 and 144: the sprites' tiles start at 256); the HUD's are from 416 on. The SAT shows one buffer;
   a new frame goes into the other.

   A frame's tiles (15 at most, 480 bytes) do not fit in the step's VBLANK after the level's flush, so they go in the
   VBLANK in the middle of the next step (sprites_flush_isr, from the frame interrupt, before the level's tiles of
   that VBLANK); the step after that shows them. Until then the SAT shows the frame sent before, with its own
   pieces, at the step's place: the place is always the step's, the frame one step late (two when a step ends
   before its middle VBLANK). A buffer the SAT shows is never written: once a frame is sent, no other is until the
   SAT has turned to it (turning).

   The step (sprites_prepare, in the display) works out the SAT and what to send; the step's VBLANK writes the SAT
   (sprites_flush). The SAT is the HUD's sprites, the player's, then the objects' in the order they are drawn.

   The objects' frames (tools/convert_objects.py) share the sprite tiles 0 to 127 (VRAM's 256 to 383), in units of 4: a
   frame drawn that is in none is given units no frame of the last steps holds, and its tiles go in the middle
   VBLANKs after the player's (send_objects), before the level's.

   player_frames is in PLAYER_DATA_BANK (Tails' in TAILS_DATA_BANK), each frame's tiles in a bank of the ones after it.

   The Pocket's screen point (x, y) is the Game Gear's display point (48 + x, 24 + y - 4): the same X, and the middle 144
   of the Pocket's 152 lines (main.c's GG_CAMERA_Y).

   The assembly sends to the VDP by its two ports: 0xBF takes an address, 0xBE the bytes for it, one after another.
   0xFFFF is the mapper's: the bank seen at 0x8000. */
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "sprites.h"
#include "level.h"
#include "anim.h"
#include "player_sprites.h"
#ifndef SPA
#include "object_sprites.h"
#include "tails_sprites.h"
#define FRAMES_BANK (cur_player_chr ? TAILS_DATA_BANK : PLAYER_DATA_BANK)      /* (player_frames is at the same place in both) */
#else
#define FRAMES_BANK PLAYER_DATA_BANK
#endif

#define BUFFER_TILES 16
#define BUFFER_FIRST 128            /* the sprite tile of the first buffer's first tile (VRAM's 384) */
#define NO_FRAME 0xFFFF
#define ISR_TILES 20                /* the player's and the objects' tiles a middle VBLANK sends at most */
#define SAT_END 0xD0                /* a Y that ends the SAT (the 192-line mode's) */

__sfr __at 0xBF vdp_control;

static unsigned int shown_frame = NO_FRAME;     /* player_frames' entry in the buffer the SAT shows */
static unsigned char shown_buffer;              /* 0 or 1 */
static volatile unsigned int send_frame = NO_FRAME;     /* the entry the middle VBLANK is to send to the other one */
static volatile unsigned int sent_frame = NO_FRAME;     /* the entry it has sent there */
static volatile unsigned char turning;          /* the SAT turns to the other buffer: 1 the step's, 2 the next flush's */

#define SPRITES 64
/* a SAT: its Ys, SAT_END after the last; its X and tile pairs */
typedef struct { unsigned char y[SPRITES + 1], xn[SPRITES * 2]; } Sat;
unsigned char sat_count;
unsigned char *place_xn, *place_ys;             /* where the step's next sprite goes in its SAT */
#ifndef SPA
static Sat sats[2];                             /* the step's and the next flush's, which change places (sprites_commit) */
static Sat *step_sat = sats, *flush_sat = sats + 1;
static unsigned char flush_count;
static unsigned char hud_y[HUD_SPRITES];        /* the HUD's, put at the start of each step's */
unsigned char hud_xn[HUD_SPRITES * 2];
#else
static Sat step_sat[1];
#define flush_sat step_sat
#define flush_count sat_count
#endif
unsigned char isr_tiles;                        /* the tiles the middle VBLANK has sent, for the level's */

/* Sends count tiles from src (the mapped bank) to VRAM from the address the VDP was given: 32 OUTIs a tile, 16
   cycles a byte, in VBLANK only (HL src, E count, not 0) */
static void send_tiles(const unsigned char *src, unsigned int count) __naked
{
	(void)src;
	(void)count;
	__asm
		ld	c, #0xBE            ; HL: the bytes, E: the tiles left, C: the port for the data
	00110$:
		outi                    ; rows 0 and 1 of the tile, 4 bytes each
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi                    ; rows 2 and 3 of the tile, 4 bytes each
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi                    ; rows 4 and 5 of the tile, 4 bytes each
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		outi                    ; rows 6 and 7 of the tile, 4 bytes each
		outi
		outi
		outi
		outi
		outi
		outi
		outi
		dec	e                   ; the next tile
		jr	NZ, 00110$
		ret
	__endasm;
}

/* Sends count bytes from src (HL src, E count, 1 to 128): SMSlib's row of OUTIs, from where that many are left; 16 cycles a byte */
static void send_bytes(const unsigned char *src, unsigned int count) __naked
{
	(void)src;
	(void)count;
	__asm
		ld	a, #128
		sub	a, e
		add	a, a                ; 2 bytes each; 256: 0 and the carry
		ld	e, a
		ld	a, #0
		adc	a, a
		ld	d, a
		push	hl                  ; the first OUTI to run is what the ret takes, and HL the bytes again
		ld	hl, #_OUTI128
		add	hl, de
		ex	(sp), hl
		ld	c, #0xBE
		ret                         ; (to the OUTIs; theirs is this one's)
	__endasm;
}

static unsigned char place_x, place_y, place_tile;      /* place_pieces' */

/* The SAT's next sprites: count pieces (E, not 0) from piece (HL), each at place_x, place_y and its own place, the
   tiles from place_tile on. Every caller's point keeps a frame's X in the display's 256 (a piece past the Game Gear's
   160 is not seen); a Y that would end the SAT (D0h, under the screen) goes further down: it can only be one when the point
   is low, and that has a loop of its own. ~100 cycles a piece */
static void place_pieces(const signed char *piece, unsigned int count) __naked
{
	(void)piece;
	(void)count;
	__asm
		ld	a, (_place_x)       ; B: the X, C: the tile, HL: the pieces, DE: where the pairs go
		ld	b, a
		ld	a, (_place_tile)
		ld	c, a
		ld	a, e
		ld	de, (_place_xn)
		exx                         ; the others: B how many, C the Y, DE where the Ys go
		ld	b, a
		ld	de, (_place_ys)
		ld	a, (_place_y)
		ld	c, a
		cp	a, #0xA0            ; so low that a piece could be at D0h: the other loop
		jr	NC, 00123$
	00120$:
		exx                         ; a piece: its X, and its tile
		ld	a, (hl)
		inc	hl
		add	a, b
		ld	(de), a
		inc	de
		ld	a, c
		ld	(de), a
		inc	de
		inc	c
		ld	a, (hl)             ; its Y
		inc	hl
		exx
		add	a, c
		ld	(de), a
		inc	de
		djnz	00120$
	00124$:
		ld	(_place_ys), de     ; where the next sprite goes
		exx
		ld	(_place_xn), de
		ret
	00123$:
		exx                         ; the same, and D0h goes to E0h
		ld	a, (hl)
		inc	hl
		add	a, b
		ld	(de), a
		inc	de
		ld	a, c
		ld	(de), a
		inc	de
		inc	c
		ld	a, (hl)             ; its Y
		inc	hl
		exx
		add	a, c
		cp	a, #0xD0
		jr	NZ, 00122$
		ld	a, #0xE0
	00122$:
		ld	(de), a
		inc	de
		djnz	00123$
		jr	00124$
	__endasm;
}

/* The pieces at piece (its bank mapped), count of them, at the display's (x, y), the tiles from tile on */
static void add_pieces(const signed char *piece, unsigned char count, int x, int y, unsigned char tile)
{
	if (count > (unsigned char)(SPRITES - sat_count))
		count = SPRITES - sat_count;            /* (the first ones of the last frame) */
	if (!count)
		return;
	place_x = (unsigned char)x;
	place_y = (unsigned char)(y - 1);           /* the VDP draws a sprite a line under its Y */
	place_tile = tile;
	place_pieces(piece, count);
	sat_count += count;
}

#ifndef SPA
static const unsigned char hud_places[HUD_SPRITES * 2] = {     /* spa's points (hud.c), each tile 7 up and left of it */
	0x0F - 7, 0x0F - 7, 0x17 - 7, 0x0F - 7, 0x1F - 7, 0x0F - 7, 0x27 - 7, 0x0F - 7,
	0x0F - 7, 0x1F - 7, 0x17 - 7, 0x1F - 7, 0x1F - 7, 0x1F - 7, 0x27 - 7, 0x1F - 7,
	0x0F - 7, 0x90 - 7, 0x1B - 7, 0x90 - 7      /* (spa's 94h: 4 lines up, 3 from the edge as on the Pocket's 152) */
};

#define UNSEEN 3                                /* the steps since a frame's last one until neither the screen nor the step to be
                                                   shown has it */
#define UNITS 32                                /* the objects' tiles, 4 a unit */
#define HELD 24                                 /* the frames in VRAM at once */
#define FREE 0xFF
static unsigned char unit_held[UNITS];          /* a unit -> the frame it is of (held_...'s place), or FREE */
static unsigned char held_low[HELD * 2];        /* the frame: its low bytes, then its high ones, NONE when it has none */
#define NONE 0xFF
#define held_high (held_low + HELD)
static unsigned char held_tile[HELD];           /* its first sprite tile */
static unsigned char held_step[HELD];           /* the last step it was drawn in */
static volatile unsigned char held_ready[HELD]; /* its tiles are in VRAM */
static unsigned char held_bank[HELD], held_count[HELD];     /* its pieces: their bank, how many, where */
static const signed char *held_pieces[HELD];
static unsigned char hold_wait;                 /* the steps until another is looked for, after no room was found */
static unsigned char hold_tried;                /* a frame was given a place in this step, or there was no room */
static unsigned char hold_unseen;               /* UNSEEN, or more: the frames of an animation that comes back to them are left there while
                                                   others are older */
#define UNSEEN_LONG 20
static unsigned char held_next;                 /* where the search for a free place starts */
static unsigned char draw_step;                 /* counts the steps */
/* the frames whose tiles are to be sent, in turn */
#define SENDS 16                                /* a power of 2 */
static unsigned char send_held[SENDS];
static volatile unsigned char send_head, send_end;
static unsigned char send_done;                 /* the tiles of the first one already sent */

/* The HUD's sprites at their places on the screen (their tiles are HUD_TILE's) */
void hud_shown(void)
{
	unsigned char i;
	for (i = 0; i < HUD_SPRITES; i++)
	{
		hud_xn[i * 2] = 48 + hud_places[i * 2];
		hud_y[i] = 24 - 4 - 1 + hud_places[i * 2 + 1];
	}
}

/* The HUD's tiles to VRAM in the act's colours: the ROM has them once, a byte of pixels a row for each of the HUD's colours */
static void hud_load(void)
{
	unsigned char entries[HUD_COLOURS], tile[32];
	const unsigned char *from = hud_pixels;
	unsigned char n, colour, pixels, entry, *row;
	SMS_mapROMBank(OBJECT_DATA_BANK);
	memcpy(entries, hud_entries, HUD_COLOURS);
	SMS_mapROMBank(HUD_BANK);
	for (n = 0; n < HUD_TILES; n++)
	{
		memset(tile, 0, sizeof tile);
		for (row = tile; row != tile + 32; row += 4)
			for (colour = 0; colour < HUD_COLOURS; colour++)
			{
				pixels = *from++;
				if (!pixels)
					continue;
				entry = entries[colour];
				if (entry & 1)
					row[0] |= pixels;
				if (entry & 2)
					row[1] |= pixels;
				if (entry & 4)
					row[2] |= pixels;
				if (entry & 8)
					row[3] |= pixels;
			}
		SMS_loadTiles(tile, HUD_FIRST_TILE + 256 + n, 32);
	}
	SMS_loadTiles(tile, BAND_SLOT, 32);         /* (the last one is the band's) */
}

/* An act's start, the display off: the HUD's tiles to VRAM, the ones that never change put in place, and no object's frame in VRAM */
void hud_start(void)
{
	unsigned char i;
	shown_frame = send_frame = sent_frame = NO_FRAME;       /* (a screen of pictures.c may have been over them) */
	turning = 0;
	hud_load();
	HUD_TILE(HUD_TIME) = HUD_TILE(HUD_TIME + 2) = HUD_TILE(HUD_TIME + 3) = HUD_DIGIT(0);
	HUD_TILE(HUD_TIME + 1) = HUD_COLON_TILE;
	HUD_TILE(HUD_RING_ICON) = HUD_RING_TILE;
	HUD_TILE(HUD_LIVES) = HUD_LIFE_TILE;
	hud_shown();
	for (i = 0; i < UNITS; i++)
		unit_held[i] = FREE;
	for (i = 0; i < HELD; i++)
	{
		held_high[i] = NONE;
		held_count[i] = 0;
	}
	send_head = send_end = send_done = 0;
}

/* 1: the rings go down to the lives' line, 96 pixels to the right, and the time out of the screen: a boss as wide as the 8 sprites a line
   has leaves none for them above. 0: back to their places */
void hud_low(unsigned char on)
{
	unsigned char i, y;
	for (i = 0; i < HUD_LIVES; i++)
	{
		y = i < HUD_RING_ICON ? 0xE0 : hud_y[HUD_LIVES];        /* (E0h: under the display) */
		hud_y[i] = on ? y : 24 - 4 - 1 + hud_places[i * 2 + 1];
		hud_xn[i * 2] = 48 + hud_places[i * 2] + (on ? 0x60 : 0);
	}
}

/* All of it under the display, until hud_start or hud_shown */
void hud_gone(void)
{
	memset(hud_y, 0xE0, sizeof hud_y);
}

static unsigned char hold_place, hold_units;    /* free_units': the place that wants them, and how many */

/* A place no frame has, or one not drawn for hold_unseen steps, from the one after held_next on; or NONE */
static unsigned char free_place(void) __naked
{
	__asm
		ld	a, (_held_next)     ; DE: the place looked at, B: how many are left to look at
		ld	e, a
		ld	d, #0
		ld	b, #HELD
	00150$:
		inc	e
		ld	a, e
		cp	a, #HELD            ; after the last one, the first
		jr	C, 00151$
		ld	e, d
	00151$:
		ld	hl, #(_held_low + HELD)     ; held_high
		add	hl, de
		ld	a, (hl)
		inc	a                   ; NONE
		jr	Z, 00153$
		call	old_place
		jr	NC, 00153$
		djnz	00150$
		ld	a, #NONE
		ret
	00153$:
		ld	a, e
		ret
	; no carry: the place DE is ready and has not been drawn for hold_unseen steps
	old_place:
		ld	hl, #_held_ready    ; its tiles are still to be sent: carry, it is not free
		add	hl, de
		ld	a, (hl)
		or	a, a
		scf
		ret	Z
		ld	hl, #_held_step     ; the steps since it was drawn, less hold_unseen
		add	hl, de
		ld	a, (_draw_step)
		sub	a, (hl)
		ld	hl, #_hold_unseen
		cp	a, (hl)
		ret
	__endasm;
}

/* The first of hold_units units one after another that are free, hold_place's own or of a frame as old; or NONE */
static unsigned char free_units(void) __naked
{
	__asm
		ld	hl, #_unit_held     ; HL: the unit looked at, B: how many are left
		ld	d, #0
		ld	bc, #(UNITS * 256)  ; C: the ones found so far
	00160$:
		ld	e, (hl)             ; E: the frame it is of
		inc	hl
		ld	a, e
		inc	a                   ; FREE
		jr	Z, 00162$
		ld	a, (_hold_place)    ; its own old one
		cp	a, e
		jr	Z, 00162$
		push	hl                  ; a frame not drawn for long
		call	old_place
		pop	hl
		jr	NC, 00162$
		ld	c, d                ; it is in use: the count starts again
		djnz	00160$
	00161$:
		ld	a, #NONE
		ret
	00162$:
		inc	c                   ; one more in a row: are they enough
		ld	a, (_hold_units)
		cp	a, c
		jr	Z, 00163$
		djnz	00160$
		jr	00161$
	00163$:
		ld	a, #(UNITS + 1)     ; the last one's number is UNITS - B
		sub	a, b
		sub	a, c
		ret
	__endasm;
}

/* A place for a frame that has none (object_frames' bank mapped): one of the HELD, and units in a row for its tiles that no frame drawn
   in the last hold_unseen steps has; the frames that had them lose their place. Its tiles are queued for the middle VBLANKs. SPRITE_NONE
   when there is no room (the frame is asked again in another step) */
static unsigned char hold(unsigned int frame)
{
	const ObjectFrame *entry = object_frames + frame;
	const unsigned char count = entry->count;
	const unsigned char units = (unsigned char)(count + 3) >> 2;
	unsigned char place, first, run = 0, k, owner;

	if ((unsigned char)(send_end - send_head) >= SENDS)
		return SPRITE_NONE;
	hold_place = place = free_place();
	if (place == NONE)
		return SPRITE_NONE;
	hold_units = run = units;
	first = free_units();
	if (first == NONE)
		return SPRITE_NONE;
	held_next = place;
	if (held_count[place])                      /* the units it still has of its old frame */
	{
		k = held_tile[place] >> 2;
		for (owner = (unsigned char)(held_count[place] + 3) >> 2; owner; owner--, k++)
			if (unit_held[k] == place)
				unit_held[k] = FREE;
	}
	for (k = first; run; run--, k++)
	{
		owner = unit_held[k];
		if (owner != FREE)
			held_high[owner] = NONE;
		unit_held[k] = place;
	}
	held_low[place] = (unsigned char)frame;
	held_high[place] = frame >> 8;
	held_bank[place] = entry->bank;
	held_count[place] = count;
	held_pieces[place] = (const signed char *)entry->tiles + count * 32;
	held_tile[place] = first << 2;
	held_ready[place] = 0;
	held_step[place] = draw_step;
	send_held[send_end & (SENDS - 1)] = place;
	send_end++;
	return place;
}

/* the frame's place, SPRITE_NONE when it has none (up to ~700 cycles) */
static unsigned char place_of(unsigned int frame) __naked
{
	(void)frame;
	__asm
	ex	de, hl                  ; DE: the frame
	ld	hl, #_held_low          ; HL: the low bytes, BC: how many are left
	ld	bc, #HELD
1$:
	ld	a, e
	cpir                            ; the next place with its low byte (HL: one after it)
	jr	NZ, 2$
	push	hl
	ld	a, l                    ; its high byte
	add	a, #HELD - 1
	ld	l, a
	jr	NC, 3$
	inc	h
3$:
	ld	a, (hl)
	pop	hl
	cp	a, d
	jr	Z, 4$
	ld	a, b                    ; it was another frame: on, while there are places
	or	a, c
	jr	NZ, 1$
2$:
	ld	a, #SPRITE_NONE
	ret
4$:
	ld	a, #HELD - 1            ; the place, from how many were left
	sub	a, c
	ret
	__endasm;
}

/* sprites_draw's other cases: the frame is not the one its object had, or its tiles are not in VRAM yet. It is looked for among the ones
   in VRAM, or a place is found for it (one a step: that is ~5,000 cycles), and until its tiles are there the object's last frame is
   shown, if it still is in VRAM and was drawn in the last step (or this one) */
static void draw_other(unsigned int frame, int x, int y, unsigned char *held)
{
	unsigned char place = *held, last;

	if (place >= HELD || held_low[place] != (unsigned char)frame || held_high[place] != frame >> 8)
		place = place_of(frame);                /* (not the one it had) */
	if (place == SPRITE_NONE && !hold_tried)
	{
		hold_tried = 1;
		SMS_mapROMBank(OBJECT_DATA_BANK);
		place = hold(frame);
		if (place == SPRITE_NONE)
		{
			if (hold_unseen == UNSEEN)
				hold_wait = 4;
			hold_unseen = UNSEEN;               /* (none that old: for a while any will do) */
		}
	}
	if (place != SPRITE_NONE)
	{
		held_step[place] = draw_step;
		if (held_ready[place])
			*held = place;
		else
			place = SPRITE_NONE;
	}
	if (place == SPRITE_NONE)                   /* not in VRAM yet: the last one, while it is still there */
	{
		last = *held;
		if (last >= HELD || held_high[last] == NONE || !held_ready[last]
		    || (unsigned char)(draw_step - held_step[last]) >= 2)
		{
			*held = SPRITE_NONE;
			return;
		}
		place = last;
		held_step[place] = draw_step;
	}
	SMS_mapROMBank(held_bank[place]);
	add_pieces(held_pieces[place], held_count[place], 48 + x, 24 - 4 + y, held_tile[place]);
}

/* The same for an object (HL; its layout is object.h's) in the usual case, in ~600 cycles and its pieces', a fifth: 1 when its
   frame (DE) was in the place its held says, or it is off the screen; 0 when it is to be drawn by sprites_draw */
unsigned char sprites_show(const void *object, unsigned int frame) __naked
{
	(void)object;
	(void)frame;
	__asm
	push	de                      ; the frame, for later; HL: the object
	ld	bc, #4                  ; its x
	add	hl, bc
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	c, l                    ; BC: its y
	ld	b, h
	ld	hl, (_cam)              ; HL: its x from the left side of the screen
	ex	de, hl
	or	a, a
	sbc	hl, de
	ld	de, #40                 ; -40 to 199: it may be seen
	add	hl, de
	ld	a, h
	or	a, a
	jp	NZ, 1$
	ld	a, l
	cp	a, #240
	jp	NC, 1$
	add	a, #48 - 40             ; in the display, where the screen begins at 48
	ld	(_place_x), a
	ld	a, (bc)                 ; DE: its y
	ld	e, a
	inc	bc
	ld	a, (bc)
	ld	d, a
	ld	hl, (_cam + 2)          ; HL: its line on the screen (the Pocket has 0x98)
	or	a, a
	sbc	hl, de
	ld	de, #0x97 + 40
	add	hl, de
	ld	a, h
	or	a, a
	jp	NZ, 1$
	ld	a, l                    ; -40 to 191
	cp	a, #232
	jp	NC, 1$
	add	a, #24 - 4 - 1 - 40     ; in the display, a line up as the VDP wants it
	ld	(_place_y), a
	ld	hl, #20 - 7             ; its flip
	add	hl, bc
	ld	a, (hl)
	rlca
	rlca
	and	a, #3
	ld	bc, #30 - 20            ; its held
	add	hl, bc
	pop	de
	sla	e
	rl	d
	sla	e
	rl	d
	or	a, e
	ld	e, a                    ; DE: the frame * 4 + its flips
	ld	a, (hl)                 ; A: the place its last frame has
	cp	a, #HELD
	jp	NC, 2$
	ld	c, a                    ; BC: the place
	ld	hl, #_held_low          ; is it still of this frame: its low byte,
	add	hl, bc
	ld	a, (hl)
	cp	a, e
	jp	NZ, 2$
	ld	hl, #_held_low + HELD   ; its high one
	add	hl, bc
	ld	a, (hl)
	cp	a, d
	jp	NZ, 2$
	ld	hl, #_held_ready        ; and its tiles are there (A 0: they are not)
	add	hl, bc
	ld	a, (hl)
	or	a, a
	ret	Z
	ld	hl, #_held_step         ; drawn in this step
	add	hl, bc
	ld	a, (_draw_step)
	ld	(hl), a
	ld	hl, #_held_bank         ; the bank of its pieces
	add	hl, bc
	ld	a, (hl)
	ld	(#0xFFFF), a
	ld	hl, #_held_tile         ; its first tile
	add	hl, bc
	ld	a, (hl)
	ld	(_place_tile), a
	ld	hl, #_held_count
	add	hl, bc
	ld	e, (hl)                 ; DE: its pieces
	ld	d, b
	ld	hl, #_held_pieces       ; HL: where the address of its pieces is
	add	hl, bc
	add	hl, bc
	ld	a, e
	or	a, a
	jr	Z, 3$
	ld	a, (_sat_count)         ; how many sprites there are with them
	ld	c, a
	add	a, e
	cp	a, #SPRITES + 1
	jr	C, 4$
	ld	a, #SPRITES             ; the SAT has room for its first ones only
	sub	a, c
	jr	Z, 3$
	ld	e, a
	ld	a, #SPRITES
4$:
	ld	(_sat_count), a         ; HL: its pieces, E: how many
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
	call	_place_pieces
3$:
	ld	a, #1                   ; done
	ret
1$:
	pop	de                      ; off the screen: nothing to draw
	ld	a, #1
	ret
2$:
	xor	a, a                    ; sprites_draw is to do it
	ret
	__endasm;
}

/* The object's frame at the screen's (x, y); *held is the caller's, its place. When it is the frame it had, in VRAM, as nearly
   always, it goes straight to the SAT (~700 cycles, and the pieces); the rest is draw_other's */
void sprites_draw(unsigned int frame, int x, int y, unsigned char *held) __naked
{
	(void)frame;
	(void)x;
	(void)y;
	(void)held;
	__asm
		ld	c, l                    ; the frame
		ld	b, h
		ld	hl, #4                  ; the caller put y and held in the stack: HL, held
		add	hl, sp
		ld	a, (hl)
		inc	hl
		ld	h, (hl)
		ld	l, a
		ld	a, (hl)                 ; A: the place its last frame has
		cp	a, #HELD
		jp	NC, 1$
		push	de                      ; X
		ld	e, a
		ld	d, #0
		ld	hl, #_held_low          ; DE: the place. Is it still of this frame: its low byte,
		add	hl, de
		ld	a, (hl)
		cp	a, c
		jp	NZ, 2$
		ld	hl, #_held_low + HELD   ; its high one,
		add	hl, de
		ld	a, (hl)
		cp	a, b
		jp	NZ, 2$
		ld	hl, #_held_ready        ; and its tiles are there
		add	hl, de
		ld	a, (hl)
		or	a, a
		jp	Z, 2$
		ld	hl, #_held_step         ; drawn in this step
		add	hl, de
		ld	a, (_draw_step)
		ld	(hl), a
		ld	hl, #_held_tile         ; its first tile
		add	hl, de
		ld	a, (hl)
		ld	(_place_tile), a
		ld	hl, #_held_bank         ; the bank of its pieces
		add	hl, de
		ld	a, (hl)
		ld	(_ROM_bank_to_be_mapped_on_slot2), a
		ld	hl, #_held_count        ; B: how many
		add	hl, de
		ld	b, (hl)
		ld	a, (_sat_count)
		ld	c, a
		ld	a, #SPRITES             ; the SAT has room for so many
		sub	a, c
		cp	a, b
		jr	NC, 3$
		ld	b, a
	3$:
		ld	hl, #_held_pieces       ; HL: its pieces
		add	hl, de
		add	hl, de
		ld	a, (hl)
		inc	hl
		ld	h, (hl)
		ld	l, a
		pop	de                      ; DE: X again; no pieces: nothing
		inc	b
		dec	b
		jp	Z, 4$
		ld	a, e
		add	a, #48                  ; in the display, where the screen begins at 48
		ld	(_place_x), a
		push	hl                      ; y, from the stack
		ld	hl, #4
		add	hl, sp
		ld	a, (hl)
		add	a, #24 - 4 - 1
		ld	(_place_y), a
		ld	a, c                    ; so many sprites now
		add	a, b
		ld	(_sat_count), a
		pop	hl
		ld	e, b
		ld	d, #0
		call	_place_pieces
	4$:
		pop	hl                      ; out, with y and held off the stack
		pop	af
		pop	af
		jp	(hl)
	2$:
		pop	de
	1$:
		ld	l, c                    ; not so: draw_other, with the same arguments
		ld	h, b
		jp	_draw_other
	__endasm;
}

/* The frame is brought to VRAM, or stays there, without being drawn: the caller will want it soon. As in draw_other, a place is looked
   for once a step */
void sprites_keep(unsigned int frame)
{
	unsigned char place = place_of(frame);
	if (place == SPRITE_NONE && !hold_tried)
	{
		hold_tried = 1;
		SMS_mapROMBank(OBJECT_DATA_BANK);
		place = hold(frame);
	}
	if (place != SPRITE_NONE)
		held_step[place] = draw_step;
}

/* In the middle VBLANK: the queued frames' tiles, room at most */
static void send_objects(unsigned char room)
{
	unsigned char place, count;
	unsigned int address;
	const ObjectFrame *entry;
	const unsigned char *tiles;

	while (room && send_head != send_end)
	{
		place = send_held[send_head & (SENDS - 1)];
		SMS_mapROMBank(OBJECT_DATA_BANK);
		entry = object_frames + (held_low[place] | held_high[place] << 8);
		count = entry->count - send_done;
		if (count > room)
			count = room;
		tiles = entry->tiles + send_done * 32;
		address = (256 + held_tile[place] + send_done) * 32;
		if ((unsigned char)(count + send_done) == entry->count)
		{
			held_ready[place] = 1;              /* (the SAT with it goes after this VBLANK) */
			send_head++;
			send_done = 0;
		}
		else
			send_done += count;
		SMS_mapROMBank(entry->bank);
		vdp_control = (unsigned char)address;
		vdp_control = (unsigned char)(address >> 8) | 0x40;
		send_tiles(tiles, count);
		room -= count;
		isr_tiles += count;
	}
}
#endif

static unsigned char place_bank;                /* where player_frames is */

/* The player's frame, player_frames[n], at place_x, place_y and from place_tile */
static void player_pieces(unsigned int n) __naked
{
	(void)n;
	__asm
		add	hl, hl
		add	hl, hl              ; (a PlayerFrame: its bank, its tiles, how many)
		ld	de, #_player_frames ; HL: its entry
		add	hl, de
		ld	a, (_ROM_bank_to_be_mapped_on_slot2) ; the bank that was mapped is put back at the end
		push	af
		ld	a, (_place_bank)
		ld	(_ROM_bank_to_be_mapped_on_slot2), a
		ld	a, (hl)             ; A: its bank, DE: its tiles, C: how many
		inc	hl
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	c, (hl)
		ld	(_ROM_bank_to_be_mapped_on_slot2), a
		ld	l, c                ; the pieces, after the tiles
		ld	h, #0
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, de
		ld	de, #_sat_count
		ld	a, (de)
		ld	b, a
		ld	a, #SPRITES
		sub	a, b                ; the places left
		cp	a, c
		jr	NC, 00140$
		ld	c, a
	00140$:
		ld	a, b                ; so many sprites now
		add	a, c
		ld	(de), a
		ld	a, c                ; HL: the pieces, E: how many
		ld	e, a
		or	a, a
		call	NZ, _place_pieces
		pop	af
		ld	(_ROM_bank_to_be_mapped_on_slot2), a
		ret
	__endasm;
}

/* The step's sprites begin: the HUD's; then the player's: the buffer a sent frame is in becomes the shown one, the
   step's frame is asked of the middle VBLANK when it is not the shown one, and the SAT is the shown frame's pieces at
   the step's place. The objects' are added after it, by sprites_show and sprites_draw */
void sprites_prepare(void)
{
	static unsigned int wanted;

	wanted = NO_FRAME;
	if (anim_draw_count)
		wanted = anim_draws[0].fid * 4 + (anim_draws[0].flip >> 6);
	INTERRUPTS_OFF();
	{
		if (sent_frame != NO_FRAME)
		{
			shown_frame = sent_frame;
			shown_buffer ^= 1;
			sent_frame = NO_FRAME;
			turning = 1;
		}
		send_frame = wanted != shown_frame ? wanted : NO_FRAME;
	}
	INTERRUPTS_ON();
	sat_count = 0;
#ifndef SPA
	draw_step++;
	if (!(draw_step & 31))
		hold_unseen = UNSEEN_LONG;
	hold_tried = hold_wait != 0;
	if (hold_wait)
		hold_wait--;
	sat_count = HUD_SPRITES;
	place_ys = step_sat->y + HUD_SPRITES;
	place_xn = step_sat->xn + HUD_SPRITES * 2;
#else
	place_ys = step_sat->y;
	place_xn = step_sat->xn;
#endif
	if (wanted != NO_FRAME && shown_frame != NO_FRAME)
	{
		/* (a frame is within 40 pixels of its point: the display's 40 to 215, -16 to 223) */
		if ((unsigned int)(anim_draws[0].x + 8) < 176 && (unsigned int)(anim_draws[0].y + 36) < 240)
		{
			place_x = (unsigned char)anim_draws[0].x + 48;
			place_y = (unsigned char)anim_draws[0].y + 24 - 4 - 1;     /* (add_pieces') */
			place_tile = shown_buffer ? BUFFER_FIRST + BUFFER_TILES : BUFFER_FIRST;
			place_bank = FRAMES_BANK;
			player_pieces(shown_frame);
		}
	}
}

/* No more sprites in this step: the VDP stops at the SAT_END after the last one's Y */
void sprites_end(void)
{
	*place_ys = SAT_END;
}

#ifndef SPA
/* The step is to be shown (main.c, once the one before is on the screen): the HUD's sprites are put at the start of its SAT, which
   changes places with the one the flush sends. level_shake moves all but the HUD down as the level */
void sprites_commit(void)
{
	Sat *const sat = step_sat;
	memcpy(sat->y, hud_y, HUD_SPRITES);
	memcpy(sat->xn, hud_xn, HUD_SPRITES * 2);
	step_sat = flush_sat;
	flush_sat = sat;
	flush_count = sat_count;
	if (level_shake)
	{
		unsigned char n, *to = sat->y + HUD_SPRITES;
		for (n = sat_count - HUD_SPRITES; n; n--, to++)
			if ((*to += level_shake) == SAT_END)
				*to = 0xE0;
	}
	if (turning)
		turning = 2;
}
#endif

/* In a step's VBLANK, after the level's flush: the SAT (its Ys at 3F00h, its X and tile pairs at 3F80h) */
void sprites_flush(void)
{
	vdp_control = 0x00;
	vdp_control = 0x3F | 0x40;
	send_bytes(flush_sat->y, flush_count + 1);
	if (flush_count)
	{
		vdp_control = 0x80;
		vdp_control = 0x3F | 0x40;
		send_bytes(flush_sat->xn, flush_count * 2);
	}
#ifdef SPA
	turning = 0;
#else
	if (turning == 2)
		turning = 0;
#endif
}

/* In the middle VBLANK (the frame interrupt, before the level's tiles): the asked frame's tiles to the buffer the
   SAT does not show, unless the SAT has yet to turn from it. The step's mapped bank is kept. */
void sprites_flush_isr(void)
{
	PlayerFrame frame;
	unsigned int address;

	isr_tiles = 0;
	if (send_frame == NO_FRAME || turning)
		goto objects;
	address = (BUFFER_FIRST + 256 + (shown_buffer ^ 1) * BUFFER_TILES) * 32;
	SMS_saveROMBank();
	SMS_mapROMBank(FRAMES_BANK);
	frame = player_frames[send_frame];
	if (frame.count)
	{
		SMS_mapROMBank(frame.bank);
		vdp_control = (unsigned char)address;
		vdp_control = (unsigned char)(address >> 8) | 0x40;
		send_tiles(frame.tiles, frame.count);
	}
	SMS_restoreROMBank();
	sent_frame = send_frame;
	send_frame = NO_FRAME;
	isr_tiles = frame.count;
objects:
#ifndef SPA
	if (send_head != send_end)
	{
		SMS_saveROMBank();
		send_objects(ISR_TILES - isr_tiles);
		SMS_restoreROMBank();
	}
#endif
	;
}
