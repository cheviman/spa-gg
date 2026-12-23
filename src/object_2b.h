/* spa-gg: the doors of Secret Plant and Gigantic Angel, spa's Obj2B and Obj2C (zone_secret_plant.c): their zones' files
   include it after object_code.h and their frames, which have the door as
   ("SPDoor", [("Obj2B_Loop_f0", 0x89), ("Obj2B_Loop_f1", 0x12A)]): AS_IT_IS where no 2C has its argument 3 (Gigantic Angel),
   which mirrors it */
#ifndef OBJECT_2B_H
#define OBJECT_2B_H

enum { TIMED_DOOR = 0x2B, ONE_WAY_DOOR };

static const Box door_box = { -6, -1, 12, 64 };         /* Obj2C_Body */

/* Obj2B: up and down its argument 1 of pixels in its argument 2 of steps, still for its argument 3 at each end. home: MoveStep,
   last_x: Progress; state 0 waits, 1 moves */
static void timed_door_start(Object *o)
{
	o->home = (uint16_t)(ARG(o, 1) << 8) / ARG(o, 2);
	o->speed_y = -o->home;
	o->timer = ARG(o, 3) + 1;
}

/* its step: it moves, or waits, wherever the screen is; it is only shown and solid near it */
static void timed_door(Object *o)
{
	if (!o->state)
	{
		if (!--o->timer)
		{
			o->speed_y = -o->speed_y;
			o->last_x = 0;
			o->state = 1;
		}
	}
	else
	{
		move_y(o);
		o->last_x += o->home;
		if ((uint8_t)((uint16_t)o->last_x >> 8) >= ARG(o, 1))
		{
			o->timer = ARG(o, 3) + 1;
			o->state = 0;
		}
	}
	if (is_far(o))
		return;
	show(o, FRAME_SPDoor);
	solid(o, &door_box, 0x0F);
}

/* Obj2C: up while the player is on its one side (the left one; the right with its argument 3), down a step at a time once he is
   past it; a: Step */
static void one_way_door(Object *o)
{
	static const uint8_t heights[13] = { 64, 64, 64, 64, 64, 56, 48, 40, 32, 24, 16, 8, 0 };       /* Obj2C_Lower */
	if ((player.x >= o->x) != (ARG(o, 3) == 1))
	{
		if (o->a != 12)
			o->a++;
	}
	else if (o->a)
		o->a--;
	o->y = o->home + heights[o->a];
	if (is_far(o))
		return;
	if (ARG(o, 3))
		o->flip = 0x80;
	show(o, FRAME_SPDoor);
	solid(o, &door_box, 0x0F);
}

#endif
