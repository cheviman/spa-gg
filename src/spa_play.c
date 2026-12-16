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

void Gbl_FrameLoop(uint32_t carried) __banked;     /* spa's: the global object's frame end (WaitSomeFrames, the joypad, ...) */

void flash_start(void) __banked;

/* 'size' bytes of a bank of the dump to a bank of the cartridge's RAM, through the system's RAM (both are slot 2's) */
static void load_bank(uint8_t rom_bank, const uint8_t *data, uint8_t ram_bank, uint16_t size)
{
	uint8_t piece[256];                 /* on the stack: it runs once, at the start, when the stack is shallow, and
	                                       spa's typed C needs the RAM for its deeper frames */
	uint16_t offset;

	for (offset = 0; offset < size; offset += sizeof(piece))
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
	load_bank(PLAY_MEMORY_BANK, play_memory, WORK_RAM_BANK, 0x3400);  /* 7400-7FFF: the flash's kept save */
	load_bank(PLAY_VIDEO_BANK, play_video, VIDEO_BANK, 0x4000);
	board_start(play_io);
	flash_start();
}

#if PLAY_BOOT
/* The registers at the cartridge's entry, as spa's runtime's bios.c gives the BIOS's boot (src/spa_test/main.c's):
   the system mode with IFF 7 in the SR, XHL3 5040, XIX FF23C3, XIY FF23DF, XIZ 6480 and the stack at 6C00 */
#define ENTRY_SR    0xF842u
#define ENTRY_XHL3  0x5040u
#define ENTRY_XIX   0xFF23C3u
#define ENTRY_XIY   0xFF23DFu
#define ENTRY_XIZ   0x6480u
#define ENTRY_XSSP  0x6C00u

/* spa's game from its entry, for good: the SEGA screen, the title, the acts */
void spa_play_run(void)
{
	static uint32_t hand_over[20];        /* XWA, XBC, XDE, XHL of banks 0-3, then XIX, XIY, XIZ, XSSP */

	SMS_enableSRAMBank(WORK_RAM_BANK);      /* spa's RAM in slot 2 for good (ram_at's array at 8000) */
	hand_over[15] = ENTRY_XHL3;
	hand_over[16] = ENTRY_XIX;
	hand_over[17] = ENTRY_XIY;
	hand_over[18] = ENTRY_XIZ;
	hand_over[19] = ENTRY_XSSP;
	ngp_game_set_object(ENTRY_XIZ);
	sr_rest = ENTRY_SR & ~0xD7u;
	f_alt_rest = 0;
	memory_sp = ENTRY_XSSP;
	ngp_game_entry(hand_over);
	spa_stop(SPA_STOP_UNREACHABLE, 0);
}
#else
/* spa's game from the dump, for good: the frame loop's wait the dump stopped in, then the object loop */
void spa_play_run(void)
{
	SMS_enableSRAMBank(WORK_RAM_BANK);      /* spa's RAM in slot 2 for good (ram_at's array at 8000) */
	uint32_t object = ROOT_OBJECT;

	memory_sp = RAM32(OBJ_STACK_PTR);
	ngp_game_set_object(object);
	Gbl_FrameLoop(0);
	for (;;)                                /* (EntryPoint's last loop: the routine may move 'self') */
	{
		object = LINKED(object, RAM16(object + OBJECT_NEXT));
		ngp_game_set_object(object);
		call_code(RAM32(object));
		object = ngp_game_object();
	}
}
#endif
#endif
