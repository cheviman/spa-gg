"""Makes the act of Chaotic Space (spa's level 0D), which has no level: a folder as tools/convert.py's for the packers.

Usage: py tools/convert_chaotic_space.py [--out build/levels/chaotic_space]

Spa has a picture on a scroll plane (the stars, the horizon, the sea) and its boss's body on the other. The Game Gear's one
plane has the body here (CSBoss_TMap1 and CSBoss_TMap2 over it), in the middle of a level of WIDE x HIGH blocks that is
empty around it: src/zone_chaotic_space.c moves the camera of that level to move the body over the screen. The picture is
made of the backdrop's colour, changed line by line (src/chaotic_sky.c), so the level's other tile has only colour 0; its
stars and waves are sprites of its own: points() finds them, 8x8 windows of the picture, and their tiles go after the body's.

--points writes src/chaotic_points.h, where each one is. --sky prints the lines' colours from the horizon down, for src/zone_chaotic_space.c: the mean of each line of LvlCS_TileMap.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
import gg_format  # noqa: E402
from convert_objects import palette_of  # noqa: E402
from convert_player import CARTRIDGE_BASE  # noqa: E402

ROM = str(SPA_DECOMP / "rom/sonic.ngc")
MAPS = SPA_DECOMP / "assets/maps"
TILES, FIRST_TILE = 0x242B54 + 2, 0x10          # LvlCS_TileData: the picture's, then the body's
BODY = (("CSBoss_TMap1", 0), ("CSBoss_TMap2", 2))       # the maps and their column (b7_Appear)
BODY_PALETTES = {0: 0xD0, 1: 0xD1, 2: 0xD2, 3: 0xD3}    # Boss7_PalLst
FLAMES = 4                                      # the plane's palette b7_CyclePal changes: D4, D5, D6
PICTURE_PALETTES = {1: 0xC9, 2: 0xCA, 3: 0xCB, 4: 0xCC, 5: 0xCD}      # LvlCS_PalLst; colour 0 is the back colour, 0CFh's
WIDE, HIGH, BLOCK_X, BLOCK_Y = 18, 16, 9, 8     # the level's blocks, the body's first one (the zone's BODY_X, BODY_Y)
LINE_0 = [0x400, 0xFFF, 0xAAA, 0x00F, 0x000, 0x0FF, 0x0FF, 0x0AF, 0x30D]      # 0: the sky's; 6 to 8: the flames'
# the sprites': 1 to 9 the act's (Super Sonic's, the rockets', the rings', the stars'), then Sonic's own, as in the other acts: he dies as himself
LINE_1 = [0x400, 0xAAA, 0x0FF, 0x0DF, 0x0AF, 0x06F, 0x4AF, 0x04A, 0xF30, 0xFA0, 0xFFF, 0xF55, 0x000, 0x2CF, 0x00F, 0x080]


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


STARS_END, WAVES = 123, (157, 200)               # the picture's lines: the stars' above, the waves' from and to (the clouds come after)
BAND = 16                                       # the stars go in groups of so many lines
LOW_STARS = 45                                  # the stars from this line on are the ones seen with the horizon at its usual place
SHADES = {0xF30: 8, 0xFA0: 9, 0xF70: 9}         # their colours in line 1
TILE_PLACES = [*range(128, 160), *range(182, 192)]      # sprite tiles: the player's buffers, which this act uses only as he dies, and
                                                # the ones the HUD leaves: the last KEPT are there then too
KEPT = 10
SAME = 1.5                                      # a look there is already is worth so many stars more: the tiles are few


def points(rom):
    """the stars and the waves as sprites, (x, line from the horizon, place in TILE_PLACES), in groups by their lines, in the order they
    are to be drawn: the last ones find no place when there is much on the screen; and the tiles"""
    image = {}
    for row, line in enumerate(map_rows("chaotic_space", "LvlCS_TileMap")):
        for column, entry in enumerate(line):
            colours = palette_of(rom, PICTURE_PALETTES[entry >> 9 & 7])
            image |= {(column * 8 + x, row * 8 + y): SHADES.get(colours[value - 1])
                      for y, some in enumerate(pixels(rom, entry)) for x, value in enumerate(some) if value in (1, 2)}
    stars = {at: shade for at, shade in image.items() if shade and at[1] < STARS_END}
    waves = {at: shade for at, shade in image.items() if shade and WAVES[0] <= at[1] < WAVES[1]}

    def window(some, x0, y0):
        return tuple((x, y, some[(x0 + x) & 255, y0 + y]) for y in range(8) for x in range(8) if ((x0 + x) & 255, y0 + y) in some)

    # the stars: the window with the most that are left, one that looks as another before it
    found, looks, left = [], {}, dict(stars)
    windows = {at: window(stars, *at) for at in sorted({((x - a) & 255, y - b) for x, y in stars for a in range(8) for b in range(8)})}
    while left:
        best = max(((new + (look in looks) * SAME, -y0, -x0, look) for (x0, y0), look in windows.items()
                    for new in [sum(((x0 + x) & 255, y0 + y) in left for x, y, _ in look)] if new))
        x0, y0, look = -best[2], -best[1], best[3]
        looks[look] = looks.get(look, 0) + 1
        found.append((x0, y0, look))
        for x, y, _ in look:
            left.pop(((x0 + x) & 255, y0 + y), None)

    # one tile too many: a look that only one place has, with the fewest stars, goes
    fewest = min((look for look in looks if looks[look] == 1), key=len)
    found = [star for star in found if star[2] != fewest]
    print(f"{len(fewest)} pixels of stars of {len(stars)} left out", file=sys.stderr)
    del looks[fewest]

    # the waves: each one's from its left side and its top on
    crests, left = [], dict(waves)
    while left:
        group, more = set(), [min(left)]
        while more:                             # (its pixels are at most 4 apart)
            x, y = more.pop()
            if (x, y) in left:
                del left[x, y]
                group.add((x, y))
                more += [((x + a) & 255, y + b) for a in range(-4, 5) for b in range(-2, 3)]
        x0 = next(x for x, _ in sorted(group) if not any(((x - a) & 255, y) in group for a in range(1, 9) for _, y in group))
        wide, y0 = max((x - x0) & 255 for x, _ in group) + 1, min(y for _, y in group)
        crests.append([((x0 + a) & 255, y0, window(waves, (x0 + a) & 255, y0)) for a in range(0, wide, 8)])
    longest = max(map(len, crests))
    crests.sort(key=lambda wave: (len(wave) != longest, wave[0][1], wave[0][0]))
    long_waves = [cell for wave in crests if len(wave) == longest for cell in wave]
    bands = {}
    for wave in crests:
        bands.setdefault((len(wave) != longest, wave[0][1]), []).extend(wave)
    waves = [bands[key] for key in sorted(bands)]           # each line's, the long ones first
    stars = [[star for star in found if at <= star[1] < at + BAND] for at in range(STARS_END // BAND * BAND, -BAND, -BAND)]
    groups = [group for group in waves[:2] + [band for band in stars if band and max(y for _, y, _ in band) >= LOW_STARS] + waves[2:]
              + [band for band in stars if band and max(y for _, y, _ in band) < LOW_STARS] if group]
    drawn = [cell for group in groups for cell in group]

    # the tiles: the kept ones are the long waves' and the looks most stars have
    kept = list(dict.fromkeys(look for *_, look in long_waves))
    kept += sorted((look for look in looks if look not in kept), key=lambda look: -looks[look])[:KEPT - len(kept)]
    others = [look for look in dict.fromkeys(look for *_, look in drawn) if look not in kept]
    assert len(others) <= len(TILE_PLACES) - KEPT, f"{len(others)} tiles of stars and waves"
    places = dict(zip(others, TILE_PLACES)) | dict(zip(kept, TILE_PLACES[-KEPT:]))
    looks = {place: look for look, place in places.items()}
    tiles = []
    for place in TILE_PLACES:
        shades = {(x, y): shade for x, y, shade in looks.get(place, ())}
        tiles.append(gg_format.encode_tile([shades.get((x, y), 0) for y in range(8) for x in range(8)]))
    return [[(x, y - 120, places[look]) for x, y, look in group] for group in groups], tiles


POINTS = """/* spa-gg: Chaotic Space's stars and waves, by tools/convert_chaotic_space.py --points: X, the line from the horizon's, the sprite tile */
#define POINTS {}
#define POINT_TILES {}
static const uint8_t points[POINTS * 3] = {{
{}
}};
/* their groups: space.view_y's from and for how many more some of it is on the screen; how many; the first and last line, + 128 */
#define GROUPS {}
static const uint8_t groups[GROUPS * 5] = {{
{}
}};
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--rom", default=ROM)
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[1] / "build" / "levels" / "chaotic_space")
    parser.add_argument("--sky", action="store_true")
    parser.add_argument("--points", action="store_true")
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    if args.sky:
        print(", ".join(f"0x{c:03X}" for c in sky(rom)))
        return
    groups, star_tiles = points(rom)
    if args.points:
        drawn, listed = [point for group in groups for point in group], []
        for group in groups:                    # (a sprite is seen from line -3 to 147 of the Pocket's; the horizon is at view_y - 64)
            top, bottom = min(y for _, y, _ in group), max(y for _, y, _ in group)
            listed.append(f"\t{max(61 - bottom, 0)}, {min(212 - top, 256) - max(61 - bottom, 0)}, {len(group)}, {top + 128}, {bottom + 128},")
        rows = ["\t" + " ".join(f"{x}, {y & 255}, {place}," for x, y, place in drawn[n:n + 8]) for n in range(0, len(drawn), 8)]
        (Path(__file__).resolve().parents[1] / "src" / "chaotic_points.h").write_text(
            POINTS.format(len(drawn), len(star_tiles), "\n".join(rows), len(groups), "\n".join(listed)), encoding="utf-8")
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
    # the stars' and the waves' tiles, in no cell: more variants of the last slots, 14 each, for zone_chaotic_space.c to queue
    slots = [(n, 0) for n in range(len(tiles))]
    last = len(tiles) - (len(star_tiles) + 13) // 14
    slots += [(last + n // 14, n % 14 + 1) for n in range(len(star_tiles))]
    tiles += star_tiles
    blocks, block_map = [bytes(32)], []
    for by in range(HIGH):
        for bx in range(WIDE):
            block = b"".join(places.get(((bx - BLOCK_X) * 4 + x, (by - BLOCK_Y) * 4 + y), 0).to_bytes(2, "little")
                             for y in range(4) for x in range(4))
            if block not in blocks:
                blocks.append(block)
            block_map.append(blocks.index(block))
    files = {"tiles.bin": b"".join(tiles), "slots.bin": b"".join(bytes(slot) for slot in slots), "blocks.bin": b"".join(blocks),
             "map.bin": b"".join(n.to_bytes(2, "little") for n in block_map), "rings.bin": bytes(2 * (WIDE + 1)), "ring_under.bin": b"",
             "ring_gone.bin": b"", "walls.bin": b"",
             "palette.bin": b"".join(c.to_bytes(2, "little") for c in LINE_0 + [0] * (16 - len(LINE_0)) + LINE_1),
             "info.json": json.dumps({"act": "chaotic_space", "size": [WIDE * 32, HIGH * 32], "blocks wide": WIDE, "tiles": len(tiles),
                                      "blocks": len(blocks), "rings": 0, "ring tiles": 0}, indent=1).encode()}
    args.out.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        (args.out / name).write_bytes(data)
    print(f"chaotic_space: {len(tiles)} tiles, {len(star_tiles)} of them stars and waves from {last + 1} on, {len(blocks)} blocks")


if __name__ == "__main__":
    main()
