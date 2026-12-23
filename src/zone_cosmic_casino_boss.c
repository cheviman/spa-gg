/* spa-gg: Cosmic Casino's act 2's boss, ported from spa's Boss2_* (bosses.c; the names in the comments are spa's): Eggman's spinning top
   bounces around the arena, faster with each of its last hits, and now and then stops and goes for the player. In a bank of its own, called
   by zone_cosmic_casino.c's step for the BOSS object, the floor's and the explosions. spa's body is on plane 1: here it is sprites, in three
   frames one under another so that a line has 5 of them: the top with Eggman's face, the band that burns, the bottom */
#include "object_code.h"
#include "frames_cosmic_casino.h"
#include "boss_code.h"
#include "zone_cosmic_casino.h"

enum { TOUCH, WAIT, FLY_IN, WAIT_LAUGH, START, FIGHT, FALL, BEATEN, STILL, HOLD, RISE, GONE };      /* the trigger's state */
enum { NO_FACE, LAUGH, HURT_LEFT, HURT_RIGHT, LOST, LOOK };
#define FIGHT_LONG 0x708            /* a minute: then its fastest */
#define CHARGE_EVERY 0xF0
#define CAM_BOTTOM 0x120            /* under the trigger's Y: the camera's limits (DoBossCam_Y) */
#define CAM_TOP (0x138 - 0x98)      /* over that */

/* with its point in here none of BodyBox's corners, 4 pixels further, is at the bowl's walls or its ledges (the act's collision): the
   level is not looked at, most of the time */
#define CLEAR_X 5126
#define CLEAR_WIDE 170
#define CLEAR_Y 494
#define CLEAR_HIGH 118

/* over zone_ram, after the zone's; boss_code.h's are at the end */
typedef struct
{
	Object *at;
	int16_t was_min_y, was_max_y;   /* the camera's limits, back at the end */
	int16_t bottom, top;            /* and the arena's */
	int16_t stop_y;                 /* StopY */
	int16_t base, move, decel;      /* BaseSpeed, MoveSpeed, KnockDecel: thrown off by a hit, it slows down to the first */
	uint16_t age;                   /* FightTmr */
	uint8_t angle;
	uint8_t charge, stop;           /* ChargeTmr, StopTmr */
	uint8_t knocked, stopped;       /* BossFlags' 4h, 80h */
	uint8_t face, face_step;
	uint8_t band, band_step, band_speed;    /* the burning band's frame; it goes on as band_step gets to 6 */
	uint8_t held[3];                /* sprites_draw's, a frame each */
} BossRam;
#define fight (*(BossRam *)(zone_ram + CC_ZONE_RAM))
typedef char fits[CC_ZONE_RAM + sizeof(BossRam) + sizeof(BossKeep) <= ZONE_RAM ? 1 : -1];

static const Box body_box = { -16, -11, 34, 33 }, point_box = { -13, -19, 28, 8 }, floor_box = { -40, 0, 80, 16 };

/* Eggman's face from this step on (NO_FACE to LOOK), from its first frame */
static void face(uint8_t to)
{
	fight.face = to;
	fight.face_step = 0;
}

/* Boss2_Load, Boss2_Setup, Boss2_Init */
static void begin(Object *o)
{
	destroy(o);                                 /* (off the list: no distance takes it away) */
	boss_begin(o->x - 0x98, o->x - 0x98 + 0x130 - 0xA0);
	plr_screen_y1 = 0x58;
	fight.at = o;
	fight.was_min_y = cam.min_y;
	fight.was_max_y = cam.max_y;
	fight.bottom = o->y - CAM_BOTTOM;
	fight.top = fight.bottom + CAM_TOP;
	make(CC_BOSS_FLOOR, o->x, o->y - 0x118);
	fight.stop_y = o->y - 0xA0;
	o->y += 0xE0 - 0xA0;
	fight.age = 0;
	fight.knocked = fight.stopped = 0;
	fight.band = fight.band_step = 0;
	fight.band_speed = 2;
	fight.held[0] = fight.held[1] = fight.held[2] = SPRITE_NONE;
	face(NO_FACE);
	o->timer = 0x3C;
	o->state = WAIT;
}

/* its angle once a wall (mirrored in X) or a floor turned it back: up to 2 more, 1 less */
static uint8_t bounced(uint8_t angle)
{
	return angle + (object_random() & 3) - 1;
}

/* 1 when the level is there, 4 pixels deep in the side of BodyBox (-18, -18, 38, 42) it goes to, looked at from that side's two corners.
   (Obj_HbWallChk and Obj_HbFloorChk look at all the sides: the others change nothing) */
static uint8_t wall(const Object *o, uint8_t left)
{
	const uint16_t x = left ? o->x - 18 : o->x + 19;
	uint16_t y = o->y - 18;
	uint8_t n;
	for (n = 2; n; n--, y += 41)
	{
		coll_side(x, y, 1, 4, left ? 2 : 1);
		if (coll_push)
			return 1;
	}
	return 0;
}

/* as wall, for the floor (under) or the ceiling */
static uint8_t ground(const Object *o, uint8_t under)
{
	const uint16_t y = under ? o->y - 18 : o->y + 23;
	uint16_t x = o->x - 18;
	uint8_t n;
	for (n = 2; n; n--, x += 37)
	{
		if (under)
			coll_chk4(x, y, 1, 4);
		else
			coll_side(x, y, 1, 4, 3);
		if (coll_push)
			return 1;
	}
	return 0;
}

/* its speed from now on, also the one it goes back to after a hit, and its band's (what band_step goes up by each step) */
static void fastest(uint16_t speed, uint8_t band)
{
	fight.base = fight.move = speed;
	fight.band_speed = band;
}

/* it stays where it is, looks at both sides, and then goes for the player */
static void stop(uint8_t steps)
{
	fight.stopped = 1;
	fight.stop = steps;
	face(LOOK);
}

/* it touched the player: Eggman laughs, and it does not stop to go for him for another CHARGE_EVERY steps */
static void laughs(void)
{
	fight.charge = CHARGE_EVERY;
	face(LAUGH);
}

/* Boss2_Main; 1 when it was beaten */
static uint8_t fights(Object *o)
{
	uint8_t hit = boss_hit(o, &body_box), air;

	if (hit == 2)
		return 1;
	if (hit)                                    /* off from the player, at 1.75 times its speed */
	{
		fight.knocked = 1;
		fight.stopped = 0;
		fight.charge = CHARGE_EVERY;
		fight.angle = coll_atan(o->x - player.x, o->y - player.y);
		fight.move = fight.base + (fight.base >> 1) + (fight.base >> 2);
		fight.decel = 0;
		face(o->x <= player.x ? HURT_RIGHT : HURT_LEFT);
	}
	else if (!death_mode && (TOUCHED(o, &point_box) && objects_hurt() || !attacks && TOUCHED(o, &body_box)))
		laughs();                               /* (only its point hurts) */

	if (!fight.stopped && !--fight.charge)
		stop(0x3C);
again:
	if (fight.stopped)
	{
		if (--fight.stop)
			return 0;
		fight.stopped = 0;
		fight.charge = CHARGE_EVERY;
		fight.angle = coll_atan(player.x - o->x, player.y - o->y);
		OBJECT_SOUND(0xBE);
	}
	if (fight.knocked)
	{
		fight.move -= fight.decel;
		fight.decel += 0x10;
		if (fight.move <= fight.base)
		{
			fight.knocked = 0;
			fight.move = fight.base;
			if (keep->hits <= 4)
			{
				fight.age = FIGHT_LONG;
				if (keep->hits == 4)
					fastest(0x4CC, 3);
				else if (keep->hits == 3)
					fastest(0x599, 4);
				else if (keep->hits == 2)
					fastest(0x600, 5);
				else
					fastest(0x700, 6);
				stop(0x28);
				goto again;
			}
		}
	}
	coll_sine(fight.angle, fight.move, &o->speed_x, &o->speed_y);
	move_x(o);
	move_y(o);
	if ((uint16_t)(o->x - cam.min_x) >= (uint16_t)(cam.max_x + 0xA0 - cam.min_x))
		fight.angle = 0x80 - fight.angle;
	air = (uint16_t)(o->x - CLEAR_X) <= CLEAR_WIDE && (uint16_t)(o->y - CLEAR_Y) <= CLEAR_HIGH;
	hit = fight.angle + 0x40 & 0x80;            /* to the left */
	if (!air && wall(o, hit))
		fight.angle = bounced(0x80 - fight.angle);
	if ((uint16_t)(o->y - cam.min_y) >= (uint16_t)(cam.max_y + 0xA0 - cam.min_y))
		fight.angle = -fight.angle;
	hit = fight.angle & 0x80;                   /* down */
	if (!air && ground(o, hit))
		fight.angle = bounced(-fight.angle);
	return 0;
}

/* the BOSS object's step, by its state: the trigger (TOUCH) until he touches it, then the boss from its entry to its escape (GONE);
   timer: the steps left of the state */
static void boss(Object *o)
{
	if (o->state == TOUCH)
	{
		const int16_t dx = player.x - o->x, dy = player.y - o->y;
		if (death_mode || dx < -107 || dx > 106 || dy < -93 || dy > -44)        /* Obj12_Boss2Box */
			return;
		begin(o);
	}
	boss_limits();
	cam.min_y = cam.pos_y + 4 < fight.bottom ? cam.pos_y + 4 : fight.bottom;
	cam.max_y = cam.pos_y - 4 > fight.top ? cam.pos_y - 4 : fight.top;
	switch (o->state)
	{
	case WAIT:
		if (--o->timer)
			return;
		OBJECT_SOUND(0xAD);
		o->state = FLY_IN;
		/* fallthrough */
	case FLY_IN:
		o->y -= 3;
		if (o->y > fight.stop_y)
			break;
		o->y = fight.stop_y;
		o->timer = 0x14;
		o->state = WAIT_LAUGH;
		/* fallthrough */
	case WAIT_LAUGH:
		if (--o->timer)
			break;
		face(LAUGH);
		o->timer = 0x2E;
		o->state = START;
		/* fallthrough */
	case START:
		if (--o->timer)
			break;
		fight.angle = (object_random() & 0xC0) + 0x20;
		fastest(0x400, 2);
		fight.age = 0;
		fight.charge = CHARGE_EVERY;
		OBJECT_SOUND(0xBE);
		o->state = FIGHT;
		/* fallthrough */
	case FIGHT:
		if (!fights(o))
		{
			if (fight.age != FIGHT_LONG && ++fight.age == FIGHT_LONG)
				fastest(0x700, 6);
			break;
		}
		if (player.invinc_tmr < 0x78)           /* Boss2_Defeated */
			player.invinc_tmr = 0x78;
		sound_song = SOUND_NO_SONG;
		OBJECT_SOUND(0x8A);
		face(LOST);
		keep->invulnerable = 0;                 /* (no blinking: the last frame stays until this one is in VRAM) */
		fight.band_speed = 0;
		fight.stop_y -= 0x58;
		o->speed_x = 0;
		o->speed_y = 0x200;
		o->state = FALL;
		/* fallthrough */
	case FALL:
		o->speed_y -= 0x40;
		move_y(o);
		if (o->y > fight.stop_y && !(o->speed_y < 0 && ground(o, 1)))
			break;
		o->timer = 0x4B;
		o->state = BEATEN;
		/* fallthrough */
	case BEATEN:
		if (!--o->timer)
		{
			o->timer = 0x19 + 2;
			o->state = STILL;
		}
		else if (!(o->timer & 3))
			boss_boom(o->x, o->y);
		break;
	case STILL:                                 /* then Eggman in his small machine: BossEscapeInit to BossEscapeEnd */
		if (--o->timer)
			break;
		o->timer = 0x14;
		o->state = HOLD;
		break;
	case HOLD:
		if (--o->timer)
			break;
		OBJECT_SOUND(0xB9);
		o->state = RISE;
		/* fallthrough */
	case RISE:                                  /* straight up, out of the screen */
		o->y += 2;
		if (o->y - cam.pos_y < 0x98 + 0x18)
			break;
		o->timer = 0x14;
		o->state = GONE;
		/* fallthrough */
	case GONE:
		if (--o->timer)
			break;
		cam.min_y = fight.was_min_y;
		cam.max_y = fight.was_max_y;
		boss_end();
		o->type = 0;
	}
}

/* Boss2_Floor: what the player stands on between the arena's two slopes, while the boss is there */
static void boss_floor(Object *o)
{
	if (!boss_on)
		o->type = 0;
	else
		solid(o, &floor_box, 1);
}

/* a step of the boss, its floor or an explosion: zone_cosmic_casino.c's steps[] has it for the three types */
void cosmic_casino_boss(Object *o) __banked
{
	if (o->type == BOSS)
		boss(o);
	else if (o->type == CC_BOSS_FLOOR)
		boss_floor(o);
	else
		boss_boom_step(o);
}

/* after all the objects: spa's explosions go over the body. Its three frames, or the escape's one, and the lost rings */
void cosmic_casino_boss_show(void) __banked
{
	Object *o = fight.at;
	uint16_t top = FRAME_CCBossTop;
	uint8_t step;
	/* Boss2_PalScr's lights, by the zone's cycle: 2 steps blue, 2 cyan, 2 blue, 10 dark; here 4 cyan and 12 dark */
	const uint8_t lit = (zone_ram[0] & 15) < 4;

	if (o->state >= HOLD)
	{
		if (o->state != GONE)
			show(o, FRAME_CCEscape);
	}
	else if (o->state != WAIT)
	{
		step = ++fight.face_step;
		switch (fight.face)                     /* Eggface_Main */
		{
		case NO_FACE:
			if (lit)
				top = FRAME_CCBossTop_lit;
			break;
		case LAUGH:                             /* two faces, 4 steps each */
			top = step & 4 ? FRAME_CCBossLaugh_1 : FRAME_CCBossLaugh_0;
			if (step == 48)
				fight.face = NO_FACE;
			break;
		case HURT_LEFT:
		case HURT_RIGHT:
			top = fight.face == HURT_LEFT ? FRAME_CCBossHurt_0 : FRAME_CCBossHurt_1;
			if (step == 15)
				fight.face = NO_FACE;
			break;
		case LOST:
			top = FRAME_CCBossLost;
			break;
		default:                                /* four faces, 10 steps each */
			top = FRAME_CCBossLook_0 + (step >= 30 ? 3 : step >= 20 ? 2 : step >= 10);
			if (step == 40)
				fight.face = NO_FACE;
		}
		fight.band_step += fight.band_speed;
		if (fight.band_step >= 6)               /* the way it turns is the way it goes */
		{
			fight.band_step -= 6;
			if (o->speed_x < 0)
				fight.band = fight.band ? fight.band - 1 : 2;
			else if (++fight.band == 3)
				fight.band = 0;
		}
		top = boss_flash(top, fight.face == HURT_LEFT ? FRAME_CCBossHitHurt_0 : fight.face == HURT_RIGHT ? FRAME_CCBossHitHurt_1 : FRAME_CCBossHitTop, 0);
		show_at(o, top, 0, &fight.held[0]);
		show_at(o, FRAME_CCBossBand_0 + fight.band, 0, &fight.held[1]);
		show_at(o, boss_flash(lit ? FRAME_CCBossBottom_lit : FRAME_CCBossBottom, FRAME_CCBossHitBottom, 0), 0, &fight.held[2]);
	}
	boss_rings();
}
