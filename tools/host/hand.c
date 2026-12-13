/* spa-gg's check of the hand-written functions (src/spa_hand.c, tools/build.py's SPA_HAND): each runs on the PC
   against spa's own (spa-decomp's spa_decompiled.lib) from the same state, and the two states after are compared.

   hand ASSETS DUMPS FUNCTION FRAME... [--fuzz N SEED]       (a FRAME may be FIRST:LAST, every second frame)

   A state is DUMPS/FRAME_main_ram.bin (the work RAM, 4000-6FFF) and random registers (xwa0, xbc0, xde0, xhl0, xix,
   xiy, xiz). Each FRAME gives 1 + N cases: the dump's own, then N with the function's inputs changed at random (its
   `fuzz`). spa's runs, its RAM and registers and result are kept, the state is put back, the hand's runs; then all of
   the work RAM, the registers and the result must be the same. tools/check_hand.py builds it and runs it.

   Prints a line for each case that differs (the first 8 bytes or registers that do), then a summary. Exit 1 if any
   case differs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <excpt.h>
#include "program.h"

#define RAM_SIZE 0x3000

uint32_t hand_RefreshPalettes(uint32_t xix);
uint32_t hand_GetLevelTileXY(uint32_t xwa0, uint16_t pos_y, uint16_t plane_select, uint32_t header);
uint32_t hand_GetCollValue(uint32_t xwa0, uint32_t pos_y, uint16_t plane_select);
void hand_GetCollDataPtr(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_horiz_map, uint32_t *p_tile_coll);
void hand_CopySprites(uint32_t *p_xwa0, uint32_t *p_xbc0, uint32_t *p_xde0, uint32_t *p_xhl0, uint32_t *p_xix,
                      uint32_t *p_xiy);
void hand_BGCollChk1(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll);
void hand_BGCollChk2(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll);
void hand_BGCollChk3(uint32_t point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll);
void hand_BGCollChk4(uint32_t *p_point_x, uint32_t *p_point_y, uint32_t *p_angle, uint32_t *p_tile_coll);
void hand_AddSpriteObject(uint16_t spr_key, uint16_t spr_frame, uint32_t *p_spr_attr, uint32_t *p_xbc0,
                          uint32_t *p_xix, uint32_t *p_xiy);

/* spa's own, as src/spa_hand.c calls them (the GG's build keeps them under these names) */
uint32_t spa_RefreshPalettes(uint32_t xix_in) { return RefreshPalettes(xix_in); }

static uint32_t seed = 1;
static uint32_t outs[4];                /* a function's results through its pointers, compared too */
static uint32_t args[4];                /* the arguments of a case (random, the fuzz's) */

static uint32_t next_random(void)
{
	seed = seed * 1103515245u + 12345u;
	return seed >> 8;
}

/* ---- the functions ---- */

static uint32_t run_spa_RefreshPalettes(void) { return RefreshPalettes(xix); }
static uint32_t run_hand_RefreshPalettes(void) { return hand_RefreshPalettes(xix); }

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
	args[0] = (next_random() << 16) | x;
	args[1] = (next_random() << 16) | y;
	if (next_random() % 8 == 0)                 /* now and then past the level's edges (a probe above its top) */
		args[1] = (args[1] & 0xFFFF0000u) | (uint16_t)(size_y + next_random() % 64u - 32u);
	args[2] = next_random() % 2 ? 0x100u : 0u;
	args[3] = next_random();
}

static uint32_t run_spa_GetLevelTileXY(void)
{
	return GetLevelTileXY(args[0], (uint16_t)args[1], (uint16_t)args[2], curLevelHdrOfs);
}
static uint32_t run_hand_GetLevelTileXY(void)
{
	return hand_GetLevelTileXY(args[0], (uint16_t)args[1], (uint16_t)args[2], curLevelHdrOfs);
}
static uint32_t run_spa_GetCollValue(void) { return GetCollValue(args[0], args[1], (uint16_t)args[2] | (uint8_t)args[3]); }
static uint32_t run_hand_GetCollValue(void)
{
	return hand_GetCollValue(args[0], args[1], (uint16_t)args[2] | (uint8_t)args[3]);
}
static uint32_t run_spa_GetCollDataPtr(void)
{
	outs[0] = args[0], outs[1] = args[1], outs[2] = args[3], outs[3] = ~args[3];
	Coll_CurPlane = (uint8_t)(args[2] >> 8);
	GetCollDataPtr(&outs[0], &outs[1], &outs[2], &outs[3]);
	return 0;
}
static uint32_t run_hand_GetCollDataPtr(void)
{
	outs[0] = args[0], outs[1] = args[1], outs[2] = args[3], outs[3] = ~args[3];
	Coll_CurPlane = (uint8_t)(args[2] >> 8);
	hand_GetCollDataPtr(&outs[0], &outs[1], &outs[2], &outs[3]);
	return 0;
}

static uint32_t run_spa_CopySprites(void)
{
	CopySprites(&xwa0, &xbc0, &xde0, &xhl0, &xix, &xiy);
	return 0;
}
static uint32_t run_hand_CopySprites(void)
{
	hand_CopySprites(&xwa0, &xbc0, &xde0, &xhl0, &xix, &xiy);
	return 0;
}

/* the sprite objects moved (some near the screen's edges), mirrored, given another object's layout; the camera's
   shake */
static void fuzz_CopySprites(void)
{
	uint16_t layouts[30];
	int n;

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

/* AddSpriteObject: a key, a frame, the attributes and a place (near the screen and off it), in args */
static void fuzz_AddSpriteObject(void)
{
	uint32_t r = next_random();

	args[0] = next_random();                                     /* spr_key (low half), the frame (high half) */
	if (r % 2)                                                   /* half of them a key the list has */
	{
		uint16_t entry = SprObjRAM, steps = (uint16_t)(next_random() % 8u);
		while (steps-- && entry != 0xFFFFu && SPRENTRY(entry)->Next != 0xFFFFu)
			entry = SPRENTRY(entry)->Next;
		if (entry != 0xFFFFu)
			args[0] = (args[0] & 0xFFFF0000u) | SPRENTRY(entry)->SortKey;
	}
	args[1] = next_random() << 8 ^ next_random();                /* spr_attr */
	xix = next_random() << 16 | (uint16_t)(next_random() % 0x200u - 0x80u);
	xiy = next_random() << 16 | (uint16_t)(next_random() % 0x200u - 0x80u);
	xbc0 = next_random() << 8 ^ next_random();
	if (r % 8 == 0)
		RemSpriteObjs = 0;
	else if (r % 8 == 1)
		RemSpriteObjs = (uint8_t)(1 + r % 3);
}
static uint32_t run_spa_AddSpriteObject(void)
{
	outs[0] = args[1];
	AddSpriteObject((uint16_t)args[0], (uint16_t)(args[0] >> 16), &outs[0], &xbc0, &xix, &xiy);
	return 0;
}
static uint32_t run_hand_AddSpriteObject(void)
{
	outs[0] = args[1];
	hand_AddSpriteObject((uint16_t)args[0], (uint16_t)(args[0] >> 16), &outs[0], &xbc0, &xix, &xiy);
	return 0;
}

/* the player's sensors (BGCollChk1-4): a point of the act on plane 1 or 2, a reach (xhl0's low byte) of 1-24
   pixels; outs the point, the plane (the angle's high byte) and the tile's entry */
static void fuzz_sensor(void)
{
	random_point();
	if (next_random() % 4 != 0)                 /* most of them near Sonic, where the walls and the floor are */
	{
		args[0] = (args[0] & 0xFFFF0000u) | (uint16_t)(PlayerPosX + (int)(next_random() % 49u) - 24);
		args[1] = (args[1] & 0xFFFF0000u) | (uint16_t)(PlayerPosY + (int)(next_random() % 49u) - 24);
	}
	xhl0 = next_random() << 8 | (1u + next_random() % 24u);
}
#define SENSOR_OUTS() (outs[0] = args[0], outs[1] = args[1], outs[2] = args[2] | (args[3] & 0xFFFF00FFu), \
                       outs[3] = ~args[3])
static uint32_t run_spa_BGCollChk1(void) { SENSOR_OUTS(); BGCollChk1(&outs[0], &outs[1], &outs[2], &outs[3]); return 0; }
static uint32_t run_hand_BGCollChk1(void)
{
	SENSOR_OUTS();
	hand_BGCollChk1(&outs[0], &outs[1], &outs[2], &outs[3]);
	return 0;
}
#ifdef HAND_BGCollChk2
static uint32_t run_spa_BGCollChk2(void) { SENSOR_OUTS(); BGCollChk2(&outs[0], &outs[1], &outs[2], &outs[3]); return 0; }
static uint32_t run_hand_BGCollChk2(void)
{
	SENSOR_OUTS();
	hand_BGCollChk2(&outs[0], &outs[1], &outs[2], &outs[3]);
	return 0;
}
#endif
#ifdef HAND_BGCollChk3
static uint32_t run_spa_BGCollChk3(void) { SENSOR_OUTS(); BGCollChk3(outs[0], &outs[1], &outs[2], &outs[3]); return 0; }
static uint32_t run_hand_BGCollChk3(void)
{
	SENSOR_OUTS();
	hand_BGCollChk3(outs[0], &outs[1], &outs[2], &outs[3]);
	return 0;
}
#endif
#ifdef HAND_BGCollChk4
static uint32_t run_spa_BGCollChk4(void) { SENSOR_OUTS(); BGCollChk4(&outs[0], &outs[1], &outs[2], &outs[3]); return 0; }
static uint32_t run_hand_BGCollChk4(void)
{
	SENSOR_OUTS();
	hand_BGCollChk4(&outs[0], &outs[1], &outs[2], &outs[3]);
	return 0;
}
#endif

typedef struct
{
	const char *name;
	uint32_t (*spa)(void);
	uint32_t (*hand)(void);
	void (*fuzz)(void);
} hand_function;

static const hand_function functions[] = {
	{ "RefreshPalettes", run_spa_RefreshPalettes, run_hand_RefreshPalettes, fuzz_RefreshPalettes },
	{ "GetLevelTileXY", run_spa_GetLevelTileXY, run_hand_GetLevelTileXY, random_point },
	{ "GetCollValue", run_spa_GetCollValue, run_hand_GetCollValue, random_point },
	{ "GetCollDataPtr", run_spa_GetCollDataPtr, run_hand_GetCollDataPtr, random_point },
	{ "CopySprites", run_spa_CopySprites, run_hand_CopySprites, fuzz_CopySprites },
	{ "AddSpriteObject", run_spa_AddSpriteObject, run_hand_AddSpriteObject, fuzz_AddSpriteObject },
	{ "BGCollChk1", run_spa_BGCollChk1, run_hand_BGCollChk1, fuzz_sensor },
#ifdef HAND_BGCollChk2
	{ "BGCollChk2", run_spa_BGCollChk2, run_hand_BGCollChk2, fuzz_sensor },
#endif
#ifdef HAND_BGCollChk3
	{ "BGCollChk3", run_spa_BGCollChk3, run_hand_BGCollChk3, fuzz_sensor },
#endif
#ifdef HAND_BGCollChk4
	{ "BGCollChk4", run_spa_BGCollChk4, run_hand_BGCollChk4, fuzz_sensor },
#endif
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
	uint32_t regs[7];
	uint32_t result;
	uint32_t outs[4];
} state;

static void take(state *s, uint32_t result)
{
	memcpy(s->ram, ram_at(0x4000), RAM_SIZE);
	s->regs[0] = xwa0; s->regs[1] = xbc0; s->regs[2] = xde0; s->regs[3] = xhl0;
	s->regs[4] = xix; s->regs[5] = xiy; s->regs[6] = xiz;
	s->result = result;
	memcpy(s->outs, outs, sizeof(outs));
}

/* a side run, its state taken; 0 if it stopped (an access violation: the PC's data holds no byte at an address a
   point past the level's edge reads, where the Game Gear reads what is there) */
static int guarded(uint32_t (*run)(void), state *after)
{
	uint32_t result;

	__try
	{
		result = run();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
	take(after, result);
	return 1;
}

static void put(const state *s)
{
	memcpy(ram_at(0x4000), s->ram, RAM_SIZE);
	xwa0 = s->regs[0]; xbc0 = s->regs[1]; xde0 = s->regs[2]; xhl0 = s->regs[3];
	xix = s->regs[4]; xiy = s->regs[5]; xiz = s->regs[6];
}

/* the differences of spa's state and the hand's, the first 8 printed; 1 if any */
static int differ(int frame, int number, const state *spa, const state *hand)
{
	static const char *names[7] = { "xwa0", "xbc0", "xde0", "xhl0", "xix", "xiy", "xiz" };
	int shown = 0, any = 0;

	if (spa->result != hand->result)
	{
		printf("frame %d case %d: result hand=%08X spa=%08X\n", frame, number, hand->result, spa->result);
		shown++, any = 1;
	}
	for (int i = 0; i < 4; i++)
		if (spa->outs[i] != hand->outs[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: out %d hand=%08X spa=%08X\n", frame, number, i, hand->outs[i], spa->outs[i]);
			any = 1;
		}
	for (int i = 0; i < 7; i++)
		if (spa->regs[i] != hand->regs[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: %s hand=%08X spa=%08X\n", frame, number, names[i], hand->regs[i], spa->regs[i]);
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
			xwa0 = next_random() << 8 ^ next_random(); xbc0 = next_random() << 8 ^ next_random();
			xde0 = next_random() << 8 ^ next_random(); xhl0 = next_random() << 8 ^ next_random();
			xix = next_random() << 8 ^ next_random(); xiy = next_random() << 8 ^ next_random();
			xiz = next_random() << 8 ^ next_random();
			memset(outs, 0, sizeof(outs));
			if (number || function->fuzz == random_point)
				function->fuzz();
			take(&before, 0);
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
