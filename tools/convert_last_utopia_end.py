"""Converts the collapse at Last Utopia's end (spa's Boss6_BadEndMap to Boss6_BadCam) to the Game Gear, for
src/zone_last_utopia_end.c.

Usage: py tools/convert_last_utopia_end.py ACT_FOLDER --out build/game/gen

In spa the platform's end goes to plane 1 (Boss6_BadMap2), which stays where it is on the screen, and the Earth
behind it, on plane 2 with the part that the platform had (Boss6_BadMap1), rises: a line every two steps, and a pixel to the left every
four. The Game Gear has one background: it scrolls with the Earth, and the platform's 18 lines (12 and the 6 its shake brings) are laid over it in
tiles made here for each of its places, a place every 4 steps: two lines and a pixel. A place's tiles go to the slots the
place before does not show, while that one is on the screen. The platform's rail is a sprite (tools/frames/last_utopia.py).

The data goes at the end of the tally's text (tally_bankN.bin, tools/pack_acts.py's), which leaves most of its bank: the
tiles; the ones of the Earth's own cells where the platform was (the act has the platform there), which stay in their
slots; that part of the act's name table without the platform; and the places: the first tile, how many, each one's number
from it, and the cells of the 3 rows, each the tile's number in the place and its flips, or FFh for the Earth's. last_utopia_end.h.
"""
import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
from convert_objects import distance, palette_of  # noqa: E402
from convert_player import CARTRIDGE_BASE  # noqa: E402
from object_frames import zone_frames  # noqa: E402
import gg_format  # noqa: E402

EARTH_MAP, PLATFORM_MAP = 0x272516, 0x272592    # Boss6_BadMap1, Boss6_BadMap2: width, height, a word, the entries
EARTH_TILES, PLATFORM_TILES = (0x271A32, 0x17C), (0x271BD4, 0x19A)      # Boss6_BadTiles1, Boss6_BadTiles2: a word, the tiles; the first's number
EARTH_PALETTES, PLATFORM_PALETTES = {15: 0x1B4}, {15: 0x1B6, 14: 0x1B7, 13: 0x1B5}      # Boss6_WallPal
WIDE, HIGH = 12, 5                              # both maps, in cells
MAP_X, MAP_Y = 108, 23                          # their place in the act
CAMERA_X, CAMERA_Y = 880, 68                    # the camera's as it begins, y down (the act has the Earth to the last place's right)
TOP, LINES = 16, 18                             # the platform's first line in its map, and how many the screen has
PLACES = 49                                     # (180 steps, a place each 4, and the 30 of the fade, each 8)
ACROSS, ROWS = 11, 3                            # the cells it can be over
UNDER_WIDE, UNDER_HIGH = 19, 18                 # the act's from MAP_X, MAP_Y that show where it was


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act", type=Path)
    parser.add_argument("--rom", default=str(SPA_DECOMP / "rom/sonic.ngc"))
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    info = json.loads((args.act / "info.json").read_text())
    wide = info["blocks wide"]
    blocks, blocks_map, slots, cram, tiles = ((args.act / f"{name}.bin").read_bytes() for name in ("blocks", "map", "slots", "palette", "tiles"))
    word = lambda data, at: int.from_bytes(data[at:at + 2], "little")

    def cell(x, y):
        return word(blocks, word(blocks_map, (y // 4 * wide + x // 4) * 2) * 32 + (y % 4 * 4 + x % 4) * 2)

    def shown(entry):
        assert not entry & 0x4000, "a cell of line 1"
        return gg_format.flip_tile(gg_format.decode_tile(tiles[(entry & 0xFFF) * 32:][:32]), entry >> 12 & 1, entry >> 13 & 1)

    line = [word(cram, 2 * n) for n in range(16)]
    for entry, colour in zone_frames("last_utopia").LINE_0.items():
        line[entry] = colour
    entry_of, far = {}, {}

    def nearest(colour):
        if colour not in entry_of:
            entry_of[colour] = min(range(1, 16), key=lambda e: (distance(colour, line[e]), e))
            far[colour] = line[entry_of[colour]]
        return entry_of[colour]

    def picture(at, first, palettes):
        """a map's pixels: {(x, y): entry}, without the transparent ones"""
        image, at, tiles_at = {}, at - CARTRIDGE_BASE + 4, first[0] - CARTRIDGE_BASE + 2
        for n in range(WIDE * HIGH):
            entry = word(rom, at + 2 * n)
            colours = palette_of(rom, palettes.get(entry >> 9 & 15, 0))           # (the empty cells have none)
            for y in range(8):
                bits = word(rom, tiles_at + ((entry & 0x1FF) - first[1]) * 16 + 2 * y)
                for x in range(8):
                    if colour := bits >> (14 - 2 * x) & 3:
                        image[n % WIDE * 8 + (7 - x if entry & 0x8000 else x), n // WIDE * 8 + (7 - y if entry & 0x4000 else y)] = nearest(colours[colour - 1])
        return image

    earth_here, platform = picture(EARTH_MAP, EARTH_TILES, EARTH_PALETTES), picture(PLATFORM_MAP, PLATFORM_TILES, PLATFORM_PALETTES)
    earth = {}                                  # the cells behind it: {(column, row): 64 entries}
    for row in range(UNDER_HIGH):
        for column in range(UNDER_WIDE):
            if column < WIDE and row < HIGH:
                earth[column, row] = [earth_here.get((column * 8 + x, row * 8 + y), 0) for y in range(8) for x in range(8)]
            else:
                earth[column, row] = shown(cell(MAP_X + column, MAP_Y + row))

    texts = list(args.out.glob("tally_bank*.bin"))
    text = max(texts, key=lambda path: int(re.search(r"\d+$", path.stem)[0]))
    bank = int(re.search(r"\d+$", text.stem)[0])
    before = text.read_bytes()
    before = before.ljust(-(-len(before) // 32) * 32, b"\xFF")
    data, numbers = bytearray(), {}

    def number(pixels):
        key, h, v = gg_format.canonical(list(pixels))
        if tuple(key) not in numbers:
            numbers[tuple(key)] = len(numbers)
            data.extend(gg_format.encode_tile(list(key)))
        return numbers[tuple(key)], h, v

    free = list(range(max(slots[::2]) + 1, 255))     # the slots no cell of the act has
    own_earth, under = [], []                   # the Earth's tiles that are not the act's; the name table's entries
    for row in range(UNDER_HIGH):
        for column in range(UNDER_WIDE):
            if column < WIDE and row < HIGH:
                n, h, v = number(earth[column, row])
                if n not in own_earth:
                    own_earth.append(n)
                under.append(free[own_earth.index(n)] | (h << 1 | v << 2) << 8)
            else:
                entry = cell(MAP_X + column, MAP_Y + row)
                under.append(slots[2 * (entry & 0xFFF)] | (entry >> 12 << 1) << 8)
    places = []
    for place in range(PLACES):
        x, y = CAMERA_X + place, MAP_Y * 8 + TOP + 2 * place
        first_column, first_row = (x >> 3) - MAP_X, (y >> 3) - MAP_Y
        own, cells = [], bytearray()
        for row in range(first_row, first_row + ROWS):
            for column in range(first_column, first_column + ACROSS):
                left, line_of = column * 8 - place, row * 8 - 2 * place - TOP       # the cell's, in the platform
                if left >= WIDE * 8:
                    cells.append(0xFF)
                    continue
                pixels = list(earth[column, row])
                for n in range(64):
                    at, down = left + n % 8, line_of + n // 8
                    if down >= LINES:           # (under the screen)
                        pixels[n] = 0
                    elif down >= 0 and at < WIDE * 8:
                        pixels[n] = platform.get((at, down + TOP), 0)       # (its last line has holes)
                n, h, v = number(pixels)
                if n not in own:
                    own.append(n)
                cells.append(own.index(n) | h << 6 | v << 7)
        places.append((own, cells))
    most = max(len(own) for own, _ in places)
    if len(own_earth) + 2 * most > len(free):
        raise SystemExit(f"the collapse: {len(own_earth)} and 2 x {most} tiles, and the act leaves {len(free)} slots")

    # a place's numbers are bytes from its first: the tiles are in the order of the places' middle that they are in
    users = {n: [k for k, (own, _) in enumerate(places) if n in own] or [-1] for n in numbers.values()}
    order = sorted(users, key=lambda n: (users[n][0] + users[n][-1], n))
    data = bytearray(b"".join(data[n * 32:n * 32 + 32] for n in order))
    first_tile = len(before) // 32
    tile_of = {n: first_tile + k for k, n in enumerate(order)}
    word_of = lambda value: value.to_bytes(2, "little")
    earth_at = len(before) + len(data)
    data += b"".join(word_of(tile_of[n]) for n in own_earth)
    under_at = len(before) + len(data)
    data += b"".join(map(word_of, under))
    places_at = len(before) + len(data)
    at = places_at + 2 * PLACES
    records = []
    for own, cells in places:
        first = min(tile_of[n] for n in own)
        records.append(word_of(first) + bytes([len(own)]) + bytes(tile_of[n] - first for n in own) + cells)
    for record in records:
        data += word_of(0x8000 + at)
        at += len(record)
    data += b"".join(records)
    if at > 0x4000:
        raise SystemExit(f"the collapse: {at} bytes in bank {bank}")
    text.write_bytes(before + data)
    names = {"BANK": bank, "EARTH_AT": hex(0x8000 + earth_at), "EARTH": len(own_earth), "SLOTS": free[0],
             "PLACE_SLOTS": most, "UNDER_AT": hex(0x8000 + under_at), "UNDER_WIDE": UNDER_WIDE, "PLACES_AT": hex(0x8000 + places_at),
             "PLACES": PLACES, "ACROSS": ACROSS, "ROWS": ROWS, "MAP_X": MAP_X, "MAP_Y": MAP_Y, "TOP": MAP_Y * 8 + TOP,
             "CAMERA_X": CAMERA_X, "CAMERA_Y": CAMERA_Y}
    (args.out / "last_utopia_end.h").write_text(
        "/* tools/convert_last_utopia_end.py: the platform over the Earth that rises (src/zone_last_utopia_end.c) */\n"
        "#ifndef LAST_UTOPIA_END_H\n#define LAST_UTOPIA_END_H\n"
        + "".join(f"#define FALL_{name} {value}\n" for name, value in names.items()) + "#endif\n", encoding="utf-8", newline="\n")
    print(f"the collapse: {len(numbers)} tiles, {most} at most in a place, {len(own_earth)} of the Earth's, {len(before) + len(data)} bytes of bank {bank}")


if __name__ == "__main__":
    main()
