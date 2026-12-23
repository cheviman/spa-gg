/* spa-gg: ngp/hardware.h, the console's hardware as spa's typed C reaches it (spa-decomp's rounds 3-5, 15-12-2026).

   Each call is the console's own (console-decomp's runtime, src/spa/hardware.c): a read or a write at the Pocket's
   address of that register, which the layer's bus takes (src/spa/layer.c: the work RAM in the cartridge's RAM, the K2GE's
   space in its second bank, the I/O on the board, src/spa/board.c), so spa's C does the same as before the typed C. The
   interrupt levels are the runtime's (board.c's ngp_ei and its checks, the VBlank only). Fixed code: spa's banked code
   calls these. */
#include "ngp/game.h"

uint32_t video_map_get(uint32_t cell)
{
	return ngp_read16(cell);
}

void video_map_put(uint32_t cell, uint32_t entry)
{
	ngp_write16(cell, entry);
}

void video_map_put_pair(uint32_t cell, uint32_t entries)
{
	ngp_write32(cell, entries);
}

void video_tiles_put(uint32_t place, uint32_t pixels)
{
	ngp_write16(place, pixels);
}

uint32_t video_sprite_offset_x(void)
{
	return ngp_read8(0x8020u);
}

void video_planes_order(uint32_t order)
{
	ngp_write8(0x8030u, (uint8_t)order);
}

void video_backdrop_select(uint32_t value)
{
	ngp_write8(0x8118u, (uint8_t)value);
}

void video_backdrop_colour(uint32_t colour)
{
	ngp_write16(0x83E0u, colour);
}

void video_outside_colour(uint32_t colour)
{
	ngp_write16(0x83F0u, colour);
}

void video_window_colour(uint32_t value)
{
	ngp_write8(0x8012u, (uint8_t)value);
}

void video_raster_stop(void)
{
	ngp_write8(0x20u, ngp_read8(0x20u) & 0x8Eu);     /* TRUN */
}

void video_raster_clock(uint32_t mode)
{
	ngp_write8(0x24u, (uint8_t)mode);                /* T01MOD */
}

void video_raster_lines(uint32_t lines)
{
	ngp_write8(0x22u, (uint8_t)lines);               /* TREG0 */
}

void sound_driver_stop(void)
{
	ngp_write16(0xB8u, 0xAAAAu);
}

void sound_driver_start(void)
{
	ngp_write16(0xB8u, 0x5555u);
}

uint32_t sound_comm_read(void)
{
	return ngp_read8(0xBCu);
}

void sound_comm_write(uint32_t value)
{
	ngp_write8(0xBCu, (uint8_t)value);
}

void sound_nmi(void)
{
	ngp_write8(0xBAu, 1u);
}

uint32_t sound_done_count(void)
{
	return ngp_read8(0x7007u);
}

uint32_t input_buttons(void)
{
	return RAM8(0x6F82u);
}

uint32_t input_state_flags(void)
{
	return RAM8(0x6F83u);
}

void watchdog_clear(void)
{
	ngp_write8(0x6Fu, 0x4Eu);
}

uint32_t system_shutdown_requested(void)
{
	return RAM8(0x6F85u);
}

void system_shutdown_set(uint32_t value)
{
	RAM8(0x6F85u) = (uint8_t)value;
}

uint32_t system_answer(void)
{
	return RAM8(0x6F86u);
}

void system_answer_set(uint32_t value)
{
	RAM8(0x6F86u) = (uint8_t)value;
}

uint32_t system_language(void)
{
	return RAM8(0x6F87u);
}

uint32_t system_os_mode(void)
{
	return RAM8(0x6F91u);
}

void system_call_select(uint32_t routine)
{
	RAM32(0x6C49u) = routine;
}

uint32_t save_read(uint32_t address)
{
	return ngp_read8(address);
}

/* the SR's level (IFF) 7 and 0, as the runtime's: sr_rest is what board.c's take_vblank looks at */
void irq_off(void)
{
	sr_rest = (sr_rest & 0x8FFFu) | 0x7000u;
	ngp_ei(7);
}

void irq_on(void)
{
	sr_rest = sr_rest & 0x8FFFu;
	ngp_ei(0);
}

void irq_point(void)
{
	ngp_check();
}

/* the program's 36 vectors to the BIOS's RAM (BIOSIntVectors), where the BIOS's handlers read them */
void irq_vectors_install(uint32_t table)
{
	uint8_t index;

	for (index = 0; index < 0x48u; index += 2u)
		RAM16(0x6FB8u + index) = (uint16_t)data16(table + index);
}

uint32_t irq_save(void)
{
	return sr_rest & ~0xD7u;
}

void irq_restore(uint32_t state)
{
	sr_rest = state;
	ngp_sr_written();
}

void system_call_begin(void)
{
	ngp_ei(7);
}

void system_call_end(void)
{
	ngp_reti();
}

void frame_wait(void)
{
	ngp_frame_wait();
}
