/* spa-gg: the screens out of the acts: the SEGA logo, the title, an act's card (pictures.c) */
#ifndef PICTURES_H
#define PICTURES_H
#include "banked.h"

extern volatile unsigned char picture_shown;    /* a picture is on: the frame interrupt leaves the VDP alone */

#define PICTURES_DEMOS 2
#define PICKED_SPECIAL 0x80                     /* pictures_select's: the special stage in the low bits, not an act */
unsigned char pictures_opening(unsigned char title) __banked;       /* the logo and ChevimanPorts's splash (not with title), the title and
                                                           its menu, until the game is to start: 0; or 30 seconds with no
                                                           key: the demo to play, 1 or 2 */
unsigned char pictures_demo(void) __banked;              /* the demo's pad in a step; FFh: it has ended */
unsigned char pictures_continue(unsigned char left) __banked;     /* CONTINUE ?, with so many left: 1 when one is taken */
unsigned char pictures_select(void) __banked;            /* after the title. With the cheat in (pictures.c) and 2 held LEFT and RIGHT
                                                           go through the acts' cards, 1 takes one; the act's number, 0
                                                           without it. Or what LEVEL SELECT (in the options) or CONTINUE
                                                           picked: an act, or PICKED_SPECIAL and a stage */
void pictures_fade(void) __banked;               /* a step of act_fade: the act's colours in from white */
void pictures_pause(unsigned char on) __banked;  /* the pause's band across the act's screen, or what was there */
void pictures_card(unsigned char act) __banked;          /* the act's name; the screen is left off for the act */

#endif
