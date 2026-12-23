/* spa-gg: spa's functions of the sprites written by hand for the Game Gear, as src/spa/spa_hand.c's (there what they are and
   how they are checked): the sprite objects' list and SpriteRAM made from it, the HUD, the objects' animations. What
   runs for every sprite of every step is in assembly on the Game Gear, with the same in C beside it: the PC's check
   runs the C, and the act's RAM, compared step by step with the one spa's own leaves, checks the assembly. */
#ifdef SPA
#include "spa_hand.h"

union hand_piece                        /* one of SpriteCollectn's pieces: a tile and its offsets, or (Tile FFFF) a
                                           run's head (OfsX the run's count) */
{
	uint32_t whole;
	struct
	{
		uint16_t tile;
		uint8_t ofs_x;
		uint8_t ofs_y;
	} part;
};

static HAND_RAM(0x19) struct SprEntry *spr_entry;
static HAND_RAM(0x1B) struct TileWord *spr_tile_word;
static HAND_RAM(0x1D) uint16_t spr_object;
static HAND_RAM(0x1F) uint16_t spr_z;
static HAND_RAM(0x21) uint16_t spr_saved_z;
static HAND_RAM(0x23) uint16_t spr_x;
static HAND_RAM(0x25) uint16_t spr_y;
static HAND_RAM(0x27) uint16_t spr_scroll_x;
static HAND_RAM(0x29) uint16_t spr_scroll_y;
static HAND_RAM(0x2B) uint16_t spr_step;
static HAND_RAM(0x2D) uint16_t spr_hl;
static HAND_RAM(0x2F) uint16_t spr_at;
static HAND_RAM(0x31) uint16_t spr_run;
static HAND_RAM(0x33) uint16_t spr_pal_at;
static HAND_RAM(0x35) uint8_t spr_count;
static HAND_RAM(0x36) uint8_t spr_top;
static HAND_RAM(0x37) uint8_t spr_flags;
static HAND_RAM(0x38) uint8_t spr_palette;
static HAND_RAM(0x39) uint8_t spr_hflip;
static HAND_RAM(0x3A) uint8_t spr_vflip;
static HAND_RAM(0x3B) uint8_t spr_left;
static HAND_RAM(0x3C) uint8_t spr_unused;
static HAND_RAM(0x3D) union hand_piece spr_piece;
static HAND_RAM(0x59) uint16_t aso_check;
static HAND_RAM(0x5B) uint16_t aso_next;
static HAND_RAM(0x5D) uint16_t aso_before;
static HAND_RAM(0x5F) uint16_t aso_added;
static HAND_RAM(0x61) struct SprEntry *aso_entry;
static HAND_RAM(0xAD) uint16_t hud_number;
static HAND_RAM(0xAF) uint8_t hud_digit;
static HAND_RAM(0xCE) uint16_t aso_x;           /* sprite_added's: the place, the frame, the attributes, the key */
static HAND_RAM(0xD0) uint16_t aso_y;
static HAND_RAM(0xD2) uint16_t aso_frame;
static HAND_RAM(0xD4) uint16_t aso_attr;
static HAND_RAM(0xD6) uint8_t show_flags;
static HAND_RAM(0xD7) uint16_t aso_key;
#ifdef __SDCC
/* copy_sprites' own */
static HAND_RAM(0xD9) uint8_t *cs_layout;       /* an object's pieces, read from the ROM */
static HAND_RAM(0xDB) uint8_t cs_page;          /* SpriteCollectn's first bank in spa_bank_gg */
static HAND_RAM(0xDC) uint16_t cs_scroll_x;     /* the scroll less 80h (80h more than an offset's place: cs_x_from) */
static HAND_RAM(0xDE) uint16_t cs_scroll_y;
static HAND_RAM(0xE0) uint16_t cs_x_from;       /* the object's: a piece's place on the screen is this + (its offset */
static HAND_RAM(0xE2) uint16_t cs_y_from;       /* ^ the turn: 80h, or 7Fh when mirrored), in 16 bits */
static HAND_RAM(0xE4) uint8_t cs_x_turn;
static HAND_RAM(0xE5) uint8_t cs_y_turn;
static HAND_RAM(0xE6) uint8_t cs_x_back;        /* the scroll's low bytes taken back from it for SpriteRAM */
static HAND_RAM(0xE7) uint8_t cs_y_back;
static HAND_RAM(0xE8) uint8_t cs_low;           /* the next sprite's tile's low byte: BFh and the sprites so far */
static HAND_RAM(0xE9) uint8_t *cs_out;          /* its place in SpriteRAM */
static HAND_RAM(0xEB) uint16_t cs_tile;
static HAND_RAM(0xED) uint8_t cs_flags;         /* the first word's high byte, in a run and out of one */
static HAND_RAM(0xEE) uint8_t cs_run_flags;
static HAND_RAM(0xEF) uint8_t cs_run_x;
#endif

/* ---- the sprites ---- */

#define SPRITES 0x40u                   /* CopySprites: SpriteRAM's sprites */
#define SPRITE_X_LAST 0xA6u             /* a piece's x + the scroll + 7 at most this, or it is left out */
#define SPRITE_Y_LAST 0x9Eu             /* and its y */
#define FIRST_SPRITE_TILE 0x1BFu        /* SpriteRAM's first word: the tile (this + the sprite's number), the flags */

#ifdef __SDCC
#define LAYOUT_BYTES 192                /* the most of a layout gg_rom_layout copies: 48 pieces */
void gg_rom_layout(void);               /* layer.c's */

/* copy_sprites_c's in assembly, from CopySprites' statics: 1 for what it leaves to the C (an object of more than 48
   pieces, or across two of the ROM's banks, all 64 sprites used), which starts again. HL is the layout's next piece,
   DE SpriteRAM's next, HL' SpriteTileIDs' next and DE' SpritePalIDs'; a piece is on the screen when its place in 16
   bits is at most the last (its high byte 0) */
static uint8_t copy_sprites(void) __naked
{
	__asm
	ld	a, #0xBF
	ld	(_cs_low), a
	ld	hl, #0x8B6E
	ld	(_cs_out), hl
	exx
	ld	hl, #0x8C6E
	ld	de, #0x8CF0
	exx
	ld	hl, #0x89FA
	ld	(_spr_object), hl
1$:                                             ; the next object of the list
	ld	hl, (_spr_object)
	ld	e, (hl)
	inc	hl
	ld	a, (hl)
	inc	a
	jp	z, 40$
	add	a, #0x3F
	ld	h, a
	ld	l, e
	ld	(_spr_object), hl
	ld	bc, #8
	add	hl, bc
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	ex	de, hl
	ld	de, (_cs_layout)
	ld	a, (_cs_page)
	call	_gg_rom_layout
	ld	a, b
	or	a, c
	jr	z, 1$
	ld	a, (_cs_low)
	sub	a, #0xBF
	add	a, c
	cp	a, #65
	jr	nc, 1$
	ld	a, b
	or	a, a
	jp	nz, 90$
	ld	a, c
	cp	a, #49
	jp	nc, 90$
	ld	(_RemSpriteTiles), a
	ld	hl, (_spr_object)
	ld	bc, #11
	add	hl, bc
	ld	a, (hl)
	ld	(_spr_palette), a
	dec	hl
	ld	a, (hl)
	ld	(_spr_flags), a
	ld	c, a
	or	a, #1
	ld	(_cs_flags), a
	ld	a, c
	inc	a
	ld	(_cs_run_flags), a
	dec	hl
	dec	hl
	dec	hl
	ld	b, (hl)
	dec	hl
	ld	c, (hl)
	dec	hl
	push	hl
	ld	hl, (_cs_scroll_y)
	add	hl, bc
	ld	a, (_spr_flags)
	bit	6, a
	ld	a, #0x80
	ld	bc, #8
	jr	z, 2$
	ld	bc, #-7
	add	hl, bc
	dec	bc
	ld	a, #0x7F
2$:
	ld	(_cs_y_turn), a
	ld	(_cs_y_from), hl
	ld	(_spr_step), bc
	pop	hl
	ld	b, (hl)
	dec	hl
	ld	c, (hl)
	ld	hl, (_cs_scroll_x)
	add	hl, bc
	ld	a, (_spr_flags)
	rlca
	ld	a, #0x80
	jr	nc, 3$
	ld	bc, #-7
	add	hl, bc
	ld	a, #0x7F
3$:
	ld	(_cs_x_turn), a
	ld	(_cs_x_from), hl
	ld	hl, (_cs_layout)
	ld	de, (_cs_out)
4$:                                             ; a piece
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	inc	hl
	ld	a, c
	and	a, b
	inc	a
	jr	z, 20$
	ld	(_cs_tile), bc
	ld	bc, (_cs_x_from)
	ld	a, (_cs_x_turn)
	xor	a, (hl)
	inc	hl
	add	a, c
	ld	c, a
	ld	a, b
	adc	a, #0
	jr	nz, 6$
	ld	a, c
	cp	a, #0xA7
	jr	nc, 6$
	ld	a, (_cs_x_back)
	add	a, c
	ex	af, af'
	ld	bc, (_cs_y_from)
	ld	a, (_cs_y_turn)
	xor	a, (hl)
	add	a, c
	ld	c, a
	ld	a, b
	adc	a, #0
	jr	nz, 6$
	ld	a, c
	cp	a, #0x9F
	jr	nc, 6$
	ld	a, (_cs_y_back)
	add	a, c
	ld	c, a
	ld	a, (_cs_low)
	ld	(de), a
	inc	de
	inc	a
	ld	(_cs_low), a
	ld	a, (_cs_flags)
	ld	(de), a
	inc	de
	ex	af, af'
	ld	(de), a
	inc	de
	ld	a, c
	ld	(de), a
	inc	de
	exx
	ld	bc, (_cs_tile)
	ld	(hl), c
	inc	hl
	ld	(hl), b
	inc	hl
	ld	a, (_spr_palette)
	ld	(de), a
	inc	de
	exx
6$:
	inc	hl
	ld	a, (_RemSpriteTiles)
	dec	a
	ld	(_RemSpriteTiles), a
	jp	nz, 4$
7$:
	ld	(_cs_out), de
	jp	1$
20$:                                            ; a run of tiles, one under the other
	ld	a, (hl)
	cp	a, #2
	jp	c, 90$
	ld	(_spr_top), a
	ld	c, a
	ld	a, (_RemSpriteTiles)
	sub	a, c
	jp	c, 90$
	ld	(_RemSpriteTiles), a
	inc	hl
	inc	hl
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	inc	hl
	ld	(_cs_tile), bc
	ld	bc, (_cs_x_from)
	ld	a, (_cs_x_turn)
	xor	a, (hl)
	inc	hl
	add	a, c
	ld	c, a
	ld	a, b
	adc	a, #0
	jr	nz, 27$
	ld	a, c
	cp	a, #0xA7
	jr	nc, 27$
	ld	a, (_cs_x_back)
	add	a, c
	ld	(_cs_run_x), a
	ld	a, (_cs_y_turn)
	xor	a, (hl)
	push	hl
	ld	hl, (_cs_y_from)
	add	a, l
	ld	l, a
	jr	nc, 21$
	inc	h
21$:
	ld	c, l
	ld	b, h
	ld	hl, (_cs_tile)
22$:                                            ; BC its place, HL its tile
	ld	a, b
	or	a, a
	jr	nz, 23$
	ld	a, c
	cp	a, #0x9F
	jr	nc, 23$
	ld	a, (_cs_low)
	ld	(de), a
	inc	de
	inc	a
	ld	(_cs_low), a
	ld	a, (_cs_run_flags)
	ld	(de), a
	inc	de
	ld	a, (_cs_run_x)
	ld	(de), a
	inc	de
	ld	a, (_cs_y_back)
	add	a, c
	ld	(de), a
	inc	de
	push	hl
	exx
	pop	bc
	ld	(hl), c
	inc	hl
	ld	(hl), b
	inc	hl
	ld	a, (_spr_palette)
	ld	(de), a
	inc	de
	exx
23$:
	inc	hl
	push	hl
	ld	hl, (_spr_step)
	add	hl, bc
	ld	c, l
	ld	b, h
	pop	hl
	ld	a, (_spr_top)
	dec	a
	ld	(_spr_top), a
	jr	nz, 22$
	pop	hl
27$:
	inc	hl
	ld	a, (_RemSpriteTiles)
	or	a, a
	jp	nz, 4$
	jp	7$
40$:                                            ; the sprites after the last
	ld	a, (_cs_low)
	sub	a, #0xBF
	ld	(_spr_count), a
	ld	b, a
	ld	a, #64
	sub	a, b
	jr	z, 90$
	ld	b, a
	exx
	ld	(_spr_pal_at), de
	exx
	ld	hl, (_cs_out)
	xor	a, a
41$:
	ld	(hl), a
	inc	hl
	ld	(hl), a
	inc	hl
	ld	(hl), a
	inc	hl
	ld	(hl), a
	inc	hl
	exx
	ld	(de), a
	inc	de
	exx
	djnz	41$
	ret
90$:
	ld	a, #1
	ret
	__endasm;
}
#endif

/* spa's SpriteRAM, SpriteTileIDs and SpritePalIDs from the sprite objects (SprObjRAM's list): each object's pieces
   (its Layout in SpriteCollectn) mirrored and placed, those off the screen left out, the sprites after the last
   cleared. spa's reads each piece's fields from the ROM one at a time (a copy of the struct each) and keeps its
   counts in the halves of 32-bit values; this reads each piece once. The result is spa's: the count of the last run
   left out (or qbc0's high byte) and the sprites' count, its low half 0; xhl0_in what spa's leaves in its pointer
   (the clearing's last word, or 9E0000h and the last piece's y or tile word when all 64 are used). (A Layout whose
   pieces cross a 64 KB block of the ROM, which none does, is read in the block of SpriteCollectn) */
static void copy_sprites_c(struct CopySprites_Result *result_out, uint16_t qbc0)
{
#define entry spr_entry
#define tile_word spr_tile_word
#define object spr_object
#define z spr_z
#define saved_z spr_saved_z
#define x spr_x
#define y spr_y
#define scroll_x spr_scroll_x
#define scroll_y spr_scroll_y
#define step spr_step
#define hl spr_hl
#define at spr_at
#define run spr_run
#define pal_at spr_pal_at
#define count spr_count
#define top spr_top
#define flags spr_flags
#define palette spr_palette
#define hflip spr_hflip
#define vflip spr_vflip
#define left spr_left
#define unused spr_unused
#define piece spr_piece

	top = (uint8_t)(qbc0 >> 8);
	hl = 0u;
	count = 0u;
	curScrScrollX = (int8_t)video_sprite_offset_x();
	curScrScrollY = (int8_t)(0u - CamShakeOfsY);
	scroll_x = curScrScrollX + 7u;
	scroll_y = curScrScrollY + 7u;
	NextSprPalID = SpritePalIDs_ADDRESS;
	at = SpriteRAM_ADDRESS;
	tile_word = &SpriteTileIDs_rec[0];
	object = SprObjRAM_ADDRESS;
	for (;;)
	{
		object = SPRENTRY(object)->Next;
		if (object == 0xFFFFu)
			break;
		entry = SPRENTRY(object);
		z = entry->Layout;
		run = DATA16((SpriteCollectn_ADDRESS & 0xFFFF0000u) | z);
		z += 2u;
		if (run == 0u)
			continue;
		if ((uint8_t)(count + (uint8_t)run) > SPRITES)
			continue;
		RemSpriteTiles = (uint8_t)run;
		flags = entry->SprFlags;
		palette = entry->SprPal;
		hflip = flags & 0x80u;
		vflip = flags & 0x40u;
		for (;;)
		{
			piece.whole = DATA32((SpriteCollectn_ADDRESS & 0xFFFF0000u) | z);
			if (piece.part.tile == 0xFFFFu)         /* a run of tiles: their count, then the first's piece */
			{
				top = piece.part.ofs_x;
				RemSpriteTiles -= top;
				z += 4u;
				saved_z = z;
				piece.whole = DATA32((SpriteCollectn_ADDRESS & 0xFFFF0000u) | z);
				x = (int8_t)piece.part.ofs_x;
				if (hflip)
					x = 0u - (x + 8u);
				x += entry->PosX;
				if ((uint16_t)(x + scroll_x) <= SPRITE_X_LAST)
				{
					y = (int8_t)piece.part.ofs_y;
					if (vflip)
						y = 0u - (y + 8u);
					y += entry->PosY;
					x = (uint8_t)x | (uint16_t)(uint8_t)y << 8;
					y += scroll_y;
					z = piece.part.tile;
					run = (((uint16_t)flags << 8) | count) + FIRST_SPRITE_TILE;
					hl = vflip ? 0xFFF8u : 8u;
					step = (uint16_t)(uint8_t)hl << 8;
					do
					{
						if (y <= SPRITE_Y_LAST)
						{
							RAMWORD(at)->Value = run;
							RAMWORD(at + 2u)->Value = x;
							tile_word->TileNum = z;
							tile_word++;
							at += 4u;
							RAMBYTE(NextSprPalLo)->Value = palette;
							NextSprPalLo++;
							run++;
							count++;
						}
						z++;
						y += hl;
						x += step;
					} while (--top != 0u);
				}
				z = saved_z + 4u;
				if (RemSpriteTiles == 0u)
					break;
				continue;
			}
			x = (int8_t)piece.part.ofs_x;
			if (hflip)
				x = 0u - (x + 8u);
			x += entry->PosX;
			if ((uint16_t)(x + scroll_x) <= SPRITE_X_LAST)
			{
				hl = (int8_t)piece.part.ofs_y;
				if (vflip)
					hl = 0u - (hl + 8u);
				hl += entry->PosY;
				if ((uint16_t)(hl + scroll_y) <= SPRITE_Y_LAST)
				{
					x = (uint8_t)x | (uint16_t)(uint8_t)hl << 8;
					hl = ((uint16_t)count + FIRST_SPRITE_TILE) | (uint16_t)flags << 8;
					count++;
					RAMWORD(at)->Value = hl;
					RAMWORD(at + 2u)->Value = x;
					at += 4u;
					RAMBYTE(NextSprPalLo)->Value = palette;
					NextSprPalLo++;
					tile_word->TileNum = piece.part.tile;
					tile_word++;
				}
			}
			z += 4u;
			left = RemSpriteTiles;
			RemSpriteTiles = left - 1u;
			if (left == 1u)
				break;
		}
	}
	SprTileCount = count;
	unused = (uint8_t)(SPRITES - count);
	result_out->ret = (uint32_t)top << 24 | (uint32_t)count << 16;
	if (unused == 0u)
	{
		result_out->xhl0_in = (uint32_t)SPRITE_Y_LAST << 16 | hl;
		return;
	}
	/* the sprites after the last: spa's copies the 0s it writes over the rest, a word or byte at a time */
	pal_at = (uint16_t)NextSprPalID;
	RAMLONG(at)->Value = 0u;
	RAMBYTE(pal_at)->Value = 0u;
	for (unused--, left = unused; left != 0u; left--)
	{
		at += 4u;
		RAMLONG(at)->Value = 0u;
		pal_at++;
		RAMBYTE(pal_at)->Value = 0u;
	}
	result_out->xhl0_in = at;
#undef entry
#undef tile_word
#undef object
#undef z
#undef saved_z
#undef x
#undef y
#undef scroll_x
#undef scroll_y
#undef step
#undef hl
#undef at
#undef run
#undef pal_at
#undef count
#undef top
#undef flags
#undef palette
#undef hflip
#undef vflip
#undef left
#undef unused
#undef piece
}

void CopySprites(struct CopySprites_Result *result_out, uint16_t rem_sprite_tiles, uint16_t qbc0, uint16_t palette_lo,
                 uint16_t palette_hi) __banked
{
#ifdef __SDCC
	uint8_t layout[LAYOUT_BYTES];           /* (on the stack: the game's loop calls this, with most of it free) */

	cs_layout = layout;
	cs_page = (uint8_t)((uint8_t)(SpriteCollectn_ADDRESS >> 16) << 2) - 0x80u;
	spr_top = (uint8_t)(qbc0 >> 8);
	curScrScrollX = (int8_t)video_sprite_offset_x();
	curScrScrollY = (int8_t)(0u - CamShakeOfsY);
	cs_scroll_x = curScrScrollX + 7u - 0x80u;
	cs_scroll_y = curScrScrollY + 7u - 0x80u;
	cs_x_back = 0u - (uint8_t)(curScrScrollX + 7u);
	cs_y_back = 0u - (uint8_t)(curScrScrollY + 7u);
	if (!copy_sprites())
	{
		SprTileCount = spr_count;
		NextSprPalID = spr_pal_at - 0x4000u;
		result_out->ret = (uint32_t)spr_top << 24 | (uint32_t)spr_count << 16;
		result_out->xhl0_in = SpriteRAM_ADDRESS + 4u * (SPRITES - 1u);
		return;
	}
#endif
	(void)rem_sprite_tiles;
	(void)palette_lo;
	(void)palette_hi;
	copy_sprites_c(result_out, qbc0);
}

/* the object of aso_frame, aso_x, aso_y, aso_attr and aso_key put in SprObjRAM's list, after those of its key or a larger one
   (aso_before the last of them) and before the rest (aso_next). spa's looks for its place from the list's head; this
   from the last object put, whose place is known to be right for a key no larger than its (the objects come one
   after another, so it is NextSprObj's before) */
#ifdef __SDCC
static void list_add(void) __naked
{
	__asm
	ld	de, (_aso_key)
	ld	hl, (_NextSprObj)
	ld	a, h
	xor	a, #0x4A
	ld	c, a
	ld	a, l
	xor	a, #0x06
	or	a, c
	jr	z, 1$                           ; the first
	ld	bc, #0x4000 - 0x0C + 2
	add	hl, bc
	ld	a, (hl)
	sub	a, e
	inc	hl
	ld	a, (hl)
	sbc	a, d
	dec	hl
	dec	hl
	dec	hl
	jr	nc, 2$
1$:
	ld	hl, #0x89FA
2$:                                             ; HL an object it goes after, DE the key
	ld	c, l
	ld	b, h
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
	ld	a, h
	inc	a
	jr	z, 3$
	add	a, #0x3F
	ld	h, a
	inc	hl
	inc	hl
	ld	a, (hl)
	sub	a, e
	inc	hl
	ld	a, (hl)
	sbc	a, d
	dec	hl
	dec	hl
	dec	hl
	jr	nc, 2$
	ld	a, h
	sub	a, #0x40
	ld	h, a
3$:                                             ; BC the last one before it, HL the next as spa has it
	ld	(_aso_next), hl
	ex	de, hl
	ld	hl, (_NextSprObj)
	ld	a, l
	ld	(bc), a
	inc	bc
	ld	a, h
	ld	(bc), a
	dec	bc
	ld	a, b
	sub	a, #0x40
	ld	b, a
	ld	(_aso_before), bc
	ld	bc, #0x0C
	push	hl
	add	hl, bc
	ld	(_NextSprObj), hl
	pop	hl
	ld	a, h
	add	a, #0x40
	ld	h, a
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	de, (_aso_key)
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	de, (_aso_x)
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	de, (_aso_y)
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	de, (_aso_frame)
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ld	de, (_aso_attr)
	ld	(hl), e
	inc	hl
	ld	a, d
	and	a, #0x0F
	ld	(hl), a
	ret
	__endasm;
}
#else
static void list_add(void)
{
	aso_next = SprObjRAM_ADDRESS;
	if (NextSprObj != SprObjList_ADDRESS && aso_key <= SPRENTRY(NextSprObj - 0xCu)->SortKey)
		aso_next = NextSprObj - 0xCu;
	do
	{
		aso_before = aso_next;
		aso_next = SPRENTRY(aso_next)->Next;
	} while (aso_next != 0xFFFFu && aso_key <= SPRENTRY(aso_next)->SortKey);
	aso_added = NextSprObj;
	NextSprObj += 0xCu;
	aso_entry = SPRENTRY(aso_added);
	aso_entry->Next = aso_next;
	aso_entry->SortKey = aso_key;
	aso_entry->PosX = (int16_t)aso_x;
	aso_entry->PosY = (int16_t)aso_y;
	aso_entry->Attr = aso_attr & ~0xF000u;
	aso_entry->Layout = aso_frame;
	SPRENTRY(aso_before)->Next = aso_added;
}
#endif

/* aso_'s sprite object put in the list (CopySprites draws them), when its place is near the screen and its flags show it:
   true when added; else aso_check has the place's checks (with room in the list, RemSpriteObjs, for the caller to
   see) */
static bool sprite_added(void)
{
	aso_check = aso_x + 0x40u;
	if (aso_check > 0x120u)
		return false;
	aso_check = aso_y + 0x40u;
	if (aso_check > 0x118u)
		return false;
	AS8(aso_check) = (uint8_t)aso_attr & 0x18u;
	if ((uint8_t)aso_check == 0u || (uint8_t)aso_attr & 2u)
		return false;
	RemSpriteObjs--;
	list_add();
	return true;
}

/* self's sprite, at its place with its flags, palette and priority */
static void add_self(uint16_t frame)
{
	if (RemSpriteObjs == 0u)
		return;
	aso_frame = frame;
	aso_x = (uint16_t)self->PosX;
	aso_y = (uint16_t)self->PosY;
	aso_key = self->SprKey;
	aso_attr = self->SprFlags | (uint16_t)self->SprPal << 8;
	sprite_added();
}

/* spa's own. The result is spa's: the object it went after (or the place's checks in spr_entry_2's low half) and the
   one after it (or spr_attr_lo). On the Game Gear this is where the stack is deepest (from the objects'
   AddSprObjFromIZ): spa's keeps 20 bytes of locals on it */
void AddSpriteObject(struct AddSpriteObject_Result *result_out, uint32_t spr_entry_2, uint16_t spr_key,
                     uint16_t spr_frame, uint16_t ix, uint16_t qix, uint16_t pos_y, uint16_t spr_attr_lo,
                     uint16_t spr_attr_hi) __banked
{
	(void)qix;
	result_out->spr_attr_lo = spr_attr_lo;
	result_out->spr_attr_hi = spr_attr_hi;
	aso_x = ix;
	aso_y = pos_y;
	aso_key = spr_key;
	aso_frame = spr_frame;
	aso_attr = spr_attr_lo;
	if (RemSpriteObjs == 0u)
		result_out->ret = spr_entry_2;
	else if (sprite_added())
	{
		result_out->ret = aso_before;
		result_out->spr_attr_lo = aso_next;
	}
	else
		result_out->ret = (spr_entry_2 & 0xFFFF0000u) | aso_check;
}

void AddSprObjFromIZ(uint16_t spr_frame) __banked
{
	add_self(spr_frame);
}

/* a digit of self's number sprites (a table of longs in the ROM, of which the low half is the sprite) */
static void add_digit(uint8_t digit)
{
	add_self(read16(self->ShowHUD.NumSprites + (int8_t)(uint8_t)(digit << 2)));
}

void AddObjectSprA(uint8_t digit) __banked
{
	add_digit(digit);
}

/* the player's sprite of an id (bit 15: the second of its pair), for the character played */
void AddPlrSprObjXIZ(uint16_t sprite_id) __banked
{
	uint16_t at;

	if ((sprite_id & ~0xC000u) > 0x84u)             /* (spa's stops there) */
	{
		spa_AddPlrSprObjXIZ(sprite_id);
		return;
	}
	at = sprite_id << 3;
	at = (at & 0xFF00u) | (uint8_t)((uint8_t)at + curPlayerChr);
	if (sprite_id & 0x8000u)
		at += 2u;
	add_self(DATA16(Player_SprList_ADDRESS + at));
}

/* ---- the HUD ---- */

/* the level's time, minutes and seconds (30 of its frames each), by taking away */
void ShowHUD_Time(void) __banked
{
	hud_number = LevelTime;
	if (hud_number >= 18000u)                       /* (ten minutes: the time is over before) */
	{
		spa_ShowHUD_Time();
		return;
	}
	self->PosY = 0xF;
	self->PosX = 0xF;
	for (hud_digit = 0u; hud_number >= 1800u; hud_digit++)
		hud_number -= 1800u;
	add_digit(hud_digit);
	self->PosX = 0x17;
	add_self((uint16_t)self->AtkBox);
	self->PosX = 0x1F;
	for (hud_digit = 0u; hud_number >= 300u; hud_digit++)
		hud_number -= 300u;
	add_digit(hud_digit);
	self->PosX = 0x27;
	for (hud_digit = 0u; hud_number >= 30u; hud_digit++)
		hud_number -= 30u;
	add_digit(hud_digit);
}

/* the rings: the icon, turning, and three digits (in the other digits, flashing, with none; from 50 in the advanced
   trial, OK! in turns) */
void ShowHUD_Rings(void) __banked
{
	hud_number = RingCounter;
	if (hud_number >= 1000u)
	{
		spa_ShowHUD_Rings();
		return;
	}
	self->SprPal = self->PalSlot[0];
	self->PosX = 0xF;
	self->PosY = 0x1F;
	add_self(DATA16(HUDRingSprPtrs_ADDRESS + ((GlobalTimerLo & 0xCu) >> 1)));
	if (hud_number >= 0x32u && GameMode == 2u && (GlobalTimerLo & 0x10u) != 0u)
	{
		add_self(0x3D6u);
		return;
	}
	if (hud_number == 0u && (GlobalTimerLo & 0x10u) != 0u)
	{
		self->ShowHUD.NumSprites = ROM_REF(HUDNumbers);
		self->SprPal = self->ShowHUD.FlashPal;
	}
	self->PosX = 0x17;
	for (hud_digit = 0u; hud_number >= 100u; hud_digit++)
		hud_number -= 100u;
	add_digit(hud_digit);
	self->PosX = 0x1F;
	for (hud_digit = 0u; (uint8_t)hud_number >= 10u; hud_digit++)
		hud_number -= 10u;
	add_digit(hud_digit);
	self->PosX = 0x27;
	add_digit((uint8_t)hud_number);
	if (RingCounter == 0u && (GlobalTimerLo & 0x10u) != 0u)
		self->ShowHUD.NumSprites = ROM_REF(HexNumSprites);
}

/* the lives: the icon and a digit, 9 at most and 0 below it */
void ShowHUDLifes(void) __banked
{
	self->SprPal = self->PalSlot[1];
	self->PosY = 0x94;
	self->PosX = 0xF;
	add_self(0x2898u);
	self->PosX = 0x1B;
	hud_digit = LifeCounter;
	add_digit(hud_digit & 0x80u ? 0u : hud_digit < 10u ? hud_digit : 9u);
}

/* ---- the animations ---- */

/* an animation's script being run: what spa's commands pass one another in registers (the results of DoAnimScript are
   where they end), and the command. In copy_sprites_c's places, which no animation runs in the middle of */
static HAND_RAM(0x19) uint32_t an_script;
static HAND_RAM(0x1D) uint32_t an_word;         /* the command's 4 bytes: its number, its byte, and mostly its frame */
static HAND_RAM(0x21) uint16_t an_wa;
static HAND_RAM(0x23) uint16_t an_qwa;
static HAND_RAM(0x25) uint32_t an_bc;
static HAND_RAM(0x29) uint16_t an_hl;
static HAND_RAM(0x2B) uint16_t an_qhl;
static HAND_RAM(0x2D) uint8_t an_de;
static HAND_RAM(0x2E) uint8_t an_arg;
static HAND_RAM(0x2F) uint8_t an_size;
static HAND_RAM(0x30) uint32_t an_shown;        /* a command 8's command, among its own */
#define HIGH8(x) AT8(x, 1)
#define AN_FRAME AT16(an_word, 2)

/* aso_'s sprite added, and what spa's leave: before is what the list's checks leave the low half of when they do not
   add it */
static void show_add(uint16_t before)
{
	an_de = (uint8_t)self->SprKey;
	aso_key = self->SprKey;
	an_wa = aso_attr;
	if (RemSpriteObjs == 0u)
		an_bc = before;
	else if (sprite_added())
	{
		an_bc = aso_before;
		an_wa = aso_next;
	}
	else
		an_bc = aso_check;
}

/* the sprite of a script's command (struct AniShow, 4 or 6 bytes, the first 4 in an_word) mirrored as self is: its frame,
   its flags with the palette of the slot they name, and show_flags, self's flags turned by the command's */
static void show_read(void)
{
	an_arg = HIGH8(an_word);
	aso_frame = AN_FRAME;
	show_flags = self->SprFlags ^ (an_arg & 0xC0u);
	AS8(aso_attr) = show_flags;
	HIGH8(aso_attr) = self->PalSlot[an_arg & 1u];
}

/* the command's sprite, unless the script waits: at self's place and the command's offsets, turned (its last 2 bytes) */
static void show_pos(uint32_t script)
{
	uint16_t offsets;

	if (AniWaiting != 0u)
		return;
	show_read();
	offsets = DATA16(script + 4u);
	aso_y = (uint16_t)(int8_t)(offsets >> 8);
	if (show_flags & 0x40u)
		aso_y = 0u - aso_y;
	aso_y += (uint16_t)self->PosY;
	offsets = (uint16_t)(int8_t)(uint8_t)offsets;
	if (show_flags & 0x80u)
		offsets = 0u - offsets;
	aso_x = offsets + (uint16_t)self->PosX;
	show_add(offsets);
}

/* the same at self's place */
static void show_here(void)
{
	if (AniWaiting != 0u)
		return;
	show_read();
	aso_x = (uint16_t)self->PosX;
	aso_y = (uint16_t)self->PosY;
	show_add((uint16_t)obj_addr(self) + 0x27u);
}

/* (for the commands that are spa's own) */
void as_AddSprFlgPos(struct as_AddSprFlgPos_Result *result_out, uint32_t ani_script, uint32_t script, uint16_t ani_timer,
                     uint16_t qwa0, uint8_t cmd_spr_key) __banked
{
	an_bc = ani_script;
	an_wa = ani_timer;
	an_de = cmd_spr_key;
	an_word = DATA32(script);
	show_pos(script);
	result_out->ret = an_bc;
	result_out->wa0 = an_wa;
	result_out->qwa0 = qwa0;
	result_out->xde0 = an_de;
}

void as_AddSpriteFlg(struct as_AddSprFlgPos_Result *result_out, uint32_t command_word, uint32_t script, uint16_t cmd_flags,
                     uint16_t qwa0, uint8_t cmd_spr_key) __banked
{
	an_bc = command_word;
	an_wa = cmd_flags;
	an_de = cmd_spr_key;
	an_word = DATA32(script);
	show_here();
	result_out->ret = an_bc;
	result_out->wa0 = an_wa;
	result_out->qwa0 = qwa0;
	result_out->xde0 = an_de;
}

/* command 1's sprite: self's, the command's frame, unless the script waits */
static void show_frame(void)
{
	if (AniWaiting != 0u)
		return;
	an_hl = AN_FRAME;
	aso_frame = an_hl;
	aso_x = (uint16_t)self->PosX;
	aso_y = (uint16_t)self->PosY;
	aso_key = self->SprKey;
	AS8(aso_attr) = self->SprFlags;
	HIGH8(aso_attr) = self->SprPal;
	an_wa = aso_attr;
	if (RemSpriteObjs == 0u)
		return;
	if (sprite_added())
	{
		an_bc = aso_before;
		an_wa = aso_next;
	}
	else
		AS16(an_bc) = aso_check;
}

/* a command of spa's own (a struct result through an out pointer on the Game Gear), which goes on with the script
   to its end */
#ifdef __SDCC
#define SPA_COMMAND(command, ...) command(out, __VA_ARGS__)
#else
#define SPA_COMMAND(command, ...) *out = command(__VA_ARGS__)
#endif
#define AN_OBJECT (obj_addr(self) + 0x1Eu)
#define AN_BC AS16(an_bc)
#define AN_QBC AT16(an_bc, 2)

/* self's script run from an_script: its commands (AniScriptJmpTbl's) until one waits. spa's are a routine each that
   jumps into the next one's, each in the C a function with all of the others' calls; the ones the acts run the most
   are here, the rest (9 CallCode, A CondJump, B PlaySound, C SpritePlr, D ChgPalette) spa's own */
static void anim_run(struct DoAnimScript_Result *out)
{
	bool ended = false;

	for (;;)
	{
		an_word = DATA32(an_script);
		AS8(an_wa) = (uint8_t)((uint8_t)an_word * 3u);
		an_hl = (uint16_t)ROUTINE(AniScriptJmpTbl);
		an_qhl = (uint16_t)(ROUTINE(AniScriptJmpTbl) >> 16);
		an_arg = HIGH8(an_word);
		switch ((uint8_t)an_word)
		{
		case 1:                                 /* SpriteWait: a frame for a time (0: from here on) */
			if (an_arg != 0u)
			{
				an_wa = self->AniTimer;
				if ((int8_t)HIGH8(an_wa) >= (int8_t)an_arg)
				{
					if (HIGH8(an_wa) == an_arg)     /* its last */
					{
						HIGH8(an_wa) = 0u;
						self->AniTimer = an_wa;
						show_frame();
						an_script += 4u;
						self->AniScript = an_script;
						ended = DATA8(an_script) == 0u;
						AS8(an_wa) = 0u;
						break;
					}
					HIGH8(an_wa) -= an_arg;
					self->AniTimer = an_wa;
					an_script += 4u;
					self->AniScript = an_script;
					continue;
				}
			}
			self->AniTimer = an_wa;
			self->AniScript = an_script;
			show_frame();
			break;
		case 2:                                 /* Jump */
			self->AniScript = an_script;
			an_script = DATA32(an_script + 1u) & 0xFFFFFFu;
			continue;
		case 3:                                 /* Wait: the sprites after it not shown */
			AniWaiting++;
			if (an_arg != 0u)
			{
				an_wa = self->AniTimer;
				if ((int8_t)HIGH8(an_wa) >= (int8_t)an_arg)
				{
					ended = HIGH8(an_wa) == an_arg;
					HIGH8(an_wa) -= an_arg;
					self->AniTimer = an_wa;
					an_script += 2u;
					self->AniScript = an_script;
					if (!ended)
						continue;
					ended = DATA8(an_script) == 0u;
					AS8(an_wa) = 0u;
					break;
				}
			}
			self->AniTimer = an_wa;
			break;
		case 4:                                 /* SprFlgPos */
			show_pos(an_script);
			an_script += 6u;
			continue;
		case 5:                                 /* Copy1: a value to a field of self's */
			an_wa = (uint8_t)(an_word >> 16);
			AT8(*self, (int16_t)an_arg) = (uint8_t)an_wa;
			an_script += 3u;
			self->AniScript = an_script;
			continue;
		case 6:                                 /* Copy2 */
			an_wa = AN_FRAME;
			AT16(*self, (int16_t)an_arg) = an_wa;
			an_script += 4u;
			self->AniScript = an_script;
			continue;
		case 7:                                 /* Copy4 */
			an_shown = DATA32(an_script + 2u);
			an_wa = AS16(an_shown);
			an_qwa = AT16(an_shown, 2);
			AT32(*self, (int16_t)an_arg) = an_shown;
			an_script += 6u;
			self->AniScript = an_script;
			continue;
		case 8:                                 /* SprFrame: one of its commands (4 or E), by a field of self's */
			an_arg = AT8(*self, (int16_t)an_arg);
			an_size = AT8(an_word, 2);
			if (an_size <= an_arg)
			{
				SPA_COMMAND(as9_CondJump, an_de, an_script, AN_OBJECT, AN_BC, AN_QBC, an_hl, an_qhl);
				return;
			}
			an_script += 3u;
			if (AT8(an_word, 3) == 0xEu)
			{
				an_shown = an_script + (uint16_t)((uint16_t)an_arg * 4u);
				an_word = DATA32(an_shown);
				show_here();
				an_wa = (uint16_t)an_size * 4u;
			}
			else
			{
				an_shown = an_script + (uint16_t)((uint16_t)an_arg * 6u);
				an_word = DATA32(an_shown);
				show_pos(an_shown);
				an_wa = (uint16_t)an_size * 6u;
			}
			an_qwa = 0u;
			an_script += an_wa;
			continue;
		case 9:
			SPA_COMMAND(asJ9_CallCode, an_de, an_script, AN_OBJECT, AN_BC, AN_QBC);
			return;
		case 0xA:                               /* (asJA_CondJump only calls it) */
			SPA_COMMAND(as9_CondJump, an_de, an_script, AN_OBJECT, AN_BC, AN_QBC, an_hl, an_qhl);
			return;
		case 0xB:
			SPA_COMMAND(asJB_PlaySound, an_de, 0u, an_script, AN_OBJECT, an_qwa, AN_BC, AN_QBC);
			return;
		case 0xC:
			SPA_COMMAND(asJC_SpritePlr, an_de, an_script, AN_OBJECT, an_wa, an_qwa, AN_BC, AN_QBC);
			return;
		case 0xD:
			SPA_COMMAND(asJD_ChgPalette, an_de, an_script, AN_OBJECT, an_wa, an_qwa, AN_BC, AN_QBC);
			return;
		case 0xE:                               /* SpriteFlg */
			show_here();
			an_script += 4u;
			continue;
		case 0:
			ended = AniScriptJmpTbl();
			break;
		default:
			ngp_invalid_jump((uint32_t)(int32_t)(int8_t)(uint8_t)an_wa + AniScriptJmpTbl_ADDRESS);
			break;
		}
		break;
	}
	out->ret = ended;
	out->wa0 = an_wa;
	out->qwa0 = an_qwa;
	out->bc0 = AN_BC;
	out->qbc0 = AN_QBC;
	out->hl0 = an_hl;
	out->qhl0 = an_qhl;
}

/* self's script from where it was, its time gone on by its speed */
static void anim_step(struct DoAnimScript_Result *out)
{
	AniWaiting = 0u;
	an_script = self->AniScript;
	an_wa = self->AniSpeed;
	self->AniTimer += an_wa;
	anim_run(out);
}

void DoAnimScript(struct DoAnimScript_Result *result_out, uint8_t cmd_byte, uint16_t qwa0, uint16_t angle_lo,
                  uint16_t qbc0) __banked
{
	an_de = cmd_byte;
	an_qwa = qwa0;
	AN_BC = angle_lo;
	AN_QBC = qbc0;
	anim_step(result_out);
}

/* self's animation, with self at its place on the screen meanwhile (the two results' fields are the same) */
void DoSpriteAnimat(struct asJA_CondJump_Result *result_out, uint8_t pos_y, uint16_t pos_x_lo, uint16_t qwa0,
                    uint16_t pos_x_hi, uint16_t qbc0) __banked
{
	struct Object *object = self;
	int16_t saved_x = object->PosX, saved_y = object->PosY;

	(void)pos_x_lo;
	(void)pos_x_hi;
	an_de = pos_y;
	an_qwa = qwa0;
	AN_BC = PlrPlane2PosY + 0x97u - (uint16_t)saved_y;
	AN_QBC = qbc0;
	object->PosX = (int16_t)((uint16_t)saved_x - PlrPlane2PosX);
	object->PosY = (int16_t)AN_BC;
	anim_step((struct DoAnimScript_Result *)(void *)result_out);
	self->PosY = saved_y;
	self->PosX = saved_x;
}
#endif
