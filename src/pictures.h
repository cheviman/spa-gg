/* spa-gg: the screens out of the acts: the SEGA logo, the title, an act's card (pictures.c) */
#ifndef PICTURES_H
#define PICTURES_H

extern volatile unsigned char picture_shown;    /* a picture is on: the frame interrupt leaves the VDP alone */

void pictures_opening(void);                    /* the logo, ChevimanPorts's splash and the title, until a button */
void pictures_card(unsigned char act);          /* the act's name; the screen is left off for the act */

#endif
