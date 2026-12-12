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
