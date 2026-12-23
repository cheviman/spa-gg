/* spa-gg: the layer under spa's decompiled C (plan stage 5).

   spa-decomp's program.h includes "ngp/game.h": its own runtime's header, which runs the C on a PC over the Neo Geo
   Pocket's memories. The port builds that same C with SDCC for the Game Gear (tools/extract_spa_objects.py: the
   object engine's routines, __banked), and this header takes its place, earlier on the include path: the same names
   (tools/object_interface.py's inventory of what the routines use), the Game Gear's way.

   - spa's work RAM (004000-006FFF) by address: ram_at, and RAM8/16/32 over it (layer.c's map of the parts the
     objects touch, tools/object_ram.py).
   - spa's ROM (cartridge 200000-3FFFFF) by address: data_at, data8/16/32, TABLE8/16/32, and the bus's reads there
     (spa_rom.c, the banks tools/pack_spa_rom.py carries).
   - The bus (ngp_read8/ngp_write8): the RAM, the ROM, and the few registers of the console the objects touch.
   - The registers the routines share (xwa0 ... xiy, xiz), the object loop's call by address (call_code, a switch
     over the routines' addresses), an object's end, and the TLCS-900's helpers the C calls (shifts, divisions).
   Both are little-endian, so a variable is its bytes as on the Pocket. */
#ifndef NGP_GAME_H
#define NGP_GAME_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <setjmp.h>

#define NGP_NORETURN

/* the console's hardware as spa's typed C reaches it (spa-decomp's rounds 3-5): the console-decomp's interface, which
   src/spa/hardware.c gives over the layer's bus (the Pocket's addresses the console's own src/spa/hardware.c writes) */
#include "ngp/hardware.h"

/* ---- spa's memories by address ---- */

/* spa's work RAM: the byte of spa's address in the cartridge's RAM, paged in slot 2 while spa's C runs (layer.c):
   spa's 004000-007FFF at + 4000h. A macro, with no test, as every access of spa's C to its RAM goes through it (plan
   stage 5: as a call it was 15% of the game's time; in line with a test SDCC took 20 minutes over one file): an
   address outside the RAM falls on its 16 KB by its low 14 bits (spa's runtime gives a scratch byte; the test ROM
   checks that frames 455-700 never do it). The RAM is an array at 8000h (__at), not a number made a pointer: SDCC
   4.5 fails inside (validateLink, validateOpType) on a constant address cast to a pointer of another width, and
   with the array a constant address is one load (ld (_spa_ram + n)) */
static __at(0x8000) uint8_t spa_ram[0x4000];
/* (the & inside a cast to 16 bits: tools/widen_int.py's rule of the low 16 bits keeps it 16-bit, not 32) */
#define ram_at(address) (&spa_ram[(uint16_t)((uint16_t)(address) & 0x3FFFu)])
/* spa's ROM: a read pages its bank in slot 2 and the work RAM back after it (layer.c). A struct read by address is
   a copy in the system's RAM (program.h's macros, rewritten by tools/extract_spa_objects.py), as no pointer into
   the ROM can outlive the read */
const uint8_t *data_at(uint32_t address);
const void *data_copy(uint32_t address, uint16_t size);
uint32_t data8(uint32_t address);
uint32_t data16(uint32_t address);
uint32_t data32(uint32_t address);

#define RAM8(address)   (*(uint8_t *)ram_at(address))
#define RAM16(address)  (*(uint16_t *)(void *)ram_at(address))
#define RAM32(address)  (*(uint32_t *)(void *)ram_at(address))
#define RAM8S(address)  (*(int8_t *)(void *)ram_at(address))
#define RAM16S(address) (*(int16_t *)(void *)ram_at(address))
#define RAM32S(address) (*(int32_t *)(void *)ram_at(address))
#define DATA8(address)   ((uint8_t)data8(address))
#define DATA16(address)  ((uint16_t)data16(address))
#define DATA32(address)  data32(address)
#define DATA8S(address)  ((int8_t)data8(address))
#define DATA16S(address) ((int16_t)data16(address))
#define DATA32S(address) ((int32_t)data32(address))
/* a table of spa's ROM by its name (program.h's NAME_ADDRESS) */
#define TABLE8(table, offset)  data8(table##_ADDRESS + (uint32_t)(offset))
#define TABLE16(table, offset) data16(table##_ADDRESS + (uint32_t)(offset))
#define TABLE32(table, offset) data32(table##_ADDRESS + (uint32_t)(offset))

/* a part of a variable at its own width */
#define AS8(x)          (*(uint8_t *)(void *)&(x))
#define AS16(x)         (*(uint16_t *)(void *)&(x))
#define AS32(x)         (*(uint32_t *)(void *)&(x))
#define AT8(x, offset)  (*(uint8_t *)((uint8_t *)(void *)&(x) + (offset)))
#define AT16(x, offset) (*(uint16_t *)(void *)((uint8_t *)(void *)&(x) + (offset)))
#define AT32(x, offset) (*(uint32_t *)(void *)((uint8_t *)(void *)&(x) + (offset)))

/* spa's pointers moved within their 64 KB or 256-byte page */
#define LINKED(base, link)     ((((uint32_t)(base)) & 0xFFFF0000u) | (uint16_t)(link))
#define PAGE_ADD(base, offset) ((((uint32_t)(base)) & 0xFFFF0000u) | (uint16_t)((uint32_t)(base) + (uint32_t)(offset)))
#define IN_PAGE(base, low)     ((((uint32_t)(base)) & 0xFFFFFF00u) | (uint8_t)(low))

/* ---- the bus: a word or a long a byte at a time, the lowest address first ---- */

uint32_t ngp_read8(uint32_t address);
void ngp_write8(uint32_t address, uint32_t data);
uint32_t ngp_read16(uint32_t address);
uint32_t ngp_read32(uint32_t address);
void ngp_write16(uint32_t address, uint32_t data);
void ngp_write32(uint32_t address, uint32_t data);

/* ---- the routines' registers and the object loop ---- */

/* XIZ the object running, XIY what the routines leave to each other, the others the program's (layer.c) */
extern uint32_t xwa0, xbc0, xde0, xhl0, xix, xiy, xiz, sr_rest, f_alt_rest, memory_sp;

void call_code(uint32_t address);               /* the object loop's call of the routine at spa's address */
void ngp_object_end(void);                       /* the object's routine ends there: back to the loop */
void ngp_frame_wait(void);
void ngp_halt(void);
void ngp_ei(unsigned level);
void ngp_check(void);
void ngp_reti(void);
void ngp_sr_written(void);
void ngp_invalid_jump(uint32_t address);         /* a jump no recording took: the port stops there */
void ngp_unreachable(void);
#define unreachable() ngp_unreachable()
void ngp_swi(unsigned number, uint32_t next);
void ngp_code_copied(uint32_t to, uint32_t length);
void ngp_unknown_call(uint32_t address, uint32_t at);
void ngp_control_write16(unsigned number, uint32_t value);
/* the running object's address (spa's table.c: its 'self' pointer, which the dump's start sets) */
void ngp_game_set_object(uint32_t address);
uint32_t ngp_game_object(void);
void ngp_power_off(void);
void ngp_restart(void);
void ngp_restart_marked(void);
extern jmp_buf ngp_restart_point;

/* ---- the game's code and tables by address (spa's table.c) ---- */

typedef struct
{
	uint32_t address;
	void (*function)(void);
} ngp_code_entry;

/* the interrupts' handlers and the objects' routines by address (tools/extract_spa_objects.py's switch of spa's
   table.c's ngp_game_code): 1, or 0 when none is there */
int ngp_game_call(uint32_t address);
void ngp_game_entry(const uint32_t *hand_over);  /* the function the BIOS hands over to */
extern uint32_t *const ngp_game_scratch[];       /* the registers the objects' routines leave to each other */
extern const unsigned ngp_game_scratch_count;

typedef struct
{
	const char *name;
	uint32_t address;
	const void **data;
} game_table;

extern const game_table game_tables[];
extern const size_t game_table_count;

typedef struct
{
	const char *name;
	uint32_t address;
	unsigned size;
	size_t count;
	const void *values;
} ngp_code_table;

extern const ngp_code_table ngp_code_tables[];
extern const size_t ngp_code_table_count;
const char *ngp_game_load_data(const char *folder);

/* ---- the TLCS-900's helpers the C calls ---- */

static inline uint32_t shl32(uint32_t value, int count)
{
	return value << (count & 31);
}

static inline uint32_t shr32(uint32_t value, int count)
{
	return value >> (count & 31);
}

static inline int32_t sar32(int32_t value, int count)
{
	return value >> (count & 31);
}

/* C of a + b + c and of a - b - c (ADD, ADC; SUB, SBC, CP), c 0 or 1 */
static inline uint32_t tlcs900_carry_add8(uint32_t a, uint32_t b, uint32_t c)
{
	return (uint32_t)(((uint32_t)(uint8_t)a + (uint8_t)b + (c & 1u)) >> 8) & 1u;
}

static inline uint32_t tlcs900_carry_sub8(uint32_t a, uint32_t b, uint32_t c)
{
	return (uint32_t)(uint8_t)a < (uint32_t)(uint8_t)b + (c & 1u);
}

/* DIV and DIVS (RR,n and XRR,nn): the quotient in the low half and the remainder in the high one (layer.c) */
uint32_t tl_lifted_div8(uint32_t a, uint32_t b);
uint32_t tl_lifted_div16(uint32_t a, uint32_t b);
uint32_t tl_lifted_divs16(uint32_t a, uint32_t b);
/* the shifts and rotations by a count in a register (the low 4 bits, 0 being 16) (layer.c) */
uint32_t tl_lifted_rlc16(uint32_t a, uint32_t s);
uint32_t tl_lifted_sla8(uint32_t a, uint32_t s);
uint32_t tl_lifted_srl8(uint32_t a, uint32_t s);
/* DAA from the flags of the operation before it: the result, and C after it (layer.c) */
uint32_t tl_lifted_daa(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract);
uint32_t tl_lifted_daa_carry(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract);

#endif
