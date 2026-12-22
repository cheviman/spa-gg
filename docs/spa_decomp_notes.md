# Notes for spa-decomp (found by the Game Gear port)

The port builds spa-decomp's decompiled C as it comes with SDCC for the Z80 (plan stage 5) and never changes
spa-decomp. What the build shows could be better in the decomp is written here, to be fixed there in a session of
its own (Sebas, 11-12-2026: "lo anotás y en otra sesión se arregla").

1. **table.c's ngp_game_code is a table of function pointers.** On a target whose code is banked (SDCC's
   `__banked`, the Game Gear's 923 KB of code), a plain pointer cannot reach the function: the 1,672 entries do not
   compile. The port's generator (tools/extract_spa_objects.py) rewrites the table as a switch
   (`ngp_game_call(address)`). The decompiler could write the switch itself (or both), which a PC build would not
   mind.
2. **Files up to 48 KB of Z80 code** (player.c 48.7 KB, boss_last_utopia.c 37.3 KB, best_times.c 36.1 KB, ... 21
   files over a 16 KB bank). The port splits them by function into banks; nothing to fix unless the decomp wants
   files by topic of a bounded size.
3. **The runtime helpers' names have no common prefix**: shl32, shr32 and sar32 beside tl_lifted_* and
   tlcs900_carry_*, so an inventory by prefix misses them (tools/object_interface.py did). A prefix (tl_shl32, ...)
   would make the layer's list complete by construction.
4. **SDCC's warning 94, "comparison is always false due to limited range of data type"**: 6 in objects.c. A
   comparison that can never hold is likely decompiler noise (a width lost on the way, or a carry test written on a
   narrower type) worth a look: the lines are in build/spa_c/*.log of the port's build. With the whole C (the
   banked build, build/spa_c), also SDCC's warnings 110 ("conditional flow changed by optimizer") and 126
   ("unreachable code"): a condition always true or false, in spa_objects_17, 18, 63 and 75 (tools/build.py's
   output names the lines).
5. **71 routines reached are not in the C** (tools/object_routines.py: States the recordings run, or a type's first
   state, whose name symbols.txt has but no decompiled function defines). To check: code copied to RAM, entries in
   the middle of a function, or names of data.
6. **`#pragma pack(push, 1)` in program.h** is unknown to SDCC (warning 115): harmless on the Z80, which never pads,
   but a guard (`#ifndef __SDCC`) would keep the build quiet.
7. **The TLCS-900 helpers the C calls (tl_lifted_div8, div16, divs16, rlc16, sla8, srl8, daa, ...) exist only as
   wrappers over MAME's core** (tlcs900_lifted.h: a scratch CPU, then the core's tl_div8 or tl_op_DAABR): a port
   without the core has to write each again and prove it the same (spa-gg's layer, tested against the wrappers on
   2 million cases each). Plain C versions in the runtime, with the core's as their test, would serve every port;
   the cases that matter are division by zero, the quotient's overflow and DAA's flags.
8. **program.h's structs of the ROM are pointers into it** (`((const struct X *)data_at(address))`, 72 macros): on
   a machine that pages its ROM a pointer may outlive its bank. spa-gg rewrites them to copies by the struct's size
   (tools/extract_spa_objects.py); macros that read a field by value (`DATA16(address + offsetof(...))`) would need
   no copy. One of them, SAVEBLOCK (3,040 bytes), is the flash save, read for two marks only.
9. **DIV's 32/16 division divides a dividend with its top bit set as negative** in spa's runtime: MAME's core
   divides with ldiv, and with MSVC's 32-bit long the dividend is signed (tl_div16). The TLCS-900 divides unsigned,
   so the C's results there may differ from the console's (and from MAME's on a 64-bit long). Only a dividend of
   0x80000000 or more is touched; to check whether spa ever divides one, and to fix in the core (unsigned
   arithmetic, no ldiv). spa-gg's layer copies the runtime's way, as the recordings come from it.
10. **The runtime is not freestanding** (spa-gg compiles it with SDCC for the Game Gear's test ROM, plan stage 5):
    tmp95c061, console, k2ge, bios, frames, t6w28, tlcs900, mix, ram and program compile as they come; game.c,
    machine.c and sound_cpu.c do not, for portability only: `FILE` in headers (no_data.h's ngp_no_data_print),
    `NGP_NORETURN` as `__attribute__((noreturn))` for any compiler but MSVC (a `#if defined(__GNUC__) ||
    defined(__clang__)` would leave others plain), and snprintf/fprintf/_Exit in the fault paths (a host hook for
    the message would do). The PC-only pieces (copies, script, data_assets, no_data, handover_values, z80_code's
    file loading) are fine as they are.
11. **ngp_machine keeps every memory inline**: the flash's save area (NGP_SAVE_SIZE, 32 KB), the work RAM (12 KB),
    the sound RAM (4 KB) and ram_end in one struct, so a machine with less memory than that cannot hold the board
    even when the save is far smaller (spa's two blocks are 3,040 bytes each). Pointers to memories the host gives
    (as the K2GE's is) would let a host place each one: spa-gg's layer takes machine.c's place for that.
12. **program.h's tables by name read through pointers the runtime sets at load** (`#define HdrStartAddr ((const
    uint8_t *)HdrStartAddr_data)`, the pointer set by ngp_game_load_data to its copy of the assets' piece): a port
    without the assets' loader has NULL there. 35 reads in the C go that way (`HdrStartAddr[3]` in 26 places,
    `Boss6_TMap0[0]` and `[1]`, `ROMBase`, `SndDrvSize`, `SeqBufSize`), the rest through TABLEn by address. Every
    table has its `_ADDRESS` already: macros that read by it (`DATA8(HdrStartAddr_ADDRESS + 3)`) would need no
    loader. spa-gg rewrites them (tools/extract_spa_objects.py: a value by data8/16/32, an array as a copy of its
    first 34 bytes, the indexes checked to be numbers inside the copy).
13. **machine.h's NGP_FRAME_CLOCKS overflows a 16-bit int**: `(NGP_LINE_CLOCKS * NGP_LINES)` is 515u * 199u, an
    unsigned int product, so with SDCC's 16-bit int it is 36949 (0x9055) and not 102485; console.c's FRAME casts it
    to 64 bits only after. The console's VBLANK came at the wrong time (vblank_of(455) = 16,853,126, not
    46,606,470), and the first frame ended at the test ROM's first step. SDCC warns of it (warning 165, 4 times in
    console.c) and nothing else in spa's C or its runtime overflows that way. `515ul` (or the product cast to
    uint32_t) would serve every compiler. spa-gg rewrites console.c's FRAME (tools/extract_spa_runtime.py) and its
    build stops on warning 165.
14. **The runtime returns uint64_t from 4 functions** (ngp_console_now, ngp_console_frame, ngp_sound_now,
    ngp_sound_cycles): fine for C, but SDCC 4.5 has a bug there for a `__banked` function, which reads its hidden
    result pointer 3 bytes off (the banked call's bank byte and second return are not counted for it), so the
    result goes over the caller's memory (spa's 53B0-53B3 got the time 0x02C5A18A). A `void f(uint64_t *out)`
    form, or the times as two 32-bit halves, would avoid it; spa-gg wraps the 4 (NAME_to(&result)).
15. **spa's C counts on a 32-bit int**: every expression of type int or unsigned int is 32 bits on the PC and
    16 on SDCC, and the C has many. `xwa0 = (xwa0 & ~0xFF00u) | ...` (6,631 `~CONSTu` in the C): `~0xFF00u` is
    0xFFFF00FF on the PC and 0x00FF on SDCC, which clears the register's high word. `(uint16_t)period * 0x3E8u`
    (RefreshZ80Timer): 2,000,000 on the PC, 33,920 on SDCC, so TREG3 is about 1 and the Z80's timer ticks about 50
    times too often (frame 455 of objects_1-1: the driver's tick count at 0070C3 is 9F where spa's is 03, and
    everything else is the same). `x8 << 8`, `a16 + b16` and `a16 - b16` into a 32-bit variable are the same
    kind. SDCC warns only for constant expressions (warning 165). Literals written with their width (`0xFF00ul`,
    or `(uint32_t)`) and operands below 32 bits cast where the result is wider would make the C mean the same
    on any int. spa-gg does it with the C's types (tools/widen_int.py, libclang: 37,934 operations of spa's C and
    1,836 of the runtime made 32 bits); a decompiler that wrote the widths would make the pass unneeded.
    Since 21-12-2026 the pass works out each expression's range and leaves in 16 bits what gives the same there, and
    tools/check_widen.py checks it on the Z80 (random expressions, against their values with a 32-bit int). The check
    found what SDCC 4.5 gets wrong by itself: `(uint32_t)x / K` and `% K` of a 16-bit x from 8000h on (taken as a
    signed one: 56448 % 10 gave FFF8), the sign lost in `c ? s16 : 5u`, in `(a < b) - (c > d)` and in `s8 ^ 128`, the
    test of a product of two bytes (its low byte alone). With the old pass 51 of 2,239 expressions differed.
