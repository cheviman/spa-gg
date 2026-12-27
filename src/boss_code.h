/* spa-gg: what the zones' bosses share, but the first one's (boss.c): each zone_*.c with a boss includes it after
   object_code.h and has its own copy. The boss is an Object (type BOSS), and so are its parts (types from ZONE_MADE);
   its variables are a struct at the start of zone_ram, these at its end. */
#include "boss.h"
#include "game.h"
#include "goal.h"

typedef struct
{
	int16_t was_min_x, was_max_x, was_screen_y;     /* the act's, back at the end */
	int16_t left, right;            /* the camera's limits in the arena: the fight may change them */
	uint8_t hits, invulnerable;
} BossKeep;
#define keep ((BossKeep *)(zone_ram + ZONE_RAM - sizeof(BossKeep)))

#define BOSS_BOOM 0xBF              /* an explosion's type: the zone's switch calls boss_boom_step */

/* the trigger (Obj12) was touched: the camera goes to the arena (left to right), the boss's song, hits (6 or 8) */
static void boss_begin(int16_t left, int16_t right)
{
	boss_on = 2;
	goal_state = 0;
	keep->was_min_x = cam.min_x;
	keep->was_max_x = cam.max_x;
	keep->was_screen_y = plr_screen_y1;
	keep->left = left;
	keep->right = right;
	keep->hits = option_easy ? 6 : 8;
	keep->invulnerable = 0;
	sound_fast = 0;
	sound_song = 0x3E;
}

/* each step, first: the limits come to the arena's 4 pixels a step; the time it cannot be hit */
static void boss_limits(void)
{
	cam.min_x = cam.pos_x + 4 < keep->left ? cam.pos_x + 4 : keep->left;
	cam.max_x = cam.pos_x - 4 > keep->right ? cam.pos_x - 4 : keep->right;
	if (keep->invulnerable)
		keep->invulnerable--;
}

/* BossPalFlash: while it cannot be hit its black is white every other step. Its frame for the step: its own or the one hit; the other
   stays in VRAM, or comes to it (until it has, sprites_draw shows the last one) */
static uint16_t boss_flash(uint16_t frame, uint16_t hit, uint8_t flip)
{
	uint16_t other = hit;
	if (!keep->invulnerable)
		return frame;
	if (keep->invulnerable & 1)
	{
		other = frame;
		frame = hit;
	}
	sprites_keep(other * 4 + flip);
	return frame;
}

/* the player's attack on its box: 1, a hit; 2, the last one (the score is in; spa's sound for it is the caller's) */
static uint8_t boss_hit(Object *o, const Box *box)
{
	if (keep->invulnerable || death_mode || !ATTACKED(o, box))
		return 0;
	player.flags |= 8;                          /* PlrSetRebound */
	keep->invulnerable = 0x1E;
	if (!--keep->hits)
	{
		game_score(4, 1);
		return 2;
	}
	OBJECT_SOUND(0x8B);
	return 1;
}

/* an explosion around the point (BossExplodeLd): every fourth step while it is beaten */
static void boss_boom(int16_t x, int16_t y)
{
	Object *o = make(BOSS_BOOM, x + (object_random() & 0x1F) - 0x10, y + (object_random() & 0x1F) - 0x10);
	if (o && !(object_random() & 0x22))
		OBJECT_SOUND(0x8A);
}

/* a step of an explosion: its 4 frames, two steps each */
static void boss_boom_step(Object *o)
{
	if (o->ani == 8)
		o->type = 0;
	else
		show(o, FRAME_BossBoom_0 + (o->ani++ >> 1));
}

/* Each step, last of all: the lost rings, after the boss's own sprites. A body has 26 or more of the SAT's 64, and the rings the
   common objects' step shows, before it, left it without its lower half. (Without the call they are shown there, as always) */
static void boss_rings(void)
{
	const uint8_t *type = &objects[0].type;
	Object *o;
	uint8_t n;
	for (n = OBJECTS; n; n--, type += sizeof(Object))
		if (*type == LOST_RING)
		{
			o = (Object *)type;
			o->b |= 0x80;                       /* (lost_ring's b: only its low bits count) */
			if (o->ani & 1 && sat_count < 64)
				show(o, FRAME_LostRing_f0 + (o->ani >> 2 & 3));
		}
}

/* it is gone (BossFreeCamera): the act's limits and song again. The camera does not go back up; to the left it does, but where the zone's
   own end says it does not (Boss1_EndCamX): in Cosmic Casino the way on is a hole in the arena's middle */
static void boss_end(void)
{
	boss_on = 0;
	cam.min_x = keep->was_min_x;
	cam.max_x = keep->was_max_x;
	plr_screen_y1 = keep->was_screen_y;
	cam_two_way_y = 0;
	game_song_back();
}

/* SetPlrRunRight: the player, held, starts to run to the right by himself, from a standstill */
static void boss_run_right(void)
{
	player.spr_flags &= 0x7F;
	player.ani_script |= 0xFFFF;
	player.gnd_speed = 0;
}

/* Plr_ScnRunRight: a step of his run, until he is out of the picture; the screen's side does not stop him */
static void boss_runs_right(void)
{
	uint16_t part;
	player.signal = 0;
	if (player.x >= cam.pos_x + 0xB8)
		return;
	player.gnd_speed += 0x20;
	player.speed_x = player.gnd_speed;
	part = player.x_frac + (uint8_t)player.gnd_speed;
	player.x_frac = (uint8_t)part;
	player.x += (player.gnd_speed >> 8) + (uint8_t)(part >> 8);
}
