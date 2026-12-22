"""Packs an act's collision, as spa reads it, into ROM banks for SDCC (plan stage 3).

spa finds the ground through its own level data, not the picture's: GetLevelTileXY reads the block of plane 1's or
plane 2's block list (Blocks1, Blocks2: a 16-bit block number for each 32x32 pixels), then the tile of the block's
4x4 cells (BlockMaps); GetCollValue makes it a collision record (CollisionData, 20 bytes: a half for the tile and a
half for its mirror, by the tile's bit 15) through the act's table (Collision, the record of each tile); the record
holds two angles and two 8x8 maps (FloorMap, WallMap) of how far the ground is from each pixel.

The Game Gear keeps the same steps, with what it does not need computed here:
  - the block lists as they are (rows of the act's width in blocks, little-endian words), plane 1's and plane 2's
  - each block's 16 cells as a byte each: the collision record's half, record * 2 + the tile's bit 15
  - the records' halves (6 bytes each: Angle1, Angle2, FloorMap and WallMap as offsets in this bank), the 82 maps
    (64 bytes each), SineVals (320 words) and AtanTable (257 bytes), in one bank

Each area starts on a new bank, from --first-bank. Writes coll_bankN.c (an array coll_bankN each) and
collision_data.h into OUT. The data comes from spa-decomp's assets (the act's planes, its zone's blocks and
collision table) and its cartridge (the records, the maps and the sine table, by their addresses in symbols.txt).

Usage: py tools/pack_collision.py ACT_FOLDER --out OUT --first-bank N
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
from measure import in_zone, read_words  # noqa: E402

SPA = SPA_DECOMP
ROM_BASE = 0x200000
COLLISION_DATA = 0x3983AA      # symbols.txt: CollisionData
MAPS = 0x396EAA                # the first map the records point to; 82 of 64 bytes, to 0x3983AA
MAP_COUNT = 82
SINE_VALS = 0x291214           # symbols.txt: SineVals, s16[320]
ATAN_TABLE = 0x2914B6          # symbols.txt: AtanTable, 257 bytes (to CalcAngle, 2915B7)
BANK = 16384


def rom_bytes():
    return (SPA / "rom" / "sonic.ngc").read_bytes()


def tables(rom, records):
    """The records' halves, the maps and the sine table, as one bank: (bytes, offsets)"""
    defs = bytearray()
    maps_at = records * 2 * 6
    for half in range(records * 2):
        at = COLLISION_DATA - ROM_BASE + (half // 2) * 0x14 + (half % 2) * 0xA
        entry = rom[at:at + 0xA]
        floor = int.from_bytes(entry[2:6], "little") - MAPS
        wall = int.from_bytes(entry[6:10], "little") - MAPS
        assert 0 <= floor < MAP_COUNT * 64 and floor % 64 == 0 and 0 <= wall < MAP_COUNT * 64 and wall % 64 == 0
        defs += bytes(entry[0:2]) + (maps_at + floor).to_bytes(2, "little") + (maps_at + wall).to_bytes(2, "little")
    maps = rom[MAPS - ROM_BASE:MAPS - ROM_BASE + MAP_COUNT * 64]
    sine_at = maps_at + len(maps)
    sine = rom[SINE_VALS - ROM_BASE:SINE_VALS - ROM_BASE + 640]
    atan_at = sine_at + len(sine)
    atan = rom[ATAN_TABLE - ROM_BASE:ATAN_TABLE - ROM_BASE + 257]
    data = bytes(defs) + maps + sine + atan
    assert len(data) <= BANK
    return data, {"COLL_MAPS": maps_at, "COLL_SINE": sine_at, "COLL_ATAN": atan_at}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act_folder", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    act = json.loads((args.act_folder / "info.json").read_text())["act"]
    level = str(SPA / "assets" / "levels" / act)
    plane1, width = read_words(in_zone(level, "plane1.txt"))
    plane2, width2 = read_words(in_zone(level, "plane2.txt"))
    blocks, _ = read_words(in_zone(level, "blocks.txt"))
    collision, _ = read_words(in_zone(level, "collision.txt"))
    assert width == width2 and len(plane1) == len(plane2) and len(blocks) % 16 == 0
    height = len(plane1) // width
    records = 0x1B                 # the records the acts' collision tables name (0 to 1Ah; FFFFh is a tile no block shows)

    cells = bytearray()
    for tile in blocks:
        record = collision[tile & 0x1FF]
        if record == 0xFFFF:
            cells.append(0xFF)     # checked below: no block of the act's planes shows such a tile
            continue
        assert record < records
        cells.append(record * 2 + (tile >> 15))
    used = set(plane1) | set(plane2)
    for block in used:
        assert 0xFF not in cells[block * 16:block * 16 + 16], f"block {block} shows a tile with no collision record"

    rom = rom_bytes()
    shared, offsets = tables(rom, records)
    row_bytes = width * 2
    rows_per_bank = BANK // row_bytes
    plane_banks = (height + rows_per_bank - 1) // rows_per_bank
    bank = args.first_bank
    out_banks = {}
    defines = {"COLL_TABLES_BANK": bank, **offsets}
    out_banks[bank] = shared
    bank += 1
    for name, plane in (("COLL_PLANE1_BANK", plane1), ("COLL_PLANE2_BANK", plane2)):
        defines[name] = bank
        data = b"".join(word.to_bytes(2, "little") for word in plane)
        for k in range(plane_banks):
            out_banks[bank] = data[k * rows_per_bank * row_bytes:(k + 1) * rows_per_bank * row_bytes]
            bank += 1
    defines["COLL_CELLS_BANK"] = bank
    for k in range(0, len(cells), BANK):
        out_banks[bank] = bytes(cells[k:k + BANK])
        bank += 1
    defines.update({"COLL_ROWS_PER_BANK": rows_per_bank, "COLL_WIDTH": width, "COLL_HEIGHT": height,
                    "COLL_SIZE_X": width * 32, "COLL_SIZE_Y": height * 32, "COLL_LAST_BANK": bank - 1})
    assert bank - 1 < 255

    args.out.mkdir(parents=True, exist_ok=True)
    for old in args.out.glob("coll_bank*.c"):
        old.unlink()
    for number, data in out_banks.items():
        lines = [", ".join(f"0x{b:02X}" for b in data[i:i + 16]) for i in range(0, len(data), 16)]
        (args.out / f"coll_bank{number}.c").write_text(
            f"/* generated by tools/pack_collision.py: {act}, bank {number} */\n"
            f"const unsigned char coll_bank{number}[{len(data)}] = {{\n\t" + ",\n\t".join(lines) + "\n};\n")
    header = [f"/* generated by tools/pack_collision.py: {act}'s collision */", "#ifndef COLLISION_DATA_H",
              "#define COLLISION_DATA_H"]
    header += [f"#define {name} {value}" for name, value in defines.items()]
    header += ["#endif", ""]
    (args.out / "collision_data.h").write_text("\n".join(header))
    print(f"{act}: collision in banks {args.first_bank}-{bank - 1}")


if __name__ == "__main__":
    main()
