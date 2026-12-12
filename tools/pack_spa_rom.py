"""spa's ROM in the Game Gear's banks, at spa's addresses (src/layer.c's data8/16/32 and data_copy).

The objects' records hold spa's ROM addresses (their layout entry, type definition, animation script, boxes, ...)
and read the data there; the port keeps those addresses (the layer under spa's C), so it carries the 16 KB banks of spa's
cartridge they point into, as they are: the program's data, 390000-3FFFFF (28 banks), and the bank of the act's
object layout (LvlObjList's entry for the act's level) and the one after it; or, with --all, the whole cartridge
(128 banks), as spa's decompiled C, all of it, reads any of them (plan stage 5). spa_bank_gg[] gives each of spa's
banks (its address >> 14, less 80h: the cartridge is 200000-3FFFFF) the Game Gear's bank that holds it, 0 none.

Files: spa_rom_bankN.c (spa's bank, at the Game Gear's bank N), spa_rom_map.c (spa_bank_gg[], and for the PC's
build spa_bank_data[], each bank's bytes), spa_rom_map.h (SPA_ROM_LAST_BANK).

    py tools/pack_spa_rom.py (--level 0 | --all) --out build/gen --first-bank N [--rom ../spa-decomp/rom/sonic.ngc]
"""
import argparse
from pathlib import Path

CARTRIDGE = 0x200000
BANK = 0x4000
PROGRAM_DATA = range(0x390000 // BANK, 0x400000 // BANK)
LVL_OBJ_LIST = 0x39F796                     # a pointer for each level to its object layout


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rom", default="D:/vs-cheviman/spa-decomp/rom/sonic.ngc")
    which = parser.add_mutually_exclusive_group(required=True)
    which.add_argument("--level", type=lambda v: int(v, 0), help="spa's level number (CurLevel)")
    which.add_argument("--all", action="store_true", help="the whole cartridge, 200000-3FFFFF")
    parser.add_argument("--out", required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()

    if args.all:
        layout, banks = None, list(range(CARTRIDGE // BANK, CARTRIDGE // BANK + 0x80))
    else:
        entry = LVL_OBJ_LIST - CARTRIDGE + args.level * 4
        layout = int.from_bytes(rom[entry:entry + 4], "little")
        banks = sorted(set(PROGRAM_DATA) | ({layout // BANK, layout // BANK + 1} if layout else set()))
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("spa_rom_*.c"):         # an earlier build's, whose banks may differ
        old.unlink()

    gg_of = {}
    for n, spa_bank in enumerate(banks):
        gg = args.first_bank + n
        gg_of[spa_bank] = gg
        data = rom[spa_bank * BANK - CARTRIDGE:(spa_bank + 1) * BANK - CARTRIDGE]
        lines = [", ".join(f"0x{b:02X}" for b in data[i:i + 32]) for i in range(0, len(data), 32)]
        (out / f"spa_rom_bank{gg}.c").write_text(
            f"/* tools/pack_spa_rom.py: spa's ROM {spa_bank * BANK:06X}-{(spa_bank + 1) * BANK - 1:06X} */\n"
            f"const unsigned char spa_rom_{spa_bank:02X}[{BANK}] = {{\n" + ",\n".join(lines) + "\n};\n",
            encoding="utf-8", newline="\n")

    first = CARTRIDGE // BANK
    table = [gg_of.get(first + i, 0) for i in range(0x80)]
    body = ["/* tools/pack_spa_rom.py: the Game Gear's bank of each of spa's ROM banks (0 none) */",
            '#include "spa_rom_map.h"',
            "const unsigned char spa_bank_gg[0x80] = {"]
    body += ["\t" + ", ".join(str(v) for v in table[i:i + 16]) + "," for i in range(0, 0x80, 16)]
    body += ["};", "", "#ifndef __SDCC", "/* the PC's build: each carried bank's bytes */"]
    body += [f"extern const unsigned char spa_rom_{b:02X}[];" for b in banks]
    body += ["const unsigned char *const spa_bank_data[0x80] = {"]
    body += [f"\t[0x{b - first:02X}] = spa_rom_{b:02X}," for b in banks]
    body += ["};", "#endif", ""]
    (out / "spa_rom_map.c").write_text("\n".join(body), encoding="utf-8", newline="\n")
    (out / "spa_rom_map.h").write_text(
        "/* tools/pack_spa_rom.py */\n#ifndef SPA_ROM_MAP_H\n#define SPA_ROM_MAP_H\n"
        f"#define SPA_ROM_LAST_BANK {args.first_bank + len(banks) - 1}\n"
        "extern const unsigned char spa_bank_gg[0x80];\n"
        "#ifndef __SDCC\nextern const unsigned char *const spa_bank_data[0x80];\n#endif\n#endif\n",
        encoding="utf-8", newline="\n")
    print(f"spa's banks {', '.join(f'{b:02X}' for b in banks)} -> Game Gear banks {args.first_bank} to "
          f"{args.first_bank + len(banks) - 1}" + (f"; the layout at {layout:06X}" if layout is not None else ""))


if __name__ == "__main__":
    main()
