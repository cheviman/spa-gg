/* spa-gg: the sprites. The player's frame of the step (anim.c's anim_draws, spa's sprite list) becomes Game Gear
   sprites: its tiles go to VRAM, its pieces to the SAT.

   The frames are in the ROM's banks as tools/convert_player.py wrote them, each flip apart (the Game Gear's sprites
   do not flip): a frame's tiles, then its pieces (two signed bytes each, from the point spa draws at). VRAM's tiles
   256 to 447 are the sprites' (the level's cache stops at 254, level.c's SLOTS); the player has two buffers of 16
   tiles there, 384 and 400 (sprite tiles 128 and 144: the sprites' tiles start at 256). The SAT shows one buffer;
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

   player_frames is in PLAYER_DATA_BANK, each frame's tiles in a bank of the ones after it. The Pocket's screen point (x, y) is the Game Gear's display point (48 + x, 24 + y - 4): the same
   X, and the middle 144 of the Pocket's 152 lines (main.c's GG_CAMERA_Y). */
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
static unsigned char sat_y[SPRITES + 1];        /* the SAT's Ys, SAT_END after the last */
unsigned char sat_xn[SPRITES * 2];       /* its X and tile pairs */
unsigned char sat_count;
#ifndef SPA
static unsigned char flush_y[SPRITES + 1], flush_xn[SPRITES * 2], flush_count;     /* the next flush's SAT */
#endif
unsigned char isr_tiles;                        /* the tiles the middle VBLANK has sent, for the level's */

/* Sends count tiles from src (the mapped bank) to VRAM from the address the VDP was given: 32 OUTIs a tile, 16
   cycles a byte, in VBLANK only (HL src, E count, not 0) */
static void send_tiles(const unsigned char *src, unsigned int count) __naked
{
	(void)src;
	(void)count;
	__asm
		ld	c, #0xBE
	00110$:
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
		outi
		outi
		dec	e
		jr	NZ, 00110$
		ret
	__endasm;
}

/* Sends count bytes from src (OTIR, 21 cycles a byte; HL src, E count, not 0) */
static void send_bytes(const unsigned char *src, unsigned int count) __naked
{
	(void)src;
	(void)count;
	__asm
		ld	c, #0xBE
		ld	b, e
		otir
		ret
	__endasm;
}

static unsigned char place_x, place_y, place_tile;      /* place_pieces' */
static unsigned char *place_xn, *place_ys;

/* The SAT's next sprites: count pieces (E, not 0) from piece (HL), each at place_x, place_y and its own place, the
   tiles from place_tile on. Every caller's point keeps a frame's X in the display's 256 (a piece past the Game Gear's
   160 is not seen); a Y that would end the SAT (D0h, under the screen) goes further down. ~125 cycles a piece */
static void place_pieces(const signed char *piece, unsigned int count) __naked
{
	(void)piece;
	(void)count;
	__asm
		ld	b, e
		ld	a, (_place_tile)
		ld	c, a
		ld	de, (_place_xn)
		push	hl
		exx
		pop	hl
		inc	hl
		ld	de, (_place_ys)
		exx
	00120$:
		ld	a, (_place_x)
		add	a, (hl)
		inc	hl
		inc	hl
		ld	(de), a
		inc	de
		ld	a, c
		ld	(de), a
		inc	de
		inc	c
		exx
		ld	a, (_place_y)
		add	a, (hl)
		inc	hl
		inc	hl
		cp	a, #0xD0
		jr	Z, 00121$
	00122$:
		ld	(de), a
		inc	de
		exx
		djnz	00120$
		ret
	00121$:
		ld	a, #0xE0
		jr	00122$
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
	place_ys = sat_y + sat_count;
	place_xn = sat_xn + sat_count * 2;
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

void hud_start(void)
{
	unsigned char i;
	shown_frame = send_frame = sent_frame = NO_FRAME;       /* (a screen of pictures.c may have been over them) */
	turning = 0;
	SMS_mapROMBank(OBJECT_DATA_BANK);
	SMS_loadTiles(hud_tiles, HUD_FIRST_TILE + 256, HUD_TILES * 32);
	HUD_TILE(HUD_TIME) = HUD_TILE(HUD_TIME + 2) = HUD_TILE(HUD_TIME + 3) = HUD_DIGIT(0);
	HUD_TILE(HUD_TIME + 1) = HUD_COLON_TILE;
	HUD_TILE(HUD_RING_ICON) = HUD_RING_TILE;
	HUD_TILE(HUD_LIVES) = HUD_LIFE_TILE;
	for (i = 0; i < HUD_SPRITES; i++)
	{
		sat_xn[i * 2] = 48 + hud_places[i * 2];
		sat_y[i] = 24 - 4 - 1 + hud_places[i * 2 + 1];
	}
	for (i = 0; i < UNITS; i++)
		unit_held[i] = FREE;
	for (i = 0; i < HELD; i++)
	{
		held_high[i] = NONE;
		held_count[i] = 0;
	}
	send_head = send_end = send_done = 0;
}

void hud_low(unsigned char on)
{
	unsigned char i, y;
	for (i = 0; i < HUD_LIVES; i++)
	{
		y = i < HUD_RING_ICON ? 0xE0 : sat_y[HUD_LIVES];        /* (E0h: under the display) */
		sat_y[i] = on ? y : 24 - 4 - 1 + hud_places[i * 2 + 1];
		sat_xn[i * 2] = 48 + hud_places[i * 2] + (on ? 0x60 : 0);
	}
}

/* A place for the frame, of count tiles: units in a row that no frame of this step or the last one holds; its tiles are
   queued. SPRITE_NONE when there is no room (the frame is asked again next step) */
static unsigned char hold(unsigned int frame)
{
	const ObjectFrame *entry = object_frames + frame;
	const unsigned char count = entry->count;
	const unsigned char units = (unsigned char)(count + 3) >> 2;
	unsigned char place, first, run = 0, k, owner;

	if ((unsigned char)(send_end - send_head) >= SENDS)
		return SPRITE_NONE;
	for (k = HELD, place = held_next; k; k--)
	{
		if (++place >= HELD)
			place = 0;
		if (held_high[place] == NONE
		    || held_ready[place] && (unsigned char)(draw_step - held_step[place]) >= hold_unseen)
			break;
	}
	if (!k)
		return SPRITE_NONE;
	for (k = 0; k < UNITS; k++)
	{
		owner = unit_held[k];
		if (owner == FREE || owner == place
		    || held_ready[owner] && (unsigned char)(draw_step - held_step[owner]) >= hold_unseen)
		{
			if (++run == units)
				break;
		}
		else
			run = 0;
	}
	if (run != units)
		return SPRITE_NONE;
	first = k + 1 - units;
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
	ex	de, hl
	ld	hl, #_held_low
	ld	bc, #HELD
1$:
	ld	a, e
	cpir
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
	ld	a, b
	or	a, c
	jr	NZ, 1$
2$:
	ld	a, #SPRITE_NONE
	ret
4$:
	ld	a, #HELD - 1
	sub	a, c
	ret
	__endasm;
}

/* (a new frame a step: a place is looked for in ~5,000 cycles) */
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
	push	de
	ld	bc, #4                  ; its x
	add	hl, bc
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	c, l                    ; BC: its y
	ld	b, h
	ld	hl, (_cam)
	ex	de, hl
	or	a, a
	sbc	hl, de
	ld	de, #40
	add	hl, de
	ld	a, h
	or	a, a
	jp	NZ, 1$
	ld	a, l
	cp	a, #240
	jp	NC, 1$
	add	a, #48 - 40
	ld	(_place_x), a
	ld	a, (bc)
	ld	e, a
	inc	bc
	ld	a, (bc)
	ld	d, a
	ld	hl, (_cam + 2)
	or	a, a
	sbc	hl, de
	ld	de, #0x97 + 40
	add	hl, de
	ld	a, h
	or	a, a
	jp	NZ, 1$
	ld	a, l
	cp	a, #232
	jp	NC, 1$
	add	a, #24 - 4 - 1 - 40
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
	ld	a, (hl)
	cp	a, #HELD
	jp	NC, 2$
	ld	c, a                    ; BC: the place
	ld	hl, #_held_low
	add	hl, bc
	ld	a, (hl)
	cp	a, e
	jp	NZ, 2$
	ld	hl, #_held_low + HELD
	add	hl, bc
	ld	a, (hl)
	cp	a, d
	jp	NZ, 2$
	ld	hl, #_held_ready
	add	hl, bc
	ld	a, (hl)
	or	a, a
	ret	Z
	ld	hl, #_held_step
	add	hl, bc
	ld	a, (_draw_step)
	ld	(hl), a
	ld	hl, #_held_bank
	add	hl, bc
	ld	a, (hl)
	ld	(#0xFFFF), a
	ld	hl, #_held_tile
	add	hl, bc
	ld	a, (hl)
	ld	(_place_tile), a
	ld	hl, #_held_count
	add	hl, bc
	ld	e, (hl)                 ; DE: its pieces
	ld	d, b
	ld	hl, #_held_pieces
	add	hl, bc
	add	hl, bc
	ld	a, e
	or	a, a
	jr	Z, 3$
	ld	a, (_sat_count)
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
	ld	(_sat_count), a
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
	push	hl
	ld	hl, #_sat_y
	add	hl, bc
	ld	(_place_ys), hl
	ld	hl, #_sat_xn
	add	hl, bc
	add	hl, bc
	ld	(_place_xn), hl
	pop	hl
	call	_place_pieces
3$:
	ld	a, #1
	ret
1$:
	pop	de
	ld	a, #1
	ret
2$:
	xor	a, a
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
		ld	hl, #4
		add	hl, sp
		ld	a, (hl)
		inc	hl
		ld	h, (hl)
		ld	l, a
		ld	a, (hl)
		cp	a, #HELD
		jp	NC, 1$
		push	de                      ; X
		ld	e, a
		ld	d, #0
		ld	hl, #_held_low
		add	hl, de
		ld	a, (hl)
		cp	a, c
		jp	NZ, 2$
		ld	hl, #_held_low + HELD
		add	hl, de
		ld	a, (hl)
		cp	a, b
		jp	NZ, 2$
		ld	hl, #_held_ready
		add	hl, de
		ld	a, (hl)
		or	a, a
		jp	Z, 2$
		ld	hl, #_held_step
		add	hl, de
		ld	a, (_draw_step)
		ld	(hl), a
		ld	hl, #_held_tile
		add	hl, de
		ld	a, (hl)
		ld	(_place_tile), a
		ld	hl, #_held_bank
		add	hl, de
		ld	a, (hl)
		ld	(_ROM_bank_to_be_mapped_on_slot2), a
		ld	hl, #_held_count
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
		ld	hl, #_held_pieces
		add	hl, de
		add	hl, de
		ld	a, (hl)
		inc	hl
		ld	h, (hl)
		ld	l, a
		pop	de
		inc	b
		dec	b
		jp	Z, 4$
		ld	a, e
		add	a, #48
		ld	(_place_x), a
		push	hl
		ld	hl, #4
		add	hl, sp
		ld	a, (hl)
		add	a, #24 - 4 - 1
		ld	(_place_y), a
		ld	e, c
		ld	d, #0
		ld	hl, #_sat_y
		add	hl, de
		ld	(_place_ys), hl
		ld	hl, #_sat_xn
		add	hl, de
		add	hl, de
		ld	(_place_xn), hl
		ld	a, c
		add	a, b
		ld	(_sat_count), a
		pop	hl
		ld	e, b
		ld	d, #0
		call	_place_pieces
	4$:
		pop	hl
		pop	af
		pop	af
		jp	(hl)
	2$:
		pop	de
	1$:
		ld	l, c
		ld	h, b
		jp	_draw_other
	__endasm;
}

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

/* The step's sprites begin: the HUD's; then the player's: the buffer a sent frame is in becomes the shown one, the
   step's frame is asked of the middle VBLANK when it is not the shown one, and the SAT is the shown frame's pieces at
   the step's place */
void sprites_prepare(void)
{
	const AnimDraw *draw = &anim_draws[0];
	PlayerFrame frame;
	unsigned int wanted = anim_draw_count ? draw->fid * 4 + (draw->flip >> 6) : NO_FRAME;
	int x, y;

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
#endif
	if (wanted != NO_FRAME && shown_frame != NO_FRAME)
	{
		x = 48 + draw->x;
		y = 24 - 4 + draw->y;
		if (x >= 40 && x < 216 && y >= -16 && y < 224)     /* (a frame is within 40 pixels of its point) */
		{
			SMS_saveROMBank();
			SMS_mapROMBank(FRAMES_BANK);
			frame = player_frames[shown_frame];
			SMS_mapROMBank(frame.bank);
			add_pieces((const signed char *)frame.tiles + frame.count * 32, frame.count, x, y,
			           BUFFER_FIRST + (shown_buffer ? BUFFER_TILES : 0));
			SMS_restoreROMBank();
		}
	}
}

void sprites_end(void)
{
	sat_y[sat_count] = SAT_END;
}

#ifndef SPA
void sprites_commit(void)
{
	memcpy(flush_y, sat_y, sat_count + 1);
	memcpy(flush_xn, sat_xn, sat_count * 2);
	flush_count = sat_count;
	if (level_shake)
	{
		unsigned char n, *to = flush_y + HUD_SPRITES;
		for (n = sat_count - HUD_SPRITES; n; n--, to++)
			if ((*to += level_shake) == SAT_END)
				*to = 0xE0;
	}
	if (turning)
		turning = 2;
}
#define sat_y flush_y
#define sat_xn flush_xn
#define sat_count flush_count
#endif

/* In a step's VBLANK, after the level's flush: the SAT (its Ys at 3F00h, its X and tile pairs at 3F80h) */
void sprites_flush(void)
{
	vdp_control = 0x00;
	vdp_control = 0x3F | 0x40;
	send_bytes(sat_y, sat_count + 1);
	if (sat_count)
	{
		vdp_control = 0x80;
		vdp_control = 0x3F | 0x40;
		send_bytes(sat_xn, sat_count * 2);
	}
#ifdef SPA
	turning = 0;
#else
	if (turning == 2)
		turning = 0;
#endif
}

#ifndef SPA
#define PAUSE_X (48 + 60)
#define PAUSE_Y (24 + 48 - 1)
void sprites_pause(void)
{
	unsigned char i;
	if (sat_count > SPRITES - 5)
		sat_count = SPRITES - 5;
	memmove(sat_y + HUD_SPRITES + 5, sat_y + HUD_SPRITES, sat_count - HUD_SPRITES);
	memmove(sat_xn + (HUD_SPRITES + 5) * 2, sat_xn + HUD_SPRITES * 2, (sat_count - HUD_SPRITES) * 2);
	for (i = 0; i < 5; i++)
	{
		sat_y[HUD_SPRITES + i] = PAUSE_Y;
		sat_xn[(HUD_SPRITES + i) * 2] = PAUSE_X + i * 8;
		sat_xn[(HUD_SPRITES + i) * 2 + 1] = HUD_PAUSE_TILE + i;
	}
	sat_count += 5;
	sat_y[sat_count] = SAT_END;
}
#endif
#undef sat_y
#undef sat_xn
#undef sat_count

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
