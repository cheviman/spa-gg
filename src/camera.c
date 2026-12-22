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
   3 pixels lower), kept in the limits; one way only, a move up is dropped while the player is not above its place */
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

/* CamFollowPlrX: screen_x and screen_y are the player's place on the screen (Plr_LockScrX's, which spa keeps in the
   record's X and Y); they move with the camera's move asked here, as spa's record does, so that the frame is drawn
   where the player will be once the camera has moved */
void cam_follow(int16_t *screen_x, int16_t *screen_y) __banked
{
	int16_t target, step, move_x, move_y, at;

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

/* RefreshPlaneCam for plane 2: the move asked, in 8.8, then the limits when they are on */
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

/* ---- the camera from spa's RAM ---- */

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
