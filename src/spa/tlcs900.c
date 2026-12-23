/* spa-gg: the TLCS-900 helpers spa's decompiled C calls (ngp/game.h), which spa's runtime has as wrappers over
   MAME's core (tlcs900_lifted.h: a scratch CPU, then tl_div8, tl_op_DAABR, ...). Each returns what the wrapper
   returns, the flags aside: tested against them on 2 million random cases each and every DAA input (the
   comparison build/objwork/test_tl.c, written for stage 5), 0 differences.

   As spa's runtime, not as the chip: DIV's 32/16 division (tl_lifted_div16) takes the dividend as signed, as the
   core's ldiv does where a long is 32 bits (the runtime that recorded spa's dumps); the TLCS-900 divides unsigned
   (docs/spa_decomp_notes.md, 9). Plain C on the Z80: no 64-bit types. */
#include "ngp/game.h"

#ifdef __SDCC
/* x / y in the low byte (its low 8 bits) and x % y in the high one, y 1 to 255: a bit at a time, 8 bits of them when x's
   high byte is under y (the quotient fits a byte), else 16. SDCC's x / y and x % y are two divisions of 16 bits, ~800
   cycles each; this is ~400 or ~800 for both. Checked as a model of these instructions on every x and y (21-12-2026) */
static uint16_t divide_by_byte(uint16_t x, uint16_t y) __naked
{
	(void)x;                                /* HL */
	(void)y;                                /* DE (E); the result in DE */
	__asm__("ld a, h");
	__asm__("cp a, e");
	__asm__("jr nc, 1$");
	__asm__("ld h, l");
	__asm__("ld l, #0");
	__asm__("ld b, #8");
	__asm__("jr 2$");
	__asm__("1$: xor a, a");
	__asm__("ld b, #16");
	__asm__("2$: add hl, hl");
	__asm__("rla");
	__asm__("jr c, 3$");
	__asm__("cp a, e");
	__asm__("jr c, 4$");
	__asm__("3$: sub a, e");
	__asm__("inc l");
	__asm__("4$: djnz 2$");
	__asm__("ld d, a");
	__asm__("ld e, l");
	__asm__("ret");
}
#else
#define divide_by_byte(x, y) ((uint16_t)((uint8_t)((x) / (y)) | ((x) % (y)) << 8))
#endif

/* TLCS-900 DIV (8-bit unsigned divide): the uint16_t result of tl_div8((uint16_t)a, (uint8_t)b). */
uint32_t tl_lifted_div8(uint32_t a, uint32_t b)
{
	/* in 16 bits, unsigned: x < 0x200 * y divides as the Z80 can (the old one in signed longs, 4,000 cycles; the
	   same results on all 2^24 inputs, 13-12-2026) */
	uint16_t x = (uint16_t)a, quot, rem, diff, range;
	uint8_t y = (uint8_t)b;

	if (!y)
		return (uint16_t)((x << 8) | ((x >> 8) ^ 0xFFu));
	if (y < 0x80u && x >= (uint16_t)((uint16_t)y << 9))
	{
		diff = x - (uint16_t)((uint16_t)y << 9);
		range = 0x100u - y;
		quot = 0x1FFu - diff / range;
		rem = diff % range + y;
	}
	else
		return divide_by_byte(x, y);
	return (uint8_t)quot | (uint16_t)((uint16_t)(uint8_t)rem << 8);
}

/* TLCS-900 DIV (16-bit unsigned divide): the uint32_t result of tl_div16((uint32_t)a, (uint16_t)b). */
uint32_t tl_lifted_div16(uint32_t a, uint32_t b)
{
	uint32_t y = (uint32_t)(uint16_t)b;
	int32_t  x = (int32_t)a;
	int32_t  quot;
	int32_t  rem;

	if (!y)
	{
		/* (a << 16) | ((a >> 16) ^ 0xffff) on the raw uint32_t pattern. */
		return (uint32_t)((a << 16) | (((a >> 16) ^ 0xffffu) & 0xffffu));
	}

	/* The core divides with ldiv, and the target's long is 32 bits, so the dividend is
	   taken as signed: a with its top bit set divides as a negative number. */
	quot = x / (int32_t)y;
	rem  = x % (int32_t)y;

	return (uint32_t)(((uint32_t)quot & 0xffffu) | (((uint32_t)rem & 0xffffu) << 16));
}

/* TLCS-900 DIVS (16-bit signed divide): tl_divs16((int32_t)a, (int16_t)b)'s result as uint32_t. */
uint32_t tl_lifted_divs16(uint32_t a, uint32_t b)
{
	int32_t x = (int32_t)a;
	int32_t y = (int32_t)(int16_t)b;
	int32_t quot;
	int32_t rem;

	if (!y)
	{
		/* (a << 16) | ((a >> 16) ^ 0xffff), on the raw 32-bit pattern: the
		   arithmetic shift's sign extension stays in the returned long. */
		uint32_t hi = (uint32_t)a >> 16;

		if ((uint32_t)a & 0x80000000u)
			hi |= 0xffff0000u;

		return (uint32_t)(((uint32_t)a << 16) | (hi ^ 0xffffu));
	}

	quot = x / y;
	rem  = x % y;

	return (uint32_t)(((uint32_t)quot & 0xffffu) | (((uint32_t)rem & 0xffffu) << 16));
}

/* TLCS-900 RLC 16 (rotate left 16-bit, count in the low nibble, 0 means 16): tl_rlc16's result. */
uint32_t tl_lifted_rlc16(uint32_t a, uint32_t s)
{
	uint16_t v     = (uint16_t)a;
	uint8_t  count = (uint8_t)((s & 0x0fu) ? (s & 0x0fu) : 16u);

	while (count > 0)
	{
		count = (uint8_t)(count - 1);
		v     = (uint16_t)(((uint32_t)v << 1) | ((uint32_t)(v >> 15) & 1u));
	}

	return (uint32_t)v;
}

/* TLCS-900 SLA 8 (shift left 8-bit, count in the low nibble, 0 means 16): tl_sla8's result. */
uint32_t tl_lifted_sla8(uint32_t a, uint32_t s)
{
	uint8_t v     = (uint8_t)a;
	uint8_t count = (uint8_t)((s & 0x0fu) ? (s & 0x0fu) : 16u);

	while (count > 0)
	{
		count = (uint8_t)(count - 1);
		v     = (uint8_t)((uint32_t)v << 1);
	}

	return (uint32_t)v;
}

/* TLCS-900 SRL 8 (logical shift right 8-bit, count in the low nibble, 0 means 16): tl_srl8's result. */
uint32_t tl_lifted_srl8(uint32_t a, uint32_t s)
{
	uint8_t v     = (uint8_t)a;
	uint8_t count = (uint8_t)((s & 0x0fu) ? (s & 0x0fu) : 16u);

	while (count > 0)
	{
		count = (uint8_t)(count - 1);
		v     = (uint8_t)((uint32_t)v >> 1);
	}

	return (uint32_t)v;
}

/* TLCS-900 DAA fix-up value, per tl_op_DAABR. */
static uint8_t tl_daa_fix(uint8_t v, uint8_t carry_in, uint8_t half)
{
	uint8_t high = (uint8_t)(v & 0xf0);
	uint8_t low  = (uint8_t)(v & 0x0f);
	uint8_t fix  = 0;

	if (carry_in)
	{
		if (half)
			fix = 0x66;
		else if (low < 0x0a)
			fix = 0x60;
		else
			fix = 0x66;
	}
	else if (half)
	{
		fix = (v < 0x9a) ? 0x06 : 0x66;
	}
	else
	{
		if ((high < 0x90) && (low > 0x09))
			fix = 0x06;
		else if ((high > 0x80) && (low > 0x09))
			fix = 0x66;
		else if ((high > 0x90) && (low < 0x0a))
			fix = 0x60;
	}

	return fix;
}

/* TLCS-900 DAA (decimal adjust accumulator): the byte tl_op_DAABR leaves in the accumulator. */
uint32_t tl_lifted_daa(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract)
{
	uint8_t v   = (uint8_t)a;
	uint8_t cin = (uint8_t)(carry & 1u);
	uint8_t hin = (uint8_t)(half_carry & 1u);
	uint8_t fix = tl_daa_fix(v, cin, hin);

	if (subtract & 1u)
		return (uint32_t)(uint8_t)((uint32_t)v - (uint32_t)fix);

	return (uint32_t)(uint8_t)((uint32_t)v + (uint32_t)fix);
}

/* TLCS-900 DAA (decimal adjust accumulator): the C flag tl_op_DAABR leaves set or clear (0 or 1). */
uint32_t tl_lifted_daa_carry(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract)
{
	uint8_t v   = (uint8_t)a;
	uint8_t cin = (uint8_t)(carry & 1u);
	uint8_t hin = (uint8_t)(half_carry & 1u);
	uint8_t fix = tl_daa_fix(v, cin, hin);
	uint8_t nv;
	uint8_t cout;

	if (subtract & 1u)
	{
		nv   = (uint8_t)((uint32_t)v - (uint32_t)fix);
		cout = (uint8_t)(cin | (((uint32_t)v < (uint32_t)fix) ? 1u : 0u));
	}
	else
	{
		nv   = (uint8_t)((uint32_t)v + (uint32_t)fix);
		cout = (uint8_t)(cin | (((uint32_t)nv < (uint32_t)v) ? 1u : 0u));
	}

	return (uint32_t)cout;
}
