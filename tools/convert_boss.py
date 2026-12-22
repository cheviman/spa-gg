"""Converts Neo South Island's boss (spa's boss 0) to the Game Gear: its body as background tiles.

Usage: py tools/convert_boss.py ACT_FOLDER --palettes FOLDER --out build/game/gen --bank N

Spa draws the body on plane 1 (Boss0_Def's map, 64x32 pixels) and the tracks and Eggman's face over it as sprites. The
Game Gear has 8 sprites a line, which the body alone would take, and one plane: the body, the tracks and the still face
go in the name table over the act's cells (src/boss.c). It moves by 2 pixels, so its picture is cut in tiles at the 4
places it can have in a cell, for each of the tracks' 2 frames; facing right it is the same tiles flipped. Its
transparent pixels are the arena's sky.

The tiles go to the slots (tools/slots.py) that no cell around the arena has, so they stay with the act's.

Files: boss_bankN.c: BOSS_TILES tiles in Sonic's line (PALETTES/object_palette.bin), the same in Tails'
(PALETTES/tails), their slots, the maps (shift / 2, the tracks' frame, 5 rows of 9 name table entries, 0 where the act's
cell shows) and the act's own entries around the arena; boss_data.h.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
from convert_objects import distance, named_layouts, palette_of, picture  # noqa: E402
from object_frames import zone_frames  # noqa: E402
from convert_player import CARTRIDGE_BASE, c_array  # noqa: E402
import gg_format  # noqa: E402

BOSS_COLOURS = zone_frames("neo_south_island").BOSS_COLOURS
MAPS = SPA_DECOMP / "assets/maps/bosses.txt"
TILE_DATA = 0x26FC4C                            # Boss0_Def_TData: a word, then the tiles from 17Ch on
FIRST_TILE = 0x17C
BODY_PALETTES = {15: 0x12F, 14: 0x12E, 13: 0x128}       # Boss0_PalLst
# the 16x16 cells of plane 1 in the arena (tools/convert.py has the same: it needs PIL, this has not)
BOSS_PLANE1 = range(338, 340), range(39, 42)
BASE_Y, TRIGGER_X = 0x200 - 1, 0x1578           # where it stands (Boss0_Init), the trigger's X
LEFT, TOP = -32, -39                            # the picture's corner from its point (32x39 of spa's plane)
COLUMNS, ROWS = 9, 5
SKY = 0xE60                                     # the sky's colour behind it
OUTLINE = 9                                     # the entry of line 1 that is its black: src/boss.c turns it white when hit
UNDER_ROWS = 24                                 # the rows it falls through, to the ground


def body(rom):
    lines = MAPS.read_text(encoding="utf-8").split("[Boss0_Def_TMap]")[1].splitlines()[2:6]
    image, at = {}, TILE_DATA - CARTRIDGE_BASE + 2
    for row, line in enumerate(lines):
        for column, word in enumerate(line.split()):
            entry = int(word, 16)
            colours = palette_of(rom, BODY_PALETTES[entry >> 9 & 15])
            for y in range(8):
                bits = int.from_bytes(rom[at + ((entry & 0x1FF) - FIRST_TILE) * 16 + 2 * y:][:2], "little")
                for x in range(8):
                    if colour := bits >> (14 - 2 * x) & 3:
                        image[LEFT + column * 8 + x, TOP + row * 8 + y] = colours[colour - 1]
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act", type=Path)
    parser.add_argument("--rom", default=str(SPA_DECOMP / "rom/sonic.ngc"))
    parser.add_argument("--palettes", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--bank", type=int, required=True)
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    named = named_layouts(Path(args.rom).parents[1] / "assets" / "sprites")
    face = picture(rom, [("Boss0_f1", 0x157), ("Boss0_f2", 0x156)], named)
    pictures = [body(rom) | picture(rom, [(f"Boss0_f{n}", 0x12F)], named) | face for n in (11, 12)]

    # the act's cells: slot and the entry's high byte; the slots free around the arena
    info = json.loads((args.act / "info.json").read_text())
    wide, high = (n // 8 for n in info["size"])
    blocks, blocks_map, slots = ((args.act / name).read_bytes() for name in ("blocks.bin", "map.bin", "slots.bin"))

    # plane 1's cells of the arena, gone during the fight (tools/convert.py's BOSS_PLANE1)
    walls = (args.act / "walls.bin").read_bytes()
    gone = {}
    for at in range(0, len(walls), 10):
        x, y = walls[at] * 2 + (walls[at + 1] & 1), walls[at + 1] >> 1
        if x in BOSS_PLANE1[0] and y in BOSS_PLANE1[1]:
            for n in range(4):
                gone[x * 2 + (n & 1), y * 2 + (n >> 1)] = int.from_bytes(walls[at + 2 + 2 * n:][:2], "little")

    def cell(x, y):
        block = int.from_bytes(blocks_map[(y // 4 * (wide // 4) + x // 4) * 2:][:2], "little")
        return int.from_bytes(blocks[block * 32 + (y % 4 * 4 + x % 4) * 2:][:2], "little")

    ground = (high * 8 - 1 - BASE_Y) // 8 + 1   # the first row under it
    camera = TRIGGER_X - 0x40
    first, last = (camera - 0x40) // 8 - 4, (camera + 160) // 8 + 5
    used = {slots[2 * (cell(x, y) & 0xFFF)] for y in range(ground - 23, min(high, ground + 18)) for x in range(first, last)}
    used |= {slots[2 * (entry & 0xFFF)] for entry in gone.values()}
    free = [slot for slot in range(255) if slot not in used]

    tiles, maps = {}, []
    for shift in range(0, 8, 2):
        for image in pictures:
            for row in range(ROWS):
                for column in range(COLUMNS):
                    pixels = [image.get((LEFT + column * 8 + x - shift, TOP + row * 8 + y)) for y in range(8) for x in range(8)]
                    if not any(p is not None for p in pixels):
                        maps.append(0)
                        continue
                    key, h, v = gg_format.canonical([SKY if p is None else p for p in pixels])
                    number = tiles.setdefault(key, len(tiles))
                    maps.append(free[number] | (0x08 | h << 1 | v << 2) << 8)
    if len(tiles) > len(free):
        sys.exit(f"the boss has {len(tiles)} tiles, the arena leaves {len(free)}")
    data = b""
    for folder in (args.palettes, args.palettes / "tails"):
        cram = (folder / "object_palette.bin").read_bytes()
        line = [BOSS_COLOURS.get(i, int.from_bytes(cram[2 * i:2 * i + 2], "little")) for i in range(16)]
        usable = [entry for entry in range(1, 16) if entry != OUTLINE]
        entry_of = {c: min(usable, key=lambda e: (distance(c, line[e]), e)) for key in tiles for c in key}
        entry_of[0] = OUTLINE
        data += b"".join(gg_format.encode_tile([entry_of[c] for c in key]) for key in tiles)
    under = [slots[2 * (entry & 0xFFF)] | (entry >> 12 << 1) << 8
             for y in range(ground - UNDER_ROWS, ground) for x in range(first, last) for entry in (gone.get((x, y), cell(x, y)),)]
    places = {"SLOTS": len(data)}
    data += bytes(free[:len(tiles)])
    data += bytes(len(data) & 1)
    places["MAPS"] = len(data)
    data += b"".join(word.to_bytes(2, "little") for word in maps)
    places["UNDER"] = len(data)
    data += b"".join(word.to_bytes(2, "little") for word in under)
    if len(data) > 0x4000:
        sys.exit(f"the boss's data has {len(data)} bytes, past a bank")
    (args.out / f"boss_bank{args.bank}.c").write_text(
        f"/* tools/convert_boss.py: boss 0's tiles and maps, bank {args.bank} */\n"
        + c_array(f"boss_data_{args.bank}", data), encoding="utf-8", newline="\n")
    (args.out / "boss_data.h").write_text(
        "/* tools/convert_boss.py: boss 0 (src/boss.c) */\n#ifndef BOSS_DATA_H\n#define BOSS_DATA_H\n"
        f"#define BOSS_BANK {args.bank}\n#define BOSS_TILES {len(tiles)}      /* Sonic's, then as many in Tails' colours */\n"
        + "".join(f"#define BOSS_{name}_AT 0x{0x8000 + at:X}\n" for name, at in places.items())
        + f"#define BOSS_ROWS {ROWS}\n#define BOSS_COLUMNS {COLUMNS}\n#define BOSS_OUTLINE {OUTLINE}\n#define BOSS_SKIN {OUTLINE - 1}\n#define BOSS_SKIN_COLOUR 0x{BOSS_COLOURS[OUTLINE - 1]:03X}\n"
        f"/* the act's cells under it: from this column and row, this many */\n#define BOSS_UNDER_X {first}\n"
        f"#define BOSS_UNDER_Y {ground - UNDER_ROWS}\n#define BOSS_UNDER_WIDE {last - first}\n#define BOSS_UNDER_HIGH {UNDER_ROWS}\n"
        "/* the 16x16 cells of plane 1 it takes away */\n"
        f"#define BOSS_PLANE1_X {BOSS_PLANE1[0].start}\n#define BOSS_PLANE1_Y {BOSS_PLANE1[1].start}\n"
        f"#define BOSS_PLANE1_WIDE {len(BOSS_PLANE1[0])}\n#define BOSS_PLANE1_HIGH {len(BOSS_PLANE1[1])}\n"
        "#endif\n", encoding="utf-8", newline="\n")
    print(f"the boss: {len(tiles)} tiles (the arena leaves {len(free)} slots), {len(data)} bytes, bank {args.bank}")


if __name__ == "__main__":
    main()
