/* spa-gg: the screens out of the acts: the SEGA logo, the title, an act's card (pictures.c) */
#ifndef PICTURES_H
#define PICTURES_H
#include "banked.h"

extern volatile unsigned char picture_shown;    /* a picture is on: the frame interrupt leaves the VDP alone */

void pictures_opening(void) __banked;                    /* the logo, ChevimanPorts's splash and the title, until a button */
unsigned char pictures_continue(unsigned char left) __banked;     /* CONTINUE ?, with so many left: 1 when one is taken */
unsigned char pictures_select(void) __banked;            /* with 2 held as the title ends: LEFT and RIGHT go through the acts' cards,
                                                           1 takes one; the act's number, 0 without it */
void pictures_card(unsigned char act) __banked;          /* the act's name; the screen is left off for the act */

#endif
