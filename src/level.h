/* spa-gg: an act on the screen (level.c) */
#ifndef LEVEL_H
#define LEVEL_H

/* The step's work on what the frame interrupt also uses. Not SDCC's __critical: it asks the state with LD A,I, and a
   Z80 that takes an interrupt in that instruction answers "off", so they would stay off for good */
#define INTERRUPTS_OFF() __asm__("di")
#define INTERRUPTS_ON() __asm__("ei")

extern unsigned int camera_x, camera_y, shown_x, shown_y;
extern unsigned char scroll_x, scroll_y;         /* the scroll registers of the step's camera */
extern unsigned int level_jumps;

void level_black(void);
void level_border(void);             /* level_black's colour, the act's again: in the VBLANK the screen comes on in */
extern unsigned char act_fade;      /* not 0: the act comes in from white (its steps left: pictures.c's pictures_fade), and level_black is white */
extern unsigned int level_own_colour;            /* line 1's last entry, the player's (game.c), sent once level_own_due is set */
extern unsigned char level_own_due;
/* the camera's points are the act's pixels, y down; it is kept in the act */
void level_start(int x, int y);     /* an act on the screen, which has to be off */
void level_move(int x, int y);      /* in the step: the camera there, and what VRAM has to change is queued */
void level_scroll(int dx, int dy);  /* the same, by so many pixels */
void level_commit(void);            /* the step's scroll and patch are the next flush's */
/* in the frame interrupt: a step's VBLANK (its scroll, cells and patch; after the sprites' table, some tiles), and the others' tiles */
void level_flush(void);
void level_flush_rest(void);
void level_flush_isr(void);

/* A rectangle of the name table over the act's cells (boss.c's body), written with the step's scroll after the queued
   cells: from the act's cell (level_patch_x, level_patch_y), its entries by rows; level_patch_rows 0: none. With a
   boss its two colours go too, and level_shake moves the act and the sprites down */
#define PATCH_ROWS 6
#define PATCH_COLUMNS 10
#define PATCH_CELLS 126                         /* (Last Utopia's boss has up to 18 columns of 7: zone_last_utopia.c) */
extern unsigned int level_patch_cells[PATCH_CELLS];
extern unsigned int level_patch_x, level_patch_y, level_window_x, level_window_y;
extern unsigned int level_patch_colours[2];     /* line 1's entries BOSS_SKIN and BOSS_OUTLINE */
extern unsigned char level_patch_on;             /* the step's flush has them to send */
extern unsigned char level_tiles_wait;          /* 1: the queued tiles go only in a step's own VBLANK, with its patch */
extern unsigned char level_patch_rows, level_patch_columns, level_shake;
/* Text over the level (tally.c), while it stays still: the tiles, their slots, their cells' places in the name table and
   entries, and the 32 colours, sent in a VBLANK once level_text_on is set, which it clears */
#define TEXT_TILES 8
extern unsigned char level_text_tiles[TEXT_TILES * 32], level_text_slots[TEXT_TILES];
extern unsigned int level_text_places[TEXT_TILES], level_text_entries[TEXT_TILES], level_text_colours[32];
extern unsigned char level_text_count, level_text_colours_on;
extern volatile unsigned char level_text_on;
extern unsigned char *queue_head, *queue_end, *tile_queue_head, *tile_queue_end;    /* what waits for a VBLANK */

#define LEVEL_MADE 0x8000                       /* LEVEL_MADE | n: the n-th tile made in goal_parts */
void level_queue_tile(unsigned int tile, unsigned char slot);       /* a tile by the act's numbers, for a slot of no cell */

extern unsigned char blocks_bank, map_row_bank[];                   /* the act's map: a row of blocks' bank and place in slot 2 */
extern const unsigned char *map_row_at[];

/* the act's rings and breakable walls, by the 16x16 cell a point of the act is in (pixels, y down) */
void level_rings_start(void);       /* all of them back */
extern unsigned char rings_taken[];              /* a bit for each one taken, by its number (acts.h's RING_PLACES_AT) */
void level_take_wall(unsigned int x, unsigned int y);
unsigned char level_take_ring(unsigned int x, unsigned int y);      /* 1 when there was one */
void level_turn_rings(unsigned char timer);     /* their animation, every 4 steps */

#endif
