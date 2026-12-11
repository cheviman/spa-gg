/* spa-gg: the sprites. The player's frame of the step (anim.c's anim_draws, spa's sprite list) becomes Game Gear
   sprites: its tiles go to VRAM, its pieces to the SAT.

   The frames are in the ROM's banks as tools/convert_player.py wrote them, each flip apart (the Game Gear's sprites
   do not flip): a frame's tiles, then its pieces (two signed bytes each, from the point spa draws at). VRAM's tiles
   384 to 447 are the sprites' (the level's cache stops at 383, level.c's SLOTS); the player has two buffers of 16
   tiles there, 384 and 400 (sprite tiles 128 and 144: the sprites' tiles start at 256). The SAT shows one buffer;
   a new frame goes into the other.

   A frame's tiles (15 at most, 480 bytes) do not fit in the step's VBLANK after the level's flush, so they go in the
   VBLANK in the middle of the next step (sprites_flush_isr, from the frame interrupt, before the level's tiles of
   that VBLANK); the step after that shows them. Until then the SAT shows the frame sent before, with its own
   pieces, at the step's place: the place is always the step's, the frame one step late (two when a step ends
   before its middle VBLANK). A buffer the SAT shows is never written: once a frame is sent, no other is until the
   SAT has turned to it (turning).

   The step (sprites_prepare, in the display) works out the SAT and what to send; the step's VBLANK writes the SAT
   (sprites_flush). player_frames is in PLAYER_DATA_BANK, each frame's tiles in a bank of the ones after it. The Pocket's screen point (x, y) is the Game Gear's display point (48 + x, 24 + y - 4): the same
   X, and the middle 144 of the Pocket's 152 lines (main.c's GG_CAMERA_Y). */
#define TARGET_GG
#include "SMSlib.h"
#include "sprites.h"
#include "anim.h"
#include "player_sprites.h"

#define BUFFER_TILES 16
#define BUFFER_FIRST 128            /* the sprite tile of the first buffer's first tile (VRAM's 384) */
#define NO_FRAME 0xFFFF
#define SAT_END 0xD0                /* a Y that ends the SAT (the 192-line mode's) */

__sfr __at 0xBF vdp_control;

static unsigned int shown_frame = NO_FRAME;     /* player_frames' entry in the buffer the SAT shows */
static unsigned char shown_buffer;              /* 0 or 1 */
static volatile unsigned int send_frame = NO_FRAME;     /* the entry the middle VBLANK is to send to the other one */
static volatile unsigned int sent_frame = NO_FRAME;     /* the entry it has sent there */
static volatile unsigned char turning;          /* the SAT turns to the other buffer at the next step's VBLANK */

static unsigned char sat_y[BUFFER_TILES + 1];   /* the SAT's Ys, SAT_END after the last */
static unsigned char sat_xn[BUFFER_TILES * 2];  /* its X and tile pairs */
static unsigned char sat_count;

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

/* The step's frame: the buffer a sent frame is in becomes the shown one, the step's frame is asked of the middle
   VBLANK when it is not the shown one, and the SAT is the shown frame's pieces at the step's place; a piece wholly
   off the Game Gear's screen is left out */
void sprites_prepare(void)
{
	const AnimDraw *draw = &anim_draws[0];
	PlayerFrame frame;
	const signed char *piece;
	unsigned int wanted = anim_draw_count ? draw->fid * 4 + (draw->flip >> 6) : NO_FRAME;
	unsigned char k;
	int x, y;

	__critical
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
	sat_count = 0;
	if (wanted != NO_FRAME && shown_frame != NO_FRAME)
	{
		SMS_saveROMBank();
		SMS_mapROMBank(PLAYER_DATA_BANK);
		frame = player_frames[shown_frame];
		SMS_mapROMBank(frame.bank);
		piece = (const signed char *)frame.tiles + frame.count * 32;
		for (k = 0; k < frame.count; k++, piece += 2)
		{
			x = 48 + draw->x + piece[0];
			y = 24 - 4 + draw->y + piece[1];
			if (x < 0 || x > 255 || y < 24 - 8 || y >= 24 + 144)
				continue;
			sat_y[sat_count] = (unsigned char)(y - 1);      /* the VDP draws a sprite a line under its Y */
			sat_xn[sat_count * 2] = (unsigned char)x;
			sat_xn[sat_count * 2 + 1] = BUFFER_FIRST + shown_buffer * BUFFER_TILES + k;
			sat_count++;
		}
		SMS_restoreROMBank();
	}
	sat_y[sat_count] = SAT_END;
}

/* In the step's VBLANK, after the level's flush: the SAT (its Ys at 3F00h, its X and tile pairs at 3F80h) */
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
	turning = 0;
}

/* In the middle VBLANK (the frame interrupt, before the level's tiles): the asked frame's tiles to the buffer the
   SAT does not show, unless the SAT has yet to turn from it. The step's mapped bank is kept. */
void sprites_flush_isr(void)
{
	PlayerFrame frame;
	unsigned int address;

	if (send_frame == NO_FRAME || turning)
		return;
	address = (BUFFER_FIRST + 256 + (shown_buffer ^ 1) * BUFFER_TILES) * 32;
	SMS_saveROMBank();
	SMS_mapROMBank(PLAYER_DATA_BANK);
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
}
