/* spa-gg: the sprites (sprites.c): what anim.c shows of the player, the objects' frames and the HUD, in the Game Gear's
   sprite tiles and SAT */
#ifndef SPRITES_H
#define SPRITES_H

#ifndef SPA
/* the HUD: the SAT's first sprites, each at its own place for good; HUD_TILE(n) is the tile each one shows (sprites_commit takes it) */
#define HUD_TIME 0                  /* minutes, the colon, tens of seconds, seconds */
#define HUD_RING_ICON 4
#define HUD_RINGS 5                 /* three digits */
#define HUD_LIVES 8                 /* the icon, the digit */
#define HUD_SPRITES 10
#define HUD_FIRST_TILE 160          /* the sprite tile of the HUD's first (VRAM's 416) */
#define HUD_DIGIT(n) (HUD_FIRST_TILE + (n))
#define HUD_COLON_TILE (HUD_FIRST_TILE + 10)
#define HUD_RING_TILE (HUD_FIRST_TILE + 11)
#define HUD_LIFE_TILE (HUD_FIRST_TILE + 15)
#define HUD_PAUSE_TILE (HUD_FIRST_TILE + 16)     /* P, A, U, S, E on the band's grey */
#define HUD_RED_DIGIT(n) (HUD_FIRST_TILE + 21 + (n))
#define HUD_BAND_TILE (HUD_FIRST_TILE + 31)      /* the pause's band (the last one before the name table); Chaotic Space has a star there */
#define BAND_SLOT 255                           /* so the pause shows this copy of it: no act's tiles go past slot 254 (tools/slots.py) */
extern unsigned char hud_xn[];
extern unsigned char sat_count;     /* the step's sprites so far: 64, the SAT is full */
extern unsigned char *place_xn, *place_ys;      /* where the next one goes in its SAT, for who puts its own (zone_chaotic_space.c's stars) */
#define HUD_TILE(n) hud_xn[(n) * 2 + 1]

void hud_start(void);               /* its tiles to VRAM (the display off) and its places */
void hud_low(unsigned char on);      /* 1: the rings by the lives and no time, for a boss as wide as the 8 sprites of a line; 0: as always */
void hud_gone(void);                /* none of it, until the next hud_start or hud_shown */
void hud_shown(void);               /* its places */

/* An object's frame (convert_objects.py's FRAME_ * 4 + flip / 40h) drawn from the Pocket's screen point (x, y), y down:
   *held is the object's own, the place its last frame has in VRAM (SPRITE_NONE at first). Until a new frame's tiles
   are in VRAM the last one is shown */
#define SPRITE_NONE 0xFF
void sprites_draw(unsigned int frame, int x, int y, unsigned char *held);
unsigned char sprites_show(const void *object, unsigned int frame);     /* object_code.h's show: 0 when sprites_draw is to do it */
void sprites_keep(unsigned int frame);          /* the frame is brought to VRAM, or stays there, without being drawn */
#endif

void sprites_prepare(void);         /* a step's sprites begin: the HUD, the player */
void sprites_end(void);             /* and there are no more */
void sprites_commit(void);          /* the step's SAT is the next flush's */
void sprites_flush(void);           /* in the frame interrupt: the SAT, in a step's VBLANK; */
void sprites_flush_isr(void);       /* the tiles of new frames, in the others */

#endif
