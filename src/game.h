/* spa-gg: the act's counters, the rings in the tiles and the HUD (game.c) */
#ifndef GAME_H
#define GAME_H

#include <stdint.h>

extern uint16_t ring_count;         /* spa's RingCounter: 0 to 999 */
extern uint8_t life_count;          /* LifeCounter and one more: 1 is the last */
extern uint8_t continue_count;      /* ContinueCount */
extern uint16_t level_time;         /* LevelTime, in steps */

void game_start(void);              /* a new game's act: option_lives lives */
void game_restart(void);            /* the act again after a death: a life less, no rings, the lamppost's time; or the next act after a clear */
void game_continue(void);           /* the act from its start with a continue: option_lives lives */
void game_special(uint8_t won);     /* after a special stage: 1, a continue more */
void game_step(void);
void game_add_rings(int16_t rings);
void game_add_life(void);
extern uint8_t score_digits[8];      /* spa's score, a digit each: shown at an act's end (tally.c) */
void game_score(uint8_t digit, uint8_t count);      /* AddScore: count (up to 9) more in the digit: 5 the hundreds, 4 the thousands */
void game_song_back(void);          /* RestoreBGM: the act's song, after a boss's or the drowning's */
void game_sounds(void);             /* the act's song, each step */

/* the title's OPTIONS (pictures.c), as spa's GAME OPTION */
extern uint8_t option_easy;         /* EASY: the objects with parameter 1 are not in the acts */
extern uint8_t option_no_time_out;  /* TIME OUT off: 10 minutes do not kill him */
extern uint8_t option_lives;        /* PLAYER: 1, 3 or 5 */
extern uint8_t option_tails;        /* PLAY AS: 1 Tails (the port's: in spa he is only the duel's second player) */

extern unsigned char tails_held;
void tails_draw(void);              /* his tails, under him: after sprites_prepare */

extern uint8_t game_lamp_passed;    /* a lamppost was touched in this act: act_again starts from it */
extern int16_t lamp_x, lamp_y;
extern uint8_t game_lamp_left;      /* it starts him again facing left */
void game_lamp_post(int16_t x, int16_t y, uint8_t left);
extern uint8_t game_song_on;        /* the card has started the act's song */

#endif
