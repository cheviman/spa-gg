/* spa-gg: what the screens out of the acts share (pictures.c has it, puzzle.c uses it too): they are in the same code bank */
#ifndef SCREENS_H
#define SCREENS_H

#define FIRE (PORT_A_KEY_1 | PORT_A_KEY_2 | START)
#define START 0x80                              /* wait_frame's: the Game Gear's START */
#define DIRECTIONS (PORT_A_KEY_UP | PORT_A_KEY_DOWN | PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT)
#define SCREEN_BUFFER 80

extern unsigned char last_keys, pressed;        /* the pad as wait_frame found it, and what has just been pressed */
extern unsigned char song_late;                 /* the frames until the menus' song starts (DoDelayedBGM), 0: none to start */
extern unsigned char screen_buffer[SCREEN_BUFFER];  /* a screen's own, while it is there */

/* count bytes (0: 256) to VRAM, in VBLANK or with the screen off */
void vram_out(unsigned int address, const unsigned char *from, unsigned char count) __naked;
void put_tiles(unsigned int number, const unsigned char *tiles, unsigned int count);    /* up to 7 more than count, the screen off */
void screen_off(unsigned char scroll);          /* black and with no sprites; scroll: its Y */
void show_picture(const unsigned char *lines);  /* the screen on, with these 64 bytes of colours */
unsigned char wait_frame(void);                 /* a VBLANK more; not 0 when a button has just been pressed */
unsigned char wait_frames(unsigned char frames);
/* 64 bytes of colours, level fifteenths of the way from to (0: black, 15: white); show_shade puts them on the screen */
void shade(const unsigned char *lines, unsigned char level, unsigned char to);
void show_shade(void);
void fade_out(const unsigned char *lines, unsigned char to);    /* to black or to white, a fifth every 6 frames, as spa's */

void puzzle_room(void);                         /* puzzle.c: the PUZZLE ROOM, until it is left */
#endif
