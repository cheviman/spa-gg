/* spa-gg: the acts in the ROM. Each has its banks, one after another from act_banks[n] (tools/pack_acts.py): the first
   is the act's own data at fixed places (rings, slots, palettes, start, objects; below), then the level's tiles, blocks and map,
   the collision's and the objects' frames in the act's colours. act_load puts in RAM what a step reads. */
#ifndef ACTS_H
#define ACTS_H
#include <stdint.h>

typedef struct
{
	uint8_t width, height;                      /* in 32x32 blocks */
	uint8_t tiles_bank, blocks_bank, map_bank, map_rows;    /* (rows of the map a bank) */
	uint16_t ring_frames;                       /* the first ring tile's frame 0 */
	uint8_t ring_tiles;                         /* how many; their 3 other frames after them */
	uint8_t cells_bank[2];                      /* the collision cells of plane 1 and of plane 2 */
	uint8_t cells_wide, cells_high, objects;    /* the objects' list */
	uint8_t song;                               /* the sound that is its song */
	uint8_t object_bank;                        /* object_sprites.h's frame table: its bank and place */
	uint16_t object_at;
	uint8_t object_bank_tails;                  /* the same frames in PALETTE_TAILS_AT's line */
	uint16_t object_at_tails;
	uint8_t zone;                               /* its zone: which zone_*.c steps its objects (objects.c's objects_step) */
} Act;

#define ACT_MAX_WIDTH 208
#define ACT_MAX_HEIGHT 68
#define ACT_MAX_RINGS 512
#define ACT_MAX_OBJECTS 254

/* the first bank's places (tools/pack_acts.py's PLACES), in slot 2 */
#define RING_COLUMNS_AT 0x8000
#define RING_PLACES_AT 0x8200
#define WALL_BITS_AT 0x8400
#define SLOT_FIRST_AT 0x8440
#define PALETTE_AT 0x8640
#define RING_TILES_AT 0x8680
#define ACT_AT 0x8880
#define START_AT 0x88A0
#define OBJECT_CELLS_AT 0x8920
#define ACT_OBJECTS_AT 0x8A80
#define RING_UNDER_AT 0x9480
#define PATHS_AT 0xAC80                         /* the ramps' and pipes' points: X and Y, 0 at each path's ends */
#define PALETTE_TAILS_AT 0xBC80                 /* line 1 with Tails' colours */
/* (then the tally's: tally_data.h) */
#define CYCLES_AT 0xBDE0                        /* the colours that go round (tools/convert.py's cycles.bin) */

extern Act act;
extern uint8_t act_number, act_bank;
extern unsigned int slot_first[256];            /* a slot -> its tile of variant 0 */
extern const uint8_t act_banks[];
extern const uint8_t acts_count;

void act_load(uint8_t number);
void play_start(void);                          /* the player and the camera where spa has them as the act starts */
#endif
