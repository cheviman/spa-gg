/* spa-gg: the music and the effects (sound.c), by spa's PlaySound numbers: 20h to 43h songs, 80h to D9h effects */
#ifndef SOUND_H
#define SOUND_H

#include <stdint.h>

#if defined(__SDCC) && !defined(SPA)
/* an effect a step for the player's code and one for the rest: the next VBLANK starts them */
extern volatile uint8_t sound_player, sound_object;
#define PLAYER_SOUND(number) (sound_player = (number))
#define OBJECT_SOUND(number) (sound_object = (number))
#else
#define PLAYER_SOUND(number) ((void)0)
#define OBJECT_SOUND(number) ((void)0)
#endif

extern volatile uint8_t sound_song;     /* a song to start in the next VBLANK, or SOUND_NO_SONG to end the one that plays */
#define SOUND_NO_SONG 1
extern volatile uint8_t sound_fast;     /* spa's PlaySound(1) and (2): the Speed Shoes' tempo */

void sound_stop(void);                  /* silence, now */
void sound_frame(void);                 /* a VBLANK of it (the frame interrupt) */
void sound_sega(void);                  /* the SEGA voice: 1.6 seconds, nothing else runs */

#endif
