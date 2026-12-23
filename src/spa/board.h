/* spa-gg: the board under spa's decompiled C, what the layer (src/spa/layer.c) leaves to it (plan stage 5).

   The layer serves spa's memories, its RAM (004000-007FFF) and its ROM (200000-3FFFFF, and the BIOS's tables of
   spa's table.c); the board serves the rest of spa's bus (the TMP95C061's registers 00-7F, the I/O 80-BF, the
   K2GE's 008000-00BFFF), the time (the waits), the interrupts and the system calls:
   - src/spa/board.c, the ROM's: the K2GE kept as it is in the cartridge's RAM, bank 1, the I/O as spa wrote it but
     for the pad (the Game Gear's), the waits the port's frame (main.c's play_frame), spa's VBlank interrupt;
   - src/spa/test/board.c, the test ROM's: spa's runtime as it comes (its console, TMP95C061, K2GE and sound CPU,
     tools/extract_spa_runtime.py), the board that spa's C is checked on against spa's dumps. */
#ifndef SPA_GG_BOARD_H
#define SPA_GG_BOARD_H
#include <stdint.h>

/* the cartridge's RAM in slot 2 (the Sega mapper's FFFC bit 3) */
#define SLOT2 ((uint8_t *)0x8000)
#define WORK_RAM_BANK 0                 /* spa's 004000-007FFF */
#define VIDEO_BANK 1                    /* spa's 008000-00BFFF */

/* spa's bus outside its RAM and ROM */
uint8_t board_read8(uint32_t address);
void board_write8(uint32_t address, uint8_t data);

/* the ROM's board (src/spa/board.c): its I/O from the dump spa's game starts from (src/spa/spa_play.c), and the K2GE's VBlank
   interrupt, which the port's frame raises after its flush to VRAM */
void board_start(const uint8_t *io_bytes);
void board_vblank(void);

/* the port's frame (main.c), where spa's waits go in the ROM: the Game Gear's VBlank, the flush to VRAM, spa's
   VBlank interrupt (board_vblank), the next screen from spa's camera */
void play_frame(void);

/* the places in bank 1 (VIDEO_BANK) that hold the end of the flash's save (flash.c): offsets in the bank, of the
   K2GE's registers it does not have, which spa's program writes none of. spa_play.c's start leaves them as they are */
#define SAVE_1 0x0410u
#define SAVE_1_SIZE 0x3D0u
#define SAVE_2 0x0140u
#define SAVE_2_SIZE 0xC0u
#define SAVE_3 0x0040u
#define SAVE_3_SIZE 0x60u

/* the cartridge's space, 200000-3FFFFF, by its offset (address - 200000): its flash's ID bytes after an ID
   command, and the save area as the program wrote it, are the board's; board_flash_read gives 1 and the byte when
   the board has it, 0 for the ROM's byte. A write is the flash's command (MAME's flash_w). Banked: the test board's
   flash (src/spa/test/flash.c) has a code bank of its own, the fixed code has no room for it */
uint8_t board_flash_read(uint32_t offset, uint8_t *byte) __banked;
extern uint8_t board_flash_reading;     /* 1 while the flash reads as the ROM but in the save area (layer.c reads
                                           the ROM straight then) */
void board_flash_write(uint32_t offset, uint8_t data) __banked;

/* Why spa's C stopped (spa_stop): the run ends there, the screen's border red, the reason and the address in
   spa_stopped and spa_stopped_at (the test ROM's runner reads them, tools/check_spa_test.py) */
enum
{
	SPA_RUNNING,
	SPA_STOP_NO_ROUTINE,         /* call_code: no routine starts at the address */
	SPA_STOP_NESTED_OBJECT,      /* call_code inside an object's routine */
	SPA_STOP_OBJECT_END,         /* ngp_object_end outside the object loop's call */
	SPA_STOP_RESTART,            /* ngp_restart with no entry's mark */
	SPA_STOP_UNKNOWN_CALL,       /* a call through a register to code no recording reached */
	SPA_STOP_INVALID_JUMP,       /* a jump no recording took */
	SPA_STOP_UNREACHABLE,
	SPA_STOP_POWER_OFF,
	SPA_STOP_COPY_SIZE,          /* a struct of the ROM larger than data_copy's buffers */
	SPA_STOP_BIOS,               /* a read of the BIOS's space where spa's table.c has no table */
	SPA_STOP_HANDLER,            /* an interrupt's vector where no function starts */
	SPA_STOP_CONTROL,            /* a control register the runtime does not have */
	SPA_STOP_SOUND,              /* the sound CPU's program left its path */
	SPA_STOP_CODE_COPY,          /* a copy of code outside the work RAM */
	SPA_STOP_FLASH,              /* a flash write or erase outside the save the board keeps */
	SPA_STOP_PASSED = 0x80,      /* the test ROM: every frame the same as spa's */
	SPA_STOP_DIFFERENT           /* the test ROM: a frame not the same as spa's (spa_stopped_at its number) */
};

extern volatile uint8_t spa_stopped;
extern volatile uint32_t spa_stopped_at;
void spa_stop(uint8_t why, uint32_t address);

/* a copy of 'size' bytes at 'offset' of the Game Gear's ROM bank 'bank', the work RAM paged back after it */
void gg_rom_copy(uint8_t bank, uint16_t offset, void *to, uint16_t size);

#endif
