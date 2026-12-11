/* spa-gg: the port's side of tools/host/dual.c (src/player.c and camera.c through their own headers, apart from
   spa's) */
#include <string.h>
#include "player.h"
#include "collision.h"
#include "camera.h"
#include "anim.h"

extern uint8_t player_timer;
extern int16_t water_level;

/* the act's water level (spa's curWaterLevel) */
void port_water(int16_t level)
{
	water_level = level;
}

/* the next step's pad and GlobalTimerLo */
void port_input(uint8_t hold, uint8_t press, uint8_t timer)
{
	pad_hold = hold;
	pad_press = press;
	player_timer = timer;
}

/* the record and the camera from spa's work RAM (4000-6FFF) */
void port_load(const uint8_t *ram, uint8_t hold, uint8_t press, uint8_t timer)
{
	static int started;
	if (!started)
	{
		coll_start();
		started = 1;
	}
	memcpy(&player, ram + 0x2708, sizeof player);
	cam_load(ram + (0x506C - 0x4000), ram + (0x67A4 - 0x4000));
	port_input(hold, press, timer);
}

void port_step(void)
{
	player_step();
}

void port_refresh(void)
{
	cam_refresh();
}

/* the camera's values dual.c compares, by number: PlrScrPosX, PlrScrPosY, plane 2's SpeedX and SpeedY,
   PlrPlane2PosX, PlrPlane2PosY, Plane2_PosX, Plane2_PosY, PlrScreenPosX1 */
uint16_t port_camera(int which)
{
	switch (which)
	{
	case 0: return (uint16_t)plr_scr_x;
	case 1: return (uint16_t)plr_scr_y;
	case 2: return (uint16_t)cam.speed_x;
	case 3: return (uint16_t)cam.speed_y;
	case 4: return (uint16_t)plr_plane2_x;
	case 5: return (uint16_t)plr_plane2_y;
	case 6: return (uint16_t)cam.pos_x;
	case 7: return (uint16_t)cam.pos_y;
	default: return (uint16_t)plr_screen_x1;
	}
}

/* the port's frames of the step (anim.c's anim_draws): the count, and the i-th's fid, flips and place */
int port_draw(int i, int *fid, int *flip, int *x, int *y)
{
	if (i < anim_draw_count)
	{
		*fid = anim_draws[i].fid;
		*flip = anim_draws[i].flip;
		*x = anim_draws[i].x;
		*y = anim_draws[i].y;
	}
	return anim_draw_count;
}

const uint8_t *port_record(void)
{
	return (const uint8_t *)&player;
}

int port_has_state(uint32_t state)
{
	static const uint32_t ported[] = {
		0x399EE5u, 0x399EF2u, 0x3999F7u, 0x399A2Bu,     /* Plr_Walking, Plr_WalkState, Plr_Stop, Plr_IdleState */
		0x39AA86u, 0x39AAEBu, 0x39AAF7u, 0x39AAC6u,     /* Plr_Jumping, Plr_JumpState, Plr_Floating, Plr_LeaveGround */
		0x399A99u, 0x399ABCu, 0x399AF3u, 0x399B19u,     /* Plr_LookUp, Plr_LookUpHold, Plr_LookDown, Plr_CrouchState */
		0x399B98u, 0x399BB7u, 0x399F3Bu, 0x399F48u,     /* Plr_Spindash, Plr_SpdshState, Plr_Rolling, Plr_RollState */
	};
	for (unsigned i = 0; i < sizeof ported / sizeof ported[0]; i++)
		if (state == ported[i])
			return 1;
	return 0;
}
