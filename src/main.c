/* spa-gg's main loop. The game steps every 2 VBLANKs as spa does (system.c's Gbl_FrameLoop and WaitSomeFrames).
   A step leaves what it shows (level_commit, sprites_commit) and the next one runs at once; the frame interrupt sends it to
   VRAM in the second VBLANK since the last one sent, or in the first after it that finds it ready (count_vblank). Never
   out of a VBLANK: spa's WaitSomeFrames, late, goes on at once, and that would be in the middle of a screen,
   where the VDP loses writes. The frame interrupt sends tiles in the other VBLANKs.

   What a step does is the build's (tools/build.py):
   - PLAY (the default): the player from spa's first dump of the act, on the pad; the camera follows him and the
     sprites show his frame (stage 4).
   - SPA (with PLAY, tools/build.py --spa): spa's decompiled C is the game (src/spa/spa_play.c), from the act's full dump
     on the pad; its waits are play_frame, which flushes, raises spa's VBlank interrupt and moves the screen to spa's
     camera. The main loop below is not reached.
   - TEST: the player from tools/make_test.py's or make_chain_test.py's records, pads and cameras; tools/
     compare_steps.py compares the records it leaves with spa's.
   - CAMPATH: the camera along a recording's path (tools/check_campath.py), no player.
   - none (--free-camera): the camera moves with the pad, 8 pixels a step (stage 2's debug mode).
   It also reads the last of the 256 banks, so that a 4 MB ROM is proven to bank. */
#define TARGET_GG
#include "SMSlib.h"
#include "level.h"
#include "player.h"
#include "collision.h"
#include "camera.h"
#include "sprites.h"
#include "screen.h"
#ifndef SPA
#include "acts.h"
#endif
#if defined(PLAY) && !defined(SPA)
#include "anim.h"
#include "boss.h"
#ifndef SPA
#include "sound.h"
#endif
#include "ending.h"
#include "game.h"
#include "objects.h"
#include "pictures.h"
#include "save.h"
#include "special_stage.h"
#include "tally.h"
#endif

volatile unsigned char steps;
volatile unsigned char vblanks;             /* counted by the frame interrupt */

#ifdef TEST
/* tools/make_test.py's (a stretch of the reference) or tools/make_chain_test.py's (the dual check's fuzz chains):
   the player's record and spa's camera at each chain's start (camera.c's cam_load), then each step's pad and
   GlobalTimerLo; the camera goes on by itself (cam_refresh), as in the PC's check;
   tools/compare_steps.py compares test_shot_steps and test_shot with the reference's */
extern const unsigned char test_chains;
extern const unsigned int test_chain_start[];
extern const unsigned char test_record[][76];
extern const unsigned char test_pad[][2];
extern const unsigned char test_camera[][CAM_PLANE2_BYTES + CAM_PLAYER_BYTES];
extern const unsigned char test_timer[];
extern const unsigned int test_steps;
extern uint8_t player_timer;
static unsigned int test_step;
static unsigned char test_chain;
/* the record as each step left it, with the step's number: a step can take more than a frame, and the next one
   starts at once, so the runner's watch reads these (test_shot_steps first, then test_shot) */
volatile uint8_t test_shot_steps;
Player test_shot;
#endif

#ifdef PLAY
#include "level_data.h"
/* spa's player and camera in the reference's dump the act starts from (acts.c; --spa: tools/make_play.py's) */
extern void play_start(void);
extern uint8_t player_timer;

/* The Game Gear's camera for spa's (the Pocket's screen's left edge, its bottom line counted up from the act's bottom):
   the same X, the top line counted down, 4 lines under the Pocket's (the middle 144 of its 152 lines) */
#define GG_CAMERA_Y(y) (LEVEL_HEIGHT * 32 - 0x94 - (y))

#endif

#ifdef SPA
#include <string.h>
#include "ngp/game.h"
#include "board.h"

#define PLANE2_POS 0x506CUL                     /* spa's camera (Plane2_PosX ...: camera.h's PlaneCam, 22 bytes) */

#define MODE_NONE 0
#define MODE_ACT 1                              /* the act's layer (level.c) draws the screen */
#define MODE_SCREEN 2                           /* the screens' layer (screen.c), from the K2GE's memory */
static unsigned char mode;
void spa_play_start(void);
void spa_play_run(void);
#endif

#ifdef CAMPATH
#include "campath.h"
unsigned int campath_step;                      /* the path's steps made (tools/make_campath.py) */
#endif

#ifndef SPA
__sfr __at 0x7E vdp_line;                       /* the V counter: VBLANK is its C0 to DA, D5 to FF */
#endif
volatile unsigned char step_running;            /* the step has not ended (only --spa's play_frame sets it) */
volatile unsigned char step_ready;              /* a step has ended and is not on the screen yet */
volatile unsigned char flushed;                 /* vblanks at the last flush */
#if defined(PLAY) && !defined(SPA)
__sfr __at 0x00 start_port;                     /* bit 7: 0 while START is down */
static unsigned char start_held;
static volatile unsigned char display_due;      /* the steps left until the screen is on: an act's first ones are not whole yet */
#define DISPLAY_STEPS 3
#endif

/* A step is on the screen for 2 VBLANKs. The game does not wait for its step to be shown: it goes on with the next one,
   and waits only when that one ends too before the first is out. So a step that takes more than 2 frames is not seen
   when the ones around it take less: only the average counts. The frame interrupt shows the steps (step_ready), and
   sends tiles in every other VBLANK: the player's new frame first (PLAY), then the level's.
   (--spa: the main loop flushes, in the second VBLANK since the last flush once the step has ended) */
static void count_vblank(void)
{
#ifdef SPA
	/* spa's C may be anywhere: slot 2 its RAM, or a bank of the ROM a read of the layer has just paged; the tiles are
	   the ROM's, and the mapper is put back as it was (FFFC and FFFF read back as the RAM's mirror of them) */
	const unsigned char control = *(volatile unsigned char *)0xFFFC;
	const unsigned char bank = *(volatile unsigned char *)0xFFFF;

	SMS_disableSRAM();
#endif
	vblanks++;
#if defined(PLAY) && !defined(SPA)
	if (picture_shown)                          /* pictures.c's screens write the VDP themselves */
	{
		sound_frame();
		return;
	}
#endif
#ifdef SPA
	if (mode != MODE_ACT)                       /* the screens' layer writes the VDP itself */
		goto done;
#endif
#ifndef SPA
	/* the step that waits, 2 VBLANKs after the last one or as soon as it is ready (a VBLANK this late, held off by the
	   step's di, cannot take it) */
	if (step_ready && (unsigned char)(vblanks - flushed) >= 2 && (unsigned char)(vdp_line - 0xC0) < 12)
	{
		flushed = vblanks;
		level_flush();
#ifdef PLAY
		sprites_flush();
#endif
		level_flush_rest();
#ifdef PLAY
		if (display_due && !--display_due)
		{
			level_border();
			SMS_displayOn();
		}
#endif
		step_ready = 0;
	}
#ifdef PLAY
#endif
	else
#else
	if (step_running || (unsigned char)(vblanks - flushed) < 2)
#endif
	{
#ifdef PLAY
		sprites_flush_isr();
#endif
		level_flush_isr();
	}
#if defined(PLAY) && !defined(SPA)
	sound_frame();
#endif
#ifdef SPA
done:
	*(volatile unsigned char *)0xFFFF = bank;
	*(volatile unsigned char *)0xFFFC = control;
#endif
}

#ifdef SPA
/* spa's waits (board.c's ngp_frame_wait and ngp_halt): the Game Gear's VBlank; every second one the flush (the
   frame interrupt sends tiles in the other, and in every VBlank spa's C runs through); spa's VBlank interrupt, which
   counts spa's frames and writes its picture to the K2GE's RAM; then the screen moved to spa's camera */
static unsigned int back_colour = 0xFFFF;      /* the colour last given to the Game Gear's entry 0 */
uint8_t screen_k2ge;                            /* spa_video.c's: spa's own copies to the K2GE run */

/* spa is in the act the ROM has the level of: drawing it (LvlDrawOn, which the frame loop clears and the level's
   object sets again in each step) in the act play_start's dump is of (CurLevel) */
static unsigned char in_act(void)
{
	return RAM8(0x6684UL) != 0 && RAM8(0x67D2UL) == cur_level;
}

/* A frame of spa's: the wait, the flush, spa's VBlank interrupt, and its camera's or its screens' picture (see above) */
void play_frame(void)
{
	unsigned char control, bank, now;
	unsigned int colour;

	step_running = 0;
	SMS_waitForVBlank();
	/* the K2GE's back colour, where both of spa's planes are transparent (the runtime's ngp_k2ge_pen_colour: entry
	   F0h, plus 8118h's low 3 bits when its top 2 are 10b): the Game Gear's entry 0, where the level's converted
	   tiles have nothing (the act's clouds, its sky) */
	colour = board_read8(0x8118UL);
	colour = 0x83E0u + ((colour & 0xC0) == 0x80 ? (colour & 7) << 1 : 0);
	colour = board_read8(colour) | (board_read8(colour + 1) << 8) & 0x0F00;
	if (colour != back_colour)
	{
		back_colour = colour;
		GG_setBGPaletteColor(0, colour);
	}
	now = in_act() ? MODE_ACT : MODE_SCREEN;
	screen_k2ge = now == MODE_SCREEN;
	control = *(volatile unsigned char *)0xFFFC;
	bank = *(volatile unsigned char *)0xFFFF;
	SMS_disableSRAM();
	if (mode == MODE_ACT && (unsigned char)(vblanks - flushed) >= 2)
	{
		flushed = vblanks;
		level_flush();
	}
	*(volatile unsigned char *)0xFFFF = bank;
	*(volatile unsigned char *)0xFFFC = control;
	board_vblank();
	if (now == MODE_ACT)
	{
		memcpy(&cam, ram_at(PLANE2_POS), sizeof(cam));
		SMS_disableSRAM();
		if (mode != MODE_ACT)                   /* the act's whole window, its palette and scroll, the screen off */
		{
			SMS_displayOff();
			level_start(cam.pos_x, GG_CAMERA_Y(cam.pos_y));
			flushed = vblanks;
			back_colour = 0xFFFF;               /* level_start loaded the act's palette: entry 0 again next frame */
			SMS_enableSRAMBank(VIDEO_BANK);
			screen_act_start();
			SMS_disableSRAM();
			SMS_displayOn();
		}
		else
			level_move(cam.pos_x, GG_CAMERA_Y(cam.pos_y));
		SMS_enableSRAMBank(VIDEO_BANK);         /* spa's sprites */
		screen_act_frame();
	}
	else
	{
		SMS_enableSRAMBank(VIDEO_BANK);
		if (mode != MODE_SCREEN)
		{
			screen_start();
			SMS_displayOn();
		}
		screen_frame();
	}
	*(volatile unsigned char *)0xFFFF = bank;
	*(volatile unsigned char *)0xFFFC = control;
	mode = now;
	step_running = 1;
}
#else
/* spa's C is not the game in these builds: its waits are the Game Gear's VBlank (none comes) */
void play_frame(void)
{
	SMS_waitForVBlank();
}
#endif

#if defined(PLAY) && !defined(SPA)
/* START has just been pressed */
static unsigned char start_pressed(void)
{
	const unsigned char before = start_held;
	start_held = !(start_port & 0x80);
	return start_held && !before;
}

/* CheckPauseBtn: the game stops with the word PAUSE until START again. The song stops with it (in spa it goes on: asked for) */
static void pause(void)
{
	OBJECT_SOUND(0x88);
	while (step_ready)
		__asm__("halt");
	pictures_pause(1);
	sound_hold(1);
	do
		__asm__("halt");
	while (!start_pressed());
	pictures_pause(0);
	sound_hold(0);
}

#define DEATH_STEPS 50                          /* Game_InLevel's wait after a death (WaitTmr, 32h) */
static unsigned char death_steps;

/* The special stage of the act's zone, after the big ring: its emerald and its continue. Its variables are over the acts' (tools/build.py's
   over_acts), which are left as at the console's start: an act's load needs no more */
static void special(void)
{
	const unsigned char who = cur_player_chr, stage = act_number >> 1;
	unsigned char flags;
	picture_shown = 1;
	flags = special_stage(who ? stage | SPECIAL_TAILS : stage);
	if (flags & SPECIAL_CLEARED)
		save_emeralds |= 1 << stage;
	game_special(flags & SPECIAL_CONTINUE);
	special_result(flags, save_emeralds, who);
	SMS_waitForVBlank();
	picture_shown = 0;
	special_end();
	cur_player_chr = who;
}

#ifndef DIRECT
static unsigned char demo;                      /* one plays: 1 or 2 (pictures.c) */
static unsigned char demo_quit;                 /* it ended by a button: the title, without the logo */

/* the opening until an act is chosen, or a demo starts; its card */
static unsigned char opening(void)
{
	unsigned char act;
	for (;;)
	{
		puzzle_keep(0);                         /* (a demo's, or an act's that was left) */
		demo = pictures_opening(demo_quit);
		act = demo ? (demo == 1 ? 0 : 4) : pictures_select();
		demo_quit = 0;
		if (!(act & PICKED_SPECIAL))
			break;
		act_number = (act & 7) << 1;            /* a special stage of the options' list: then, the title */
		cur_player_chr = option_tails << 2;
		special();
		sound_stop();
		demo_quit = 1;
	}
	cur_player_chr = demo ? 0 : option_tails << 2;
	act_load(act);
	pictures_card(act);
	return act;
}
#endif

#ifdef DIRECT
unsigned char test_act;                         /* the checks poke it: the act that follows a death, from 1 */
#endif
/* What follows an act's end: after a death the act again, with a life less; with no lives left the continue screen (Game_Continue)
   and the act from its start; after the signpost the next act, and after the last one its ending; then, or with no continue taken, the
   title and a new game. A demo's end is the title too. DIRECT (tools/build.py --direct, the tests' ROM) has no pictures: the acts go
   round. The screen is off, and the frame interrupt held off until level_start has the whole window in: it writes to the VDP too */
static void act_again(void)
{
	unsigned char next = act_number, over = 0, more = 0;
	const unsigned char cleared = act_cleared;
	if (act_cleared)
	{
		next++;
		if (next == acts_count || tally_then == TALLY_OVER)     /* (Last Utopia's bad end) */
		{
			next = 0;
			over = 1;
		}
	}
	else if (life_count <= 1)
		over = 1;
	tally_phase = tally_then = 0;
	step_ready = 0;                             /* (the step before: not shown any more) */
	sound_stop();
	if (cleared && special_due)
	{
		special();
		act_cleared = cleared;                  /* (game_restart asks) */
	}
#ifndef DIRECT
	if (demo)
		over = 1;
	else if (cleared)
	{
		puzzle_keep(1);
		save_act(over ? act_number : next);
	}
	else if (over)                              /* (the last life: the parts of this act are lost, as in spa) */
		puzzle_keep(0);
	if (over && !demo && !cleared && continue_count && pictures_continue(continue_count))
	{
		over = 0;
		more = 1;
	}
#endif
	if (over)
		next = 0;
#ifdef DIRECT
	if (test_act)
		next = test_act - 1;
#else
	if (cleared && !demo)
	{
		if (over)                               /* Game_NextStep: the bad ending after Last Utopia, the good one after Chaotic Space */
			ending_play(cur_level == 0x0D);
		else if (cur_level == 7)                /* KnuxCutscn: the emerald, the ruin's fall, the plane */
			ruin_scene();
		else if (cur_level == 0x0C)             /* CSIntro: Eggman goes into his machine */
			chaos_scene();
	}
	if (over)
		next = opening();
	else
	{
		act_load(next);
		pictures_card(next);
	}
#endif
	__asm
		di
	__endasm;
	SMS_displayOff();
	level_black();
#ifdef DIRECT
	if (over)
		cur_player_chr = option_tails << 2;
#endif
	if (over || next != act_number)
		act_load(next);
	if (over)
		game_start();
	else if (more)
		game_continue();
	else
		game_restart();
	play_start();
	player_still = 0;
	if (game_lamp_passed)                       /* from the lamppost: the player and the camera moved to it together */
	{
		const int dx = lamp_x - player.x, dy = lamp_y - player.y;
		player.x += dx;
		player.y += dy;
		cam.pos_x += dx;
		cam.pos_y += dy;
		if (game_lamp_left)
		{
			player.spr_flags |= 0x80;
			cam.pos_x = player.x - 0x70;
		}
		if (cam.pos_x > player.x)               /* (Gigantic Angel's act 2 begins with him out of the picture, to its left) */
			cam.pos_x = player.x - 0x50;
		if (cam.pos_x < cam.min_x)
			cam.pos_x = cam.min_x;
		if (cam.pos_x > cam.max_x)
			cam.pos_x = cam.max_x;
		if (cam.pos_y < cam.min_y)
			cam.pos_y = cam.min_y;
		if (cam.pos_y > cam.max_y)
			cam.pos_y = cam.max_y;
	}
	objects_start();
	level_rings_start();
	level_start(cam.pos_x, GG_CAMERA_Y(cam.pos_y));     /* (its end lets the interrupts in) */
	coll_start();
	display_due = DISPLAY_STEPS;
}
#endif

/* The start (the save, the title and the act picked there, its first screen), then the loop for good, a step each time: it waits for the
   frame interrupt to have taken the step before the last, leaves it the last one (step_ready) and runs the next. In PLAY's step: the
   player, the camera, the level, the counters, and last the objects, which act on him for his next step */
void main(void)
{
#if !defined(TEST) && !defined(CAMPATH)
	unsigned int keys;
#endif
#ifdef PLAY
	unsigned char hold;
#endif
#if !defined(SPA) && !defined(PLAY)
	act_load(0);
#endif
#ifdef CAMPATH
	level_start(CAMPATH_START_X, CAMPATH_START_Y);
#elif defined(SPA)
	play_start();                               /* the camera's first place, from the dump (make_play.py) */
	spa_play_start();
	SMS_disableSRAM();                          /* (play_frame's first frame starts the act's layer or the screens') */
#elif defined(PLAY)
#ifndef DIRECT
	SMS_setFrameInterruptHandler(count_vblank);
	__asm__("ei");
	save_load();
	act_number = opening();
#else
	cur_player_chr = option_tails << 2;
#endif
	act_load(act_number);
	play_start();
	level_rings_start();
	level_start(cam.pos_x, GG_CAMERA_Y(cam.pos_y));
	game_start();
	objects_start();
	sprites_prepare();                          /* nothing yet: the first step's frame comes with its VBLANK */
	sprites_end();
#else
	level_start(START_X, START_Y);              /* tools/build.py --start */
#endif
	coll_start();
	SMS_setFrameInterruptHandler(count_vblank);
#if defined(PLAY) && !defined(SPA)
	display_due = DISPLAY_STEPS;
#elif !defined(SPA)
	SMS_displayOn();
#endif
#ifdef SPA
	spa_play_run();                             /* for good */
#else
	for (;;)
	{
		while (step_ready)
			__asm__("halt");
		level_commit();
#ifdef PLAY
		sprites_commit();
#endif
		step_ready = 1;
#ifdef TEST
		if (test_step < test_steps)
		{
			if (test_chain < test_chains && test_step == test_chain_start[test_chain])
			{
				unsigned char i;
				for (i = 0; i < sizeof player; i++)
					((unsigned char *)&player)[i] = test_record[test_chain][i];
				cam_load(test_camera[test_chain], test_camera[test_chain] + CAM_PLANE2_BYTES);
				test_chain++;
			}
			pad_hold = test_pad[test_step][0];
			pad_press = test_pad[test_step][1];
			player_timer = test_timer[test_step];
			player_step();
			cam_refresh();                      /* the camera goes on as spa's, as in the PC's check */
			test_step++;
			test_shot = player;
			test_shot_steps = player_steps;
		}
#elif defined(CAMPATH)
		if (campath_step < CAMPATH_STEPS)
		{
			const unsigned int *at;
			int x, y;
			SMS_mapROMBank(CAMPATH_FIRST_BANK + (campath_step >> 12));
			at = (const unsigned int *)0x8000 + ((campath_step & 4095) << 1);
			x = (int)at[0];
			y = (int)at[1];
			level_move(x, y);
			campath_step++;
		}
#elif defined(PLAY)
		/* the pad as spa's (4D40 held, 4D41 pressed): the Game Gear's 1 and 2 are the Pocket's A and B */
		keys = SMS_getKeysStatus();
		hold = (keys & PORT_A_KEY_UP ? PAD_UP : 0) | (keys & PORT_A_KEY_DOWN ? PAD_DOWN : 0)
		       | (keys & PORT_A_KEY_LEFT ? PAD_LEFT : 0) | (keys & PORT_A_KEY_RIGHT ? PAD_RIGHT : 0)
		       | (keys & PORT_A_KEY_1 ? PAD_A : 0) | (keys & PORT_A_KEY_2 ? PAD_B : 0);
#ifndef DIRECT
		if (demo)
		{
			if (hold & (PAD_A | PAD_B) || start_pressed())
				demo_quit = 1;
			hold = pictures_demo();
			if (demo_quit || hold == 0xFF || death_mode)
			{
				act_again();
				hold = 0;
			}
		}
		else
#endif
		if (start_pressed() && !death_mode && !act_cleared)
			pause();
		pad_press = hold & ~pad_hold;
		pad_hold = hold;
		player_timer++;
		player_step();
		if (!death_mode)                        /* (NeedCamRefresh: only CamFollowPlrX asks, not while he dies) */
			cam_refresh();                      /* the global object's RefreshCameras, after the player */
		if (act_cleared && tally_step())
			act_again();
		if (!death_mode)
			death_steps = 0;
		else if (death_steps < DEATH_STEPS)
			death_steps++;
		if (tally_phase < TALLY_STILL || death_mode)            /* (GAME OVER and its fade: the bosses go on queueing tiles, and this takes
		                                                           the queue back to its start) */
			level_move(cam.pos_x, GG_CAMERA_Y(cam.pos_y) - level_shake);
		game_step();
		game_sounds();
		if (act_fade && !display_due)
			pictures_fade();
		sprites_prepare();
		if (death_steps == DEATH_STEPS && over_step())          /* (its words before a boss's sprites, which can take all the SAT) */
		{
			death_steps = 0;
			act_again();
			sprites_prepare();                  /* the act's first step */
		}
		else
		{
			tails_draw();
			objects_step();
			if (boss_on == 1)
				boss_step();
		}
		sprites_end();
#else
		keys = SMS_getKeysStatus();
		level_scroll((keys & PORT_A_KEY_RIGHT ? 8 : 0) - (keys & PORT_A_KEY_LEFT ? 8 : 0),
		             (keys & PORT_A_KEY_DOWN ? 8 : 0) - (keys & PORT_A_KEY_UP ? 8 : 0));
#endif
		steps++;
	}
#endif
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER(0, 2, 2026, 12, 10, "cheviman", "spa-gg", "Sonic Pocket Adventure for the Game Gear");
