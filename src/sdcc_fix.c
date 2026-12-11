/* spa-gg: SDCC 4.5.0 #15242's z80.lib, ___mulsint2slong (the signed 16 x 16 -> 32 multiply the compiler calls for
   (int32_t)a * b of two int16_t), takes the sign of its operands from bit 7 of their low bytes (L and E) instead of
   the high ones (H and D): 62 * 0x90 came out as -0x3DDD20, and a roll on a slope ran off at full speed (found by the
   test ROM against spa, tools/make_chain_test.py). This module defines both of the library module's symbols, so the
   linker takes these and never the library's: lib/src/z80/__mulsint2slong.s (Philipp Klaus Krause, 2021, GPL 2+
   with the library exception), with H and D tested. */
#ifdef __SDCC
void sdcc_mul_fix(void) __naked
{
	__asm
	.globl	___mulsint2slong
	.globl	___muluint2ulong
___mulsint2slong:
	ld	bc, #0              ; bit 0 of C: negate the result; B: 0
	bit	#7, h
	jr	Z, 00001$
	ld	a, b
	sub	a, l
	ld	l, a
	ld	a, b
	sbc	a, h
	ld	h, a
	inc	c
00001$:
	bit	#7, d
	jr	Z, 00002$
	ld	a, b
	sub	a, e
	ld	e, a
	ld	a, b
	sbc	a, d
	ld	d, a
	inc	c
00002$:
	push	bc
	call	___muluint2ulong
	pop	bc
	bit	#0, c
	ret	Z
	ld	a, b                ; negate DEHL (HL the high word)
	sub	a, e
	ld	e, a
	ld	a, b
	sbc	a, d
	ld	d, a
	ld	a, b
	sbc	a, l
	ld	l, a
	ld	a, b
	sbc	a, h
	ld	h, a
	ret
___muluint2ulong:
	ld	iy, #0
	ld	b, #16
00003$:
	add	iy, iy
	adc	hl, hl
	jr	NC, 00004$
	add	iy, de
	jr	NC, 00004$
	inc	hl
00004$:
	djnz	00003$
	push	iy
	pop	de
	ret
	__endasm;
}
#endif
