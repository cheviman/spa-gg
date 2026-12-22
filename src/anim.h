/* spa-gg: the player's animation (anim.c): spa's animation scripts (animation_scripts.c) run on the player's record,
   and the frame of its walk, run and roll (Plr_AngledSpr). What they show is kept in anim_draws, for sprites.c and
   for the checks against spa (tools/host/dual.c). */
#ifndef ANIM_H
#define ANIM_H

#include "banked.h"
#include <stdint.h>

/* spa's addresses of the player's scripts the ported states set (symbols.txt); AniScript holds them as spa's does */
#define ANI_STAND 0x398737UL
#define ANI_STAND_TAILS 0x398750UL
#define ANI_IDLE 0x3987F1UL
#define ANI_IDLE_TAILS 0x39884CUL
#define ANI_SKID 0x3988DDUL
#define ANI_CORK_RIGHT 0x39A014UL      /* PAniList_CorkR's 16, 6 bytes each */
#define ANI_CORK_LEFT 0x39A0D5UL
#define ANI_BAL_FRONT 0x3989B3UL
#define ANI_BAL_FRONT_TAILS 0x3989D2UL
#define ANI_BAL_BACK 0x3989EBUL
#define ANI_BAL_BACK_TAILS 0x398A04UL
#define ANI_WALK_UP 0x398963UL
#define ANI_WALK_UP_TAILS 0x398997UL
#define ANI_PUSH 0x398A1DUL
#define ANI_CLEAR 0x398A3CUL           /* the act cleared */
#define ANI_CLEAR_TAILS 0x398A4FUL
#define ANI_JUMP 0x398B20UL
#define ANI_CROUCH 0x398B88UL
#define ANI_CROUCH_TAILS 0x398B8EUL
#define ANI_SPINDASH 0x398BAAUL
#define ANI_HURT 0x39893DUL
#define ANI_SPRING 0x398A68UL          /* PlrAni_Spring1 */
#define ANI_SPRING2 0x398A85UL         /* he turns once */
#define ANI_SPRING3 0x398AD1UL         /* he goes on turning */
#define ANI_THROWN 0x398946UL          /* PlrAni_GA2Hurt */
#define ANI_DYING 0x398950UL
#define ANI_LOOK_UP 0x398BC6UL
#define ANI_LOOK_UP_TAILS 0x398BCCUL

/* A player's frame on the screen, as spa's AddSpriteObject puts it in the sprite list: the frame (fid, 0 to 84h),
   its flips (40h upside down, 80h mirrored) and the point it is drawn from, on the Pocket's screen (y down) */
typedef struct
{
	uint8_t fid;
	uint8_t flip;
	int16_t x, y;
} AnimDraw;

#define ANIM_DRAWS 4
extern AnimDraw anim_draws[ANIM_DRAWS];
extern uint8_t anim_draw_count;
extern uint8_t cur_player_chr;      /* curPlayerChr (67B1): 0 Sonic, 4 Tails */

void set_ani_script(uint32_t script) __banked;
uint8_t do_anim_script(void) __banked;
uint16_t angled_sprite(void) __banked;
void show_player_sprite(uint16_t sprite, uint8_t spr_flags) __banked;

#endif
