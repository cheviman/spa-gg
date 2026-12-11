/* spa-gg: spa's ROM at spa's addresses (spa_rom.c, tools/pack_spa_rom.py): the byte, the word and the long there,
   little-endian as the Pocket's */
#ifndef SPA_ROM_H
#define SPA_ROM_H

#include <stdint.h>

uint8_t spa_rom8(uint32_t address);
uint16_t spa_rom16(uint32_t address);
uint32_t spa_rom32(uint32_t address);

#endif
