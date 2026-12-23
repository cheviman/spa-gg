/* spa-gg: Chaotic Space's sky (chaotic_sky.h). Spa has it on a scroll plane; the Game Gear's only one has the boss, whose tiles
   leave the backdrop (line 0's entry 0) around him. The frame interrupt sets the sky's colour, and a line interrupt at the
   horizon writes the entry again in each of its SKY_LINES lines, between two of them: ~7,000 cycles a frame.

   These are the only VDP writes of the game while the screen is drawn. In the fixed code: the interrupts come with any bank in
   slot 1. */
#define TARGET_GG
#include "SMSlib.h"
#include "chaotic_sky.h"
#include "pictures.h"

extern void (*SMS_theFrameInterruptHandler)(void);
extern void (*SMS_theLineInterruptHandler)(void);
extern volatile unsigned char step_ready, vblanks, flushed;     /* main.c's */

__sfr __at 0xBF sky_control;
__sfr __at 0xBE sky_data;
__sfr __at 0x7E sky_line;

static void (*frame_handler)(void);             /* main.c's */

/* The line interrupt comes three times a frame: after line 15, after 31 and after sky.shown. The VDP's counter takes the
   register's value each time it runs out, for the time after; a console also takes it in each line of the VBLANK, htmlgear does
   not. So the last count of the frame ends at line 192 with 15 in the register, and the next frame starts alike in both.

   The colours: each write is past the visible part of a line, for the next one; then one each 228 cycles. Held off by a di, it
   goes on from the line there is */
static void sky_lines(void) __naked
{
	__asm
		ld	a, (_picture_shown) ; the act has ended: the VDP writes of the screens are not to be cut
		or	a, a
		ret	NZ
		ld	hl, #_gone + 3      ; sky.stage
		ld	a, (hl)             ; 157 cycles from the end of the line (that is SMSlib)
		inc	(hl)
		cp	a, #2
		jr	C, 3$
		ret	NZ                  ; (left over: the end of the frame is near)
		ld	a, (_gone + 1)      ; sky.first
		ld	b, a                ; b: the line the horizon begins at
		ld	a, #4               ; (a wait of 66 cycles)
	1$:
		dec	a
		jr	NZ, 1$
		in	a, (_sky_line)      ; (in the second line after the interrupt)
		sub	a, b
		jr	C, 7$
		cp	a, #SKY_LINES
		jr	NC, 8$
		add	a, a                ; hl: the colour of the line there is, b: the bytes from it to the last
		ld	e, a
		ld	d, #0
		ld	hl, #_gone + 29     ; sky.lines
		add	hl, de
		ld	a, #2 * SKY_LINES
		sub	a, e
		ld	b, a
		ld	c, #0xBE
		jr	9$                  ; (12 cycles)
	9$:
		nop
		call	2$                  ; 427 cycles from the end of the line, with the call
	8$:
		ld	a, #15
		jr	4$
	7$:
		in	a, (_sky_line)      ; early, as the first interrupt was held off some lines
		cp	a, b
		jr	C, 7$
		ld	a, #2
		jr	1$
	2$:
		xor	a, a                ; 4
		out	(_sky_control), a   ; 11
		ld	a, #0xC0            ; 7
		out	(_sky_control), a   ; 11
		outi                        ; 16
		outi                        ; 16
		ret	Z                   ; 5
		ld	a, #9               ; 7
	5$:
		dec	a                   ; 4
		jr	NZ, 5$              ; 12, 7
		jr	2$                  ; 12: 228
	3$:
		or	a, a
		ld	a, (_gone + 1)
		ld	b, a
		jr	NZ, 6$
		in	a, (_sky_line)      ; (the second line too) the first: the count after the next one, which ends 16 lines from here
		add	a, #17
		ld	c, a
		ld	a, b
		sub	a, c
		jr	NC, 4$
		dec	(hl)                ; past the horizon: only as the act starts. Each 16 lines until the frame ends
		ld	a, #15
		jr	4$
	6$:
		ld	a, #193             ; the second: the one after the horizon
		sub	a, b
	4$:
		out	(_sky_control), a   ; register 10: the count that comes after the one that runs now
		ld	a, #0x8A
		out	(_sky_control), a
		ret
	__endasm;
}

/* The frame interrupt while there is a sky: the horizon's line if a new step is to be seen, the first count of the line interrupts, the
   colours over the horizon; then main.c's. Once the act has ended it takes itself out, with the line interrupts */
static void sky_frame(void)
{
	const uint16_t *colour = sky.colours;
	uint8_t n;

	if (!sky.on || picture_shown)               /* the act has ended */
	{
		sky_control = 0x04;                     /* register 0 as SMSlib has it */
		sky_control = 0x80;
		SMS_theFrameInterruptHandler = frame_handler;
		frame_handler();
		return;
	}
	if (step_ready && (uint8_t)(vblanks + 1 - flushed) >= 2)        /* (count_vblank's: it is to show a step now) */
	{
		sky.shown = sky.tops[sky.next & 3];
		sky.next++;
	}
	sky.first = sky.shown + 2;
	sky.stage = 0;
	sky_control = 15;
	sky_control = 0x8A;
	sky_control = 0;
	sky_control = 0xC0;
	for (n = sky.count; n; n--, colour++)
	{
		sky_data = (uint8_t)*colour;
		sky_data = *colour >> 8;
	}
	sky_control = (16 + SKY_GLOW) * 2;
	sky_control = 0xC0;
	sky_data = (uint8_t)sky.glow;
	sky_data = sky.glow >> 8;
	__asm__("ei");                              /* its sound goes on past the horizon; its VDP writes end before the display */
	frame_handler();
}

/* The act begins: both interrupts are the sky's, until sky_frame sees that it is over */
void sky_start(void)
{
	__asm__("di");
	sky.on = 1;
	sky.count = SKY_COLOURS;
	sky.shown = 0xFF;                           /* (no line, until a step is shown) */
	if (SMS_theFrameInterruptHandler != sky_frame)
	{
		frame_handler = SMS_theFrameInterruptHandler;
		SMS_theFrameInterruptHandler = sky_frame;
	}
	SMS_theLineInterruptHandler = sky_lines;
	sky_control = 0x14;                         /* register 0 with the line interrupts */
	sky_control = 0x80;
	__asm__("ei");
}

/* The step before this one is waiting for its VBLANK (step_ready) or already shown; then this one's turn comes */
void sky_top(uint8_t line)
{
	line += 24 - 4 - 3;                         /* the picture's place; what the interrupt changes is seen 3 lines after its own */
	__asm__("di");
	sky.tops[sky.made & 3] = line;
	sky.next = step_ready ? sky.made - 1 : sky.made;
	sky.made++;
	__asm__("ei");
}
