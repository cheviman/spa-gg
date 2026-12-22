/* spa-gg: what the objects do to the player, from spa's player.c: out of player.c, whose bank is full (tools/build.py's
   BOSS_BANKED) */
#include "player.h"
#include "collision.h"
#include "camera.h"
#include "anim.h"

#define ST_WALKING 0x399EE5UL
#define ST_CLEAR_IDLE 0x39AA11UL        /* (Death_Wait's) */
#define BOX_STAND 0x39939EUL
#define ST_ROLLING 0x399F3BUL
#define ST_SPRING_JUMP 0x39A98AUL
#define ST_CSCREW_RIGHT 0x39A18EUL
#define ST_CSCREW_LEFT 0x39A23FUL

static int16_t magnitude(int16_t value)
{
	return value < 0 ? -value : value;
}

/* DoSpring: SpringPtrTbl's directions: 0 to the right, 1 up and right, 2 up, 3 up and left, 4 to the left, 6 down */
uint8_t player_spring(uint8_t dir, uint8_t red) __banked
{
	const int16_t speed = red ? 0xF00 : 0xD00, slanted = red ? 0xA9B : 0x931;

	switch (dir)
	{
	case 0:
	case 4:
		if (player.flags & 2)
			return 0;
		player.spr_flags = dir ? player.spr_flags | 0x80 : player.spr_flags & 0x7F;
		player.angle = 0;
		player.ctrl_lock_tmr = 7;
		player.state = player.flags & 4 ? ST_ROLLING : ST_WALKING;
		player.gnd_speed = player.flags & 4 ? 0xF00 : 0xD00;
		return 1;
	case 2:
		if (!(player.flags & 2) || player.speed_y >= 0)
			return 0;
		player.speed_y = speed;
		break;
	case 6:
		if (player.speed_y < 0)
			return 0;
		player.speed_y = -speed;
		break;
	default:
		player.spr_flags = dir == 3 ? player.spr_flags | 0x80 : player.spr_flags & 0x7F;
		player.speed_x = dir == 3 ? -slanted : slanted;
		player.speed_y = slanted;
		break;
	}
	player.state = ST_SPRING_JUMP;
	return 1;
}

void player_corkscrew(int16_t x, int16_t y) __banked
{
	if (death_mode || (player.flags & 2) || (uint16_t)magnitude(player.speed_x) < 0x700)
		return;
	player.state = player.speed_x < 0 ? ST_CSCREW_LEFT : ST_CSCREW_RIGHT;
	player.lvl_data = (uint16_t)x | (uint32_t)(uint16_t)y << 16;
	player.coll_plane = 0;
}

void player_corkscrew_end(void) __banked
{
	if (death_mode)
		return;
	player.state = player.flags & 4 ? ST_ROLLING : ST_WALKING;
	player.gnd_speed = magnitude(player.speed_x);
}


/* Plr_ActClear, once he is on the ground (Game_ClearPose): he stands, turned to the screen's middle; his state is then
   Plr_ActClrIdle's, which only draws him, as the death's wait */
uint8_t player_clear_pose(void) __banked
{
	if (player.flags & 2 || (uint16_t)player.state == (uint16_t)ST_PATH_MOVING)
		return 0;
	if (player.body_box != BOX_STAND)           /* Plr_HBox_Unroll */
	{
		player.body_box = BOX_STAND;
		player.atk_box = 0;
		player.radius_x = 7;
		player.radius_y = 0x0D;
		player.y += 3;
		player.flags &= ~4;
	}
	set_ani_script(cur_player_chr ? ANI_CLEAR_TAILS : ANI_CLEAR);
	player.spr_flags &= 0x7F;
	if (player.x - cam.pos_x > 0x50)
		player.spr_flags |= 0x80;
	player.state = ST_CLEAR_IDLE;
	return 1;
}
