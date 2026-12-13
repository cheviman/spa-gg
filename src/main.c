/* spa-gg's main loop. The game steps every 2 VBLANKs as spa does (system.c's Gbl_FrameLoop and WaitSomeFrames):
   VRAM is sent at a step's VBLANK, then the step runs, with 2 frames for it; the next flush waits for the second
   VBLANK since this one. A step that takes longer waits for the next VBLANK (the game slows down; spa's
   WaitSomeFrames would go on at once, and the flush would come in the middle of a screen, where the VDP loses
   writes). The frame interrupt sends tiles in the other VBLANKs (count_vblank).

   What a step does is the build's (tools/build.py):
   - PLAY (the default): the player from spa's first dump of the act, on the pad; the camera follows him and the
     sprites show his frame (stage 4).
   - SPA (with PLAY, tools/build.py --spa): spa's decompiled C is the game (src/spa_play.c), from the act's full dump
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

volatile unsigned char steps;
volatile unsigned char vblanks;             /* counted by the frame interrupt */
volatile unsigned char bank_check;          /* the first byte of bank 255, read through the mapper: 's' */

extern const unsigned char last_bank_mark[];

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
/* tools/make_play.py's: spa's player and camera in the reference's dump the act starts from */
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

volatile unsigned char step_running;            /* the step has not ended */
volatile unsigned char flushed;                 /* vblanks at the last flush */

/* The frame interrupt sends tiles in every VBLANK but the one the main loop flushes in (the second since the last
   flush, once the step has ended): the middle one, and those a step that overruns runs through; the player's new
   frame first (PLAY), then the level's */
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
#ifdef SPA
	if (mode != MODE_ACT)                       /* the screens' layer writes the VDP itself */
		goto done;
#endif
	if (step_running || (unsigned char)(vblanks - flushed) < 2)
	{
#ifdef PLAY
		sprites_flush_isr();
#endif
		level_flush_isr();
	}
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

void main(void)
{
#if !defined(TEST) && !defined(CAMPATH)
	unsigned int keys;
#endif
#ifdef PLAY
	unsigned char hold;
#endif
	SMS_mapROMBank(255);
	bank_check = last_bank_mark[0];
#ifdef CAMPATH
	level_start(CAMPATH_START_X, CAMPATH_START_Y);
#elif defined(SPA)
	play_start();                               /* the camera's first place, from the dump (make_play.py) */
	spa_play_start();
	SMS_disableSRAM();                          /* (play_frame's first frame starts the act's layer or the screens') */
#elif defined(PLAY)
	play_start();
	level_start(cam.pos_x, GG_CAMERA_Y(cam.pos_y));
	sprites_prepare();                          /* nothing yet: the first step's frame comes with its VBLANK */
#else
	level_start(START_X, START_Y);              /* tools/build.py --start */
#endif
	coll_start();
	SMS_setFrameInterruptHandler(count_vblank);
#ifndef SPA
	SMS_displayOn();
#endif
#ifdef SPA
	spa_play_run();                             /* for good */
#endif
	for (;;)
	{
		do
			SMS_waitForVBlank();
		while ((unsigned char)(vblanks - flushed) < 2);
		flushed = vblanks;
		level_flush();
#ifdef PLAY
		sprites_flush();
#endif
		step_running = 1;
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
		pad_press = hold & ~pad_hold;
		pad_hold = hold;
		player_timer++;
		player_step();
		cam_refresh();                          /* the global object's RefreshCameras, after the player */
		level_move(cam.pos_x, GG_CAMERA_Y(cam.pos_y));
		sprites_prepare();
#else
		keys = SMS_getKeysStatus();
		level_scroll((keys & PORT_A_KEY_RIGHT ? 8 : 0) - (keys & PORT_A_KEY_LEFT ? 8 : 0),
		             (keys & PORT_A_KEY_DOWN ? 8 : 0) - (keys & PORT_A_KEY_UP ? 8 : 0));
#endif
		steps++;
		step_running = 0;
	}
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER(0, 2, 2026, 12, 10, "cheviman", "spa-gg", "Sonic Pocket Adventure for the Game Gear");
