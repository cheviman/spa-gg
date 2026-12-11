/* spa-gg's dual check: runs spa's decompiled player routine (spa-decomp's spa_decompiled.lib) and the port's
   (src/player.c) on the same state and compares the player's records.

   dual ASSETS DUMPS FRAME... [--fuzz N SEED [--chain L]]     (a FRAME may be FIRST:LAST, every second frame)
   --chain: each fuzzed case goes on for up to L steps in all, the port and spa each from its own record, with a
   pad that keeps its last buttons three times in four (so that a crouch lasts until the spin dash's press)
   --trace FILE N: the first N chains that go all their L steps with the port the same as spa are written to FILE,
   a line a step: CHAIN STEP HOLD PRESS TIMER CAMERA BEFORE AFTER (spa's record before and after the step, in hex),
   for tools/make_chain_test.py: the test ROM runs them again (SDCC's C against MSVC's)

   Each FRAME is a step of the reference: DUMPS/FRAME_main_ram.bin is the work RAM at the end of the frame before
   (FRAME - 2), DUMPS/(FRAME)_main_ram.bin the RAM after the step (its pad is the step's, ReadJoypad's before the
   objects). spa's step runs as Game_InLevel and the object loop run it: SavePlrPos, then the player's state
   (call_code). Without --fuzz the case is the reference's own step, and spa's record must also be the dump's
   after it (the check of the harness). With --fuzz each frame gives N more cases with a random pad, ground speed,
   facing, angle and position near the reference's. Solid objects are taken away (PushHbCount 0, StandObj 0).

   Prints a line for each case that differs ("frame F case K: FIELD port=.. spa=.."), then a summary. Exit 1 if
   any case differs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "program.h"

/* the port (src/player.c), through tools/host/port.c */
void port_load(const uint8_t *ram, uint8_t hold, uint8_t press, uint8_t timer);
void port_step(void);
void port_water(int16_t level);
void port_input(uint8_t hold, uint8_t press, uint8_t timer);
void port_refresh(void);
uint16_t port_camera(int which);
const uint8_t *port_record(void);
int port_has_state(uint32_t state);

#define RECORD 0x6708u
#define SIZE 0x4C

/* the fields compared: everything but the object list's links and the animation's and palette's bytes */
static const struct { const char *name; int offset, size; } fields[] = {
	{"State", 0x00, 4}, {"Flags", 0x0B, 1}, {"Angle", 0x10, 1}, {"XFrac", 0x11, 1}, {"X", 0x12, 2},
	{"SprFlags", 0x14, 1}, {"YFrac", 0x15, 1}, {"Y", 0x16, 2}, {"GndSpeed", 0x18, 2}, {"SpeedX", 0x1A, 2},
	{"SpeedY", 0x1C, 2}, {"CollPlane", 0x29, 1}, {"BodyBox", 0x2E, 4}, {"AtkBox", 0x32, 4},
	{"RadiusX", 0x36, 1}, {"RadiusY", 0x37, 1}, {"PrevX", 0x38, 2}, {"PrevY", 0x3A, 2}, {"SpdshChrg", 0x3C, 2},
	{"InvincTmr", 0x3E, 2}, {"StandObj", 0x40, 2}, {"SpeedUpTmr", 0x46, 1}, {"BlinkTmr", 0x47, 1},
	{"CtrlLock", 0x48, 1},
	/* AniScrLow (+1E) and Action (+49) are the animation scripts' (stage 4): not compared yet */
};

static uint8_t ram_before[0x3000];

/* a crash names its place: the offset in dual.exe, for dual.map (Windows' own declarations, without windows.h,
   whose names meet program.h's) */
typedef struct { unsigned long code, flags; void *record, *address; } dual_exception;
typedef struct { dual_exception *record; void *context; } dual_exception_pointers;
__declspec(dllimport) void *__stdcall SetUnhandledExceptionFilter(long (__stdcall *)(dual_exception_pointers *));
__declspec(dllimport) void *__stdcall GetModuleHandleA(const char *);

static long __stdcall crashed(dual_exception_pointers *info)
{
	fprintf(stderr, "dual: exception %08lX at %08llX (dual.exe's base 140000000 in dual.map: %08llX)\n",
	        info->record->code,
	        (unsigned long long)((char *)info->record->address - (char *)GetModuleHandleA(NULL)),
	        (unsigned long long)((char *)info->record->address - (char *)GetModuleHandleA(NULL)) + 0x140000000ull);
	return 1;                                   /* EXCEPTION_EXECUTE_HANDLER: the process ends */
}

/* the camera's values after the player's step (CamFollowPlrX's), then after RefreshCameras: port_camera's order */
static const struct { const char *name; uint32_t address; } camera_fields[] = {
	{"PlrScrPosX", 0x67A4u}, {"PlrScrPosY", 0x67A6u}, {"CamSpeedX", 0x5072u}, {"CamSpeedY", 0x5074u},
	{"PlrPlane2PosX", 0x67BCu}, {"PlrPlane2PosY", 0x67BEu}, {"Plane2_PosX", 0x506Cu}, {"Plane2_PosY", 0x506Eu},
};

/* compares camera_fields[first..last] of the port with spa's RAM (or a dump's, ram not NULL); 1 when they differ */
static int compare_camera(const char *what, int frame, int number, int first, int last, const uint8_t *ram,
                          const char *left, const char *right)
{
	int differ = 0;
	for (int i = first; i <= last; i++)
	{
		uint32_t at = camera_fields[i].address;
		uint16_t mine = ram ? RAM16(at) : port_camera(i);
		uint16_t theirs = ram ? (uint16_t)(ram[at - 0x4000] | (ram[at - 0x3FFF] << 8)) : RAM16(at);
		if (mine != theirs)
		{
			if (!differ)
				printf("frame %d case %d %s:", frame, number, what);
			printf(" %s %s=%04X %s=%04X", camera_fields[i].name, left, mine, right, theirs);
			differ = 1;
		}
	}
	if (differ)
		printf("\n");
	return differ;
}

/* spa's state for a step, 0 when it crashed: a fuzzed step can take spa where the harness's board is not set up
   (a crushed player's death calls into the sound CPU's interrupts: ngp_tmp95c061_pending) */
static int run_spa(uint32_t state)
{
	__try
	{
		SavePlrPos();
		xiz = RECORD;
		call_code(state);
	}
	__except (1)
	{
		return 0;
	}
	return 1;
}

/* both cameras make the step's move (spa's RefreshCameras runs once a step, NeedCamRefresh clear) */
static void refresh_both(void)
{
	uint32_t xde = 0, xix_saved = 0;
	RAM8(0x5087u) = 0;
	RefreshCameras(&xde, &xix_saved);
	port_refresh();
}

/* a fuzzed step that starts within 48 pixels of the act's top or bottom (LevelSizeY, 5098) is not run: there spa
   reads its collision far past its plane's list (the port finds nothing), and may crash */
static int near_edge(const uint8_t *record)
{
	int16_t y = (int16_t)(record[0x16] | (record[0x17] << 8));
	return y < 0x30 || y >= (int16_t)RAM16(0x5098u) - 0x30;
}

/* --trace: the chain being run, written out if it goes all its steps */
static FILE *trace;
static int trace_left, traced;
static char *chain_lines;
static size_t chain_used;

static void trace_step(int step, uint8_t hold, uint8_t press, uint8_t timer, int16_t camera, const uint8_t *before,
                       const uint8_t *after)
{
	if (!trace || !trace_left)
		return;
	if (step == 0)
		chain_used = 0;
	chain_used += sprintf(chain_lines + chain_used, "%d %d %02X %02X %02X %d ", traced, step, hold, press, timer, camera);
	for (int i = 0; i < SIZE; i++)
		chain_used += sprintf(chain_lines + chain_used, "%02X", before[i]);
	chain_lines[chain_used++] = ' ';
	for (int i = 0; i < SIZE; i++)
		chain_used += sprintf(chain_lines + chain_used, "%02X", after[i]);
	chain_lines[chain_used++] = '\n';
}

static void trace_chain_done(void)
{
	if (!trace || !trace_left)
		return;
	fwrite(chain_lines, 1, chain_used, trace);
	traced++;
	trace_left--;
}

/* the steps compared, by the state spa started them in */
static struct { uint32_t state; int steps; } by_state[64];

static void count_state(uint32_t state)
{
	for (int i = 0; i < 64; i++)
		if (by_state[i].state == state || by_state[i].steps == 0)
		{
			by_state[i].state = state;
			by_state[i].steps++;
			return;
		}
}

static int read_dump(const char *folder, int frame, uint8_t *ram)
{
	char path[512];
	FILE *file;
	size_t got;

	snprintf(path, sizeof path, "%s/%d_main_ram.bin", folder, frame);
	file = fopen(path, "rb");
	if (!file)
		return 0;
	got = fread(ram, 1, 0x3000, file);
	fclose(file);
	return got == 0x3000;
}

static uint32_t value_of(const uint8_t *record, int offset, int size)
{
	uint32_t value = 0;
	for (int i = size - 1; i >= 0; i--)
		value = value << 8 | record[offset + i];
	return value;
}

/* 1 if they differ; prints the fields */
static int compare(const char *what, int frame, int number, const uint8_t *port, const uint8_t *spa,
                   const char *port_name, const char *spa_name)
{
	int differ = 0;
	for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++)
	{
		uint32_t a = value_of(port, fields[i].offset, fields[i].size), b = value_of(spa, fields[i].offset, fields[i].size);
		if (a == b)
			continue;
		if (!differ)
			printf("frame %d case %d %s:", frame, number, what);
		printf(" %s %s=%0*X %s=%0*X", fields[i].name, port_name, fields[i].size * 2, a, spa_name, fields[i].size * 2, b);
		differ = 1;
	}
	if (differ)
		printf("\n");
	return differ;
}

static uint32_t seed = 1;

static uint32_t next_random(void)
{
	seed = seed * 1103515245u + 12345u;
	return seed >> 8;
}

int main(int argc, char **argv)
{
	int fuzz = 0, chain = 1, frame_count = 0, cases = 0, differing = 0, not_ported = 0, leaving = 0, harness_wrong = 0,
	    edge = 0, spa_crashed = 0;
	static uint8_t ram_after[0x3000];
	static int frames[16384];

	if (argc < 4)
	{
		fprintf(stderr, "usage: dual ASSETS DUMPS FRAME... [--fuzz N SEED]\n");
		return 2;
	}
	for (int i = 3; i < argc; i++)
	{
		if (!strcmp(argv[i], "--fuzz") && i + 2 < argc)
		{
			fuzz = atoi(argv[i + 1]);
			seed = (uint32_t)strtoul(argv[i + 2], NULL, 0);
			i += 2;
		}
		else if (!strcmp(argv[i], "--chain") && i + 1 < argc)
			chain = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--trace") && i + 2 < argc)
		{
			trace = fopen(argv[i + 1], "w");
			trace_left = atoi(argv[i + 2]);
			i += 2;
			if (!trace)
			{
				fprintf(stderr, "dual: cannot write %s\n", argv[i - 1]);
				return 2;
			}
		}
		else if (strchr(argv[i], ':'))          /* FIRST:LAST, every second frame */
		{
			int first = atoi(argv[i]), last = atoi(strchr(argv[i], ':') + 1);
			for (int frame = first; frame <= last && frame_count < 16384; frame += 2)
				frames[frame_count++] = frame;
		}
		else if (frame_count < 16384)
			frames[frame_count++] = atoi(argv[i]);
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	SetUnhandledExceptionFilter(crashed);           /* a crash keeps all that was printed before it */
	if (trace)
		chain_lines = malloc((size_t)chain * 400);
	const char *problem = ngp_game_load_data(argv[1]);
	if (problem)
	{
		fprintf(stderr, "dual: %s\n", problem);
		return 2;
	}
	memset(&ngp_board.hooks, 0, sizeof(ngp_board.hooks));
	ngp_game_board_data();
	ngp_board.bios = NULL;
	ngp_insert(NULL, 0x200000u, 0x1F8000u);
	ngp_power_on();
	static ngp_tmp95c061 quiet_chip;            /* the interrupts' controller: none pending (spa's EI asks it) */
	ngp_game.chip = &quiet_chip;

	for (int f = 0; f < frame_count; f++)
	{
		int frame = frames[f];
		if (!read_dump(argv[2], frame - 2, ram_before) || !read_dump(argv[2], frame, ram_after))
		{
			fprintf(stderr, "dual: no dump for frame %d or %d\n", frame - 2, frame);
			return 2;
		}
		for (int number = 0; number <= fuzz; number++)
		{
			uint8_t record[SIZE], hold = ram_after[0x0D40], press = ram_after[0x0D41], timer = ram_after[0];
			memcpy(ram_at(0x4000), ram_before, sizeof ram_before);
			PushHbCount = 0;
			memcpy(record, ram_at(RECORD), SIZE);
			if (number > 0)
			{
				int16_t speed = (int16_t)(next_random() % 0x2000) - 0x1000;
				hold = (uint8_t)(next_random() & 0x3F);
				press = (uint8_t)(next_random() & hold & 0x30);
				record[0x18] = (uint8_t)speed;
				record[0x19] = (uint8_t)(speed >> 8);
				record[0x14] ^= (uint8_t)(next_random() & 0x80);
				record[0x12] += (uint8_t)(next_random() % 33) - 16;
				record[0x16] += (uint8_t)(next_random() % 17) - 8;
				if (next_random() & 1)
					record[0x10] = (uint8_t)(next_random() % 0x30) - 0x18;
			}
			record[0x40] = record[0x41] = 0;            /* StandObj */
			memcpy(ram_at(RECORD), record, SIZE);
			RAM8(0x4D40) = hold;
			RAM8(0x4D41) = press;
			RAM8(0x4000) = timer;
			if (!port_has_state(value_of(record, 0, 4)))
			{
				not_ported++;
				continue;
			}
			if (number > 0 && near_edge(record))
			{
				edge++;
				continue;
			}
			cases++;
			count_state(value_of(record, 0, 4));
			port_load(ram_at(0x4000), hold, press, timer);
			port_water((int16_t)RAM16(0x67CEu));                /* curWaterLevel */
			port_step();
			if (!run_spa(value_of(record, 0, 4)))
			{
				spa_crashed++;
				continue;
			}
			if (number == 0)
				harness_wrong += compare("harness", frame, number, ram_at(RECORD), ram_after + 0x2708, "spa", "dump");
			/* a step where spa goes into a state the port does not have yet (LookUp, the death, ...) is counted
			   apart: the port stays in its own, and the rest of the record follows from that */
			if (!port_has_state(value_of(ram_at(RECORD), 0, 4)))
			{
				leaving++;
				continue;
			}
			if (compare("port", frame, number, port_record(), ram_at(RECORD), "port", "spa")
			    || compare_camera("camera", frame, number, 0, 5, NULL, "port", "spa"))
			{
				differing++;
				continue;
			}
			refresh_both();
			if (number == 0)
				harness_wrong += compare_camera("harness camera", frame, number, 6, 7, ram_after, "spa", "dump");
			if (compare_camera("camera", frame, number, 6, 7, NULL, "port", "spa"))
			{
				differing++;
				continue;
			}
			if (number > 0)
				trace_step(0, hold, press, timer, (int16_t)RAM16(0x506Cu), record, ram_at(RECORD));
			int link;
			for (link = 1; number > 0 && link < chain; link++)
			{
				uint8_t before[SIZE];
				if (near_edge(ram_at(RECORD)))
				{
					edge++;
					break;
				}
				if (!(next_random() & 3))
					hold = (uint8_t)(next_random() & 0x3F);
				press = (uint8_t)(next_random() & hold & 0x30);
				timer += 2;
				RAM8(0x4D40) = hold;
				RAM8(0x4D41) = press;
				RAM8(0x4000) = timer;
				cases++;
				count_state(value_of(ram_at(RECORD), 0, 4));
				port_input(hold, press, timer);
				port_step();
				memcpy(before, ram_at(RECORD), SIZE);
				if (!run_spa(value_of(ram_at(RECORD), 0, 4)))
				{
					spa_crashed++;
					break;
				}
				if (!port_has_state(value_of(ram_at(RECORD), 0, 4)))
				{
					leaving++;
					break;
				}
				if (compare("port", frame, number * 1000 + link, port_record(), ram_at(RECORD), "port", "spa")
				    || compare_camera("camera", frame, number * 1000 + link, 0, 5, NULL, "port", "spa"))
				{
					differing++;
					break;
				}
				refresh_both();
				if (compare_camera("camera", frame, number * 1000 + link, 6, 7, NULL, "port", "spa"))
				{
					differing++;
					break;
				}
				trace_step(link, hold, press, timer, (int16_t)RAM16(0x506Cu), before, ram_at(RECORD));
			}
			if (number > 0 && link == chain)
				trace_chain_done();
		}
	}
	if (trace)
	{
		fclose(trace);
		printf("trace: %d chains\n", traced);
	}
	printf("steps by state:");
	for (int i = 0; i < 64 && by_state[i].steps; i++)
		printf(" %06X %d", by_state[i].state, by_state[i].steps);
	printf("\n");
	printf("%d cases, %d differ; %d into states not ported, %d in them; %d fuzzed by the act's edge; %d where spa "
	       "crashed; harness: %d of the reference's steps not the dump's\n", cases, differing, leaving, not_ported, edge,
	       spa_crashed, harness_wrong);
	return differing || harness_wrong ? 1 : 0;
}
