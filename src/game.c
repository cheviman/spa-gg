/* spa-gg: the act's counters (rings, lives, time), the rings in the level's tiles that the player takes, and the HUD.
   Ported from spa's player_status.c (AddRings, SomePlrCollChk), player.c (Plr_GetTileRing) and hud.c (ShowHUD_Time,
   ShowHUD_Rings, ShowHUDLifes: the story mode's HUD).

   The HUD is the SAT's first HUD_SPRITES sprites, whose places never change (sprites.c's hud_start): each step only
   the tiles that change are written. */
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "game.h"
#include "boss.h"
#include "acts.h"
#include "anim.h"
#include "camera.h"
#include "collision.h"
#include "level.h"
#include "level_data.h"
#include "objects.h"
#include "player.h"
#include "sound.h"
#include "sprites.h"
#include "object_sprites.h"
#include "tally.h"

uint16_t ring_count;
uint8_t life_count, continue_count;
uint16_t level_time;
uint8_t option_easy, option_no_time_out, option_lives = 3;
#ifdef TAILS_FIRST
uint8_t option_tails = 1;
#else
uint8_t option_tails;
#endif
unsigned char tails_held;

#define TIME_OUT 17999                  /* spa's 464Fh: 10 minutes less a step */

extern uint8_t player_timer;

static uint8_t time_sub, time_sec, time_ten, time_min;     /* level_time as the HUD shows it: steps, seconds, minutes */

/* The count's three digits, by subtraction: the Z80 has no division */
static void show_rings(void)
{
	uint16_t left = ring_count;
	uint8_t hundreds = 0, tens = 0;
	while (left >= 100)
	{
		left -= 100;
		hundreds++;
	}
	while (left >= 10)
	{
		left -= 10;
		tens++;
	}
	HUD_TILE(HUD_RINGS) = HUD_DIGIT(hundreds);
	HUD_TILE(HUD_RINGS + 1) = HUD_DIGIT(tens);
	HUD_TILE(HUD_RINGS + 2) = HUD_DIGIT((uint8_t)left);
}

static void show_lives(void)            /* the ones left after this one, as spa's */
{
	HUD_TILE(HUD_LIVES + 1) = HUD_DIGIT(life_count > 10 ? 9 : life_count - 1);
}

static uint8_t song_back;           /* BGMRestartCntr: the steps until the act's song is back, after the extra life's */
static uint8_t was_invincible;

/* A life more, and its song for 120 steps */
void game_add_life(void)                /* DoExtraLife */
{
	life_count++;
	show_lives();
	sound_song = 0x22;
	sound_fast = 0;
	song_back = 0x78;
}

static void act_song(void)              /* RestoreBGM: the act's or the invincibility's */
{
	sound_song = was_invincible ? 0x23 : act.song;
	song_back = 0;
}

/* The act's song after one that was not game_sounds's: a boss's, the drowning's */
void game_song_back(void)
{
	act_song();
}

/* A step of the songs: the invincibility's as it begins, the act's as it ends and after the extra life's, and the speed shoes' tempo.
   As he dies, with the act cleared or with a boss they are others' */
void game_sounds(void)
{
	const uint8_t invincible = player.flags & 0x40;
	if (death_mode || act_cleared || boss_on)
		return;
	if (invincible != was_invincible)
	{
		was_invincible = invincible;
		act_song();
	}
	else if (song_back && !--song_back)
		act_song();
	if (!song_back)
		sound_fast = player.speed_up_tmr;
}

uint8_t score_digits[8];

/* AddScore: count more in a digit (score_digits[0] is the highest), and what is over 9 to the ones before it */
void game_score(uint8_t digit, uint8_t count)
{
	uint8_t *at = score_digits + digit;
	*at += count;
	while (*at > 9)
	{
		if (at == score_digits)                 /* 99,999,900 at most */
		{
			memset(score_digits, 9, 6);
			return;
		}
		*at -= 10;
		(*--at)++;
	}
}

uint8_t game_lamp_passed;
int16_t lamp_x, lamp_y;
static uint16_t lamp_time;              /* lampPostTime, and its digits */
static uint8_t lamp_digits[4];

uint8_t game_lamp_left;
/* What the act starts again from after a death: the post's place, the side he faces, and the time with its digits */
void game_lamp_post(int16_t x, int16_t y, uint8_t left)        /* ActivateLmpPost */
{
	game_lamp_passed = 1;
	game_lamp_left = left;
	lamp_x = x;
	lamp_y = y;
	lamp_time = level_time;
	lamp_digits[0] = time_sub;
	lamp_digits[1] = time_sec;
	lamp_digits[2] = time_ten;
	lamp_digits[3] = time_min;
}

/* AddRings: 0 to 999, and a life at each new hundred */
void game_add_rings(int16_t rings)
{
	const uint16_t before = ring_count;
	uint16_t hundred;
	int16_t now = (int16_t)(ring_count + rings);
	if (now < 0)
		now = 0;
	if (now > 999)
		now = 999;
	ring_count = now;
	for (hundred = 100; hundred <= ring_count; hundred += 100)
		if (before < hundred && cur_level != 0x0D)      /* (Chaotic Space's give none) */
			game_add_life();
	show_rings();
}

static uint16_t last_x, last_y;     /* take_rings' last cells */
static uint8_t turn_due;            /* the rings' next frame is still to send */

#define TIME_NEAR 0x3F48                        /* 9:00 */
static uint8_t time_digits;                     /* the tile of the time's 0: white, or red */
/* Minutes, tens of seconds and seconds, in time_digits' colour; the minutes stay at 9 */
static void show_time(void)
{
	HUD_TILE(HUD_TIME) = time_digits + (time_min > 9 ? 9 : time_min);
	HUD_TILE(HUD_TIME + 2) = time_digits + time_ten;
	HUD_TILE(HUD_TIME + 3) = time_digits + time_sec;
}

extern int16_t water_level;
static uint8_t dash_shown;
/* DoPlrPal_SpDsh, DoPlrPal_Normal: while he charges the spin dash, the last of his colours is another, in the water too. level.c's next
   flush sends it. The table: Sonic or Tails, charging or not, in the water or out */
static void dash_colour(void)
{
	static const uint16_t colours[2][2][2] = { { { 0x080, 0x980 }, { 0xFC5, 0xFBB } }, { { 0xF00, 0xF69 }, { 0x7FF, 0x9DE } } };
	const uint8_t dash = player.body_box == BOX_SPDASH && !act_cleared;
	if (dash == dash_shown)
		return;
	dash_shown = dash;
	level_own_colour = colours[cur_player_chr != 0][dash][water_level && player.y + 8 <= water_level];
	level_own_due = 1;
}

uint8_t game_song_on;
/* What an act starts with, new or again: no rings, the lamppost's time if he touched one, the act's song unless its card began it
   (game_song_on), and the HUD */
static void counters_start(void)
{
	ring_count = 0;
	if (!game_lamp_passed || death_mode == 2)   /* (after a TIME OVER from 0) */
		lamp_time = lamp_digits[0] = lamp_digits[1] = lamp_digits[2] = lamp_digits[3] = 0;
	level_time = lamp_time;
	time_sub = lamp_digits[0];
	time_sec = lamp_digits[1];
	time_ten = lamp_digits[2];
	time_min = lamp_digits[3];
	last_x = last_y = 0xFFFF;
	tails_held = SPRITE_NONE;
	was_invincible = 0;
	if (game_song_on)
		song_back = 0;
	else
		act_song();
	game_song_on = 0;
	hud_start();
	show_lives();
	show_rings();
	time_digits = HUD_DIGIT(0);
	show_time();
	dash_shown = 0;
}

/* A new game: the options' lives, no score, no continues */
void game_start(void)
{
	life_count = option_lives;
	continue_count = 0;                     /* (they are won in the special stages) */
	memset(score_digits, 0, sizeof score_digits);
	game_lamp_passed = 0;
	counters_start();
}

/* A continue won in a special stage; 9 at most */
void game_special(uint8_t won)
{
	if (won && continue_count < 9)
		continue_count++;
}

/* The act after a death, with a life less, or the next one after a clear, which forgets the lamppost */
void game_restart(void)
{
	if (act_cleared)                        /* the next act */
		game_lamp_passed = 0;
	else
		life_count--;                       /* (after the last main.c does not come here) */
	counters_start();
}

/* The act from its start with a continue: the options' lives again */
void game_continue(void)
{
	life_count = option_lives;
	continue_count--;
	game_lamp_passed = 0;
	counters_start();
}

/* 1 when there was a ring at the point (y down); it goes in a sparkle */
static uint8_t take_ring(uint16_t x, uint16_t y)
{
	if (!level_take_ring(x, y))
		return 0;
	objects_sparkle((x & 0xFFF0) + 8, LEVEL_HEIGHT * 32 - 8 - (y & 0xFFF0));
	return 1;
}

static uint16_t rings_left, rings_top;          /* the first of the player's four corners, y down */

/* rings_left, rings_top; last_x and last_y, each corner's column (or row) of 16 pixels twice, and 1 more when the other corner is in
   the next one. 1 when they were these */
static uint8_t same_cells(void) __naked
{
	__asm
		ld	bc, #0              ; B: one of them is another
		ld	hl, (_player + 18)  ; x
		ld	de, #-7
		add	hl, de
		ld	(_rings_left), hl
		ld	a, l                ; is x + 14 in the next column? (carry: it is not)
		and	a, #0x0F
		cp	a, #2               ; (14 pixels on)
		ld	de, (_last_x)
		call	00301$              ; HL = the column twice, 1 more if it is
		ld	(_last_x), hl
		ld	hl, (_act + 1)      ; the height
		ld	h, l                ; HL = height * 32, in pixels; y is from the bottom
		ld	l, #0
		srl	h
		rr	l
		srl	h
		rr	l
		srl	h
		rr	l
		ld	de, (_player + 22)  ; y
		or	a, a                ; HL = height * 32 - y - 9: the top corners, from the top
		sbc	hl, de
		ld	de, #-9
		add	hl, de
		ld	(_rings_top), hl
		ld	a, l                ; and the lower ones in the next row?
		and	a, #0x0F
		cp	a, #4               ; (12 on)
		ld	de, (_last_y)
		call	00301$
		ld	(_last_y), hl
		ld	a, b                ; 1: both the same as the last time
		xor	a, #1
		ret
	00301$:                             ; in: HL the place of a corner, carry, DE the last cell; out: HL the cell
		ccf                         ; C = 1 when the other corner is in the next one
		ld	a, #0
		rla
		ld	c, a
		srl	h                   ; HL = the place / 16, twice, + C
		rr	l
		srl	h
		rr	l
		srl	h
		rr	l
		ld	a, l
		and	a, #0xFE
		or	a, c
		ld	l, a
		or	a, a                ; is it the last one? (HL stays)
		sbc	hl, de
		add	hl, de
		ret	Z
		ld	b, #1               ; no
		ret
	__endasm;
}

/* SomePlrCollChk: the rings in the tiles at the player's four corners. The four cells are looked for only when one of
   them is not the last step's */
static uint8_t take_rings(void)
{
	uint8_t taken;
	if (!player.body_box || same_cells())
		return 0;
	taken = take_ring(rings_left + 14, rings_top);
	if ((uint8_t)last_x & 1)
		taken += take_ring(rings_left, rings_top);
	if ((uint8_t)last_y & 1)
	{
		taken += take_ring(rings_left + 14, rings_top + 12);
		if ((uint8_t)last_x & 1)
			taken += take_ring(rings_left, rings_top + 12);
	}
	if (taken)
	{
		OBJECT_SOUND(0x9A);
		game_add_rings(taken);
	}
	return taken;
}

/* ShowTailsTails: as he rolls or goes in a pipe, turned to where he goes, a frame every 2 steps */
void tails_draw(void)
{
	enum { UPRIGHT = 0, ACROSS = 16, SLANTED = 32 };     /* TailsTailsSpr's lists: 4 frames of 4 flips each */
	static const uint8_t turned[8] = { ACROSS + 2, SLANTED + 2, UPRIGHT, SLANTED, ACROSS, SLANTED + 1, UPRIGHT + 1, SLANTED + 3 };
	uint8_t angle = 0xC0;
	if (!cur_player_chr || !anim_draw_count
	    || !(player.state == ST_PATH_MOVING ? player.param & 1 : player.body_box == BOX_ROLL))
		return;
	if (player.speed_x | player.speed_y)
		angle = coll_atan(player.speed_x, player.speed_y);
	SMS_saveROMBank();
	sprites_draw(FRAME_TailsTails_0 * 4 + turned[(uint8_t)(angle + 0x10) >> 5] + ((player_timer & 6) << 1), anim_draws[0].x,
	             anim_draws[0].y, &tails_held);
	SMS_restoreROMBank();
}

/* A step of the act, after the player's and the camera's */
void game_step(void)
{
	if (!(player_timer & 3))
		turn_due = !tally_phase;                /* (not once the tally waits for the queues to be empty: it would for good) */
	if (tally_phase < TALLY_STILL && !take_rings() && turn_due)          /* (both in a step are long: the turn waits for the next) */
	{
		turn_due = 0;
		level_turn_rings(player_timer);
	}
	HUD_TILE(HUD_RING_ICON) = HUD_RING_TILE + (player_timer >> 2 & 3);
	if (!ring_count && !(player_timer & 15))                    /* ShowHUD_Rings: red in turns while there are none */
		HUD_TILE(HUD_RINGS) = HUD_TILE(HUD_RINGS + 1) = HUD_TILE(HUD_RINGS + 2) = player_timer & 16 ? HUD_RED_DIGIT(0) : HUD_DIGIT(0);
	if (!(player_timer & 15) && level_time >= TIME_NEAR && !option_no_time_out)       /* HUD_ShowRings: the time too from 9:00 */
	{
		time_digits = player_timer & 16 ? HUD_RED_DIGIT(0) : HUD_DIGIT(0);
		show_time();
	}
	dash_colour();
	/* the time stops with him (Sky Chase: his plane comes; 2: act 6-2's scene) */
	if (death_mode || act_cleared || cur_level == 8 && !player.signal || player.signal == 2)
		return;
	if (level_time == TIME_OUT)
		return;
	if (++level_time == TIME_OUT && !option_no_time_out)
	{
		player_kill();
		death_mode = 2;
	}
	if (++time_sub == 30)
	{
		time_sub = 0;
		if (++time_sec == 10)
		{
			time_sec = 0;
			if (++time_ten == 6)
			{
				time_ten = 0;
				time_min++;
			}
		}
		show_time();
	}
}
