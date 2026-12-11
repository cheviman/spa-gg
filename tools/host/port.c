/* spa-gg: the port's side of tools/host/dual.c (src/player.c through its own header, apart from spa's) */
#include <string.h>
#include "player.h"
#include "collision.h"

extern uint8_t player_timer;
extern int16_t spa_camera_x;
extern int16_t water_level;

/* the act's water level (spa's curWaterLevel) */
void port_water(int16_t level)
{
	water_level = level;
}

/* the next step's pad, GlobalTimerLo and spa's camera X */
void port_input(uint8_t hold, uint8_t press, uint8_t timer, int16_t camera_x)
{
	spa_camera_x = camera_x;
	pad_hold = hold;
	pad_press = press;
	player_timer = timer;
}

void port_load(const uint8_t *record, uint8_t hold, uint8_t press, uint8_t timer, int16_t camera_x)
{
	static int started;
	if (!started)
	{
		coll_start();
		started = 1;
	}
	memcpy(&player, record, sizeof player);
	port_input(hold, press, timer, camera_x);
}

void port_step(void)
{
	player_step();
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
