/* spa-gg: step_all() for a zone_*.c, which includes it after its static void step_one(Object *): step_one of each object in
   play that is a zone's (IS_ZONE). In C the loop alone took 6,000 cycles; it takes 2,000 */
static void step_all(void) __naked
{
	__asm
	ld	hl, #_objects           ; HL: the object, B: how many are left
	ld	de, #32                 ; an object's size
	ld	b, #OBJECTS
1$:
	ld	a, (hl)                 ; its type: ZONE_FIRST to SPARKLE, from ZONE_MADE on, BOSS
	cp	a, #ZONE_FIRST
	jr	C, 3$
	cp	a, #0x80                ; SPARKLE
	jr	C, 2$
	cp	a, #0x90                ; ZONE_MADE
	jr	C, 4$
2$:
	push	hl                      ; step_one keeps no register; HL is its argument
	push	bc
	call	_step_one
	pop	bc
	pop	hl
	ld	de, #32
4$:
	add	hl, de                  ; the next one
	djnz	1$
	ret
3$:
	cp	a, #0x12                ; BOSS
	jr	Z, 2$
	add	hl, de
	djnz	1$
	ret
	__endasm;
}
