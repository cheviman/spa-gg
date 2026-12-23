/* spa-gg: Gigantic Angel's badniks, act 2's opening scene and its boss, ported from spa's badniks.c, player_scenes.c, boss_gigantic_angel.c and
   zone_gigantic_angel.c (the names in the comments are spa's). In a bank of its own: zone_gigantic_angel.c calls it */
#include "object_code.h"
#include "anim.h"
#include "frames_gigantic_angel.h"
#include "zone_gigantic_angel.h"
#include "boss_code.h"

/* ChkPlrInFront: before it, within so many pixels, and half the height over or under it */
static uint8_t in_front(const Object *o, uint8_t distance, uint8_t height)
{
	const int16_t dx = o->flip & 0x80 ? player.x - o->x : o->x - player.x;
	return (uint16_t)dx < distance && (uint16_t)(player.y - o->y + (height >> 1)) < height;
}

/* Obj62, the Shellcracker: it walks to and fro, never turning round, and shoots its claw at the player before it. state: 0 walks, 1 about to,
   2 the claw goes, 3 it is out; a: WalkTime (0: it stands still), b: WalkTmr, c: Attacking, d: ClawState, timer: Angle, last_x: ClawX */
static void crab(Object *o)
{
	static const Box body = { -10, 0, 26, 20 }, whole = { -22, 0, 38, 20 }, claw_box = { -23, 4, 16, 16 };
	const int16_t x = o->x;
	const uint8_t flip = o->flip, claw = o->state >= 2 ? 1 : 0;
	Object *shot;
	uint8_t frame;

	switch (o->state)
	{
	case 0:
		if (o->a)
			move_x(o);
		if (!o->c && in_front(o, 0x40, 0x30))
		{
			o->state = 1;
			o->timer = 9;
			break;
		}
		if (!--o->b)                            /* Obj62_Turn */
		{
			o->speed_x = -o->speed_x;
			o->b = o->a ? o->a : 0x1E;
			o->c = 0;
		}
		break;
	case 1:
		if (!--o->timer)
		{
			o->c = 1;
			o->state = 2;
			o->timer = 7;
			o->d = 1;
			o->ani = 0;
			o->last_x = o->x;
		}
		break;
	case 2:
		o->last_x += (flip != 0) == o->d ? 6 : -6;
		if (!--o->timer)
		{
			o->state = o->d ? 3 : 0;
			o->timer = 5;
			o->ani = o->d ? o->ani : 0;
		}
		break;
	case 3:
		if (!--o->timer)
		{
			o->d = 0;
			o->state = 2;
			o->timer = 7;
		}
		break;
	}
	if (is_far(o))
		return;
	if (!(++o->ani & 3) && o->a && !o->state)   /* Obj_PutOnFloor (spa looks each step, under both its sides) */
	{
		coll_chk4(o->x, o->y - 8, 1, 0x10);
		o->y += coll_push - 8;
	}
	if (claw)
	{
		o->x = o->last_x;
		if (TOUCHED(o, &claw_box))
			objects_hurt();
		show_at(o, FRAME_Shellcrk_claw, 0, &o->held2);
		o->x = x;
	}
	if (badnik_hits(o, &body, &whole))
	{
		if (claw && (shot = make(CLAW, o->last_x, o->y)))       /* it falls */
		{
			shot->flip = flip;
			shot->speed_x = flip ? 0x100 : -0x100;
			shot->speed_y = 0x400;
		}
		return;
	}
	frame = FRAME_Shellcrk_0;
	if (o->state >= 2)                          /* Obj62_AniAttack */
		frame = o->ani < 3 || o->ani >= 19 ? FRAME_Shellcrk_arm_0 : o->ani < 6 || o->ani >= 16 ? FRAME_Shellcrk_arm_1 : FRAME_Shellcrk_arm_2;
	else if (o->a && !o->state)
		frame += o->ani >> 3 & 3;
	show(o, frame);
}

/* The claw of a Shellcracker destroyed with it out: up and down again, no harm to him, until it is far */
static void claw(Object *o)
{
	move_x(o);
	move_y(o);
	if (o->speed_y > -0x800)
		o->speed_y -= 0x80;
	if (is_far(o))
		remove(o);
	else
		show(o, FRAME_Shellcrk_claw);
}

/* Obj63, the Slicer: with the player before it, it throws its two blades (one object). state: 0 waits, 1 throws, 2 has thrown */
static void slicer(Object *o)
{
	static const Box body = { -13, 1, 24, 24 }, armed = { -13, 1, 24, 32 };
	Object *made;

	if (is_far(o) || badnik_hits(o, &body, o->state ? &body : &armed))
		return;
	if (!o->state)
	{
		if (in_front(o, 0x50, 0x40))
			o->state = 1;
	}
	else if (o->state == 1 && ++o->ani == 2)
	{
		made = make(BLADES, o->x + (o->flip ? 10 : -10), o->y + 0x10);
		if (made)
		{
			made->flip = o->flip;
			made->a = o->flip ? 0x2B : 0x55;
			made->b = (uint8_t)(o - objects);
			made->timer = 0x78;
		}
	}
	else if (o->ani == 3)
		o->state = 2;
	show(o, o->state == 2 ? FRAME_Slicer_f2 : o->state ? FRAME_Slicer_f1 : FRAME_Slicer_f0);
}

/* Slider_Blades: after the player for 4 seconds (120 steps), turning 2 a step (4 every other step here), then they fall; the Slicer gone, they fall
   at once and hurt no more. a: their way, b: the Slicer's place, state 1: they fall, d: harmless */
static void blades(Object *o)
{
	static const Box boxes[4] = { { -22, -4, 24, 16 }, { -10, -4, 24, 16 }, { -10, 6, 24, 16 }, { -22, 6, 24, 16 } };
	uint8_t frame;

	if (!o->state)
	{
		if (o->timer & 1)
		{
			o->a += (int8_t)(o->a - coll_atan(player.x - o->x, player.y - o->y)) >= 0 ? -4 : 4;
			coll_sine(o->a, 0x200, &o->speed_x, &o->speed_y);
		}
		if (objects[o->b].type != SLICER)
		{
			o->d = 1;
			o->speed_x = 0;
			o->state = 1;
		}
		else if (!--o->timer)
			o->state = 1;
	}
	else
		o->speed_y -= 0x80;
	move_x(o);
	move_y(o);
	if (is_far(o))
	{
		remove(o);
		return;
	}
	frame = o->ani++ >> 1 & 3;
	if (!o->d && TOUCHED(o, boxes + frame))
		objects_hurt();
	show(o, FRAME_Obj63_BladeLp_f0 + frame);
}

/* Obj64, the Asteron: with the player near it goes after him, inside a box round its place (last_x, home), flashes and bursts into five
   spikes. state: 0 waits, 1 chases, 2 flashes, 3 is the spike that goes up */
static void star(Object *o)
{
	static const Box body = { -11, 4, 20, 20 }, point = { -3, 16, 8, 8 };
	static const int16_t speeds[4][2] = { { -1215, 401 }, { -763, -1028 }, { 1215, 401 }, { 763, -1028 } };     /* 500h at 73h, A6h, 0Dh, DAh */
	Object *made;
	uint8_t n;

	if (is_far(o))
	{
		if (o->state == 3)
			remove(o);
		return;
	}
	switch (o->state)
	{
	case 0:
		if ((uint16_t)(player.x - o->x + 0x40) < 0x80 && (uint16_t)(player.y - o->y + 0x40) < 0x80)
		{
			o->state = 1;
			o->timer = 0x28;
		}
		break;
	case 1:
		if (!(o->timer & 3))                    /* (spa aims each step) */
			coll_sine(coll_atan(player.x - o->x, player.y - o->y), 0x180, &o->speed_x, &o->speed_y);
		move_x(o);
		move_y(o);
		if (o->x < o->last_x - ARG(o, 3))
			o->x = o->last_x - ARG(o, 3);
		else if (o->x > o->last_x + ARG(o, 4))
			o->x = o->last_x + ARG(o, 4);
		if (o->y > o->home + ARG(o, 1))
			o->y = o->home + ARG(o, 1);
		else if (o->y < o->home - ARG(o, 2))
			o->y = o->home - ARG(o, 2);
		if (!--o->timer)
		{
			o->state = 2;
			o->timer = 0x14;
		}
		break;
	case 2:
		if (--o->timer)
			break;
		OBJECT_SOUND(0xC0);
		for (n = 0; n < 4; n++)
		{
			made = make(SPIKE, o->x, o->y);
			if (!made)
				break;
			made->speed_x = speeds[n][0];
			made->speed_y = speeds[n][1];
			made->flip = n >= 2 ? 0x80 : 0;
			made->a = n & 1;
		}
		o->speed_y = 0x500;
		o->state = 3;
		break;
	}
	if (o->state == 3)
	{
		move_y(o);
		if (TOUCHED(o, &point))
			objects_hurt();
		show(o, FRAME_Asteron_up);
		return;
	}
	if (badnik_hits(o, &body, &body))
		return;
	show(o, o->state == 2 && !(o->timer & 2) ? FRAME_Asteron_lit : FRAME_Asteron);
}

/* One of the four spikes the Asteron makes: straight on until it is off the screen. a: 0 to a side, 1 down */
static void spike(Object *o)
{
	static const Box boxes[2] = { { -14, 9, 8, 8 }, { -9, 0, 8, 8 } };
	move_x(o);
	move_y(o);
	if ((uint16_t)(o->x - cam.pos_x + 0x10) >= 0xC0 || (uint16_t)(o->y - cam.pos_y + 0x18) >= 0xB8)
	{
		remove(o);
		return;
	}
	if (TOUCHED(o, boxes + o->a))
		objects_hurt();
	show(o, o->a ? FRAME_Asteron_down : FRAME_Asteron_side);
}

/* ---- act 2's boss (Obj12, then spa's Boss5_*): the player is taken to Eggman, who runs off and comes back in his flying machine. It goes from
   side to side over the arena, going down now and then, drops bombs whose blast throws flames to both sides, and shoots fans of five ---- */

#define ST_IDLE 0x399A2BUL
#define WAIT_X 0xEB0                            /* where the player stops, first and then */
#define ARENA_X 0xEF0
#define LEAVE_X 0xF60                           /* once it is over: from there the act is cleared */
#define FLY_HEIGHT (0x6E + 4)                   /* over the trigger's height, BaseY */
#define SONG 0x2A

/* the trigger's state, which is the machine's too */
enum { TOUCH, WALK, SIGN, SETUP, APPEAR, FLY_IN, WAIT_LAUGH, START, FIGHT, FALL, BEATEN, STILL, FLEE, AFTER, LEAVE, LANDS, RUNS, OVER };
enum { FACE_STILL, FACE_LAUGH, FACE_LAUGH_2, FACE_HURT, FACE_BEATEN, FACE_LOOK };
enum { LOWER, HANG, UP, DOWN, LET, DROP, BOMB_FALL };   /* a bomb's: until BOMB_FALL it goes with the machine */

#define FIRES 6

/* after the zone's own; boss_code.h's are at zone_ram's end. The machine's own in its Object: home: BaseY, last_x: StopX, a: its bob's Angle,
   b: BobsLeft, c: BombTmr, d: ShotTmr */
typedef struct
{
	Object *at, *bomb;              /* the machine; the bomb it holds, or 0 */
	uint16_t age;                   /* FightTmr: after two minutes it is weak */
	int16_t walk;                   /* where the player walks to, 0: he does not */
	uint8_t armed;                  /* its bombs hurt */
	uint8_t weak;                   /* 4 hits left or fewer, or its time is over: more bombs, and faster */
	uint8_t dives;                  /* BossMode 0Bh */
	uint8_t signal;                 /* Eggman is gone */
	uint8_t face, face_step, held_face;
	uint8_t steps;
	uint8_t fires;                  /* the step's blast and flames, for show_fires: how many */
	Object *fire[FIRES];
} Fight;
#define fight (*(Fight *)(zone_ram + sizeof(Zone)))
typedef char they_fit[sizeof(Zone) + sizeof(Fight) + sizeof(BossKeep) <= ZONE_RAM ? 1 : -1];

static const Box machine_box = { -24, -11, 49, 39 };

/* Eggman's other face (FACE_...), from its first step */
static void face(uint8_t to)
{
	fight.face = to;
	fight.face_step = 0;
}

/* what hurts him makes Eggman laugh */
static void boss_hurts(void)
{
	if (objects_hurt() && fight.face != FACE_BEATEN)
		face(FACE_LAUGH);
}

/* A frame of the object dx pixels to the right of its point: Eggman's trembling, the machine's jet */
static void show_aside(const Object *o, uint16_t frame, int8_t dx, uint8_t *held)
{
	const int16_t x = o->x + dx - cam.pos_x, y = cam.pos_y + 0x97 - o->y;
	if ((uint16_t)(x + 40) < 240 && (uint16_t)(y + 40) < 232)
		sprites_draw(frame * 4 + (o->flip >> 6), x, y, held);
}

/* Boss5_PlrWalkTo: the player walks to the right by himself, 4 pixels a step, up to x: walked() stops him */
static void walk_to(int16_t x)
{
	fight.walk = x;
	player.state = ST_HELD;
	player.spr_flags &= 0x7F;
	player.speed_x = player.gnd_speed = 0x400;
	player.speed_y = 0;
	set_ani_script(cur_player_chr ? ANI_STAND_TAILS : ANI_STAND);
	player.ani_script |= 0xFFFF;                /* the walking frames, by his speed */
}

/* 1 when he is there; as he comes to the place or past it he is put on it, standing */
static uint8_t walked(void)
{
	if (fight.walk && player.x >= fight.walk)
	{
		player.x = fight.walk;
		fight.walk = 0;
		player.speed_x = player.gnd_speed = 0;
		set_ani_script(cur_player_chr ? ANI_STAND_TAILS : ANI_STAND);
	}
	return !fight.walk;
}

/* Boss5_EggInit to Boss5_EggRun, and Boss5_EggFlee (state 2 from the start). timer: InvulnTmr */
static void boss_eggman(Object *o)
{
	uint16_t frame = FRAME_GAEggman_think;
	int8_t dx = 0;

	switch (o->state)
	{
	case 0:
		if (!--o->timer)
		{
			o->timer = 0x32;
			o->state = 1;
		}
		break;
	case 1:
		frame = FRAME_GAEggman_shock;
		if (o->timer <= 25)                     /* Eggman_ShockLp: he trembles */
		{
			frame = FRAME_GAEggman_shock_2;
			dx = o->timer & 1;
		}
		if (!--o->timer)
		{
			o->speed_x = 0x300;
			o->state = 2;
		}
		break;
	case 2:
		move_x(o);
		if (o->x - cam.pos_x > 160 + 0x20)
		{
			fight.signal = 1;
			o->type = 0;
			return;
		}
		frame = FRAME_GAEggman_run_0 + (o->ani >> 2);
		o->ani = (o->ani + 1) & 15;
		break;
	}
	show_aside(o, frame, dx, &o->held);
}

/* Boss5_BombLoad to Boss5_BombFall. home: DropY, last_y: BombGrav */
static void boss_bomb(Object *o)
{
	static const Box box = { -8, -14, 16, 24 };
	static const uint8_t gravities[4] = { 32, 16, 64, 32 };     /* Boss5_BombSpd */
	const Object *at = fight.at;

	if (o->state == BOMB_FALL)
	{
		if (o->y - 0x0E <= at->home)
		{
			o->y = at->home;
			o->type = GA_BLAST;
			o->ani = 0;
			OBJECT_SOUND(0xBA);
			return;
		}
		move_y(o);
		o->speed_y -= o->last_y;
	}
	else
	{
		if (o->state == LOWER)
		{
			o->home += o->speed_y;
			if (o->home <= 0)
			{
				o->timer = 3;
				o->state = HANG;
			}
		}
		else if (o->state == DROP)
		{
			if (o->timer == 0x0C)
				OBJECT_SOUND(0xBC);
			o->home += o->speed_y;
			o->speed_y -= o->last_y;
			if (!--o->timer)
			{
				o->state = BOMB_FALL;
				fight.bomb = 0;
			}
		}
		else if (!--o->timer)
			switch (o->state++)
			{
			case HANG:
				o->home += 0x100;
				o->timer = fight.weak ? 8 : 0x0F;
				break;
			case UP:
				o->home -= 0x400;
				o->timer = 3;
				break;
			case DOWN:
				o->home += 0x100;
				o->timer = 4;
				break;
			case LET:
				o->last_y = gravities[object_random() & 3];
				o->speed_y = 0;
				o->timer = 0x12;
				break;
			}
		o->x = at->x + (at->flip ? 13 : -13);   /* Boss5_BombAnchr */
		o->y = at->y - 7 + (o->home >> 8);
	}
	if (fight.armed && TOUCHED(o, &box))
		boss_hurts();
	if (o->state == BOMB_FALL)
		show(o, FRAME_GABomb_0 + (fight.steps >> 1 & 1));
}

/* The explosion or flame is one of the step's for show_fires, with its frame in last_x; past FIRES it is not seen */
static void add_fire(Object *o)
{
	if (fight.fires != FIRES)
		fight.fire[fight.fires++] = o;
}

/* boss_boom_step, but shown by show_fires */
static void boss_boom_shared(Object *o)
{
	if (o->ani == 8)
	{
		o->type = 0;
		return;
	}
	o->last_x = FRAME_BossBoom_0 + (o->ani++ >> 1);
	add_fire(o);
}

/* Boss5_Blast: the cloud, whose top carries the player up to the machine; three flames to each side. ani: its steps */
static void boss_blast(Object *o)
{
	static const uint8_t frames[21] = { 0, 1, 1, 2, 2, 3, 3, 4, 4, 4, 5, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9 };
	static const uint8_t pictures[10] = { 0, 0, 1, 1, 2, 2, 2, 3, 3, 4 };
	static const Box hurts[7] = { { -13, 0, 30, 14 }, { -10, 0, 21, 10 }, { -6, 0, 12, 10 }, { -6, 0, 12, 22 }, { -6, 0, 12, 30 }, { -6, 0, 12, 30 },
	                              { -6, 0, 12, 30 } };
	static const Box tops[3] = { { -9, 10, 18, 10 }, { -12, 21, 24, 13 }, { -12, 30, 24, 18 } };
	Object *made;
	uint8_t frame, out;

	if (o->ani == 21)
	{
		o->type = 0;
		return;
	}
	frame = frames[o->ani++];
	if (o->ani == 6 || o->ani == 12 || o->ani == 18)
	{
		out = o->ani == 6 ? 16 : o->ani == 12 ? 32 : 48;
		make(GA_BURST, o->x - out, o->y + 8);
		made = make(GA_BURST, o->x + out, o->y + 8);
		if (made)
			made->flip = 0x80;
	}
	if (frame < 7 && TOUCHED(o, hurts + frame))
		boss_hurts();
	if (frame >= 2 && frame < 8)
		solid(o, tops + (frame < 4 ? frame - 2 : 2), 1);
	o->last_x = FRAME_GABlast_0 + pictures[frame];
	add_fire(o);
}

/* Boss5_Burst: a flame at the blast's side: 10 steps where it is, and it hurts in the first 8 */
static void boss_burst(Object *o)
{
	static const Box box = { -6, -6, 15, 15 };
	if (o->ani == 10)
	{
		o->type = 0;
		return;
	}
	if (o->ani < 8 && TOUCHED(o, &box))
		boss_hurts();
	o->last_x = FRAME_GABurst_0 + (o->ani++ >> 1);
	add_fire(o);
}

/* Boss5_Shot, five times: a fan, 45 degrees from one to the next, from straight ahead round by straight down to straight back */
static void boss_shoot(const Object *o)
{
	uint8_t angle = 0x80;
	int16_t x, y;
	Object *made;
	do
	{
		coll_sine(angle, 3, &x, &y);
		made = make(GA_SHOT, o->x + (o->flip ? -15 - x : 15 + x), o->y + 6 + y);
		if (made)
		{
			coll_sine(angle, 0x400, &x, &y);
			made->speed_x = o->flip ? -x : x;
			made->speed_y = y;
		}
		angle += 0x20;
	}
	while (angle != 0x20);
	OBJECT_SOUND(0xBD);
}

/* One of the fan's shots: straight on until it is off the screen; its two frames in turns */
static void boss_shot(Object *o)
{
	static const Box box = { -2, -2, 5, 5 };
	move_x(o);
	move_y(o);
	if ((uint16_t)(o->x - cam.pos_x + 0x10) >= 0xC0 || (uint16_t)(o->y - cam.pos_y + 0x10) >= 0xB8)
	{
		o->type = 0;
		return;
	}
	if (TOUCHED(o, &box))
		boss_hurts();
	if (o->ani++ & 1)                           /* (each frame's place kept) */
		show_at(o, FRAME_GABossShot_1, 0, &o->held2);
	else
		show_at(o, FRAME_GABossShot_0, 0, &o->held);
}

/* Boss5_Main: 1 when it is beaten */
static uint8_t boss_fight(Object *o)
{
	static const uint8_t counts[8] = { 7, 7, 7, 7, 6, 4, 8, 10 };          /* Boss5_Counts */
	const uint8_t hit = boss_hit(o, &machine_box);
	int16_t x, y;
	Object *made;

	if (hit)
	{
		player.flags &= ~8;                     /* he is thrown away from it instead */
		coll_sine(coll_atan(player.x - o->x, player.y - o->y), 0x400, &x, &y);
		player.speed_x = x;
		player.speed_y = y;
		if (hit == 2)
			return 1;
		face(FACE_HURT);
		if (keep->hits <= 4)
			fight.weak = 1;
	}
	move_x(o);
	if (!fight.dives)
	{
		o->a += 6;
		if ((uint8_t)(o->a - 0x7E) < 6 && !--o->b)
			fight.dives = 1;
	}
	if (fight.dives)
		o->a += 3;
	coll_sine(o->a, fight.dives ? 0x20 : 4, &x, &y);        /* its bob is of 4 pixels, a dive of 32 */
	o->y = o->home + FLY_HEIGHT + y;
	if (fight.dives && (int8_t)(o->a + 2) >= 0)
	{
		fight.dives = 0;
		o->b = counts[object_random() & 7];
	}
	x = keep->left + 0x10;
	if ((uint16_t)(o->x - x) >= (uint16_t)(keep->right + 0x90 - x))
	{
		o->flip ^= 0x80;
		o->speed_x = -o->speed_x;
	}
	if (!--o->c)
	{
		o->c = fight.weak ? 0x5A : 0x96;
		made = make(GA_BOMB, o->x, o->y);
		if (made)
		{
			made->home = 0x800;
			made->speed_y = fight.weak ? -0x100 : -0x80;
			fight.bomb = made;
		}
	}
	if (!--o->d)
	{
		o->d = 0xF0;
		boss_shoot(o);
	}
	if (fight.age < 0xE10)
		fight.age++;
	else
		fight.weak = 1;
	return 0;
}

/* The trigger's step, then the machine's (Boss5_Trigger to Boss5_ClearPose), by its state. timer: the state's steps left. What is seen of it is
   gigantic_angel_boss's, after all the objects */
static void boss(Object *o)
{
	static const uint8_t shake[8] = { 2, 0, 3, 0, 2, 0, 1, 0 };             /* Boss5_Shake */
	Object *made;
	int16_t dx, dy;

	if (o->state == TOUCH)
	{
		dx = player.x - o->x;
		dy = player.y - o->y;
		if (death_mode || player.flags & 2 || dx < -10 || dx > 82 || dy < -14 || dy > 90)    /* Boss5_TrigBody */
			return;
		destroy(o);                             /* (off the list: no distance takes it away) */
		boss_begin(o->x - 0x40, o->x + 0x100);
		sound_song = 0;                         /* (the act's goes on until he stops) */
		plr_screen_y1 = 0x7E + 4;               /* (the Game Gear shows 4 lines less at the top, where Eggman's face is) */
		cam_two_way_y = 0;
		fight.at = o;
		fight.bomb = 0;
		fight.age = 0;
		fight.armed = fight.weak = fight.dives = fight.signal = fight.fires = 0;
		fight.held_face = SPRITE_NONE;
		face(FACE_LOOK);
		o->home = o->y;
		o->last_x = o->x + 0xC0;
		walk_to(WAIT_X);
		made = make(GA_EGGMAN, o->last_x + 0x70, o->y);
		if (made)
			made->timer = 0x4B;
		else
			fight.signal = 1;
		o->state = WALK;
	}
	boss_limits();
	switch (o->state)
	{
	case WALK:                                  /* Boss5_WaitStop */
		plr_screen_x1 = 0x18;
		if (!walked())
			break;
		sound_song = SONG;
		o->state = SIGN;
		break;
	case SIGN:
		plr_screen_x1 = 0x18;
		if (!fight.signal)
			break;
		keep->left = keep->right = cam.pos_x;
		walk_to(ARENA_X);
		o->state = SETUP;
		break;
	case SETUP:                                 /* and Boss5_Init */
		if (!walked())
			break;
		plr_screen_x1 = 0;
		o->last_x += 0x64;
		keep->left = o->last_x - 0x78;
		keep->right = o->last_x - 0x50;
		o->x = o->last_x + 0x8C;
		o->y = o->home + 0x6E;
		o->flip = 0;
		o->timer = 0x3C;
		hud_low(1);
		OBJECT_SOUND(0xBF);
		o->state = APPEAR;
		break;
	case APPEAR:
		level_shake = shake[-o->timer & 7];
		if (--o->timer)
			break;
		OBJECT_SOUND(0xAE);
		set_ani_script(cur_player_chr ? ANI_LOOK_UP_TAILS : ANI_LOOK_UP);
		o->state = FLY_IN;
		break;
	case FLY_IN:
		level_shake = shake[-o->timer-- & 7];
		o->x -= 2;
		if (o->x > o->last_x)
			break;
		level_shake = 0;
		if (!death_mode)                        /* Boss5_PlrStop */
		{
			player.state = ST_IDLE;
			set_ani_script(cur_player_chr ? ANI_IDLE_TAILS : ANI_IDLE);
		}
		o->timer = 0x14;
		o->state = WAIT_LAUGH;
		break;
	case WAIT_LAUGH:
		if (--o->timer)
			break;
		face(FACE_LAUGH);
		o->timer = 0x2E;
		o->state = START;
		break;
	case START:
		if (--o->timer)
			break;
		fight.armed = 1;
		o->speed_x = -0x140;
		o->a = 0xC0;
		o->b = (object_random() & 3) + 6;
		o->c = 0x78;
		o->d = 0x3C;
		o->state = FIGHT;
		break;
	case FIGHT:
		if (!boss_fight(o))
			break;
		fight.armed = 0;                        /* Boss5_Defeated */
		if (player.invinc_tmr < 0x78)
			player.invinc_tmr = 0x78;
		sound_song = SOUND_NO_SONG;
		OBJECT_SOUND(0x8A);
		face(FACE_BEATEN);
		keep->invulnerable = 0;
		o->speed_y = 0x200;
		o->timer = 0x3C;
		o->state = FALL;
		/* fallthrough */
	case FALL:
		o->timer--;
		move_y(o);
		o->speed_y -= 0x40;
		if (o->y <= o->home + 0x14)
		{
			o->timer = 0x4B;
			o->state = BEATEN;
		}
		goto booms;
	case BEATEN:
		if (!--o->timer)
		{
			o->timer = 0x19;
			o->state = STILL;
		}
booms:
		if (!(o->timer & 3))
			boss_boom(o->x, o->y);
		break;
	case STILL:                                 /* then Eggman runs off again */
		if (--o->timer)
			break;
		hud_low(0);
		fight.signal = 1;
		made = make(GA_EGGMAN, o->x, o->home);
		if (made)
		{
			fight.signal = 0;
			made->state = 2;
			made->speed_x = 0x400;
		}
		o->state = FLEE;
		break;
	case FLEE:
		if (!fight.signal)
			break;
		o->timer = 0x1E;
		o->state = AFTER;
		break;
	case AFTER:                                 /* Boss5_FreeCam: the way to the right is open */
		if (--o->timer)
			break;
		keep->right = keep->was_max_x;          /* (no song until the tally's) */
		o->state = LEAVE;
		break;
	case LEAVE:
		if (player.x < LEAVE_X || death_mode)
			break;
		act_cleared = 1;
		player.flags &= ~0x60;
		o->state = LANDS;
		/* fallthrough */
	case LANDS:
		if (player.flags & 2)
			break;
		player_hold(0);                         /* Plr_ScnRunInit */
		boss_run_right();
		o->timer = 0x3C;
		o->state = RUNS;
		break;
	case RUNS:
		boss_runs_right();
		if (--o->timer)
			break;
		act_cleared = 2;
		o->state = OVER;
		break;
	}
}

/* The blast and its flames, or the explosions: with the machine they are more than the 64 sprites there are, and what is left out is
   the last. They are drawn before it in one step and after it in the next, so that all is seen */
static void show_fires(void)
{
	Object **fire = fight.fire;
	do
	{
		show(*fire, (*fire)->last_x);
		fire++;
	}
	while (--fight.fires);
}

/* The machine, with Eggman and the bomb behind it. It is 7 sprites wide */
void gigantic_angel_boss(void) __banked
{
	Object *o = fight.at;
	uint8_t frame = fight.face;

	if (fight.steps++ & 1 && fight.fires)
		show_fires();
	if (o->state >= APPEAR && o->state <= STILL)
	{
		if (frame == FACE_LAUGH)                /* three steps each, 12 times */
		{
			if (fight.face_step & 4)
				frame = FACE_LAUGH_2;
			if ((++fight.face_step & 3) == 3)
				fight.face_step++;
			if (fight.face_step == 12 * 4)
				fight.face = FACE_STILL;
		}
		else if (frame == FACE_HURT && ++fight.face_step == 15)
			fight.face = FACE_STILL;
		show(o, boss_flash(FRAME_GABoss, FRAME_GABossHit, o->flip >> 6));
		if (fight.bomb)
			show(fight.bomb, (fight.bomb->state == DROP ? FRAME_GABomb_0 : FRAME_GABombLow_0) + (fight.steps >> 1 & 1));
		show_at(o, FRAME_GABossFace_0 + frame, 0, &fight.held_face);
		if (o->state < FALL)                    /* Boss5_Anim */
			show_aside(o, (uint8_t)(fight.steps + 1) & 2 ? FRAME_GABossJet_1 : FRAME_GABossJet_0, fight.steps & 1 ? 0 : o->flip ? -8 : 8, &o->held2);
		/* its other side comes to VRAM before it turns: with a blast in play there is no room for it at once */
		if (o->state == FIGHT && (o->flip ? keep->right + 0x90 - o->x : o->x - keep->left - 0x10) < 48)
			sprites_keep(FRAME_GABoss * 4 + ((o->flip ^ 0x80) >> 6));
	}
	if (fight.fires)
		show_fires();
	boss_rings();
}

/* ---- the bridge act 2 starts on, which Eggman breaks ---- */

#define BRIDGE_X 0x180                          /* Obj7A's left edge: 13 pieces of 8 pixels */
#define BRIDGE_Y 0x4B8
#define BRIDGE_PIECES 13
#define BRIDGE_ROW 960                          /* its first line, y down (tools/convert.py's BRIDGE_TOP) */

/* Obj7A and its 12 pieces, side by side: while the bridge stands it is the act's cells. Broken, each piece starts to fall at a step of its
   own (timer), with a pull of its own (home), and blinks from its 15th; the two of a 16x16 cell are sprites once the first of them starts (a) */
static void bridge_breaks(void)
{
	Object *o, *beside = 0;
	uint8_t n;
	for (n = 0; n < BRIDGE_PIECES; n++)
	{
		o = make(GA_PIECE, BRIDGE_X + 8 + n * 8, BRIDGE_Y);
		if (!o)
			break;
		o->timer = o->a = n ? object_random() % 10 + 1 : 7;
		o->home = (object_random() & 0x1F) + 0x80;
		if (n & 1)
		{
			if (o->a < beside->a)
				beside->a = o->a;
			o->a = beside->a;
		}
		beside = o;
	}
}

/* A piece's step: a and timer count down, to the cell's turn into sprites and to its own fall; 30 steps after that it is gone */
static void bridge_piece(Object *o)
{
	if (o->a)
	{
		if (--o->a)
		{
			o->timer--;
			return;
		}
		level_take_wall(o->x - 8, BRIDGE_ROW);
	}
	if (o->timer)
		o->timer--;
	else
	{
		o->speed_y -= o->home;
		move_y(o);
		if (++o->b == 30)
		{
			remove(o);
			return;
		}
		if (o->b > 15 && !(o->b & 1))
			return;
	}
	show(o, FRAME_GABridge);
}

/* A badnik the list brought in: its side, and the crab's walk: the steps argument 1's pixels take at 48h a step (its first way is half of it;
   with none it stands still) */
void gigantic_angel_badnik_start(Object *o) __banked
{
	switch (o->type)
	{
	case CRAB:
		o->a = (uint16_t)(ARG(o, 1) << 8) / 0x48;
		o->b = o->a ? o->a >> 1 : 0x1E;
		o->speed_x = -0x48;
		o->flip = ARG(o, 2) ? 0x80 : 0;
		break;
	case SLICER:
		o->flip = ARG(o, 1) ? 0x80 : 0;
		break;
	case STAR:
		o->last_x = o->x;
		break;
	}
}

/* The step of a badnik, of the boss and of what they make, by its type (zone_gigantic_angel.c's calls it: this bank is another) */
void gigantic_angel_badnik(Object *o) __banked
{
	switch (o->type)
	{
	case CRAB: crab(o); break;
	case SLICER: slicer(o); break;
	case STAR: star(o); break;
	case BLADES: blades(o); break;
	case SPIKE: spike(o); break;
	case CLAW: claw(o); break;
	case BOSS: boss(o); break;
	case GA_EGGMAN: boss_eggman(o); break;
	case GA_BOMB: boss_bomb(o); break;
	case GA_BLAST: boss_blast(o); break;
	case GA_BURST: boss_burst(o); break;
	case GA_SHOT: boss_shot(o); break;
	case GA_PIECE: bridge_piece(o); break;
	case BOSS_BOOM: boss_boom_shared(o); break;
	}
}

/* ---- act 2's scene ---- */

#define ST_SCENE 0x3997D7UL                     /* Plr_GA2Wait: the act's record of the player starts in it */
#define ST_LEAVE_GROUND 0x39AAC6UL

/* The scene's next part, from its first step */
static void scene_goes_to(uint8_t scene)
{
	zone.scene = scene;
	zone.scene_step = 0;
}

/* GA2_Cutscene: Eggman over the bridge's end, with his lever */
static void eggman(void)
{
	const int16_t x = 0x200 - cam.pos_x, y = cam.pos_y + 0x97 - 0x518;
	if ((uint16_t)(x + 40) < 240 && (uint16_t)(y + 40) < 232)
		sprites_draw((FRAME_GA2_Eggman_0 + zone.eggman) * 4, x, y, &zone.held_eggman);
}

/* Plr_GA2Wait to Plr_GA2Fall, and GA2Cut_AniLaugh: the player runs in and stops, looks up at Eggman, who laughs and pulls the lever, and
   falls with the bridge. ST_HELD moves and draws him */
void gigantic_angel_scene(void) __banked
{
	const uint8_t step = ++zone.scene_step;
	Object *made;
	uint8_t n;

	if (zone.scene == SCENE_START)
	{
		if ((uint16_t)player.state != (uint16_t)ST_SCENE)       /* act 1 */
		{
			zone.scene = SCENE_OVER;
			return;
		}
		if (player.x != 0x20)                   /* act 2 from a star post */
		{
			player.signal = 1;
			player.state = ST_IDLE;
			zone.scene = SCENE_OVER;
			for (n = 0; n < BRIDGE_PIECES + 1 << 3; n += 16)        /* (the bridge is gone) */
				level_take_wall(BRIDGE_X + n, BRIDGE_ROW);
			return;
		}
		player.state = ST_HELD;
		hud_gone();
		scene_goes_to(SCENE_WAIT);
	}
	if (zone.scene < SCENE_FALL)
		player.signal = 2;                      /* (the time stands still) */
	switch (zone.scene)
	{
	case SCENE_WAIT:
		if (step < 10)
			break;
		player.speed_x = player.gnd_speed = 0x800;
		player.ani_script |= 0xFFFF;            /* the running frames, by his speed */
		scene_goes_to(SCENE_RUN);
		break;
	case SCENE_RUN:
		if (player.x < 0x180)
			break;
		OBJECT_SOUND(0xA1);
		set_ani_script(ANI_SKID);
		for (n = 1; n < 5; n += 3)     /* two clouds: now and 3 steps later */
		{
			made = make(DUST, player.x, player.y);
			if (made)
				made->state = n;
		}
		scene_goes_to(SCENE_SKID);
		break;
	case SCENE_SKID:
		player.speed_x -= 0x68;
		if (player.x < 0x1A8)
			break;
		player.x = 0x1A8;
		player.speed_x = player.gnd_speed = 0;
		set_ani_script(cur_player_chr ? ANI_STAND_TAILS : ANI_STAND);
		scene_goes_to(SCENE_STAND);
		break;
	case SCENE_STAND:
		if (step < 20)
			break;
		set_ani_script(cur_player_chr ? ANI_LOOK_UP_TAILS : ANI_LOOK_UP);
		scene_goes_to(SCENE_LOOK);
		break;
	case SCENE_LOOK:
		if (step == 10)
			scene_goes_to(SCENE_PAN);
		break;
	case SCENE_PAN:
		plr_screen_y1 += 2;
		if (plr_screen_y1 >= 0x7C)
			scene_goes_to(SCENE_LAUGH);
		break;
	case SCENE_LAUGH:
		sprites_keep(FRAME_GABridge * 4);       /* (a piece is seen from its first step) */
		zone.eggman = step < 20 || step >= 68 ? 0 : (uint8_t)(step - 20) & 4 ? 2 : 1;
		if (step >= 98)
			zone.eggman = 3;
		if (step == 98)
			OBJECT_SOUND(0x96);
		else if (step == 113)
		{
			bridge_breaks();
			zone.bridge = 1;
		}
		else if (step == 131)
		{
			player.speed_x = player.speed_y = 0;
			player.signal = 1;
			plr_screen_y1 = 0x4C;
			set_ani_script(ANI_THROWN);
			player.state = ST_LEAVE_GROUND;
			hud_shown();
			scene_goes_to(SCENE_FALL);
		}
		break;
	}
	eggman();
	if (zone.bridge)
	{
		if (zone.bridge == 1 || zone.bridge == 9 || zone.bridge == 16)
			OBJECT_SOUND(0x8F);
		if (++zone.bridge > 46)
			zone.scene = SCENE_OVER;
	}
}
