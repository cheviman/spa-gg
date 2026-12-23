/* spa-gg: the test ROM's board under spa's decompiled C (src/spa/board.h, plan stage 5): spa's runtime as it comes
   (tools/extract_spa_runtime.py), on which spa's C runs from the BIOS's hand-over and is checked frame by frame
   against spa's dumps (tools/make_spa_test.py).

   This file is what spa's runtime gets from its machine.c and game.c, which the Game Gear does not carry (the
   board's struct holds the flash's 32 KB, docs/spa_decomp_notes.md 11):
   - the bus: the TMP95C061's registers (00-7F) to the runtime's chip, the I/O (80-BF) as MAME's io_r and io_w
     (the clock in BCD, the pad, the sound's ports, the Z80's lines), the K2GE's space through the runtime's K2GE
     (008000-00BFFF is the cartridge's RAM, bank 1, paged in around each call);
   - the time: a wait is a step of the runtime's console (ngp_console_step: up to 8 master clocks, the chip's timers
     and micro DMA for them, then the events: the lines' starts, the HBLANK's ends, the clock's seconds, VBLANK),
     then the interrupts taken as game.c takes them (take_interrupts, run_handler: the handler at the BIOS's vector,
     the registers the objects' routines share kept around it);
   - the sound CPU: the runtime's sound_cpu.c with spa's decompiled Z80 driver, started, stopped and interrupted by
     the I/O and TO3 as ngpsound does, at the console's time;
   - the check, at each frame's end (VBLANK): the script's events of the frame (the pad, the pokes), then the sums
     of the work RAM, the Z80's RAM, the K2GE and the I/O against spa's (spa_test_sums); the first frame not the
     same stops the run (SPA_STOP_DIFFERENT), and the last one checked ends it (SPA_STOP_PASSED). */
#include <string.h>
#include "ngp/game.h"
#include "board.h"
#include "ngp/console.h"
#include "ngp/k2ge.h"
#include "ngp/sound_cpu.h"
#include "ngp/tmp95c061.h"
#include "spa_test.h"
#include "spa_test_data.h"

#define TARGET_GG
#include "SMSlib.h"

#define K2GE SLOT2                      /* the K2GE's 16 KB, with VIDEO_BANK paged in */
#define NGP_POWER 0x80                  /* the controls' power button (ngp/script.h) */

static ngp_tmp95c061 chip;

/* MAME's board: the I/O bytes as last written, the pad, TO3 as port A last showed it, the clock */
static uint8_t io[0x40];
static uint8_t controls;
static uint8_t old_to3;
static struct
{
	uint16_t year;
	uint8_t month, day, hour, minute, second;
} clock;

/* ---- the K2GE, paged in ---- */

static uint8_t k2ge_read(uint16_t offset)
{
	uint8_t value;

	SMS_enableSRAMBank(VIDEO_BANK);
	value = ngp_k2ge_read(K2GE, offset, ngp_console_line(), ngp_console_dot());
	SMS_enableSRAMBank(WORK_RAM_BANK);
	return value;
}

static void k2ge_write(uint16_t offset, uint8_t data)
{
	int call;

	SMS_enableSRAMBank(VIDEO_BANK);
	call = ngp_k2ge_write(K2GE, offset, data);
	SMS_enableSRAMBank(WORK_RAM_BANK);
	if (call != NGP_K2GE_NO_CALL)                /* a write to 000 calls VBLANK */
		ngp_tmp95c061_set_input(&chip, NGP_TMP95C061_INT4, call);
}

/* console.c's line start (tools/extract_spa_runtime.py points it here) */
void gg_k2ge_line_start(uint8_t *k2ge, unsigned line, ngp_k2ge_window *window, ngp_k2ge_calls *calls)
{
	SMS_enableSRAMBank(VIDEO_BANK);
	ngp_k2ge_line_start(k2ge, line, window, calls);
	SMS_enableSRAMBank(WORK_RAM_BANK);
}

/* ---- the sound CPU, as ngpsound runs spa's decompiled driver ---- */

static uint8_t sound_attached;           /* the driver attached (at the Z80's first start) */
static uint64_t sound_time;              /* the board's time the Z80 has run up to */

static uint8_t comm_read(void)
{
	return io[0x3C];
}

static void comm_write(uint8_t data)
{
	io[0x3C] = data;
}

static void int5(int state)
{
	ngp_tmp95c061_set_input(&chip, NGP_TMP95C061_INT5, state);
}

/* the PSG's writes make no byte of the RAM: not played in the test */
static void psg_write(uint64_t time, unsigned offset, uint8_t data)
{
	(void)time;
	(void)offset;
	(void)data;
}

static void sound_fault(const char *what, uint32_t address)
{
	(void)what;
	spa_stop(SPA_STOP_SOUND, address);
}

static const ngp_sound_host sound_host = { psg_write, comm_read, comm_write, int5, NULL, sound_fault };

/* the Z80 up to 'time' (ngpsound's run_to) */
static void sound_until(uint64_t time)
{
	if (sound_attached && time > sound_time)
	{
		ngp_sound_run(time);
		sound_time = time;
	}
}

static void sound_after(uint64_t time)
{
	if (time > sound_time)
		sound_time = time;
}

/* 0000B9 = 55: the Z80 starts, the driver attached the first time (ns_z80_start) */
static void z80_start(void)
{
	uint64_t time;

	ngp_console_now_to(&time);   /* (a result wider than 4 bytes: tools/extract_spa_runtime.py's WIDE_RESULT) */

	sound_until(time);
	if (!sound_attached)
	{
		ngp_sound_attach(time, &sound_host);
		sound_attached = 1;
	}
	ngp_sound_start(time);
	sound_after(time);
}

/* 0000B9 = AA, 0000BA, TO3 rising: before the driver is attached the Z80 never ran, and takes nothing */
static void z80_stop(void)
{
	uint64_t time;

	ngp_console_now_to(&time);

	if (sound_attached)
	{
		ngp_sound_stop(time);
		sound_after(time);
	}
}

static void z80_nmi(void)
{
	uint64_t time;

	ngp_console_now_to(&time);

	if (sound_attached)
	{
		ngp_sound_nmi(time);
		sound_after(time);
	}
}

static void z80_irq(void)
{
	uint64_t time;

	ngp_console_now_to(&time);

	if (sound_attached)
	{
		ngp_sound_irq(time);
		sound_after(time);
	}
}

/* ---- the I/O (machine.c's io_read, io_write) ---- */

static uint8_t to_bcd(uint8_t value)
{
	return (uint8_t)((value / 10) << 4 | value % 10);
}

static uint8_t from_bcd(uint8_t value)
{
	return (uint8_t)((value >> 4) * 10 + (value & 0x0F));
}

static uint8_t io_read(uint8_t offset)
{
	switch (offset)
	{
	case 0x11: return to_bcd((uint8_t)(clock.year % 100));
	case 0x12: return to_bcd(clock.month);
	case 0x13: return to_bcd(clock.day);
	case 0x14: return to_bcd(clock.hour);
	case 0x15: return to_bcd(clock.minute);
	case 0x16: return to_bcd(clock.second);
	case 0x30: return (uint8_t)(controls & 0x7F);
	case 0x31: return (uint8_t)((controls & NGP_POWER ? 0x01 : 0x00) | 0x02);
	}
	return io[offset];
}

static void io_write(uint8_t offset, uint8_t data)
{
	switch (offset)
	{
	case 0x11: clock.year = from_bcd(data); break;
	case 0x12: clock.month = from_bcd(data); break;
	case 0x13: clock.day = from_bcd(data); break;
	case 0x14: clock.hour = from_bcd(data); break;
	case 0x15: clock.minute = from_bcd(data); break;
	case 0x16: clock.second = from_bcd(data); break;
	/* (20-23, 38: the PSG's and the DACs' writes and its enable make no byte of the RAM) */
	case 0x39:
		if (data == 0x55)
			z80_start();
		else if (data == 0xAA)
			z80_stop();
		break;
	case 0x3A:
		z80_nmi();
		break;
	}
	io[offset] = data;
}

/* ---- the bus ---- */

uint8_t board_read8(uint32_t address)
{
	if (address < 0x80)
		return ngp_tmp95c061_read(&chip, (uint8_t)address);
	if (address < 0xC0)
		return io_read((uint8_t)address - 0x80);
	if (address - 0x8000UL < 0x4000UL)
		return k2ge_read((uint16_t)address - 0x8000);
	return 0;                                   /* nothing there */
}

void board_write8(uint32_t address, uint8_t data)
{
	if (address < 0x80)
		ngp_tmp95c061_write(&chip, (uint8_t)address, data);
	else if (address < 0xC0)
		io_write((uint8_t)address - 0x80, data);
	else if (address - 0x8000UL < 0x4000UL)
		k2ge_write((uint16_t)address - 0x8000, data);
}

/* ---- the chip's host (the micro DMA's bus, port A) ---- */

/* MAME's tlcs900_porta: TO3 (bit 3) rising raises the Z80's IRQ; ngp.cpp binds no other port */
static void port_write(unsigned port, uint8_t data)
{
	const uint8_t to3 = (uint8_t)(data & 0x08 ? 1 : 0);

	if (port != NGP_TMP95C061_PORT_A)
		return;
	if (to3 && !old_to3)
		z80_irq();
	old_to3 = to3;
}

/* AN0 is the battery's level, full */
static uint16_t an_read(unsigned channel)
{
	return channel == 0 ? 0x3FF : 0;
}

static uint8_t bus_read8(uint32_t address)
{
	return (uint8_t)ngp_read8(address);
}

static uint16_t bus_read16(uint32_t address)
{
	return (uint16_t)ngp_read16(address);
}

static uint32_t bus_read32(uint32_t address)
{
	return ngp_read32(address);
}

static void bus_write8(uint32_t address, uint8_t data)
{
	ngp_write8(address, data);
}

static void bus_write16(uint32_t address, uint16_t data)
{
	ngp_write16(address, data);
}

static void bus_write32(uint32_t address, uint32_t data)
{
	ngp_write32(address, data);
}

static const ngp_tmp95c061_host chip_host = { port_write, NULL, an_read, bus_read8, bus_read16, bus_read32,
	bus_write8, bus_write16, bus_write32 };

/* LDC's control registers (game.c's): the micro DMA's counts, DMAC0-3 at 20-2C */
void ngp_control_write16(unsigned number, uint32_t value)
{
	if (number >= 0x20u && number < 0x30u && !(number & 3))
		chip.dmac[(number - 0x20u) >> 2] = (uint16_t)value;
	else
		spa_stop(SPA_STOP_CONTROL, number);
}

/* ---- the interrupts (game.c's) ---- */

static uint8_t check_irqs;               /* the C's: an EI, a RETI, the SR written */

/* the handler at the BIOS's vector, as the CPU runs it: the SR's IFF to 'level' (kept for the NMI), the SR put back
   when it returns, and the registers the objects' routines share kept around it (its pushes and pops) */
static void run_handler(uint8_t vector, int8_t level)
{
	const uint32_t saved = sr_rest;
	const uint32_t address = data32(0xFFFF00UL + vector) & 0xFFFFFFUL;
	uint32_t kept[6];
	uint8_t index;

	for (index = 0; index < ngp_game_scratch_count && index < 6; index++)
		kept[index] = *ngp_game_scratch[index];
	if (level != NGP_TMP95C061_KEEP_IFF)
		sr_rest = (sr_rest & 0x8FFFu) | ((uint32_t)level << 12);
	if (!ngp_game_call(address))
		spa_stop(SPA_STOP_HANDLER, address);
	for (index = 0; index < ngp_game_scratch_count && index < 6; index++)
		*ngp_game_scratch[index] = kept[index];
	sr_rest = saved;                             /* RETI */
	check_irqs = 1;
}

static uint8_t take_interrupts(void)
{
	uint8_t taken = 0;
	ngp_tmp95c061_irq irq;

	while (check_irqs || chip.check_irqs)
	{
		check_irqs = 0;
		if (!ngp_tmp95c061_pending(&chip, (sr_rest >> 12) & 7, &irq))
		{
			chip.check_irqs = 0;
			break;
		}
		chip.check_irqs = 0;
		ngp_tmp95c061_acknowledge(&chip, &irq);
		taken = 1;
		run_handler(irq.vector, irq.level);
	}
	return taken;
}

void ngp_frame_wait(void)
{
	spa_test_steps++;
	ngp_console_step();
	take_interrupts();
}

/* MAME's core in HALT: each round with nothing taken is a step of the time */
void ngp_halt(void)
{
	for (;;)
	{
		if ((check_irqs || chip.check_irqs) && take_interrupts())
			return;
		spa_test_steps++;
		ngp_console_step();
	}
}

void ngp_swi(unsigned number, uint32_t next)
{
	(void)next;
	run_handler((uint8_t)(4u * number), NGP_TMP95C061_KEEP_IFF);
}

/* EI: MAME's core lets the next instruction run before it checks, and the C has ngp_check() after that one */
void ngp_ei(unsigned level)
{
	(void)level;
	check_irqs = 1;
}

void ngp_check(void)
{
	take_interrupts();
}

void ngp_reti(void)
{
	check_irqs = 1;
}

void ngp_sr_written(void)
{
	check_irqs = 1;
	take_interrupts();
}

/* ---- the console's host ---- */

static uint8_t days_in_month(uint8_t month, uint16_t year)
{
	static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)))
		return 29;
	return days[month - 1];
}

/* MAME's seconds_callback (console.c calls it) */
void ngp_clock_second(void)
{
	if (++clock.second < 60)
		return;
	clock.second = 0;
	if (++clock.minute < 60)
		return;
	clock.minute = 0;
	if (++clock.hour < 24)
		return;
	clock.hour = 0;
	if (++clock.day <= days_in_month(clock.month, clock.year))
		return;
	clock.day = 1;
	if (++clock.month <= 12)
		return;
	clock.month = 1;
	clock.year++;
}

/* a step's time for the chip: its devices, then the micro DMA with the C's IFF */
static void pass(int cycles)
{
	ngp_tmp95c061_run(&chip, cycles);
	ngp_tmp95c061_dma(&chip, (sr_rest >> 12) & 7);
}

static void cpu_line(unsigned line, int state)
{
	ngp_tmp95c061_set_input(&chip, line, state);
}

/* ---- the check ---- */

static uint16_t next_event;              /* spa_test_events' first not applied */

/* the script's events of 'frame', applied at its end as ngpref's end_frame does (ngp_script_apply) */
static void apply_events(uint16_t frame)
{
	spa_test_event event;

	for (; next_event < SPA_TEST_EVENT_COUNT; next_event++)
	{
		gg_rom_copy(SPA_TEST_CHECK_BANK, (uint16_t)((uint16_t)&spa_test_events[next_event] - 0x8000), &event,
			sizeof(event));
		if (event.frame > frame)
			break;
		if (event.kind == SPA_TEST_EVENT_POKE)
			ngp_write8(event.address, event.value);
		else
			controls = event.value;             /* (no change of the power button in the test's scripts) */
	}
}

/* the sum the check compares (tools/make_spa_test.py's): s1 the bytes' sum, s2 the sum of the s1s */
static uint16_t s1, s2;

static void sum(const uint8_t *bytes, uint16_t count)
{
	while (count--)
	{
		s1 += *bytes++;
		s2 += s1;
	}
}

static uint32_t sum_of(const uint8_t *bytes, uint16_t count)
{
	s1 = s2 = 0;
	sum(bytes, count);
	return (uint32_t)s2 << 16 | s1;
}

/* VBLANK of frame 'frame': its events, then its sums against spa's */
static void frame_end(uint64_t frame, uint64_t time)
{
	spa_test_sum want, have;

	apply_events((uint16_t)frame);
	gg_rom_copy(SPA_TEST_CHECK_BANK,
		(uint16_t)((uint16_t)&spa_test_sums[(uint16_t)frame - SPA_TEST_FIRST_FRAME] - 0x8000), &want, sizeof(want));
	/* the work RAM but 006B4C-006BFF, spa's stack, which spa's checks skip too (run_scenarios.py's --state-skip) */
	s1 = s2 = 0;
	sum(SLOT2, 0x2B4C);
	sum(SLOT2 + 0x2C00, 0x3000 - 0x2C00);
	have.main_ram = (uint32_t)s2 << 16 | s1;
	have.sound_ram = sum_of(SLOT2 + 0x3000, 0x1000);
	SMS_enableSRAMBank(VIDEO_BANK);
	have.k2ge = sum_of(K2GE, 0x4000);
	SMS_enableSRAMBank(WORK_RAM_BANK);
	have.io = sum_of(io, sizeof(io));
	spa_test_frame = (uint16_t)frame;
	spa_test_time = time;
	if (memcmp(&want, &have, sizeof(want)))
	{
		spa_test_have = have;
		spa_test_want = want;
		spa_stop(SPA_STOP_DIFFERENT, (uint32_t)frame);
	}
	if (frame >= SPA_TEST_LAST_FRAME)
		spa_stop(SPA_STOP_PASSED, (uint32_t)frame);
}

/* ---- the start, from the hand-over ---- */

void spa_test_start(void)
{
	static const ngp_console_host host = { K2GE, NULL, pass, cpu_line, sound_until, frame_end };
	static ngp_k2ge_window window;        /* (only the picture's: none is drawn) */

	flash_start();
	memcpy(&chip, &spa_test_chip, sizeof(chip));
	chip.host = &chip_host;
	memcpy(io, spa_test_io, sizeof(io));
	controls = SPA_TEST_CONTROLS;
	old_to3 = SPA_TEST_OLD_TO3;
	clock.year = SPA_TEST_CLOCK_YEAR;
	clock.month = SPA_TEST_CLOCK_MONTH;
	clock.day = SPA_TEST_CLOCK_DAY;
	clock.hour = SPA_TEST_CLOCK_HOUR;
	clock.minute = SPA_TEST_CLOCK_MINUTE;
	clock.second = SPA_TEST_CLOCK_SECOND;
	sound_time = SPA_TEST_TIME;
	ngp_console_start(SPA_TEST_TIME, SPA_TEST_FIRST_FRAME, SPA_TEST_NEXT_SECOND, &window, &host);
}
