"""Makes the act of Chaotic Space (spa's level 0D), which has no level: a folder as tools/convert.py's for the packers.

Usage: py tools/convert_chaotic_space.py [--out build/levels/chaotic_space]

Spa has a picture on a scroll plane (the stars, the horizon, the sea) and its boss's body on the other. The Game Gear's one
plane has the body here (CSBoss_TMap1 and CSBoss_TMap2 over it), in the middle of a level of WIDE x HIGH blocks that is
empty around it: src/zone_chaotic_space.c moves the camera of that level to move the body over the screen. The picture is
made of the backdrop's colour, changed line by line (src/chaotic_sky.c), so the level's other tile has only colour 0; its
stars and waves are sprites (tools/frames/chaotic_space.py).

--sky prints the lines' colours from the horizon down, for src/zone_chaotic_space.c: the mean of each line of LvlCS_TileMap.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gg_format  # noqa: E402
from convert_objects import palette_of  # noqa: E402
from convert_player import CARTRIDGE_BASE  # noqa: E402

ROM = "D:/vs-cheviman/spa-decomp/rom/sonic.ngc"
MAPS = Path("D:/vs-cheviman/spa-decomp/assets/maps")
TILES, FIRST_TILE = 0x242B54 + 2, 0x10          # LvlCS_TileData: the picture's, then the body's
BODY = (("CSBoss_TMap1", 0), ("CSBoss_TMap2", 2))       # the maps and their column (b7_Appear)
BODY_PALETTES = {0: 0xD0, 1: 0xD1, 2: 0xD2, 3: 0xD3}    # Boss7_PalLst
FLAMES = 4                                      # the plane's palette b7_CyclePal changes: D4, D5, D6
PICTURE_PALETTES = {1: 0xC9, 2: 0xCA, 3: 0xCB, 4: 0xCC, 5: 0xCD}      # LvlCS_PalLst; colour 0 is the back colour, 0CFh's
WIDE, HIGH, BLOCK_X, BLOCK_Y = 18, 16, 9, 8     # the level's blocks, the body's first one (the zone's BODY_X, BODY_Y)
LINE_0 = [0x400, 0xFFF, 0xAAA, 0x00F, 0x000, 0x0FF, 0x0FF, 0x0AF, 0x30D]      # 0: the sky's; 6 to 8: the flames'
# the sprites': 1 to 9 the act's (Super Sonic's, the rockets', the rings', the stars'), then Sonic's own, as in the other acts: he dies as himself
LINE_1 = [0x400, 0xAAA, 0x0FF, 0x0DF, 0x0AF, 0x06F, 0x4AF, 0x04A, 0xD30, 0xFA0, 0xFFF, 0xF55, 0x000, 0x2CF, 0x00F, 0x080]


def map_rows(file, name):
    text = (MAPS / f"{file}.txt").read_text(encoding="utf-8")
    return [[int(word, 16) for word in line.split()] for line in text.split(f"[{name}]")[1].split("[")[0].splitlines()[2:]]


def pixels(rom, entry):
    """the 8 rows of a map's cell: its colours 0 to 3"""
    at = TILES - CARTRIDGE_BASE + ((entry & 0x1FF) - FIRST_TILE) * 16
    rows = [[int.from_bytes(rom[at + 2 * y:at + 2 * y + 2], "little") >> (14 - 2 * x) & 3 for x in range(8)] for y in range(8)]
    if entry & 0x8000:
        rows = [row[::-1] for row in rows]
    return rows[::-1] if entry & 0x4000 else rows


def sky(rom):
    """the mean colour of each line of the picture from its horizon (row 15) to where the sea is one colour"""
    out = []
    for row in map_rows("chaotic_space", "LvlCS_TileMap")[15:19]:
        cells = [(pixels(rom, entry), [0xDDC, *palette_of(rom, PICTURE_PALETTES[entry >> 9 & 7])]) for entry in row]
        for y in range(8):
            line = [colours[value] for cell, colours in cells for value in cell[y]]
            out.append(sum(round(sum(c >> k & 15 for c in line) / len(line)) << k for k in (0, 4, 8)))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--rom", default=ROM)
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[1] / "build" / "levels" / "chaotic_space")
    parser.add_argument("--sky", action="store_true")
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    if args.sky:
        print(", ".join(f"0x{c:03X}" for c in sky(rom)))
        return
    cells = {}
    for name, column in BODY:
        for y, row in enumerate(map_rows("common", name)):
            cells |= {(column + x, y): entry for x, entry in enumerate(row)}
    tiles, places = [bytes(32)], {}
    for place, entry in cells.items():
        line = entry >> 9 & 7
        entries = [0, 6, 7, 8] if line == FLAMES else [0, *(LINE_0.index(c, 1) for c in palette_of(rom, BODY_PALETTES[line]))]
        data = gg_format.encode_tile([entries[value] for row in pixels(rom, entry) for value in row])
        if data not in tiles:
            tiles.append(data)
        places[place] = tiles.index(data)
    blocks, block_map = [bytes(32)], []
    for by in range(HIGH):
        for bx in range(WIDE):
            block = b"".join(places.get(((bx - BLOCK_X) * 4 + x, (by - BLOCK_Y) * 4 + y), 0).to_bytes(2, "little")
                             for y in range(4) for x in range(4))
            if block not in blocks:
                blocks.append(block)
            block_map.append(blocks.index(block))
    files = {"tiles.bin": b"".join(tiles), "slots.bin": b"".join(bytes((n, 0)) for n in range(len(tiles))), "blocks.bin": b"".join(blocks),
             "map.bin": b"".join(n.to_bytes(2, "little") for n in block_map), "rings.bin": bytes(2 * (WIDE + 1)), "ring_under.bin": b"",
             "ring_gone.bin": b"", "walls.bin": b"",
             "palette.bin": b"".join(c.to_bytes(2, "little") for c in LINE_0 + [0] * (16 - len(LINE_0)) + LINE_1),
             "info.json": json.dumps({"act": "chaotic_space", "size": [WIDE * 32, HIGH * 32], "blocks wide": WIDE, "tiles": len(tiles),
                                      "blocks": len(blocks), "rings": 0, "ring tiles": 0}, indent=1).encode()}
    args.out.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        (args.out / name).write_bytes(data)
    print(f"chaotic_space: {len(tiles)} tiles, {len(blocks)} blocks")


if __name__ == "__main__":
    main()
