/* spa-gg: spa's type 68h (objects_common.c's Obj68_...), a row of spikes that comes out of the floor and goes back, for the zones
   that have it (Sky Chase, Aerobase, Cosmic Casino, Gigantic Angel). Include it after object_code.h and the zone's frames_ZONE.h; in the zone's
   tools/frames/ZONE.py: *series("MovSpikes", 2, 0x89) in FRAMES and "MovSpikes" in AS_IT_IS. In the zone's file:
   case MOVING_SPIKES in start(): moving_spikes_start(o), and in its step: moving_spikes(o).
   a: its spikes (argument 1), b: half their width; ani: its cycle's step, of 77: 60 hidden, one half out, 15 out, one half out */
#ifndef OBJECT_68_H
#define OBJECT_68_H

#define MOVING_SPIKES 0x68

/* its list point is the first spike's: x goes to the row's middle, for its boxes */
static void moving_spikes_start(Object *o)
{
	o->a = ARG(o, 1);
	o->b = o->a << 3;                           /* 16 pixels each */
	o->x += o->b - 6;                           /* its middle */
}

/* Its step: the cycle goes on wherever the screen is. Out or half out it is shown spike by spike, its points hurt and its body is solid
   at its sides */
static void moving_spikes(Object *o)
{
	Box box;
	uint8_t n, frame;
	int16_t x;

	if (++o->ani == 77)
		o->ani = 0;
	if (o->ani < 60 || is_far(o))
		return;
	if (o->home + 24 < cam.pos_y)               /* under the screen: no sprites wasted */
		return;
	frame = FRAME_MovSpikes_f1;
	o->y = o->home;
	if (o->ani == 60 || o->ani == 76)
		frame = FRAME_MovSpikes_f0;
	x = o->x;
	o->x += 6 - (int16_t)o->b;                  /* each one's point is 6 pixels from its left */
	for (n = o->a; n; n--)
	{
		show(o, frame);
		o->x += 16;
	}
	o->x = x;
	if (frame == FRAME_MovSpikes_f0)
		o->y -= 8;                              /* half out: only its boxes go down */
	if ((uint16_t)(o->x + o->b - cam.pos_x) >= 160 + (o->b << 1) || (uint16_t)(o->y + 24 - cam.pos_y) >= 152 + 24)
		return;                                 /* off the screen */
	if (o->ani == 60)
		OBJECT_SOUND(0x91);
	if ((uint16_t)(player.x - o->x + 96) >= 192)
		return;                                 /* (its boxes only matter near him) */
	box.x = -(int8_t)o->b + 2;
	box.y = 0x17;
	box.w = (o->b << 1) - 4;
	box.h = 3;
	if (TOUCHED(o, &box))
		objects_hurt();
	box.x = -(int8_t)o->b;
	box.y = 0;
	box.w = o->b << 1;
	box.h = 24;
	solid(o, &box, 0x0C);
}

#endif
