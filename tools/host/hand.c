/* spa-gg's check of the hand-written functions (src/spa_hand.c, tools/build.py's SPA_HAND): each runs on the PC
   against spa's own (spa-decomp's spa_decompiled.lib) from the same state, and the two states after are compared.

   hand ASSETS DUMPS FUNCTION FRAME... [--fuzz N SEED]       (a FRAME may be FIRST:LAST, every second frame)

   A state is DUMPS/FRAME_main_ram.bin (the work RAM, 4000-6FFF, into spa's variables by ram_image.c) and random
   values of the registers the typed C still keeps (left_ix, left_iy, ...). Each FRAME gives 1 + N cases: the dump's own, then N with the function's inputs changed at random (its
   `fuzz`). spa's runs, its RAM and registers and result are kept, the state is put back, the hand's runs; then all of
   the work RAM, those registers and the result (field by field) must be the same. tools/check_hand.py builds it and runs it.

   Prints a line for each case that differs (the first 8 bytes or registers that do), then a summary. Exit 1 if any
   case differs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <excpt.h>
#include "program.h"

#define RAM_SIZE 0x3000

/* spa-decomp's ram_image.c: the typed C's variables from the RAM's bytes, and back */
void ngp_ram_image_load(void);
void ngp_ram_image_write(void);

/* the hand's, as src/spa_hand.c defines them (a struct result through an out pointer, as on the Game Gear) */
uint32_t hand_RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0);
uint16_t hand_GetLevelTileXY(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select, uint32_t header);
uint32_t hand_GetCollValue(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select);
void hand_GetCollDataPtr(struct GetCollDataPtr_Result *result_out, uint16_t point_x, uint16_t point_y_in);
void hand_AddSpriteObject(struct AddSpriteObject_Result *result_out, uint32_t spr_entry_2, uint16_t spr_key,
                          uint16_t spr_frame, uint16_t ix, uint16_t qix, uint16_t pos_y, uint16_t spr_attr_lo,
                          uint16_t spr_attr_hi);
void hand_CopySprites(struct CopySprites_Result *result_out, uint16_t rem_sprite_tiles, uint16_t qbc0, uint16_t palette_lo,
                      uint16_t palette_hi);

/* spa's own, as src/spa_hand.c calls them (the GG's build keeps them under these names) */
uint32_t spa_RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0) { return RefreshPalettes(c0, b0, qbc0); }

static uint32_t seed = 1;
static uint32_t outs[8];                /* a function's result, field by field, compared too */
static uint32_t args[8];                /* the arguments of a case (random, the fuzz's) */
static int fuzz_round;                  /* 0: the dump's own state (its arguments still random) */

static uint32_t next_random(void)
{
	seed = seed * 1103515245u + 12345u;
	return seed >> 8;
}

/* ---- the functions ---- */

static void run_spa_RefreshPalettes(void) { outs[0] = RefreshPalettes((uint8_t)args[0], (uint8_t)args[1], (uint16_t)args[2]); }
static void run_hand_RefreshPalettes(void)
{
	outs[0] = hand_RefreshPalettes((uint8_t)args[0], (uint8_t)args[1], (uint16_t)args[2]);
}

/* the palettes' refresh asked, some slots' users and fades changed, now and then a global fade */
static void fuzz_RefreshPalettes(void)
{
	NeedPalRefresh = next_random() % 4 ? 1 : 0;
	for (int slot = 0; slot < 0x32; slot++)
	{
		struct PalSlot *p = PALSLOT(PalObj_Sprite_ADDRESS + slot * 8);
		uint32_t r = next_random();
		if (r % 8 == 0)
			p->Users = (uint8_t)(r >> 8) % 3;
		if (r % 16 == 1)
		{
			p->FadeSpeed = (uint8_t)(r >> 12);
			p->FadeCnt = (uint8_t)(r >> 20);
			p->DestID = (uint16_t)((r >> 4) % 64);
		}
	}
	if (next_random() % 16 == 0)
		GblFade_ColR = (uint8_t)next_random();
}

/* a point of the act (the level's size), on plane 1 or 2 */
static void random_point(void)
{
	uint16_t size_x = (uint16_t)(LEVELHDR(curLevelHdrOfs)->SizeX * 32u), size_y = LevelSizeY;
	static uint16_t x, y;                       /* half of them near the last one, as the game's probes are */

	if (next_random() % 2 || !size_x || !size_y)
		x = (uint16_t)(next_random() % (size_x ? size_x : 1)), y = (uint16_t)(next_random() % (size_y ? size_y : 1));
	else
	{
		x = (uint16_t)((x + next_random() % 81u - 40u) % size_x);
		y = (uint16_t)((y + next_random() % 81u - 40u) % size_y);
	}
	args[0] = x;
	args[1] = y;
	if (next_random() % 8 == 0)                 /* now and then past the level's edges (a probe above its top) */
		args[1] = (uint16_t)(size_y + next_random() % 64u - 32u);
	args[2] = next_random() % 2 ? 0x100u : 0u;
	args[3] = next_random();
}

static void run_spa_GetLevelTileXY(void)
{
	outs[0] = GetLevelTileXY((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3], curLevelHdrOfs);
}
static void run_hand_GetLevelTileXY(void)
{
	outs[0] = hand_GetLevelTileXY((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3],
	                              curLevelHdrOfs);
}
static void run_spa_GetCollValue(void)
{
	outs[0] = GetCollValue((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3]);
}
static void run_hand_GetCollValue(void)
{
	outs[0] = hand_GetCollValue((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3]);
}

static void colldata_outs(const struct GetCollDataPtr_Result *r)
{
	outs[0] = r->ret, outs[1] = r->point_y_in, outs[2] = r->horiz_map_lo, outs[3] = r->horiz_map_hi;
	outs[4] = r->wall_map_lo, outs[5] = r->wall_map_hi, outs[6] = r->xix, outs[7] = r->tile_coll_in;
}
static void run_spa_GetCollDataPtr(void)
{
	Coll_CurPlane = (uint8_t)(args[2] >> 8);
	struct GetCollDataPtr_Result r = GetCollDataPtr((uint16_t)args[0], (uint16_t)args[1]);
	colldata_outs(&r);
}
static void run_hand_GetCollDataPtr(void)
{
	struct GetCollDataPtr_Result r;
	memset(&r, 0xA5, sizeof(r));
	Coll_CurPlane = (uint8_t)(args[2] >> 8);
	hand_GetCollDataPtr(&r, (uint16_t)args[0], (uint16_t)args[1]);
	colldata_outs(&r);
}

static void run_spa_CopySprites(void)
{
	struct CopySprites_Result r = CopySprites((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3]);
	outs[0] = r.ret, outs[1] = r.xhl0_in;
}
static void run_hand_CopySprites(void)
{
	struct CopySprites_Result r;
	hand_CopySprites(&r, (uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3]);
	outs[0] = r.ret, outs[1] = r.xhl0_in;
}

/* the sprite objects moved (some near the screen's edges), mirrored, given another object's layout; the camera's
   shake */
static void fuzz_CopySprites(void)
{
	uint16_t layouts[30];
	int n;

	args[0] = next_random(), args[1] = next_random(), args[2] = next_random(), args[3] = next_random();
	if (!fuzz_round)
		return;
	for (n = 0; n < 30; n++)
		layouts[n] = SPRENTRY(SPRENTRY_ADDRESS(n))->Layout;
	for (n = 0; n < 30; n++)
	{
		struct SprEntry *entry = SPRENTRY(SPRENTRY_ADDRESS(n));
		uint32_t r = next_random();
		if (r % 4 == 0)
			entry->PosX = (int16_t)(entry->PosX + (int16_t)(next_random() % 241u) - 120);
		if (r % 4 == 1)
			entry->PosY = (int16_t)(entry->PosY + (int16_t)(next_random() % 241u) - 120);
		if (r % 8 == 2)
			entry->SprFlags ^= (uint8_t)(next_random() & 0xC0u);
		if (r % 16 == 3 && layouts[next_random() % 30])
			entry->Layout = layouts[next_random() % 30];
		if (r % 32 == 4)
			entry->PosX = (int16_t)(next_random() % 16u) - 8 + (next_random() % 2 ? 0 : 0xA0);
	}
	if (next_random() % 4 == 0)
		CamShakeOfsY = (uint8_t)(next_random() % 9u - 4u);
}

/* AddSpriteObject: a key (half of them one the list has), a frame, the attributes and a place (near the screen
   and off it); now and then no objects left */
static void fuzz_AddSpriteObject(void)
{
	uint32_t r = next_random();

	args[0] = next_random() << 8 ^ next_random();               /* spr_entry_2 */
	args[1] = next_random();                                     /* spr_key */
	if (r % 2)
	{
		uint16_t entry = SprObjRAM, steps = (uint16_t)(next_random() % 8u);
		while (steps-- && entry != 0xFFFFu && SPRENTRY(entry)->Next != 0xFFFFu)
			entry = SPRENTRY(entry)->Next;
		if (entry != 0xFFFFu)
			args[1] = SPRENTRY(entry)->SortKey;
	}
	args[2] = next_random();                                     /* spr_frame */
	args[3] = (uint16_t)(next_random() % 0x200u - 0x80u);        /* ix */
	args[4] = next_random();                                     /* qix */
	args[5] = (uint16_t)(next_random() % 0x200u - 0x80u);        /* pos_y */
	args[6] = next_random();                                     /* spr_attr_lo */
	args[7] = next_random();                                     /* spr_attr_hi */
	if (r % 8 == 0)
		RemSpriteObjs = 0;
	else if (r % 8 == 1)
		RemSpriteObjs = (uint8_t)(1 + r % 3);
}
static void run_spa_AddSpriteObject(void)
{
	struct AddSpriteObject_Result r = AddSpriteObject(args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3],
	                                                  (uint16_t)args[4], (uint16_t)args[5], (uint16_t)args[6],
	                                                  (uint16_t)args[7]);
	outs[0] = r.ret, outs[1] = r.spr_attr_lo, outs[2] = r.spr_attr_hi;
}
static void run_hand_AddSpriteObject(void)
{
	struct AddSpriteObject_Result r;
	hand_AddSpriteObject(&r, args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3], (uint16_t)args[4],
	                     (uint16_t)args[5], (uint16_t)args[6], (uint16_t)args[7]);
	outs[0] = r.ret, outs[1] = r.spr_attr_lo, outs[2] = r.spr_attr_hi;
}

/* RefreshPalettes' arguments, then its state's fuzz */
static void fuzz_palettes(void)
{
	args[0] = next_random(), args[1] = next_random(), args[2] = next_random();
	if (fuzz_round)
		fuzz_RefreshPalettes();
}

typedef struct
{
	const char *name;
	void (*spa)(void);
	void (*hand)(void);
	void (*fuzz)(void);
} hand_function;

static const hand_function functions[] = {
	{ "RefreshPalettes", run_spa_RefreshPalettes, run_hand_RefreshPalettes, fuzz_palettes },
	{ "GetLevelTileXY", run_spa_GetLevelTileXY, run_hand_GetLevelTileXY, random_point },
	{ "GetCollValue", run_spa_GetCollValue, run_hand_GetCollValue, random_point },
	{ "GetCollDataPtr", run_spa_GetCollDataPtr, run_hand_GetCollDataPtr, random_point },
	{ "CopySprites", run_spa_CopySprites, run_hand_CopySprites, fuzz_CopySprites },
	{ "AddSpriteObject", run_spa_AddSpriteObject, run_hand_AddSpriteObject, fuzz_AddSpriteObject },
};

/* ---- the check ---- */

static int read_dump(const char *dumps, int frame, uint8_t *ram)
{
	char path[1024];
	snprintf(path, sizeof(path), "%s/%d_main_ram.bin", dumps, frame);
	FILE *file = fopen(path, "rb");
	if (!file)
		return 0;
	size_t got = fread(ram, 1, RAM_SIZE, file);
	fclose(file);
	return got == RAM_SIZE;
}

typedef struct
{
	uint8_t ram[RAM_SIZE];
	uint32_t regs[5];
	uint32_t outs[8];
} state;

/* the registers the typed C still keeps (program.h's), what a function may leave in them */
static const char *reg_names[5] = { "sr_rest", "f_alt_rest", "memory_sp", "left_ix", "left_iy" };

static void take(state *s)
{
	ngp_ram_image_write();                  /* the typed C's variables to the RAM's bytes */
	memcpy(s->ram, ram_at(0x4000), RAM_SIZE);
	s->regs[0] = sr_rest; s->regs[1] = f_alt_rest; s->regs[2] = memory_sp; s->regs[3] = left_ix; s->regs[4] = left_iy;
	memcpy(s->outs, outs, sizeof(outs));
}

/* a side run, its state taken; 0 if it stopped (an access violation: the PC's data holds no byte at an address a
   point past the level's edge reads, where the Game Gear reads what is there) */
static int guarded(void (*run)(void), state *after)
{
	memset(outs, 0, sizeof(outs));
	__try
	{
		run();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
	take(after);
	return 1;
}

static void put(const state *s)
{
	memcpy(ram_at(0x4000), s->ram, RAM_SIZE);
	ngp_ram_image_load();                   /* and the bytes to the variables */
	sr_rest = s->regs[0]; f_alt_rest = s->regs[1]; memory_sp = s->regs[2]; left_ix = s->regs[3]; left_iy = s->regs[4];
}

/* the differences of spa's state and the hand's, the first 8 printed; 1 if any */
static int differ(int frame, int number, const state *spa, const state *hand)
{
	int shown = 0, any = 0;

	for (int i = 0; i < 8; i++)
		if (spa->outs[i] != hand->outs[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: result %d hand=%08X spa=%08X\n", frame, number, i, hand->outs[i], spa->outs[i]);
			any = 1;
		}
	for (int i = 0; i < 5; i++)
		if (spa->regs[i] != hand->regs[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: %s hand=%08X spa=%08X\n", frame, number, reg_names[i], hand->regs[i],
				       spa->regs[i]);
			any = 1;
		}
	for (int i = 0; i < RAM_SIZE; i++)
		if (spa->ram[i] != hand->ram[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: %04X hand=%02X spa=%02X\n", frame, number, 0x4000 + i, hand->ram[i], spa->ram[i]);
			any = 1;
		}
	return any;
}

int main(int argc, char **argv)
{
	static int frames[16384];
	static state before, after_spa, after_hand;
	static uint8_t ram[RAM_SIZE];
	int fuzz = 0, frame_count = 0, cases = 0, differing = 0, skipped = 0;
	const hand_function *function = NULL;

	if (argc < 5)
	{
		fprintf(stderr, "usage: hand ASSETS DUMPS FUNCTION FRAME... [--fuzz N SEED]\n");
		return 2;
	}
	for (size_t i = 0; i < sizeof(functions) / sizeof(functions[0]); i++)
		if (!strcmp(functions[i].name, argv[3]))
			function = &functions[i];
	if (!function)
	{
		fprintf(stderr, "hand: no hand function %s\n", argv[3]);
		return 2;
	}
	for (int i = 4; i < argc; i++)
	{
		if (!strcmp(argv[i], "--fuzz") && i + 2 < argc)
		{
			fuzz = atoi(argv[i + 1]);
			seed = (uint32_t)strtoul(argv[i + 2], NULL, 0);
			i += 2;
		}
		else if (strchr(argv[i], ':'))
		{
			int first = atoi(argv[i]), last = atoi(strchr(argv[i], ':') + 1);
			for (int frame = first; frame <= last && frame_count < 16384; frame += 2)
				frames[frame_count++] = frame;
		}
		else if (frame_count < 16384)
			frames[frame_count++] = atoi(argv[i]);
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	const char *problem = ngp_game_load_data(argv[1]);
	if (problem)
	{
		fprintf(stderr, "hand: %s\n", problem);
		return 2;
	}
	memset(&ngp_board.hooks, 0, sizeof(ngp_board.hooks));
	ngp_game_board_data();
	ngp_board.bios = NULL;
	ngp_insert(NULL, 0x200000u, 0x1F8000u);
	ngp_power_on();
	static ngp_tmp95c061 quiet_chip;
	ngp_game.chip = &quiet_chip;

	for (int f = 0; f < frame_count; f++)
	{
		if (!read_dump(argv[2], frames[f], ram))
		{
			fprintf(stderr, "hand: no dump for frame %d\n", frames[f]);
			return 2;
		}
		const int trace = getenv("HAND_TRACE") != 0;   /* each case's side on stderr before it runs (a crash's) */
		for (int number = 0; number <= fuzz; number++)
		{
			memcpy(ram_at(0x4000), ram, RAM_SIZE);
			ngp_ram_image_load();
			sr_rest = next_random(); f_alt_rest = next_random(); memory_sp = next_random();
			left_ix = next_random() << 8 ^ next_random(); left_iy = next_random() << 8 ^ next_random();
			memset(outs, 0, sizeof(outs));
			fuzz_round = number;
			function->fuzz();
			take(&before);
			if (trace)
				fprintf(stderr, "frame %d case %d: spa\n", frames[f], number), fflush(stderr);
			if (!guarded(function->spa, &after_spa))
			{
				skipped++;                      /* spa's own stopped (a read past what the PC's data holds) */
				continue;
			}
			put(&before);
			if (trace)
				fprintf(stderr, "frame %d case %d: hand\n", frames[f], number), fflush(stderr);
			cases++;
			if (!guarded(function->hand, &after_hand))
			{
				printf("frame %d case %d: the hand's stopped, spa's did not\n", frames[f], number);
				differing++;
				continue;
			}
			differing += differ(frames[f], number, &after_spa, &after_hand);
		}
	}
	printf("%s: %d cases, %d differ", function->name, cases, differing);
	if (skipped)
		printf(" (%d left out: spa's own stopped)", skipped);
	printf("\n");
	return differing != 0;
}
