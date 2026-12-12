/* spa-gg: spa's game in the playable ROM (plan stage 5, tools/build.py --spa).

   spa's decompiled C runs the act from one of spa's dumps (tools/make_play.py --spa: its work RAM and the Z80's,
   the K2GE's and the I/O at a frame's VBLANK), on the layer (src/layer.c) and the ROM's board (src/board.c); the
   port draws what it leaves in spa's RAM (main.c's play_frame). At a dump's VBLANK spa waits in its frame loop: the
   object loop's first record (RootObject, the global object's Gbl_SegaScreen) is in Gbl_FrameLoop's WaitSomeFrames,
   so the game goes on from there, and then the object loop goes on with the next record (EntryPoint's last loop).
   All of the game's state is spa's RAM; what spa had on its stack at the dump is only that call, made again. */
#ifdef SPA
#include <stdint.h>
#include <string.h>
#include "ngp/game.h"
#include "board.h"
#include "play_spa.h"

#define TARGET_GG
#include "SMSlib.h"

#define ROOT_OBJECT 0x401AUL            /* RootObject: the object list's first record (spa_program.h) */
#define OBJ_STACK_PTR 0x4016UL          /* ObjStackPtr: spa's stack at the object loop */
#define OBJECT_NEXT 6                   /* struct Object's Next: the next record's address in the page */

void Gbl_FrameLoop(void) __banked;      /* spa's: the global object's frame end (WaitSomeFrames, the joypad, ...) */

/* one bank of the dump to one bank of the cartridge's RAM, through the system's RAM (both are slot 2's) */
static void load_bank(uint8_t rom_bank, const uint8_t *data, uint8_t ram_bank)
{
	static uint8_t piece[256];
	uint16_t offset;

	for (offset = 0; offset < 0x4000; offset += sizeof(piece))
	{
		gg_rom_copy(rom_bank, (uint16_t)data - 0x8000 + offset, piece, sizeof(piece));
		SMS_enableSRAMBank(ram_bank);
		memcpy(SLOT2 + offset, piece, sizeof(piece));
	}
	SMS_enableSRAMBank(WORK_RAM_BANK);
}

/* spa's memories and I/O as the dump has them */
void spa_play_start(void)
{
	load_bank(PLAY_MEMORY_BANK, play_memory, WORK_RAM_BANK);
	load_bank(PLAY_VIDEO_BANK, play_video, VIDEO_BANK);
	board_start(play_io);
}

/* spa's game from the dump, for good: the frame loop's wait the dump stopped in, then the object loop */
void spa_play_run(void)
{
	memory_sp = RAM32(OBJ_STACK_PTR);
	xiz = ROOT_OBJECT;
	Gbl_FrameLoop();
	for (;;)
	{
		xiz = LINKED(xiz, RAM16(xiz + OBJECT_NEXT));
		call_code(RAM32(xiz));
	}
}
#endif
