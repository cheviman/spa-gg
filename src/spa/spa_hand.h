/* spa-gg: what the files of spa's functions written by hand share (src/spa/spa_hand.c, src/spa/spa_sprites.c: a bank each) */
#ifndef SPA_HAND_H
#define SPA_HAND_H
#include <string.h>
#include "spa_program.h"
#ifdef __SDCC
#include "board.h"
#endif

/* the hand functions' variables. Static: SDCC reaches a static at its address, a local through IX (half as slow
   again), and a field of a struct or union by copying it whole (ldir). On the Game Gear they are in the cartridge's
   RAM, not the GG's (whose last bytes the stack needs): at the Pocket's 7100-71FF, the Z80's sound driver, which
   does not run here (layer.c's ngp_write8 loses spa's copies of it), and the cartridge's RAM is paged in wherever
   spa's variables are. The rest of the Z80's RAM: src/spa/flash.c's table. spa_hand.c has 00-18, 41-58, 63-AC and B0-CD,
   spa_sprites.c 19-40, 59-62, AD-AF and CE-EF */
#ifdef __SDCC
#define HAND_RAM(offset) __at(0xB100u + (offset))
#else
#define HAND_RAM(offset)
#endif

/* 2 bytes of spa's memory as ref_read16 reads them: the cartridge's (200000-3FFFFF) straight (DATA16), the rest by
   ref_read16 (a point past the level's top reads past the cartridge) */
#define IN_ROM(address) ((uint8_t)((uint8_t)((address) >> 16) - 0x20u) < 0x20u)
static uint16_t read16(uint32_t address)
{
	return IN_ROM(address) ? DATA16(address) : (uint16_t)ref_read16(address);
}

#endif
