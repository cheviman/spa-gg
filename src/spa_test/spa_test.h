/* spa-gg: the test ROM that checks spa's decompiled C on spa's runtime against spa's dumps (plan stage 5;
   src/spa_test/main.c, src/spa_test/board.c, tools/make_spa_test.py, tools/check_spa_test.py) */
#ifndef SPA_GG_SPA_TEST_H
#define SPA_GG_SPA_TEST_H
#include "spa_test_data.h"

/* the frame being checked, and the sums of the first one not the same: the runner reads them (with the layer's
   spa_stopped and spa_stopped_at) */
extern volatile uint16_t spa_test_frame;
/* the console's time at that frame's end (its VBLANK, master clocks), and the console's steps so far */
extern volatile uint64_t spa_test_time;
extern volatile uint32_t spa_test_steps;
extern spa_test_sum spa_test_have, spa_test_want;

/* the board's start from the hand-over: the chip, the I/O, the clock and the console's time (src/spa_test/board.c) */
void spa_test_start(void);

/* the flash's start: the save the board keeps erased, the chip reading, its ID bytes from the ROM (flash.c) */
void flash_start(void) __banked;

#endif
