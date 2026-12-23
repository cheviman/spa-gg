"""spa's ROM in the Game Gear's banks, at spa's addresses (src/spa/layer.c's data8/16/32 and data_copy).

The objects' records hold spa's ROM addresses (their layout entry, type definition, animation script, boxes, ...)
and read the data there; the port keeps those addresses (the layer under spa's C), so it carries the 16 KB banks of spa's
cartridge they point into, as they are: the program's data, 390000-3FFFFF (28 banks), and the bank of the act's
object layout (LvlObjList's entry for the act's level) and the one after it; or, with --all, the whole cartridge
(128 banks), as spa's decompiled C, all of it, reads any of them (plan stage 5). spa_bank_gg[] gives each of spa's
banks (its address >> 14, less 80h: the cartridge is 200000-3FFFFF) the Game Gear's bank that holds it, 0 none.

The Z80 driver's code is zeros, as spa's assets have it (spa-decomp's tools/data_assets.py): the driver the C reads
(records.txt's "z80" lines: SoundDriver.bin at 3E85AE, which LoadSoundDriver copies to the Z80's RAM) keeps its data,
and its code, where z80_code.txt says, is zeros; spa's decompiled C has that code, and spa's runs (the reference the
test ROM is checked against, tools/check_spa_test.py) copy those zeros to the Z80's RAM.

Files: spa_rom_bankN.c (spa's bank, at the Game Gear's bank N), spa_rom_map.c (spa_bank_gg[], and for the PC's
build spa_bank_data[], each bank's bytes), spa_rom_map.h (SPA_ROM_LAST_BANK).

    py tools/pack_spa_rom.py (--level 0 | --all) --out build/gen --first-bank N [--rom ../spa-decomp/rom/sonic.ngc]
"""
import argparse
import re
import sys
from pathlib import Path

CARTRIDGE = 0x200000
BANK = 0x4000
PROGRAM_DATA = range(0x390000 // BANK, 0x400000 // BANK)
LVL_OBJ_LIST = 0x39F796                     # a pointer for each level to its object layout
SPA = Path("D:/vs-cheviman/spa-decomp")
RECORDS = SPA / "tools" / "forms" / "records.txt"       # the "z80" lines: ADDRESS LENGTH z80, the driver's place
Z80_CODE = SPA / "assets" / "pieces" / "z80_code.txt"   # FIRST LAST in the Z80's RAM: the driver's code


def without_z80_code(rom):
    """the ROM with the Z80 driver's code zeros, as spa's assets have it: (rom, bytes zeroed)"""
    drivers = [(int(match.group(1), 16), int(match.group(2))) for line in RECORDS.read_text(encoding="utf-8").splitlines()
               if (match := re.match(r"([0-9A-F]{6}) (\d+) z80\b", line))]
    code = [tuple(int(word, 16) for word in line.split()) for line in Z80_CODE.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.startswith("#")]
    if len(drivers) != 1:
        raise SystemExit(f"{RECORDS}: {len(drivers)} z80 lines, not 1")
    address, length = drivers[0]
    rom = bytearray(rom)
    zeroed = 0
    for first, last in code:
        if last >= length:
            raise SystemExit(f"{Z80_CODE}: {first:04X}-{last:04X} past the driver's {length} bytes")
        start = address - CARTRIDGE + first
        zeroed += last - first + 1
        rom[start:start + last - first + 1] = bytes(last - first + 1)
    return bytes(rom), zeroed


PIECES = SPA / "assets" / "pieces"
ROM_REFS = SPA / "build" / "decompiled" / "rom_refs.h"


def piece_bytes(name):
    """a piece of spa-decomp's assets/pieces: (its address, its bytes)"""
    rows = (PIECES / "pieces.txt").read_text(encoding="utf-8").splitlines()
    address, group = next((int(words[1], 16), words[2]) for words in (row.split() for row in rows)
                          if len(words) == 3 and words[0] == name)
    data, inside = bytearray(), False
    for row in (PIECES / f"{group}.txt").read_text(encoding="utf-8").splitlines():
        if row.startswith("["):
            inside = row == f"[{name}]"
        elif inside and row.startswith("hex "):
            data += bytes.fromhex(row[4:])
    return address, bytes(data)


def apply_edits(rom, path):
    """the port's changes to spa's data (assets/gg_edits.txt says how they are written): the ROM with them, and what
    was changed"""
    sys.path.insert(0, str(SPA / "tools"))
    from forms import sprite                    # spa-decomp's converter of sprite frames
    tiles = int(re.search(r"#define SpriteTiles_ADDRESS ROM_DATA\(SpriteTiles, 0x0u, 0x([0-9A-F]+)u\)",
                          ROM_REFS.read_text(encoding="utf-8")).group(1), 16)
    rom, done = bytearray(rom), []
    sections, current = [], None
    for row in Path(path).read_text(encoding="utf-8").splitlines():
        if not row.strip() or row.startswith("#"):
            continue
        if row.startswith("["):
            current = (row.strip("[] \n").split(), [])
            sections.append(current)
        else:
            current[1].append(row.strip())
    for (kind, name), rows in sections:
        if kind == "tile":
            if len(rows) != 8 or any(len(r) != 8 or set(r) - set(".123") for r in rows):
                raise SystemExit(f"{path}: [tile {name}]: 8 rows of 8 of . 1 2 3")
            words = [sum(".123".index(r[p]) << (14 - 2 * p) for p in range(8)) for r in rows]
            at = tiles + 16 * int(name, 16) - CARTRIDGE
            rom[at:at + 16] = b"".join(word.to_bytes(2, "little") for word in words)
            done.append(f"tile {name}")
        elif kind == "sprite":
            address, old = piece_bytes(name)
            new = sprite.sprite_from_text(rows)
            if new is None or len(new) > len(old):
                raise SystemExit(f"{path}: [sprite {name}]: not a frame, or longer than its {len(old)} bytes")
            rom[address - CARTRIDGE:address - CARTRIDGE + len(new)] = new
            done.append(f"sprite {name}")
        else:
            raise SystemExit(f"{path}: [{kind} {name}]: not a kind of change it knows")
    return bytes(rom), done


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rom", default="D:/vs-cheviman/spa-decomp/rom/sonic.ngc")
    which = parser.add_mutually_exclusive_group(required=True)
    which.add_argument("--level", type=lambda v: int(v, 0), help="spa's level number (CurLevel)")
    which.add_argument("--all", action="store_true", help="the whole cartridge, 200000-3FFFFF")
    parser.add_argument("--out", required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--edits", help="the port's changes to spa's data (assets/gg_edits.txt), applied first")
    args = parser.parse_args()
    rom, zeroed = without_z80_code(Path(args.rom).read_bytes())
    if args.edits:
        rom, done = apply_edits(rom, args.edits)
        print(f"{args.edits}: {', '.join(done)}")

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
          f"{args.first_bank + len(banks) - 1}" + (f"; the layout at {layout:06X}" if layout is not None else "")
          + f"; the Z80 driver's code zeros ({zeroed} bytes)")


if __name__ == "__main__":
    main()
