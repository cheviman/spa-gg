/* spa-gg: Aquatic Relix's own objects, ported from spa's zone_aquatic_relix.c, badniks.c and objects_common.c (the names in the
   comments are spa's). zone_aquatic_relix() is their step: objects.c's calls it after the common objects'. This zone is the one with
   water, so its step also has what spa's player_status.c, hud.c and sound.c do with it: the splash, the player's air, the drowning. */
#include "object_code.h"
#include <string.h>
#define TARGET_GG
#include "SMSlib.h"
#include "anim.h"
#include "boss.h"
#include "game.h"
#include "zone_aquatic_relix.h"
#include "frames_aquatic_relix.h"

enum
{
	GROUNDER = 0x39, CHOP_CHOP, WHISP, SPOUT, CIRCLE, SWING, PILLAR, LAUNCHER, GROUNDER_WALL, FALLING, BLOCK, SPRING_BOARD,
	PLATFORM, PLATFORM_X, WET_PLATFORM, WET_PLATFORM_X, CRUMBLING,
	CIRCLE_PART = ZONE_MADE, BRICKS, ARROW, BUBBLE, SPLASH
};

/* the zone's own, over zone_ram (0 as an act starts) */
typedef struct
{
	uint8_t swing;                  /* LvlCycle1: the swinging platforms' step, of 116 */
	int8_t swing_angle;             /* and where it has them */
	int16_t air;                    /* the steps under water: 900 of air (remAirFrames is what is left) */
	uint8_t second, second_left;    /* the number shown over him, and the steps until the next one */
	uint8_t held;                   /* its sprite's place */
	uint8_t jingle;                 /* 0; 1 it plays; else, he has air again: the steps and one until the act's song is back */
	uint8_t breath;                 /* the steps he still stops for a bubble */
	uint8_t drowning;
	uint8_t wet;                    /* line 1 has his colours under water */
	uint8_t splash;                 /* the splash's frame that is kept in VRAM, by turns */
} Zone;
#define zone (*(Zone *)zone_ram)

#define AIR 900                     /* 384h, 30 seconds */
#define AIR_LOW 541                 /* 167h left: the jingle and the numbers, 5 to 0 */
#define JINGLE 0x2E

extern int16_t water_level;

/* ---- what they do to the player ---- */

#define ST_LEAVE_GROUND 0x39AAC6UL
#define ST_FLOATING 0x39AAF7UL
#define ST_STILL 0x39AA11UL         /* Death_Wait's: only drawn, with its script and the frame checks */
#define ANI_BUBBLE 0x39895CUL       /* PlrAni_Bubble, PlrAni_Drown, PlrAni_Spring2 */
#define ANI_DROWN 0x398956UL
#define ANI_SPRING2 0x398A85UL
#define BOX_STAND 0x39939EUL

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

/* Obj3C_Breathe, GetAirBubble: he stops for the 12 steps of his breath's script */
static void breathe(void)
{
	unroll();
	OBJECT_SOUND(0x9F);
	set_ani_script(ANI_BUBBLE);
	player.state = ST_STILL;
	zone.breath = 13;
	zone.air = -12;
}

/* GetPlrPalette: his six colours under water and out of it, which the objects have too. All 32 are sent, as the tally does, in a
   VBLANK of their own */
static void wet_colours(uint8_t wet)
{
	static const uint16_t colours[2][6] = { { 0xFFF, 0xF69, 0x900, 0xBCF, 0x94F, 0x980 }, { 0xFFF, 0x95F, 0x900, 0x94F, 0xFAD, 0xF69 } };

	if (wet == zone.wet || level_text_on)
		return;
	zone.wet = wet;
	SMS_saveROMBank();
	SMS_mapROMBank(act_bank);
	memcpy(level_text_colours, (const void *)PALETTE_AT, 32);
	memcpy(level_text_colours + 16, (const void *)(cur_player_chr ? PALETTE_TAILS_AT : PALETTE_AT + 32), 32);
	SMS_restoreROMBank();
	if (wet)
		memcpy(level_text_colours + 26, colours[cur_player_chr >> 2], 12);
	level_text_count = 0;
	level_text_colours_on = 1;
	level_text_on = 1;
}

/* CheckWater's splash, Plr_BubbleWait, DoAirInWater, DoDrownJingle and Death_Drown. (CheckWater's halved speeds are player.c's.) */
static void water(void)
{
	const int16_t under = water_level - 8 - player.y;
	uint8_t near = (uint16_t)(under + 48) < 96;

	if (act_cleared < 2 && !death_mode)         /* (the tally has its own) */
		wet_colours(under >= 0);
	if (near && !death_mode)
	{
		if ((under ^ (water_level - 8 - (int16_t)player.prev_y)) < 0)
		{
			OBJECT_SOUND(0xA0);
			make(SPLASH, player.x, water_level);
		}
		else if (player.flags & 2)              /* its frames are brought before it is there: each is shown two steps */
		{
			if (++zone.splash >= 5)
				zone.splash = 0;
			sprites_keep((FRAME_WaterSplash_f0 + zone.splash) * 4);
		}
	}
	if (zone.breath && !--zone.breath && !death_mode && (uint16_t)player.state == (uint16_t)ST_STILL)
	{
		player.ani_script |= 0xFFFF;
		player.speed_x = player.speed_y = 0;
		player.state = ST_LEAVE_GROUND;
	}
	if (zone.drowning)                          /* Death_DrownSink */
	{
		if (player.y > cam.pos_y - 64)
		{
			if (player.speed_y > -0x780)
				player.speed_y -= 0x40;
			player.y += player.speed_y >> 8;
			if ((uint8_t)(player.y_frac += (uint8_t)player.speed_y) < (uint8_t)player.speed_y)
				player.y++;
		}
		return;
	}
	if (death_mode || act_cleared)
		return;
	if (water_level < player.y)
		zone.air = 0;
	else
		zone.air++;
	if (zone.air < AIR_LOW)
	{
		if (zone.jingle == 1)
		{
			if (under >= 0)
			{
				sound_song = SOUND_NO_SONG;     /* DrownJingle_Chk: silence, then the song */
				zone.jingle = 21;
			}
			else
				zone.jingle = 2;
		}
		if (zone.jingle && !(--zone.jingle - 1))
		{
			zone.jingle = 0;
			if (boss_on)
				sound_song = 0x29;              /* (Knuckles's) */
			else
				game_song_back();
		}
		return;
	}
	if (zone.air == AIR_LOW)
	{
		zone.jingle = 1;
		zone.second = 6;
		zone.second_left = 1;
		zone.held = SPRITE_NONE;
		sound_song = JINGLE;
	}
	else if (sound_song)                        /* PlayInvincMusic, RestoreBGM: no other song meanwhile */
		sound_song = 0;
	if (!--zone.second_left)
	{
		zone.second_left = 60;
		zone.second--;
	}
	if (zone.air >= AIR)
	{
		player_kill();
		set_ani_script(ANI_DROWN);
		player.state = ST_STILL;
		player.speed_x = player.speed_y = 0;
		player.spr_flags = 0x18;
		zone.drowning = 1;
		return;
	}
	sprites_draw((FRAME_AirLeft_0 + zone.second) * 4, player.x - cam.pos_x, cam.pos_y + 0x97 - 0x18 - player.y, &zone.held);
}

/* the player's crossing of the surface: its 5 frames, two steps each */
static void splash(Object *o)
{
	if (o->ani == 10)
		remove(o);
	else
	{
		show(o, FRAME_WaterSplash_f0 + (o->ani >> 1));
		o->ani++;
	}
}

/* ---- the badniks ---- */

static const Box grounder_box = { -6, 1, 14, 22 }, chop_box = { -12, -8, 24, 16 }, whisp_box = { -12, -7, 24, 14 },
                 arrow_box = { -7, 2, 14, 5 };

/* Obj39_Init: a: how far it walks from its start (home); b: it is one of the water's */
static void grounder_start(Object *o, uint8_t right)
{
	o->home = o->x;
	o->a = ARG(o, 1);
	o->ani = 0;
	o->timer = 0;
	o->speed_x = right ? 0x150 : -0x150;
	o->flip = right ? 0x80 : 0;
}

/* Obj39_Walk: from its start to a side, a turn of 30 steps in its place, back and to the other; timer: TurnTmr */
static void grounder(Object *o)
{
	const uint8_t far = is_far(o);
	int16_t d;

	if (o->timer)
	{
		if (!--o->timer)
			o->flip = o->speed_x < 0 ? 0 : 0x80;
	}
	else
	{
		d = o->home - o->x;
		if (d < 0)
			d = -d;
		if (d >= o->a)
		{
			o->timer = 0x1E;
			o->speed_x = -o->speed_x;
		}
		move_x(o);
		if (far ? !o->ani : o->ani & 1)         /* Obj_PutOnFloor, each step in spa: its two probes are ~4,000 cycles */
		{
			coll_chk4(o->x + 8, o->y - 7, 1, 0x10);
			d = coll_push;
			coll_chk4(o->x - 6, o->y - 7, 1, 0x10);
			if (coll_push > d)
				d = coll_push;
			o->y += d - 8;
		}
	}
	if (++o->ani == 8)
		o->ani = 0;
	if (far || badnik_hits(o, &grounder_box, &grounder_box))
		return;
	show(o, (o->b ? FRAME_WaterGrounder_f0 : FRAME_Grounder_f0) + (o->ani >> 2));
}

/* two of the wall's bricks, one object, thrown up at a speed */
static void bricks_of(Object *o, int16_t dx, int16_t dy, int16_t speed)
{
	Object *made = make(BRICKS, o->x + dx, o->y + dy);
	if (made)
	{
		made->timer = 0x0F;
		made->speed_y = speed;
	}
}

/* Obj41_Bricks: they fall, two pixels more apart at each side each step (a), for 15 steps */
static void bricks(Object *o)
{
	const int16_t x = o->x;
	if (!--o->timer)
	{
		remove(o);
		return;
	}
	o->a += 2;
	o->speed_y -= 0x80;
	move_y(o);
	o->x = x + o->a;
	show_at(o, FRAME_Brick, -8, &o->held);
	o->x = x - 8 - o->a;
	show_at(o, FRAME_Brick, 0, &o->held2);
	o->x = x;
}

/* Obj41_WaitPlr: a Grounder behind bricks, until the player is near and it is on the screen */
static void grounder_wall(Object *o)
{
	if (is_far(o))
		return;
	if ((uint16_t)(player.x - o->x + 0x50) > 0xA0 || (uint16_t)(o->x - cam.pos_x) >= 0xA0 || (uint16_t)(o->y - cam.pos_y) >= 0x98)
	{
		show(o, FRAME_GrounderWall);
		return;
	}
	OBJECT_SOUND(0x8F);
	bricks_of(o, 8, 8, 0x500);
	bricks_of(o, -8, 0, 0x100);
	o->type = GROUNDER;
	o->b = ARG(o, 4);
	grounder_start(o, player.x >= o->x);
}

/* Obj3A: state 0 swims, 1 stops, 2 has turned, 3 goes straight to where he was; a: SwimTime */
static void chop_chop(Object *o)
{
	uint16_t d;

	if (o->state == 3)
	{
		move_x(o);
		move_y(o);
		if (is_far(o))                          /* (it comes back with its cell) */
		{
			remove(o);
			return;
		}
		if (badnik_hits(o, &chop_box, &chop_box))
			return;
		show(o, FRAME_ChopChop_f0 + !three_and_three(o));
		return;
	}
	if (!o->state)
	{
		if ((uint16_t)(player.y - o->y + 0x10) < 0x20)         /* ChkPlrInFront */
		{
			d = o->flip ? player.x - o->x : o->x - player.x;
			if (d < 0x78)
			{
				coll_sine(coll_atan(player.x - o->x, player.y - o->y), 0x400, &o->speed_x, &o->speed_y);
				o->state = 3;
				o->ani = 5;
				return;
			}
		}
		move_x(o);
	}
	if (!--o->timer)
	{
		o->timer = 4;
		if (o->state == 1)
		{
			o->speed_x = -o->speed_x;
			o->flip ^= 0x80;
		}
		else if (o->state)
			o->timer = o->a;
		if (++o->state == 3)
			o->state = 0;
	}
	if (is_far(o) || badnik_hits(o, &chop_box, &chop_box))
		return;
	show(o, FRAME_ChopChop_f0);
}

/* Obj3B_Aim: a swoop begins, for 45 steps, 59 degrees off the player's way */
static void whisp_aim(Object *o)
{
	const uint8_t angle = coll_atan(player.x - o->x, player.y - o->y);
	o->last_x = 0x400;
	o->b = angle & 0x40 ? angle - 0x2A : angle + 0x2A;
	o->timer = 0x2D;
	o->state = 1;
}

/* Obj3B: state 0 waits, 1 swoops, 2 rests, 3 goes for good; a: SwoopsLeft, b: its angle, c: the player's, last_x: SwoopSpd. In a swoop it
   turns toward the player, faster while it goes his way */
static void whisp(Object *o)
{
	if (is_far(o))
	{
		if (o->state == 3)
			remove(o);
		if (!o->state || o->state == 3)
			return;
	}
	if (o->state < 2)
		o->flip = o->x <= player.x ? 0x80 : 0;
	switch (o->state)
	{
	case 0:
		if ((uint16_t)(player.x - o->x + 0x78) < 0xF0 && (uint16_t)(player.y - o->y + 0x50) < 0xA0)
			whisp_aim(o);
		break;
	case 1:
		if (o->timer & 1)                       /* (each step in spa: the division is ~4,000 cycles) */
			o->c = coll_atan(player.x - o->x, player.y - o->y);
		o->b += (int8_t)(o->b - o->c) >= 0 ? -4 : 4;
		if ((uint8_t)(o->c - o->b + 0x40) < 0x80)
			o->last_x = o->last_x > 0x3A0 ? 0x400 : o->last_x + 0x60;
		else
			o->last_x = o->last_x < 0x160 ? 0x100 : o->last_x - 0x60;
		coll_sine(o->b, o->last_x, &o->speed_x, &o->speed_y);
		move_x(o);
		move_y(o);
		if (--o->timer)
			break;
		o->timer = 0x0A;
		o->state = 2;
		/* fallthrough */
	case 2:
		if (--o->timer)
			break;
		if (--o->a)
		{
			whisp_aim(o);
			break;
		}
		coll_sine(0x60, 0x400, &o->speed_x, &o->speed_y);
		o->flip = 0;
		o->state = 3;
		/* fallthrough */
	case 3:
		move_x(o);
		move_y(o);
		break;
	}
	o->ani ^= 1;
	if (!badnik_hits(o, &whisp_box, &whisp_box))
		show(o, FRAME_Obj3B_Loop_f0 + o->ani);
}

/* Obj40: in a column's face. Once the player has been near (state 1) and goes, it opens (2) and shoots to the right; ani: the
   steps of its animation */
static void launcher(Object *o)
{
	static const uint8_t opening[12] = { 0, 1, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1 };
	const uint8_t near = (uint16_t)(player.x - o->x + 0x27) < 0x4F;
	Object *made;

	if (is_far(o))
		return;
	if (o->state == 2)
	{
		if (o->ani == 12)                       /* Obj40_Reset */
			o->state = 0;
		else
		{
			if (o->ani == 3)
			{
				made = make(ARROW, o->x + 8, o->y);
				if (made)
				{
					made->speed_x = 0x500;
					made->timer = 0x3C;
				}
			}
			show(o, FRAME_ArrowLnch_f2 + opening[o->ani]);
			o->ani++;
			return;
		}
	}
	if (!o->state)
	{
		if (!near)
			return;
		o->state = 1;
		o->ani = 0;
	}
	else if (!near)
	{
		o->state = 2;
		o->ani = 1;
		show(o, FRAME_ArrowLnch_f2);
		return;
	}
	show(o, FRAME_ArrowLnch_f0 + three_and_three(o));
}

/* the launcher's: straight to the right for 60 steps, or until it is far off the screen */
static void arrow(Object *o)
{
	move_x(o);
	if (!--o->timer || is_far(o))
	{
		remove(o);
		return;
	}
	if (TOUCHED(o, &arrow_box))
		objects_hurt();
	show(o, FRAME_Arrow);
}

/* ---- the air bubbles ---- */

/* spa's distance: its sign is looked for in the low byte, so that 128 to 255 pixels to a side are near too */
static int16_t odd_distance(int16_t d)
{
	return (uint8_t)d & 0x80 ? -d : d;
}

/* Obj3C_Main: a: RestOrPopTmr, timer: NearTmr */
static void spout(Object *o)
{
	Object *made;

	if (o->a)
	{
		o->a--;
		o->timer = 0x5A;
	}
	else if (is_far(o))
		return;
	else if (odd_distance(player.y - o->y) > 0x28 || odd_distance(player.x - o->x) > 0x60)
		o->timer = 0x5A;
	else if (o->timer)
		o->timer--;
	else
	{
		made = make(BUBBLE, o->x, o->y);
		if (made)
		{
			made->home = o->x;
			made->speed_y = 0x80;
		}
		o->a = 0x96;
	}
	if (++o->ani == 16)
		o->ani = 0;
	show(o, FRAME_Bubble_f0 + (o->ani >> 3));
}

static const Box bubble_box = { -5, -7, 11, 2 };

/* Obj3C_Bubble: it grows in 48 steps (timer, ani) and goes up, 8 pixels to each side; state 1: breathed, 2: it bursts */
static void bubble(Object *o)
{
	static const int8_t sway[32] = { 0, 1, 3, 4, 5, 6, 7, 7, 8, 7, 7, 6, 5, 4, 3, 1, 0, -2, -4, -5, -6, -7, -8, -8,
	                                 -8, -8, -8, -7, -6, -5, -4, -2 };
	if (o->y > water_level || is_far(o))
	{
		remove(o);
		return;
	}
	if (o->state == 2)
	{
		if (!--o->timer)
			remove(o);
		show(o, FRAME_Bubble_pop);
		return;
	}
	if (o->state && !--o->c)
	{
		o->state = 2;
		o->timer = 3;
		return;
	}
	o->a += 2;
	o->x = o->home + sway[o->a >> 3];
	move_y(o);
	if (o->ani < 4)
	{
		show(o, FRAME_Bubble_f2 + o->ani);
		if (++o->timer == 12)
		{
			o->timer = 0;
			o->ani++;
		}
		return;
	}
	if (!o->state && TOUCHED(o, &bubble_box))
	{
		o->state = 1;
		o->c = 9;
		breathe();
		o->x = player.spr_flags & 0x80 ? player.x - 7 : player.x + 7;
		o->y = player.y + 4;
	}
	show(o, FRAME_Bubble_big);
}

/* ---- the platforms ---- */

static const Box plank_box = { -16, 0, 32, 8 }, platform_box = { -15, -23, 30, 24 }, falling_box = { -16, -8, 32, 32 },
                 block_box = { -8, -8, 16, 16 }, crumbling_box = { -11, 0, 24, 16 }, pillar_box = { -7, -7, 16, 72 },
                 pillar_top = { -5, 0, 12, 8 }, board_box = { -12, -10, 26, 20 };

/* a bead of a platform's chain (DrawPlatChain), so far from its centre (last_x, last_y) */
static void bead(Object *o, int16_t dx, int16_t dy)
{
	const int16_t x = o->last_x + dx - cam.pos_x, y = cam.pos_y + 0x97 - dy - o->last_y;
	if ((uint16_t)(x + 8) < 176 && (uint16_t)(y + 8) < 168)
		sprites_draw((o->d ? FRAME_ARLink_wet : FRAME_ARLink_dry) * 4, x, y, &o->held2);
}

/* a quarter of SineVals times the radius, 40h and 50h: all the circles have one of the two; and a third of up to 50h */
static const int8_t on_64[65] = { 0, 1, 3, 4, 6, 7, 9, 10, 12, 14, 15, 17, 18, 20, 21, 23, 24, 25, 27, 28, 30, 31, 32, 34, 35, 36, 38,
	39, 40, 41, 42, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 54, 55, 56, 57, 57, 58, 59, 59, 60, 60, 61, 61, 62, 62, 62, 63, 63, 63,
	63, 63, 63, 63, 64 };
static const int8_t on_80[65] = { 0, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 26, 28, 30, 32, 34, 35, 37, 39, 40, 42, 44, 45, 47,
	49, 50, 52, 53, 55, 56, 57, 59, 60, 61, 62, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 73, 74, 75, 75, 76, 76, 77, 77, 78, 78, 79, 79,
	79, 79, 79, 79, 80 };
static const int8_t thirds[81] = { 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5, 6, 6, 6, 7, 7, 7, 8, 8, 8, 9, 9, 9, 10, 10, 10,
	11, 11, 11, 12, 12, 12, 13, 13, 13, 14, 14, 14, 15, 15, 15, 16, 16, 16, 17, 17, 17, 18, 18, 18, 19, 19, 19, 20, 20, 20, 21, 21, 21,
	22, 22, 22, 23, 23, 23, 24, 24, 24, 25, 25, 25, 26, 26, 26 };

static int8_t bead_part;                        /* part's: the third of what it gives */

/* the angle's sine times the table's radius (on_64, on_80), and in bead_part a third of it */
static int8_t part(const int8_t *table, uint8_t angle)
{
	uint8_t at = angle & 0x3F;
	int8_t value;
	if (angle & 0x40)
		at = 0x40 - at;
	value = table[at];
	bead_part = thirds[(uint8_t)value];
	if (angle & 0x80)
	{
		bead_part = -bead_part;
		return -value;
	}
	return value;
}

/* CircPlat_Move: one of the three of a circle; last_x, last_y: its centre, a: Radius, b: its angle, c: TurnSpd, d: it is under
   water; the two made by the list's (Obj3D_Child) go when it does: home is it. (SetPlatOnCircle's sine is ~2,500 cycles) */
static void circle(Object *o)
{
	const int8_t *table;
	int16_t third_x, third_y;

	if (o->type == CIRCLE_PART && ((Object *)o->home)->type != CIRCLE)
	{
		remove(o);
		return;
	}
	o->b += o->c;
	if ((uint16_t)(o->last_x - far_x + 32) >= 352 || (uint16_t)(o->last_y - far_y + 32) >= 344)
		return;
	table = o->a == 0x40 ? on_64 : on_80;
	o->x = o->last_x + part(table, o->b + 0x40);
	third_x = bead_part;
	o->y = o->last_y + part(table, o->b);
	third_y = bead_part;
	if ((uint16_t)(o->last_y - cam.pos_y + 56) < 264)       /* (its beads are 53 pixels from the centre at most) */
	{
		bead(o, third_x, third_y);
		bead(o, third_x << 1, third_y << 1);
	}
	if (is_far(o))
		return;
	show(o, o->d ? FRAME_ARCircle_wet : FRAME_ARCircle_dry);
	solid(o, &plank_box, 1);
}

/* AR_StepSwing and Obj3E_Main's angle: half a turn in 58 steps and back, from Obj3E_Swing, a quarter */
static void swing_step(void)
{
	static const uint8_t swings[29] = { 64, 64, 63, 63, 63, 62, 61, 60, 59, 58, 56, 55, 53, 51, 49, 47, 45, 42, 40, 37, 34, 31, 27,
	                                    24, 20, 17, 13, 9, 4 };
	uint8_t step;
	int8_t angle;

	if (++zone.swing == 116)
		zone.swing = 0;
	step = zone.swing >= 58 ? zone.swing - 58 : zone.swing;
	angle = step == 29 ? 0 : step < 29 ? swings[step] : -swings[58 - step];
	zone.swing_angle = zone.swing >= 58 ? -angle : angle;
}

/* Obj3E_Main: a platform that hangs from (last_x, last_y) by a chain of three beads; a: its length. All of them have the zone's angle, or
   the opposite one with their argument 2. It is shown where the last step left it, and then moved */
static void swing(Object *o)
{
	int16_t dx, dy;
	const uint8_t angle = (ARG(o, 2) ? -zone.swing_angle : zone.swing_angle) - 0x40;

	if ((uint16_t)(o->last_x - far_x + 64) >= 416 || (uint16_t)(o->last_y - far_y + 32) >= 440)
		return;
	dx = (o->x - o->last_x) >> 2;
	dy = (o->y - o->last_y) >> 2;
	show(o, FRAME_ARCircle_dry);
	bead(o, dx, dy);
	bead(o, dx << 1, dy << 1);
	bead(o, dx * 3, dy * 3);
	coll_sine(angle, o->a, &dx, &dy);
	o->x = o->last_x + dx;
	o->y = o->last_y + dy;
	solid(o, &plank_box, 1);
}

/* Obj_PltfrmMain: up and down, or left and right, between two places, three steps still at each end */
static void platform(Object *o)
{
	const uint8_t range = ARG(o, 4), across = o->type == PLATFORM_X || o->type == WET_PLATFORM_X, wet = o->type >= WET_PLATFORM;
	const uint8_t far = is_far(o);
	const int16_t at = across ? o->x : o->y;

	if (!far)
		show(o, wet ? FRAME_ARPlatform_wet : FRAME_ARPlatform_dry);
	if (o->timer)
		o->timer--;
	else if (range && (at <= o->home - range || o->home + range <= at))
	{
		o->speed_x = -o->speed_x;
		o->speed_y = -o->speed_y;
		o->timer = 2;
	}
	if (!o->timer)
	{
		if (across)
			move_x(o);
		else
			move_y(o);
	}
	if (!far)
		solid(o, &platform_box, wet ? 0x0F : 1);
}

/* Obj27_Main: it sinks, ever faster, from when the player stands on it (state 1); past its range (its argument 1, by 8) he is not
   held any more; out of the screen's reach it is back in its place (state 2), for when that is out of the screen too */
static void falling(Object *o)
{
	if (o->state == 2)
	{
		if (is_far(o))
			o->state = 0;
		return;
	}
	if (o->state && o->speed_y > -0xF00)
		o->speed_y -= 0x40;
	if (player.stand_obj && stand_at == &o->x)
		o->state = 1;
	if (is_far(o))
	{
		if (o->state)
		{
			o->y = o->home;
			o->speed_y = 0;
			o->state = 2;
		}
		return;
	}
	show(o, FRAME_ARFalling);
	if (o->state)
	{
		move_y(o);
		if (ARG(o, 4) && land(o, 8))
			o->speed_y = 0;
	}
	if (ARG(o, 4))
		solid(o, &falling_box, 0x0F);
	else if ((int16_t)((ARG(o, 1) | ARG(o, 2) << 8) << 3) > o->home - o->y)
		solid(o, &falling_box, 1);
}

/* Obj43: a piece of a column: the player near, it shakes and falls. state 1: Triggered, 2: on the floor for good; timer: ShakeTmr,
   a: ShakeDone */
static void block(Object *o)
{
	if (o->timer)
	{
		o->timer--;
		if (!o->timer)
			o->a = 1;
		if (o->timer & 1)
			o->y += 2;
		else
			o->y -= 2;
	}
	else if (o->state < 2)
	{
		if (!o->state && (uint16_t)(player.x - o->x + 0x77) < 0xEF)
		{
			o->state = 1;
			o->timer = 10;
		}
		if (o->state && o->speed_y > -0xF00)
			o->speed_y -= 0x80;
	}
	if (is_far(o))
		return;
	show(o, FRAME_ARBlock);
	if (o->state == 1)
	{
		move_y(o);
		if (land(o, 8))
		{
			o->speed_y = 0;
			o->timer = 0;
			o->state = 2;
			OBJECT_SOUND(0x8F);
		}
	}
	solid(o, &block_box, 0x0F);
}

/* Obj3F: a column sunk in the ground: the player near, it goes up; hit on its top, it breaks in nine pieces, each at one side and at
   the other by turns. state 0 waits, 1 goes up, 2 stands, 3 falls to pieces, 4 is gone; b: RiseFrame */
static void pillar(Object *o)
{
	static const int8_t heights[26][9] = {      /* Obj3F_PiecesRun's, in pixels */
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0 },
	{ 1, 0, 0, 0, 0, 0, 0, 0, 0 },
	{ 3, 1, 0, 0, 0, 0, 0, 0, 0 },
	{ 4, 3, 1, 2, 0, 0, 0, 0, 0 },
	{ 4, 3, 2, 3, 1, 0, 0, 0, 0 },
	{ 4, 4, 3, 4, 3, 1, 0, 0, 0 },
	{ 3, 3, 3, 5, 4, 3, 1, 2, 0 },
	{ 2, 3, 3, 5, 4, 3, 2, 3, 1 },
	{ 1, 1, 2, 4, 4, 4, 3, 4, 3 },
	{ -2, 0, 0, 3, 3, 3, 3, 5, 4 },
	{ -4, -3, -1, 2, 2, 3, 3, 5, 4 },
	{ -7, -5, -4, 0, 1, 1, 2, 4, 4 },
	{ -11, -9, -7, -3, -2, 0, 0, 3, 3 },
	{ -15, -12, -10, -6, -4, -3, -1, 2, 2 },
	{ -20, -17, -14, -9, -7, -5, -4, 0, 1 },
	{ -25, -21, -18, -13, -11, -9, -7, -3, -2 },
	{ -30, -27, -23, -18, -15, -12, -10, -6, -4 },
	{ -37, -32, -29, -23, -20, -17, -14, -9, -7 },
	{ -43, -39, -34, -28, -25, -21, -18, -13, -11 },
	{ -50, -45, -41, -34, -30, -27, -23, -18, -15 },
	{ -58, -53, -48, -41, -37, -32, -29, -23, -20 },
	{ -66, -60, -55, -48, -43, -39, -34, -28, -25 },
	{ -75, -69, -63, -55, -50, -45, -41, -34, -30 },
	{ -84, -77, -71, -63, -58, -53, -48, -41, -37 },
	{ -93, -87, -80, -72, -66, -60, -55, -48, -43 },
	{ -104, -96, -90, -81, -75, -69, -63, -55, -50 }
	};
	static const int8_t places[9] = { 0, 0, 40, 32, 24, 16, 8, 0, -8 };        /* each one's height, from its frame's own */
	const int8_t *height;
	const int16_t x = o->x;
	int16_t apart;
	uint8_t n, side, d;

	if (is_far(o))
	{
		if (o->state == 3)
			o->state = 4;
		return;
	}
	switch (o->state)
	{
	case 0:
		if (has_body && (uint16_t)(player.x - o->x + 63) <= 110 && (uint16_t)(player.y - o->y - 48 + 13) <= 106)
		{
			o->timer = 12;
			o->state = 1;
			OBJECT_SOUND(0x8E);
		}
		break;
	case 1:
		if (o->b ^= 1, !o->b)
			o->y += 8;
		if (!--o->timer)
			o->state = 2;
		break;
	case 2:
		o->y += 60;                             /* (over() looks no farther than 64 pixels) */
		d = ATTACKED(o, &pillar_top);
		o->y -= 60;
		if (!d)
		{
			if (attacks)                        /* its pieces, before they are needed */
			{
				if (++o->b >= 3)
					o->b = 0;
				sprites_keep((FRAME_ARPillarPiece_0 + o->b) * 4);
			}
			break;
		}
		OBJECT_SOUND(0x8D);
		player.speed_y = 0x100;
		o->state = 3;
		o->timer = 0;
		show(o, FRAME_ARPillar);
		return;
	case 3:
		height = heights[o->timer];
		apart = o->timer * -0x2C0 - 0x2C0;
		side = o->timer & 1;
		for (n = 0; n < 9; n++, height++)
		{
			apart += 0x380;
			if (apart > 0)
				apart = 0;
			d = (uint8_t)(apart >> 8);
			o->x = side & 1 ? x + (n ? 8 : 24) - (int8_t)d : x + (int8_t)d;
			show_at(o, FRAME_ARPillarPiece_0 + (n > 2 ? 2 : n), places[n] + *height, &o->held2);
			side++;
		}
		o->x = x;
		if (++o->timer == 26)
			o->state = 4;
		return;
	default:
		return;
	}
	show(o, FRAME_ARPillar);
	solid(o, &pillar_box, 0x0C);
}

/* Obj49: a floor that falls in six pieces, one after another, once the player stands on it. state 1: it crumbles, 2: it is gone;
   a: CrumbleCnt */
static void crumbling(Object *o)
{
	static const uint8_t delays[6] = { 1, 4, 5, 6, 9, 10 };
	static const uint8_t frames[6] = { FRAME_ARCrumblePiece_0, FRAME_ARCrumblePiece_0, FRAME_ARCrumblePiece_0, FRAME_ARCrumblePiece_2,
	                                   FRAME_ARCrumblePiece_1, FRAME_ARCrumblePiece_3 };
	static const int8_t places[6] = { 0, 8, -8, 0, 0, 0 };
	static const uint8_t falls[33] = { 0, 1, 1, 1, 2, 2, 3, 4, 5, 6, 7, 9, 10, 12, 14, 15, 17, 20, 22, 24, 27, 29, 0xFE, 35, 0xFE, 41,
	                                   0xFE, 48, 0xFE, 55, 0xFE, 62, 0xFF };   /* Obj49_Falls: FEh it is not shown */
	const int16_t x = o->x;
	uint8_t n, fall, left;

	if (is_far(o))
	{
		if (o->state == 1)
			o->state = 2;
		return;
	}
	if (o->state == 2)
		return;
	if (!o->state)
	{
		show(o, FRAME_ARCrumble);
		if (player.stand_obj && stand_at == &o->x)
		{
			o->state = 1;
			OBJECT_SOUND(0x8D);
		}
		else if ((uint16_t)(player.x - o->x + 48) < 96)         /* its pieces, before they are needed */
		{
			if (++o->b >= 4)
				o->b = 0;
			sprites_keep((FRAME_ARCrumblePiece_0 + o->b) * 4);
		}
	}
	else
	{
		left = 0;
		for (n = 0; n < 6; n++)
		{
			fall = o->a > delays[n] ? o->a - delays[n] : 0;
			if (fall >= 32)
				continue;
			left = 1;
			fall = falls[fall];
			if (fall == 0xFE)
				continue;
			o->x = x + places[n];
			show_at(o, frames[n], -(int16_t)fall, &o->held2);
		}
		o->x = x;
		if (!left)
			o->state = 2;
		if (++o->a > 6)                         /* (its body is gone with the fourth) */
			return;
	}
	solid(o, &crumbling_box, 0x0F);
}

/* Obj44: touched, it throws the player up two steps later, higher the farther to the right. timer: LaunchTmr, a: Pressed, b: the
   steps its pressed frame, which has no body, is still shown */
static void spring_board(Object *o)
{
	uint8_t touched;
	int16_t d;

	if (is_far(o))
	{
		o->timer = 0;
		return;
	}
	if (o->timer && !--o->timer && !death_mode)             /* Obj44_LaunchUp, Plr_SpringJump2 */
	{
		d = player.x - o->x;
		player.speed_y = d <= -5 ? 0x700 : d <= 5 ? 0x900 : 0xB00;
		set_ani_script(ANI_SPRING2);
		unroll();
		player.flags = (player.flags | 2) & 0x7F;
		player.stand_obj = 0;
		player.state = ST_FLOATING;
	}
	touched = !o->b && TOUCHED(o, &board_box);
	if (touched && !o->a)
	{
		o->timer = 2;
		o->a = 1;
		o->b = 3;
		OBJECT_SOUND(0x95);
	}
	if (!touched)
		o->a = 0;
	if (o->b)
		o->b--;
	show(o, o->b ? FRAME_ARSprBrd_f1 : FRAME_ARSprBrd_f0);
	if (!o->b && !(player.flags & 2))
		solid(o, &board_box, 8);
}

/* ---- the step ---- */

/* one of a circle's three platforms at its angle, with what the list's one has: its centre, radius, speed and colours */
static void circle_place(Object *o, uint8_t angle, const Object *list)
{
	o->last_x = list->last_x;                   /* the centre */
	o->last_y = list->last_y;
	o->a = list->a;
	o->c = list->c;
	o->d = list->d;
	o->b = angle;
}

/* an object the list brought in: its first state */
static void start(Object *o)
{
	Object *made;

	switch (o->type)
	{
	case GROUNDER:
		o->b = ARG(o, 4);
		grounder_start(o, ARG(o, 3));
		break;
	case CHOP_CHOP:
		o->a = ARG(o, 1) << 1;
		o->timer = o->a >> 1;
		o->speed_x = -0x80;
		break;
	case WHISP:
		o->a = 4;
		break;
	case SPOUT:
		o->timer = 0x5A;
		break;
	case CIRCLE:
		o->last_x = o->x;
		o->last_y = o->y;
		o->a = ARG(o, 2);
		o->c = ARG(o, 1) ? 1 : -1;
		o->d = o->y <= water_level;
		made = make(CIRCLE_PART, o->x, o->y);
		if (made)
		{
			made->home = (int16_t)o;
			circle_place(made, ARG(o, 3) + 0x56, o);
		}
		made = make(CIRCLE_PART, o->x, o->y);
		if (made)
		{
			made->home = (int16_t)o;
			circle_place(made, ARG(o, 3) + 0xAC, o);
		}
		circle_place(o, ARG(o, 3), o);
		break;
	case SWING:
		o->last_x = o->x;
		o->last_y = o->y;
		o->a = ARG(o, 1);
		break;
	case PILLAR:
		o->y -= 0x30;
		break;
	case PLATFORM_X:
	case WET_PLATFORM_X:
		o->home = o->x;
		/* fallthrough */
	case PLATFORM:
	case WET_PLATFORM:
		o->speed_y = ARG(o, 1) | ARG(o, 2) << 8;
		if (ARG(o, 3))
			o->speed_y = -o->speed_y;
		if (!ARG(o, 4))
			o->speed_y = 0;
		if (o->type == PLATFORM_X || o->type == WET_PLATFORM_X)
		{
			o->speed_x = o->speed_y;
			o->speed_y = 0;
		}
		break;
	case CRUMBLING:
		o->x--;
		break;
	case LAUNCHER:
	case GROUNDER_WALL:
	case FALLING:
	case BLOCK:
	case SPRING_BOARD:
	case BOSS:
		break;
	default:                                    /* not ported */
		destroy(o);
		o->type = 0;
		break;
	}
}

static void (*const list_handlers[])(Object *) = {
	grounder, chop_chop, whisp, spout, circle, swing, pillar, launcher, grounder_wall, falling, block, spring_board, platform, platform,
	platform, platform, crumbling
};
/* the boss's emerald: its step is in the boss's file, in another bank */
static void emerald(Object *o)
{
	knuckles_emerald(o);
}

static void (*const made_handlers[])(Object *) = { circle, bricks, arrow, bubble, splash, emerald };

/* a step of one of the zone's objects, by its type, started first if the list has just brought it in: each calls it */
static void step_of(Object *o)
{
	uint8_t type = o->type;
	if (o->state == FRESH)
	{
		o->state = 0;
		start(o);
		type = o->type;
	}
	if (type >= ZONE_MADE)
		made_handlers[(uint8_t)(type - ZONE_MADE)](o);
	else if (type >= GROUNDER && type <= CRUMBLING)
		list_handlers[(uint8_t)(type - GROUNDER)](o);
	else if (type == BOSS)
		knuckles(o);
}

/* step_of for each of the zone's (IS_ZONE): in C the ones that are not took ~350 cycles each */
static void each(void) __naked
{
	__asm
	ld	hl, #_objects           ; HL: the object
	ld	b, #OBJECTS             ; B: the ones left
1$:
	ld	a, (hl)                 ; its type: is it one of the zone?
	cp	a, #ZONE_FIRST
	jr	C, 3$
	cp	a, #0x80                ; SPARKLE: from here they are the common ones made in play
	jr	C, 2$
	cp	a, #0x90                ; ZONE_MADE: and from here the ones the zone makes
	jr	C, 4$
2$:
	push	bc                      ; its step, with the object in HL
	push	hl
	call	_step_of
	pop	hl
	pop	bc
4$:
	ld	de, #32                 ; the next one: an object has 32 bytes
	add	hl, de
	djnz	1$
	ret
3$:
	cp	a, #0x12                ; BOSS: under ZONE_FIRST, but the zone has it too
	jr	Z, 2$
	jr	4$
	__endasm;
}

/* the zone's step: the player's air and splash, the swinging platforms' angle, then its objects */
void zone_aquatic_relix(void) __banked
{
	water();
	swing_step();
	each();
}
