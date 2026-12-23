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
#define ST_FLOATING 0x39AAF7UL
#define ST_LEAVE_GROUND 0x39AAC6UL
#define ST_CSCREW_RIGHT 0x39A18EUL
#define ST_CSCREW_LEFT 0x39A23FUL

/* The value without its sign (player.c's own is in another bank) */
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

/* PlrSpeedBoost */
void player_boost(uint8_t to_left) __banked
{
	if (death_mode || (player.flags & 2))
		return;
	if (!player.gnd_speed)
		player.state = ST_WALKING;
	player.ctrl_lock_tmr = 7;
	player.angle = 0;
	player.gnd_speed = 0xF00;
	player.spr_flags = to_left ? player.spr_flags | 0x80 : player.spr_flags & 0x7F;
}

/* Plr_CScrewStart: on the ground at 7 pixels a step or more he goes round the corkscrew; (x, y) is its object's place, which lvl_data
   keeps for player.c's cscrew_height */
void player_corkscrew(int16_t x, int16_t y) __banked
{
	if (death_mode || (player.flags & 2) || (uint16_t)magnitude(player.speed_x) < 0x700)
		return;
	player.state = player.speed_x < 0 ? ST_CSCREW_LEFT : ST_CSCREW_RIGHT;
	player.lvl_data = (uint16_t)x | (uint32_t)(uint16_t)y << 16;
	player.coll_plane = 0;
}

/* Past the corkscrew's object without going round it, or out of it: he walks or rolls on at the speed he has in X */
void player_corkscrew_end(void) __banked
{
	if (death_mode)
		return;
	player.state = player.flags & 4 ? ST_ROLLING : ST_WALKING;
	player.gnd_speed = magnitude(player.speed_x);
}


/* The standing box and radius, if he has not got them: his middle goes up 3 pixels, what the radius grows (player.c's hbox_unroll) */
static void unroll(void)                        /* Plr_HBox_Unroll */
{
	if (player.body_box == BOX_STAND)
		return;
	player.body_box = BOX_STAND;
	player.atk_box = 0;
	player.radius_x = 7;
	player.radius_y = 0x0D;
	player.y += 3;
	player.flags &= ~4;
}

/* Plr_SpringJump2, Plr_SpringJump3 (again 1: it goes on turning): into the air at a speed, turning */
void player_launch(int16_t speed_x, int16_t speed_y, uint8_t again) __banked
{
	if (death_mode)
		return;
	player.speed_x = speed_x;
	player.speed_y = speed_y;
	if (!again)
		set_ani_script(ANI_SPRING2);
	else if (player.action != 0x0C)
		set_ani_script(ANI_SPRING3);
	unroll();
	player.flags = (player.flags | 2) & 0x7F;   /* Plr_SetInAir */
	player.stand_obj = 0;
	player.state = ST_FLOATING;
}

/* He stands as an object holds him, in a script: his state only draws him until the object moves him on (Plr_PlnStand,
   Plr_BoosterGrab...) */
void player_hold(uint32_t script) __banked
{
	unroll();
	if (script)
		set_ani_script(script);
	player.flags &= ~2;
	player.stand_obj = 0;
	player.state = ST_CLEAR_IDLE;
}

/* the end of PathMove_Delay and of Plr_PathMoving */
void player_let_go(uint8_t rolled) __banked
{
	player.spr_flags = (int8_t)(player.angle + 0x40) < 0 ? player.spr_flags | 0x80 : player.spr_flags & 0x7F;
	player.angle = 0;
	player.speed_y = 0;
	player.speed_x = player.gnd_speed = rolled ? 0x800 : 0;
	player.ani_speed = 0x100;
	player.ani_script |= 0xFFFF;
	player.state = ST_LEAVE_GROUND;
	if (!rolled)
		unroll();
	else if (player.body_box != BOX_ROLL)       /* Plr_HBox_Roll */
	{
		player.body_box = player.atk_box = BOX_ROLL;
		player.flags |= 4;
		player.radius_y = 0x0A;
		player.y -= 3;
	}
}

/* Plr_ActClear, once he is on the ground (Game_ClearPose): he stands, turned to the screen's middle; his state is then
   Plr_ActClrIdle's, which only draws him, as the death's wait */
uint8_t player_clear_pose(void) __banked
{
	if (player.flags & 2 || (uint16_t)player.state == (uint16_t)ST_PATH_MOVING)
		return 0;
	unroll();
	set_ani_script(cur_player_chr ? ANI_CLEAR_TAILS : ANI_CLEAR);
	player.spr_flags &= 0x7F;
	if (player.x - cam.pos_x > 0x50)
		player.spr_flags |= 0x80;
	player.state = ST_CLEAR_IDLE;
	return 1;
}
