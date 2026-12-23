/* spa-gg: the conveyor belts of Cosmic Casino and Gigantic Angel, spa's Obj4D (objects_common.c): their zones' files include it
   after object_code.h. The belt itself is in the act's map: nothing is drawn. In the zone's file: case CONVEYOR in start():
   conveyor_start(o), and in its step: conveyor(o).
   home: its right end's X (its box is 1 pixel high, 1 to 2 over its point); speed_x: what it carries him by (arguments 1 and 2) */
#ifndef OBJECT_4D_H
#define OBJECT_4D_H

#define CONVEYOR 0x4D

/* its speed and its right end, from its arguments */
static void conveyor_start(Object *o)
{
	static const uint8_t widths[4] = { 58, 82, 106, 130 };         /* CnvBelt_HBoxes, by its argument 3 */
	o->speed_x = ARG(o, 1) | ARG(o, 2) << 8;
	o->home = o->x - 1 + widths[ARG(o, 3) ? (ARG(o, 3) - 1) & 3 : 0];
}

/* Obj4D_Main: the player on it, on the ground, is moved by its speed */
static void conveyor(Object *o)
{
	const int16_t dy = o->y + 1 - player.y;
	uint8_t frac;

	/* (over() takes no box this wide) */
	if (dy > plr_top || dy + 1 < plr_bottom || (player.flags & 2) || !has_body || player.x + 7 < o->x - 1 || player.x - 7 > o->home)
		return;
	frac = player.x_frac + (uint8_t)o->speed_x;
	player.x += (int8_t)(o->speed_x >> 8) + (frac < (uint8_t)o->speed_x);
	player.x_frac = frac;
}

#endif
