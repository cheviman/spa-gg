/* spa-gg: Aquatic Relix's act 2's boss, Knuckles, ported from spa's boss_knuckles.c (the names in the comments are spa's): in a bank of
   its own, called by zone_aquatic_relix.c's step for the BOSS object and for its emerald. All of it is sprites. After his fall comes the
   tally; the scene in the ruin (Eggman takes the emerald, the plane) is src/ending.c's. */
#include "object_code.h"
#include "anim.h"
#include "boss_data.h"
#include "object_sprites.h"
#include "boss_code.h"
#include "zone_aquatic_relix.h"
#include "frames_aquatic_relix.h"

/* Knuckles' own in his Object: timer: WaitTmr, a: InvulnTmr, b: HitPlr, c: his animation, d: its frame, ani: its steps so far, home: RadiusY */
enum
{
	TOUCH, INTRO, READY, FIRST_PUNCH, STAND, STAND_MAIN, MOVE_COUNT, HURT, HURT_FALL, PRE_PUNCH, PUNCH_NEXT, PUNCH, PUNCH_END, JUMP, JUMP_RISE,
	GLIDE, DROP, DEFEND, DEFEND_LOOP, SPIN_CHARGE, SPIN_RELEASE, SPIN, KO_FALL, KO_LAND, KO_STILL
};

#define PLACE_X 0x1948
#define PLAYER_AT 0x18F0
#define FLOOR 0x2A8                 /* the arena's, flat between its two walls */
#define EMERALD_FLOOR 0x2B2
#define WALL_LEFT 0x18B7            /* how far his point goes */
#define WALL_RIGHT 0x1969
#define TALL 13
#define LOW 10
#define SONG 0x29
#define VIOLET 0xF9C                /* the emerald's, in line 1's entry BOSS_SKIN for the fight (tools/frames/aquatic_relix.py) */
#define ST_STOP 0x3999F7UL

/* ---- his animations (assets/scripts/bosses/knuckles.txt): the frames, the steps of each, its boxes ---- */

typedef struct { uint8_t count, steps, loop; const uint8_t *frames; const Box *body, *attack; } Ani;
enum { ANI_K_STAND, ANI_K_HURT, ANI_K_ROLL, ANI_K_DEFEND, ANI_K_READY, ANI_K_RISE, ANI_K_DROP, ANI_K_KO, ANI_K_KO_FALL, ANI_K_PUNCH, ANI_K_CHARGE };

static const Box stand_body = { -7, -13, 14, 26 }, roll_box = { -7, -10, 14, 20 }, rise_body = { -8, -8, 26, 16 },
                 rise_attack = { -18, -8, 13, 16 }, punch_attack = { -18, -13, 9, 17 };
#define F(name) (FRAME_Knux##name - FRAME_KnuxStand_0)
static const uint8_t stand_frames[] = { F(Stand_0), F(Stand_1), F(Stand_2), F(Stand_3) }, hurt_frames[] = { F(Hurt) },
	roll_frames[] = { F(Roll_0), F(Roll_1), F(Roll_2), F(Roll_3), F(Roll_4) }, defend_frames[] = { F(Defend_0), F(Defend_1), F(Defend_0) },
	rise_frames[] = { F(Rise) }, drop_frames[] = { F(Drop_0), F(Drop_1) }, ko_frames[] = { F(KO_0), F(KO_1), F(KO_2) },
	ko_fall_frames[] = { F(KO_3), F(KO_2) }, charge_frames[] = { F(Charge_0), F(Charge_1), F(Charge_2), F(Charge_3) },
	punch_frames[] = { F(Punch_0), F(Punch_1), F(Punch_0), F(Punch_1), F(Punch_0), F(Punch_2), F(Punch_3), F(Punch_4), F(Punch_0) };
static const Ani anis[] = {
	{ 4, 4, 1, stand_frames, &stand_body, 0 }, { 1, 0, 0, hurt_frames, 0, 0 }, { 5, 1, 1, roll_frames, 0, &roll_box },
	{ 3, 3, 0, defend_frames, &roll_box, 0 }, { 2, 3, 0, defend_frames, &roll_box, 0 }, { 1, 0, 0, rise_frames, &rise_body, &rise_attack },
	{ 2, 2, 0, drop_frames, &stand_body, 0 }, { 3, 3, 0, ko_frames, 0, 0 }, { 2, 3, 0, ko_fall_frames, 0, 0 },
	{ 9, 2, 0, punch_frames, &stand_body, &punch_attack }, { 4, 1, 1, charge_frames, 0, &roll_box }
};

/* one of his animations (ANI_K_STAND to ANI_K_CHARGE), from its first frame */
static void animate(Object *o, uint8_t ani)
{
	o->c = ani;
	o->d = o->ani = 0;
}

/* Knux_DoFrame: it is shown (hidden every other step while he cannot be hit) and hurts the player; 1 as its animation ends */
static uint8_t do_frame(Object *o)
{
	const Ani *ani = anis + o->c;
	const uint8_t at = o->d;
	uint8_t ended = 0;

	if (o->a)
		o->a--;
	if (!(o->a & 1))
		show(o, FRAME_KnuxStand_0 + ani->frames[at]);
	if (ani->steps && ++o->ani >= ani->steps)
	{
		if (at + 1 < ani->count)
		{
			o->d = at + 1;
			o->ani = 0;
		}
		else if (ani->loop)
			o->d = o->ani = 0;
		else
		{
			ended = 1;
			o->ani = ani->steps;
		}
	}
	o->b = 0;
	if (keep->hits && ani->attack && (o->c != ANI_K_PUNCH || at && at < 8) && TOUCHED(o, ani->attack))
		o->b = objects_hurt();
	return ended;
}

/* Knux_ChkHit: the state it leaves is only his if nothing after it in the step changes it, as spa's */
static void check_hit(Object *o)
{
	if (o->a || death_mode || !anis[o->c].body || !ATTACKED(o, anis[o->c].body))
		return;
	keep->hits--;
	o->state = HURT;
	if (player.flags & 2 && player.y > o->y)
		player.flags |= 8;                      /* PlrSetRebound */
}

static void size(Object *o, uint8_t radius)     /* Knux_StandSize, Knux_LowSize */
{
	o->y += radius - o->home;
	o->home = radius;
}

static uint8_t at_edge(const Object *o)         /* Knux_ChkEdge */
{
	const int16_t x = o->x - cam.pos_x;
	return o->speed_x >= 0 ? x >= 0x88 : x <= 0x18;
}

static uint8_t past_player(const Object *o)     /* Knux_ChkEdgePlr */
{
	if (at_edge(o))
		return 1;
	return o->flip ? player.x + 0x20 < o->x : player.x - 0x20 > o->x;
}

static void ahead(Object *o, int16_t speed)     /* Knux_SetSpdX */
{
	o->speed_x = o->flip ? speed : -speed;
}

/* Knux_FacePlr: his frames look to the left; mirrored, to the right */
static void face_player(Object *o)
{
	o->flip = player.x > o->x ? 0x80 : 0;
}

/* Knux_ChooseAtk */
static void choose(Object *o)
{
	const int16_t dx = player.x - o->x;
	o->a = 0;
	if (dx >= 0x40 || dx <= -0x40)
		o->state = object_random() & 0x80 ? JUMP : SPIN_CHARGE;
	else if (!(object_random() & 0x80))
		o->state = PUNCH;
	else
		o->state = object_random() & 3 ? JUMP : SPIN_CHARGE;
}

static void next(Object *o)                     /* Knux_Next */
{
	if (object_random() & 1)
		choose(o);
	else
		o->state = STAND;
}

/* Knux_Fall: 1 while he is in the air */
static uint8_t fall(Object *o)
{
	uint8_t air = 1;
	o->speed_y -= 0x80;
	move_x(o);
	move_y(o);
	if (o->x < WALL_LEFT)
		o->x = WALL_LEFT;
	else if (o->x > WALL_RIGHT)
		o->x = WALL_RIGHT;
	if (o->speed_y < 0 && o->y <= FLOOR + o->home)
	{
		o->y = FLOOR + o->home;
		air = 0;
	}
	do_frame(o);
	return air;
}

static void to_middle(Object *o, int16_t speed) /* Knux_SetKOSpd */
{
	o->speed_x = o->x - cam.pos_x > 0x50 ? -speed : speed;
}

/* Knux_EmrldInit to Knux_EmrldRest: out of him, it bounces once. state 0: it falls, 1: it bounces, 2: it lies there. He shows it */
void knuckles_emerald(Object *o) __banked
{
	if (o->state < 2)
	{
		o->speed_y -= 0x80;
		move_x(o);
		move_y(o);
		if (o->y <= EMERALD_FLOOR)
		{
			o->y = EMERALD_FLOOR;
			o->speed_x >>= 1;
			o->speed_y = -o->speed_y >> 1;
			o->state++;
		}
	}
}

/* the two of them, by turns the first: with the player they are more than the 8 sprites of a line */
static uint8_t with_emerald(Object *o, uint8_t falls)
{
	Object *emerald = (Object *)o->last_x;
	uint8_t result;

	if (emerald && player_steps & 1)
		show(emerald, FRAME_KnuxEmerald);
	result = falls ? fall(o) : do_frame(o);
	if (emerald && !(player_steps & 1))
		show(emerald, FRAME_KnuxEmerald);
	return result;
}

/* the trigger, then Boss3_Load, objKnuckles and his states */
void knuckles(Object *o) __banked
{
	Object *made;
	int16_t d, dy;

	switch (o->state)
	{
	case TOUCH:                                 /* BossObj_Wait */
		d = player.x - o->x;
		dy = player.y - o->y;
		if (death_mode || d < -23 || d > 150 || dy < -13 || dy > 36)        /* Obj12_Boss3Box */
			return;
		destroy(o);                             /* (off the list: no distance takes it away) */
		boss_begin(0x18C0, 0x18D0);
		sound_song = 0;                         /* (the act's goes on until he lands) */
		plr_screen_y1 = 0x7B;
		cam_two_way_y = 0;
		level_patch_colours[0] = VIOLET;
		level_patch_colours[1] = 0xFC0;         /* (as it is) */
		level_patch_rows = 0;
		level_patch_on = 1;
		o->x = PLACE_X;
		o->y = FLOOR + TALL;
		o->home = TALL;
		o->flip = o->a = o->b = 0;
		animate(o, ANI_K_STAND);
		o->state = INTRO;
		/* fallthrough */
	case INTRO:                                 /* the player is taken to his place */
		do_frame(o);
		d = PLAYER_AT - player.x;
		player.x += d > 2 ? 4 : d;
		player.ctrl_lock_tmr = 3;
		if (player.flags & 2 || death_mode)
			return;
		sound_song = SONG;
		player_hold(cur_player_chr ? ANI_STAND_TAILS : ANI_STAND);      /* Plr_KnuxHold */
		player.spr_flags &= 0x7F;
		player.speed_x = player.speed_y = player.gnd_speed = 0;
		o->timer = 0x3C;
		o->state = READY;
		return;
	case READY:                                 /* Knux_Wait */
		level_patch_on = 0;
		do_frame(o);
		if (--o->timer)
			return;
		animate(o, ANI_K_PUNCH);
		o->state = FIRST_PUNCH;
		return;
	case FIRST_PUNCH:                           /* Knux_LockCam */
		if (!do_frame(o))
			return;
		player.state = ST_STOP;
		o->state = STAND;
		break;
	}
	if (o->state < KO_FALL)
		boss_limits();
	switch (o->state)
	{
	case STAND:
		animate(o, ANI_K_STAND);
		size(o, TALL);
		o->timer = 0x2D;
		o->state = STAND_MAIN;
		/* fallthrough */
	case STAND_MAIN:
		if (!(player.flags & 2) && ATTACKED(o, &stand_body))            /* on the ground he only backs off (Knux_ChkGndHit) */
		{
			player.spr_flags ^= 0x80;
			animate(o, ANI_K_READY);
			o->speed_y = 0;
			ahead(o, -0x400);
			o->timer = 0x0C;
			o->state = MOVE_COUNT;
			goto back_off;
		}
		do_frame(o);
		check_hit(o);
		d = player.x - o->x;
		if (d <= 0x18 && d >= -0x18 && !attacks)
			o->state = PUNCH;
		if (!--o->timer)
			choose(o);
		break;
	case MOVE_COUNT:
	back_off:
		move_x(o);
		do_frame(o);
		if (at_edge(o))
			o->speed_x = 0;
		if (!--o->timer)
			o->state = STAND;
		break;
	case HURT:                                  /* Knux_Hurt */
		OBJECT_SOUND(0x8B);
		o->speed_y = 0x600;
		if ((int8_t)keep->hits > 0)
		{
			o->speed_x = o->flip ? -0x100 : 0x100;
			animate(o, ANI_K_HURT);
			o->a = 0xC8;
			o->state = HURT_FALL;
			goto hurt_fall;
		}
		keep->hits = 0;
		act_cleared = 1;                        /* DoActClear: the time stops, nothing hurts the player any more */
		player.flags &= ~0x60;
		to_middle(o, 0x200);
		animate(o, ANI_K_KO);
		o->a = o->timer = 0;
		o->home = TALL;
		o->state = KO_FALL;
		do_frame(o);                            /* (spa shows nothing in this step) */
		break;
	case HURT_FALL:
	hurt_fall:
		if (fall(o))
			break;
		if (!(object_random() & 1))
		{
			choose(o);
			break;
		}
		animate(o, ANI_K_STAND);
		size(o, TALL);
		o->timer = 0x0F;
		o->state = PRE_PUNCH;
		break;
	case PRE_PUNCH:
		do_frame(o);
		if (--o->timer)
			break;
		o->a = 0;
		animate(o, ANI_K_PUNCH);
		face_player(o);
		o->state = PUNCH_NEXT;
		break;
	case PUNCH_NEXT:
		if (!do_frame(o))
			break;
		o->state = (player.flags & 2 ? 1 : 0) ^ (object_random() > 0xC0) ? JUMP : SPIN_CHARGE;
		break;
	case PUNCH:
		face_player(o);
		animate(o, ANI_K_PUNCH);
		size(o, TALL);
		o->state = PUNCH_END;
		/* fallthrough */
	case PUNCH_END:
		if (do_frame(o))
			next(o);
		break;
	case JUMP:
		OBJECT_SOUND(0x85);
		animate(o, ANI_K_ROLL);
		size(o, LOW);
		o->speed_x = 0;
		o->speed_y = 0x700;
		o->state = JUMP_RISE;
		/* fallthrough */
	case JUMP_RISE:
		o->speed_y -= 0x80;
		move_y(o);
		do_frame(o);
		if (o->speed_y > 0)
			break;
		face_player(o);
		animate(o, ANI_K_RISE);
		size(o, TALL);
		ahead(o, 0x540);
		o->speed_y = -0xE0;
		o->state = GLIDE;
		break;
	case GLIDE:
		move_x(o);
		move_y(o);
		do_frame(o);
		if (!o->b)
			check_hit(o);
		if (!past_player(o))
			break;
		animate(o, ANI_K_DROP);
		o->speed_x = 0;
		o->state = DROP;
		break;
	case DROP:
		o->speed_y -= 0x80;
		move_y(o);
		check_hit(o);
		if (o->y <= FLOOR + o->home)
		{
			o->y = FLOOR + o->home;
			o->state = DEFEND;
		}
		do_frame(o);
		break;
	case DEFEND:
		animate(o, ANI_K_DEFEND);
		o->state = DEFEND_LOOP;
		/* fallthrough */
	case DEFEND_LOOP:
		check_hit(o);
		if (!do_frame(o))
			break;
		o->flip ^= 0x80;
		next(o);
		break;
	case SPIN_CHARGE:
		animate(o, ANI_K_CHARGE);
		OBJECT_SOUND(0xA3);
		size(o, LOW);
		o->timer = 0x1E;
		o->state = SPIN_RELEASE;
		/* fallthrough */
	case SPIN_RELEASE:
		do_frame(o);
		if (--o->timer)
			break;
		animate(o, ANI_K_ROLL);
		OBJECT_SOUND(0xA2);
		o->speed_y = 0;
		ahead(o, 0x800);
		o->state = SPIN;
		break;
	case SPIN:
		move_x(o);
		do_frame(o);
		if (!at_edge(o))
			break;
		o->flip ^= 0x80;
		next(o);
		break;
	case KO_FALL:                               /* he drops the emerald and bounces */
		if (fall(o))
			break;
		made = make(KNUX_EMERALD, o->x, o->y);
		o->last_x = (int16_t)made;
		if (made)
		{
			made->flip = 0;
			to_middle(made, 0x200);
			made->speed_y = 0x500;
		}
		OBJECT_SOUND(0xB7);
		animate(o, ANI_K_KO_FALL);
		o->speed_x = 0;
		o->speed_y = 0x400;
		o->state = KO_LAND;
		break;
	case KO_LAND:
		if (with_emerald(o, 1))
			break;
		game_score(4, 1);
		act_cleared = 2;
		o->state = KO_STILL;
		break;
	case KO_STILL:
		with_emerald(o, 0);
		if (level_text_colours_on && !o->timer)         /* the tally's colours, once: the emerald's too */
		{
			level_text_colours[16 + BOSS_SKIN] = VIOLET;
			o->timer = 1;
		}
		break;
	}
}
