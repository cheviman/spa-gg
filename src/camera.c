/* spa-gg: spa's camera, as player_status.c's DoPlrMainAction (CamFollowPlrX, CamFollowPlrY, SetPlrPlane2Pos),
   player.c's Plr_MoveScrPosY and camera.c's RefreshPlaneCam do it for plane 2 (the Game Gear shows plane 1 in the
   same tiles, so its own camera is not kept). The player's step asks a move (cam.speed_x, cam.speed_y) and the
   global object's RefreshCameras makes it once a step, in its limits. */
#include <string.h>
#include "camera.h"
#include "player.h"

PlaneCam cam;
uint8_t cam_limit_enable;
int16_t plr_scr_x, plr_scr_y, plr_screen_x1, plr_screen_y1, plr_plane2_x, plr_plane2_y;
uint8_t cam_two_way_x, cam_two_way_y, cur_level, death_mode;


/* CamFollowPlrY: the camera's Y move that brings the player to plr_scr_y (screen_y top-down; a rolled player sits
   3 pixels lower), kept in the limits. With the camera one way only (cam_two_way_y 0) a move up is dropped, but not while the place sought
   (plr_screen_y1) is lower on the screen than plr_scr_y */
static int16_t follow_y(int16_t screen_y)
{
	int16_t move, at;

	if (player.flags & 4)
		screen_y -= 3;
	move = (int16_t)(plr_scr_y - screen_y);
	at = (int16_t)(move + cam.pos_y);
	if (plr_screen_y1 <= plr_scr_y && !cam_two_way_y && move >= 0)
		move = 0;
	if (at < cam.min_y)
		move = (int16_t)(cam.min_y - cam.pos_y);
	if (cam.max_y < at)
		move = (int16_t)(cam.max_y - cam.pos_y);
	return move;
}

#if defined(__SDCC) && !defined(SPA)
static int16_t on_x, on_y;                  /* follow's: the player's place on the screen */

/* carry: HL < DE, signed; keeps HL, DE and BC */
static void less(void) __naked
{
	__asm
	ld	a, h                    ; have they the same sign?
	xor	a, d
	jp	M, 1$
	ld	a, l                    ; yes: the carry of HL - DE says it
	sub	a, e
	ld	a, h
	sbc	a, d
	ret
1$:
	ld	a, h                    ; no: HL is the less one if it is the negative one, its bit 15
	rla
	ret
	__endasm;
}

/* HL, a step, from -BC to BC (its low byte in C, B 0); keeps DE */
static void ease(void) __naked
{
	__asm
	bit	7, h                    ; positive: BC if it is over it
	jr	NZ, 2$
	ld	a, h
	or	a, a
	jr	NZ, 1$
	ld	a, c
	cp	a, l
	ret	NC
1$:
	ld	h, b                    ; HL = BC
	ld	l, c
	ret
2$:
	add	hl, bc                  ; under -BC: still negative
	bit	7, h
	jr	NZ, 3$
	or	a, a                    ; it is not under -BC: HL as it was
	sbc	hl, bc
	ret
3$:
	ld	hl, #0                  ; it is: HL = -BC
	or	a, a
	sbc	hl, bc
	ret
	__endasm;
}

/* cam_follow's usual way in assembly (the C under it is the same): ~900 cycles, half of the C's */
static void follow(void) __naked
{
	__asm
	ld	hl, (_plr_screen_x1)    ; HL = the X sought for him on the screen; 0: by his facing
	ld	a, h
	or	a, l
	jr	NZ, 1$
	ld	l, #0x30                ; to the right, 30h
	ld	a, (_player + 20)       ; spr_flags
	rlca
	jr	NC, 1$
	ld	l, #0x70                ; to the left, 70h
1$:
	ld	de, (_plr_scr_x)        ; plr_scr_x (DE) goes to it, 2 pixels a step at most
	or	a, a
	sbc	hl, de
	jr	Z, 2$
	ld	bc, #2
	call	_ease
	add	hl, de
	ld	(_plr_scr_x), hl
	ex	de, hl
2$:
	ld	hl, (_on_x)             ; the camera to pos_x - (plr_scr_x - on_x)
	or	a, a
	sbc	hl, de
	ld	bc, (_cam)              ; pos_x
	add	hl, bc
	ld	b, h                    ; BC: to
	ld	c, l
	ld	de, (_cam + 14)         ; under min_x
	call	_less
	jr	NC, 3$
	ld	b, d
	ld	c, e
3$:
	ex	de, hl                  ; DE = to, as it was before the limit
	ld	hl, (_cam + 16)         ; over max_x
	call	_less
	jr	NC, 4$
	ld	b, h
	ld	c, l
4$:
	ld	hl, (_cam)
	or	a, a
	sbc	hl, bc                  ; the step
	ld	a, (_cam_two_way_x)     ; one way only: a step of the camera to the left (0 or more) is none
	or	a, a
	jr	NZ, 5$
	bit	7, h
	jr	NZ, 5$
	ld	hl, #0
5$:
	ex	de, hl                  ; DE = the step: he moves by it on the screen, the camera by its opposite
	ld	hl, (_on_x)
	add	hl, de
	ld	(_on_x), hl
	ld	hl, (_cam)              ; plr_plane2_x = pos_x - the step
	or	a, a
	sbc	hl, de
	ld	(_plr_plane2_x), hl
	xor	a, a                    ; HL = the opposite of the step, in 8.8
	ld	l, a
	sub	a, e
	ld	h, a
	ld	(_cam + 6), hl          ; speed_x
	; follow_y
	ld	de, (_on_y)
	ld	a, (_player + 11)       ; flags
	and	a, #4
	jr	Z, 6$
	dec	de                      ; rolled up he is 3 pixels lower
	dec	de
	dec	de
6$:
	ld	hl, (_plr_scr_y)        ; HL = the move that takes him to plr_scr_y
	or	a, a
	sbc	hl, de
	ld	b, h                    ; BC: the move
	ld	c, l
	ld	de, (_cam + 2)
	add	hl, de
	push	hl                      ; at
	bit	7, b                    ; one way only: a move up is none, unless plr_scr_y is under plr_screen_y1
	jr	NZ, 7$
	ld	a, (_cam_two_way_y)
	or	a, a
	jr	NZ, 7$
	ld	hl, (_plr_scr_y)
	ld	de, (_plr_screen_y1)
	call	_less
	jr	C, 7$
	ld	bc, #0
7$:
	pop	hl                      ; HL = at: where the move takes the camera
	ld	de, (_cam + 20)         ; under min_y
	call	_less
	jr	NC, 8$
	push	hl
	ld	hl, (_cam + 2)          ; BC = the move to min_y: min_y - pos_y
	ex	de, hl
	or	a, a
	sbc	hl, de
	ld	b, h
	ld	c, l
	pop	hl
8$:
	ex	de, hl
	ld	hl, (_cam + 18)         ; over max_y
	call	_less
	jr	NC, 9$
	ld	de, (_cam + 2)          ; BC = the move to max_y: max_y - pos_y
	or	a, a
	sbc	hl, de
	ld	b, h
	ld	c, l
9$:
	ld	hl, (_on_y)             ; he moves by it on the screen (its Y goes down, the one of the camera up)
	add	hl, bc
	ld	(_on_y), hl
	ld	hl, (_cam + 2)          ; plr_plane2_y = pos_y + the move
	add	hl, bc
	ld	(_plr_plane2_y), hl
	ld	h, c                    ; the move in 8.8
	ld	l, #0
	ld	(_cam + 8), hl          ; speed_y
	ld	hl, (_plr_screen_y1)    ; plr_scr_y goes to plr_screen_y1, 4 pixels a step at most
	ld	de, (_plr_scr_y)
	or	a, a
	sbc	hl, de
	ret	Z
	ld	bc, #4
	call	_ease
	add	hl, de
	ld	(_plr_scr_y), hl
	ret
	__endasm;
}
#endif

/* CamFollowPlrX: screen_x and screen_y are the player's place on the screen (Plr_LockScrX's, which spa keeps in the
   record's X and Y); they move with the camera's move asked here, as spa's record does, so that the frame is drawn
   where the player will be once the camera has moved */
void cam_follow(int16_t *screen_x, int16_t *screen_y) __banked
{
#if defined(__SDCC) && !defined(SPA)
	int16_t move_y;
#else
	int16_t target, step, move_x, move_y, at;
#endif

	if (death_mode)
		return;
	if (cur_level == 8)                     /* Sky Chase: the camera goes on a pixel a step */
	{
		move_y = follow_y(*screen_y);
		*screen_y += move_y;
		plr_plane2_x = (int16_t)(cam.pos_x + 1);
		plr_plane2_y = (int16_t)(cam.pos_y + move_y);
		cam.speed_x = cam.pos_x == cam.max_x ? 0 : 0x100;     /* (still at the end, for tally.c) */
		cam.speed_y = (int16_t)((uint16_t)move_y << 8);
		return;
	}
#if defined(__SDCC) && !defined(SPA)
	on_x = *screen_x;
	on_y = *screen_y;
	follow();
	*screen_x = on_x;
	*screen_y = on_y;
#else
	target = plr_screen_x1;
	if (!target)
		target = player.spr_flags & 0x80 ? 0x70 : 0x30;
	if (target != plr_scr_x)                /* the place eases 2 pixels a step */
	{
		step = (int16_t)(target - plr_scr_x);
		if (step > 2)
			step = 2;
		else if (step < -2)
			step = -2;
		plr_scr_x += step;
	}
	step = (int16_t)(plr_scr_x - *screen_x);
	at = (int16_t)(cam.pos_x - step);
	if (at < cam.min_x)
		step = (int16_t)(cam.pos_x - cam.min_x);
	if (cam.max_x < at)
		step = (int16_t)(cam.pos_x - cam.max_x);
	if (!cam_two_way_x && step >= 0)
		step = 0;
	*screen_x += step;
	move_x = (int16_t)-step;
	move_y = follow_y(*screen_y);
	*screen_y += move_y;
	plr_plane2_x = (int16_t)(cam.pos_x + move_x);
	plr_plane2_y = (int16_t)(cam.pos_y + move_y);
	cam.speed_x = (int16_t)((uint16_t)move_x << 8);
	cam.speed_y = (int16_t)((uint16_t)move_y << 8);
	if (plr_screen_y1 != plr_scr_y)         /* the Y place eases 4 pixels a step */
	{
		step = (int16_t)(plr_screen_y1 - plr_scr_y);
		if (step > 4)
			step = 4;
		if (step < -4)
			step = -4;
		plr_scr_y += step;
	}
#endif
}

/* Plr_MoveScrPosY: the look up's and down's pan, 8 to 136 (not in Sky Chase and Last Utopia) */
void cam_move_scr_y(int16_t delta) __banked
{
	if (cur_level == 8 || cur_level == 0x0C)
		return;
	if (!cam_two_way_y && delta < 0)
		return;
	plr_scr_y += delta;
	if (plr_scr_y < 8)
		plr_scr_y = 8;
	else if (plr_scr_y > 0x88)
		plr_scr_y = 0x88;
}

#if defined(__SDCC) && !defined(SPA)
/* pos (HL) by the speed DE and its fraction A: the new one in HL and A */
static void go_on(void) __naked
{
	__asm
	add	a, e                    ; the fractions; the carry goes on to HL
	ld	c, a
	ld	a, l                    ; HL + D, the pixels
	adc	a, d
	ld	l, a
	ld	a, h
	adc	a, #0
	bit	7, d                    ; D negative: FFh in the high byte, 1 less
	jr	Z, 1$
	dec	a
1$:
	ld	h, a
	ld	a, c                    ; A = the new fraction
	ret
	__endasm;
}

/* RefreshPlaneCam for plane 2: the move asked, in 8.8, then the limits when they are on. The C below is the same */
void cam_refresh(void) __banked __naked
{
	__asm
	ld	hl, (_cam)              ; HL = pos_x
	ld	(_cam + 10), hl         ; last_x
	ld	de, (_cam + 6)          ; HL and A = pos_x and its fraction, by speed_x
	ld	a, (_cam + 4)
	call	_go_on
	ld	(_cam + 4), a
	ld	a, (_cam_limit_enable)  ; the limits of X, if they are on
	and	a, #4
	jr	Z, 2$
	ld	de, (_cam + 16)         ; max_x
	call	_less
	jr	C, 1$
	ex	de, hl                  ; at max_x or over it: max_x, with no fraction
	xor	a, a
	ld	(_cam + 4), a
1$:
	ld	de, (_cam + 14)         ; min_x
	call	_less
	jr	NC, 2$
	ex	de, hl                  ; under min_x: min_x, with no fraction
	xor	a, a
	ld	(_cam + 4), a
2$:
	ld	(_cam), hl              ; pos_x; and all of it again for Y
	ld	hl, (_cam + 2)
	ld	(_cam + 12), hl         ; last_y
	ld	de, (_cam + 8)          ; speed_y
	ld	a, (_cam + 5)
	call	_go_on
	ld	(_cam + 5), a
	ld	a, (_cam_limit_enable)  ; the limits of Y
	and	a, #8
	jr	Z, 4$
	ld	de, (_cam + 18)         ; max_y
	call	_less
	jr	C, 3$
	ex	de, hl
	xor	a, a
	ld	(_cam + 5), a
3$:
	ld	de, (_cam + 20)         ; min_y
	call	_less
	jr	NC, 4$
	ex	de, hl
	xor	a, a
	ld	(_cam + 5), a
4$:
	ld	(_cam + 2), hl
	ret
	__endasm;
}
#else
/* the same in C */
void cam_refresh(void) __banked
{
	uint8_t frac;
	int16_t to;

	cam.last_x = cam.pos_x;
	cam.last_y = cam.pos_y;
	frac = (uint8_t)(cam.frac_x + (uint8_t)cam.speed_x);
	to = (int16_t)(cam.pos_x + (int8_t)((uint16_t)cam.speed_x >> 8) + (frac < (uint8_t)cam.speed_x));
	cam.frac_x = frac;
	if (cam_limit_enable & 4)
	{
		if (cam.max_x <= to)
		{
			to = cam.max_x;
			cam.frac_x = 0;
		}
		if (to < cam.min_x)
		{
			to = cam.min_x;
			cam.frac_x = 0;
		}
	}
	cam.pos_x = to;
	frac = (uint8_t)(cam.frac_y + (uint8_t)cam.speed_y);
	to = (int16_t)(cam.pos_y + (int8_t)((uint16_t)cam.speed_y >> 8) + (frac < (uint8_t)cam.speed_y));
	cam.frac_y = frac;
	if (cam_limit_enable & 8)
	{
		if (cam.max_y <= to)
		{
			to = cam.max_y;
			cam.frac_y = 0;
		}
		if (to < cam.min_y)
		{
			to = cam.min_y;
			cam.frac_y = 0;
		}
	}
	cam.pos_y = to;
}
#endif

/* ---- the camera from spa's RAM ---- */

/* A 16-bit value of spa's, the low byte first */
static int16_t word_at(const uint8_t *bytes, uint8_t offset)
{
	return (int16_t)(bytes[offset] | bytes[offset + 1] << 8);
}

/* plane2: spa's bytes from 506Ch (Plane2_PosX), player_cam: from 67A4h (PlrScrPosX) */
void cam_load(const uint8_t *plane2, const uint8_t *player_cam) __banked
{
	memcpy(&cam, plane2, sizeof cam);
	cam_limit_enable = plane2[0x5088 - 0x506C];
	plr_scr_x = word_at(player_cam, 0x67A4 - 0x67A4);
	plr_scr_y = word_at(player_cam, 0x67A6 - 0x67A4);
	cam_two_way_y = player_cam[0x67B4 - 0x67A4];
	cam_two_way_x = player_cam[0x67B5 - 0x67A4];
	plr_screen_x1 = word_at(player_cam, 0x67B8 - 0x67A4);
	plr_screen_y1 = word_at(player_cam, 0x67BA - 0x67A4);
	plr_plane2_x = word_at(player_cam, 0x67BC - 0x67A4);
	plr_plane2_y = word_at(player_cam, 0x67BE - 0x67A4);
	death_mode = player_cam[0x67AE - 0x67A4];
	cur_level = player_cam[0x67D2 - 0x67A4];
}
