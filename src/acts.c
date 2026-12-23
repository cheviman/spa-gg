/* spa-gg: the acts in the ROM (acts.h) */
#define TARGET_GG
#include "SMSlib.h"
#include <string.h>
#include "acts.h"
#include "anim.h"
#include "camera.h"
#include "player.h"

Act act;
uint8_t act_number, act_bank;
unsigned int slot_first[256];

extern uint8_t player_timer;
extern int16_t water_level;

/* The act's own data into RAM: act and slot_first; with Tails, the objects' frames in his colours. Its first bank stays in slot 2 */
void act_load(uint8_t number)
{
	act_number = number;
	act_bank = act_banks[number];
	SMS_mapROMBank(act_bank);
	memcpy(&act, (const void *)ACT_AT, sizeof act);
	if (cur_player_chr)
	{
		act.object_bank = act.object_bank_tails;
		act.object_at = act.object_at_tails;
	}
	memcpy(slot_first, (const void *)SLOT_FIRST_AT, sizeof slot_first);
}

/* what spa has in its RAM in the reference's first dump of the act (tools/pack_acts.py's start_of) */
typedef struct
{
	uint8_t record[76], camera[22];
	int16_t scr_x, scr_y, screen_x1, screen_y1, plane2_x, plane2_y, water;
	uint8_t limit_enable, two_way_y, two_way_x, level, death, timer;
} Start;

/* After act_load: the player, his camera and his timer as in that dump; Tails with his own waiting animation */
void play_start(void)
{
	const Start *start = (const Start *)START_AT;
	SMS_mapROMBank(act_bank);
	memcpy(&player, start->record, sizeof player);
	memcpy(&cam, start->camera, sizeof cam);
	plr_scr_x = start->scr_x;
	plr_scr_y = start->scr_y;
	plr_screen_x1 = start->screen_x1;
	plr_screen_y1 = start->screen_y1;
	plr_plane2_x = start->plane2_x;
	plr_plane2_y = start->plane2_y;
	water_level = start->water;
	cam_limit_enable = start->limit_enable;
	cam_two_way_y = start->two_way_y;
	cam_two_way_x = start->two_way_x;
	cur_level = start->level;
	death_mode = start->death;
	player_timer = start->timer;
	if (cur_player_chr)
		set_ani_script(ANI_IDLE_TAILS);
}
