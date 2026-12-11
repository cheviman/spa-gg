/* spa-gg: stage 2's ROM. The act's camera moves with the pad, 8 pixels a step (a debug mode), and the game steps
   every 2 VBLANKs as spa does (system.c's Gbl_FrameLoop and WaitSomeFrames): VRAM is sent at a step's VBLANK, then
   the step runs, with 2 frames for it; the next flush waits for the second VBLANK since this one. A step that takes
   longer waits for the next VBLANK (the game slows down; spa's WaitSomeFrames would go on at once, and the flush
   would come in the middle of a screen, where the VDP loses writes). It also reads the last of the 256 banks, so that a 4 MB ROM is proven to bank. */
#define TARGET_GG
#include "SMSlib.h"
#include "level.h"
#include "player.h"
#include "collision.h"
#include "camera.h"

volatile unsigned char steps;
volatile unsigned char vblanks;             /* counted by the frame interrupt */
volatile unsigned char bank_check;          /* the first byte of bank 255, read through the mapper: 's' */

extern const unsigned char last_bank_mark[];

#ifdef TEST
/* tools/make_test.py's (a stretch of the reference) or tools/make_chain_test.py's (the dual check's fuzz chains):
   the player's record at each chain's start, then each step's pad, spa's camera X and GlobalTimerLo;
   tools/compare_steps.py compares test_shot_steps and test_shot with the reference's */
extern const unsigned char test_chains;
extern const unsigned int test_chain_start[];
extern const unsigned char test_record[][76];
extern const unsigned char test_pad[][2];
extern const short test_camera_x[];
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

/* The player as a box of 8x8 sprites of one tile (VRAM's 384, the sprites' 128: stage 4 brings Sonic's frames), its
   RadiusY above and below its Y and 8 pixels each side of its X; the SAT is written in VBLANK */
__sfr __at 0xBF vdp_control;
__sfr __at 0xBE vdp_data;
static unsigned char box_y[9], box_xn[16], box_count;

static void player_box(void)
{
	int x = player.x - cam.pos_x, top = cam.pos_y + 0x97 - player.y - 4 - player.radius_y;
	unsigned char rows = (unsigned char)((player.radius_y * 2 + 7) >> 3), r, c;
	box_count = 0;
	for (r = 0; r < rows && r < 4; r++)
		for (c = 0; c < 2; c++)
		{
			int sx = x - 8 + c * 8, sy = top + r * 8;
			if (sx < -7 || sx >= 160 || sy < -7 || sy >= 144)
				continue;
			box_y[box_count] = (unsigned char)(24 + sy - 1);
			box_xn[box_count * 2] = (unsigned char)(48 + sx);
			box_xn[box_count * 2 + 1] = 128;
			box_count++;
		}
	box_y[box_count] = 0xD0;
}

static void sprites_flush(void)
{
	unsigned char i;
	vdp_control = 0x00;
	vdp_control = 0x3F | 0x40;
	for (i = 0; i <= box_count; i++)
		vdp_data = box_y[i];
	vdp_control = 0x80;
	vdp_control = 0x3F | 0x40;
	for (i = 0; i < box_count * 2; i++)
		vdp_data = box_xn[i];
}
#endif

#ifdef CAMPATH
#include "campath.h"
unsigned int campath_step;                      /* the path's steps made (tools/make_campath.py) */
#endif

volatile unsigned char step_running;            /* the step has not ended */
volatile unsigned char flushed;                 /* vblanks at the last flush */

/* The frame interrupt sends tiles in every VBLANK but the one the main loop flushes in (the second since the last
   flush, once the step has ended): the middle one, and those a step that overruns runs through */
static void count_vblank(void)
{
	vblanks++;
	if (step_running || (unsigned char)(vblanks - flushed) < 2)
		level_flush_isr();
}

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
#elif defined(PLAY)
	play_start();
	level_start(cam.pos_x, GG_CAMERA_Y(cam.pos_y));
	SMS_VRAMmemset(384 * 32, 0xFF, 32);         /* the box's tile: colour 15 */
	player_box();
#else
	level_start(START_X, START_Y);              /* tools/build.py --start */
#endif
	coll_start();
	SMS_setFrameInterruptHandler(count_vblank);
	SMS_displayOn();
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
				test_chain++;
			}
			pad_hold = test_pad[test_step][0];
			pad_press = test_pad[test_step][1];
			cam.pos_x = test_camera_x[test_step];
			player_timer = test_timer[test_step];
			player_step();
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
		player_box();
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
