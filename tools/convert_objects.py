"""Converts the frames of spa's objects and of its HUD (the Pocket's ROM) into Game Gear sprite tiles, in the ROM's banks.

Usage: py tools/convert_objects.py ACT_FOLDER ... [--rom sonic.ngc] --out build/game/gen --first-bank N

FRAMES (tools/object_frames.py) names each frame: spa's layout of 2-bit pieces (CopySprites reads it; the low word of
its address), one or more (layout, palette) layers, the first over the later ones, and the palette of PalCollection.
Each frame becomes a picture of 0BGR colours, kept in the turns the game shows
(AS_IT_IS, ALL_TURNS), cut in 8x8 tiles.

The colours are the ones of the act's line 1 (the level's and Sonic's), each colour of a frame the closest entry; the
entries the act leaves free take the colours that are farthest from any.

Each act has its table for Sonic and one for Tails (the same frames in the line with his colours); a frame whose tiles
and pieces are the same in several is in the ROM once.

Files: object_sprites_bankN.bin: the HUD's tiles, once for all the acts (each row of a tile: a byte of pixels for each of the HUD's
colours), the tables (each: the entry of each of the HUD's colours, then bank, address and count by frame * 4 + flip /
40h), then the frames (tiles, pieces), the longest first, so that the short ones fill the banks' ends; object_sprites.h: a FRAME_ name for each common frame, frames_ZONE.h: for each of
the zone's; objects.json: where each act's
tables are, and what goes in the holes (--holes: the free ends of the levels' banks, which take frames before any new bank); <act>/object_palette.bin and <act>/tails/: the act's line 1 with the free entries filled.
"""
import argparse
import json
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
from convert_player import TAILS_PLACES, CARTRIDGE_BASE, ORIENTATIONS, BANK_SIZE, pieces_of, tile_pixels  # noqa: E402
from object_frames import ALL_TURNS, AS_IT_IS, BOSS_ACTS, BOSS_COMMON, FRAMES, HUD, HUD_LETTERS, HUD_RED, PAUSE_GREY, POWER_UP, ZONES, zone_frames, zone_of  # noqa: E402

PAL_COLLECTION = 0x23C748
ZONE = {}                                       # the acts' zones' tools/frames
TAILS_PALETTES = (0x1B9, 0x1BA)                 # PlrPal_AWater's second pair


def palette_of(rom, number):
    at = PAL_COLLECTION - CARTRIDGE_BASE + number * 6
    return [int.from_bytes(rom[at + 2 * i:at + 2 * i + 2], "little") & 0xFFF for i in range(3)]


def named_layouts(folder):
    """The frames of assets/sprites by name: their pieces (tile, x, y), a column's tiles one under another"""
    layouts, pieces = {}, None
    for path in Path(folder).rglob("*.txt"):
        for line in path.read_text(encoding="utf-8").splitlines():
            if line.startswith("["):
                pieces = layouts.setdefault(line[1:line.index("]")], [])
            elif line.startswith("tile "):
                tile, x, y = line.split()[1:4]
                pieces.append((int(tile, 16), int(x), int(y)))
            elif line.startswith("column "):
                tile, x, y, count = line.split()[1:5]
                pieces += [(int(tile, 16) + k, int(x), int(y) + 8 * k) for k in range(int(count))]
    return layouts


def map_picture(rom, name, tiles, palettes, left, top, first=0x17C):
    """A boss's body, which spa draws on a scroll plane: the map NAME of assets/maps/bosses.txt (or FILE/NAME), its tiles' address (TILES of
    assets/tables/bosses.txt), {PalLst's line - 16: palette}, and what the body's point is from its corner (X and Y there)"""
    file, name = name.split("/") if "/" in name else ("bosses", name)
    maps = (SPA_DECOMP / f"assets/maps/{file}.txt").read_text(encoding="utf-8")
    image, at = {}, tiles - CARTRIDGE_BASE + 2
    for row, line in enumerate(maps.split(f"[{name}]")[1].split("[")[0].splitlines()[2:]):
        for column, entry in enumerate(int(word, 16) for word in line.split()):
            colours = palette_of(rom, palettes[entry >> 9 & 15]) if entry >> 9 & 15 in palettes else None
            for y in range(8):
                bits = int.from_bytes(rom[at + ((entry & 0x1FF) - first) * 16 + 2 * y:][:2], "little")
                for x in range(8):
                    if colours and (colour := bits >> (14 - 2 * x) & 3):
                        image[(column * 8 + (7 - x if entry & 0x8000 else x) - left,
                               row * 8 + (7 - y if entry & 0x4000 else y) - top)] = colours[colour - 1]
    return image


def picture(rom, layers, named):
    """{(x, y): 0BGR} from the point spa draws at; the first layer, and in a layer the earlier piece, over the others"""
    image = {}
    for layout, palette, *moved in reversed(layers):    # (moved: so many pixels to the right, and then mirrored if 1)
        if callable(layout):                    # (a picture of tools/frames' own making)
            image |= layout(rom, named)
            continue
        if isinstance(layout, tuple):
            image |= map_picture(rom, *layout[:2], palette, *layout[2:])
            continue
        colours, (dx, mirrored) = palette_of(rom, palette), moved or (0, 0)
        for tile, x, y in reversed(named[layout] if isinstance(layout, str) else layout if isinstance(layout, list)    # (its pieces)
                                   else pieces_of(rom, CARTRIDGE_BASE | layout)):
            for r, row in enumerate(tile_pixels(rom, tile)):
                for c, colour in enumerate(row):
                    if colour:
                        image[(-1 - (x + dx + c) if mirrored else x + dx + c, y + r)] = colours[colour - 1]
    return image


def stacked(image):
    """The two words of a line one over the other, in the middle: side by side they are more than the 8 sprites of a line"""
    columns = {x for x, _ in image}
    left, right = min(columns), max(columns)
    gaps, start = [], None
    for x in range(left, right + 2):
        if x in columns or x > right:
            if start is not None:
                gaps.append((x - start, start))
            start = None
        elif start is None:
            start = x
    middle = max(gaps)[1]
    out = {}
    for low, high, dy in ((left, middle, -8), (middle, right + 1, 8)):
        word = {(x, y): c for (x, y), c in image.items() if low <= x < high}
        shift = -(min(x for x, _ in word) + max(x for x, _ in word) + 1) // 2
        out |= {(x + shift, y + dy): c for (x, y), c in word.items()}
    return out


def distance(a, b):
    return sum(((a >> k & 15) - (b >> k & 15)) ** 2 for k in (0, 4, 8))


def fill_line(line, images):
    """The act's line 1 with its free entries (0, but the first and Sonic's black) given to the colours it lacks most"""
    line = list(line)
    use = Counter(c for image in images for c in image.values() if c is not None)
    for entry in [e for e in range(1, 10) if line[e] == 0]:
        held = [line[e] for e in range(1, 16) if e >= 10 or line[e]]
        worst = max(use, key=lambda c: (min(distance(c, h) for h in held) * use[c], c))
        if min(distance(worst, h) for h in held) == 0:
            break
        line[entry] = worst
    return line


def tiles_of(image, entry_of, by_column=False):
    """The picture cut into 8x8 tiles from its top-left pixel, the empty cells left out: (tiles, pieces). A pixel of colour None shows
    nothing and only moves that corner, so that a frame's rows of tiles meet another's. by_column: each column of tiles has its own rows, from
    its first pixel down, and the lowest tiles go first: the highest are the ones a full line drops"""
    if not image:
        return b"", b""
    left, top = min(x for x, _ in image), min(y for _, y in image)
    right, bottom = max(x for x, _ in image), max(y for _, y in image)
    cells = [(cell_x, cell_y) for cell_y in range(top, bottom + 1, 8) for cell_x in range(left, right + 1, 8)]
    if by_column:
        cells = []
        for cell_x in range(left, right + 1, 8):
            for y in sorted({y for x, y in image if cell_x <= x < cell_x + 8}):
                if not cells or cells[-1][0] != cell_x or y >= cells[-1][1] + 8:
                    cells.append((cell_x, y))
        cells.sort(key=lambda cell: -cell[1])
    tiles, pieces = bytearray(), bytearray()
    for cell_x, cell_y in cells:
        data, any_pixel = bytearray(32), False
        for r in range(8):
            for c in range(8):
                colour = image.get((cell_x + c, cell_y + r))
                if colour is None:
                    continue
                any_pixel = True
                for plane in range(4):
                    if entry_of[colour] >> plane & 1:
                        data[4 * r + plane] |= 0x80 >> c
        if any_pixel:
            tiles += data
            pieces += bytes((cell_x & 0xFF, cell_y & 0xFF))
    return bytes(tiles), bytes(pieces)


def letter(rom, at):
    """A letter of the small font, white with its shadow, without the box's ground"""
    rows = [int.from_bytes(rom[at - CARTRIDGE_BASE + 2 * y:at - CARTRIDGE_BASE + 2 * y + 2], "little") for y in range(8)]
    return {(x - 7, y - 7): 0xFFF if value == 1 else 0 for y, row in enumerate(rows) for x in range(8)
            if (value := row >> (14 - 2 * x) & 3) in (1, 3)}


def frames_of(act):
    """the frames an act's table has, in their order: the common ones, its zone's, its boss's (empty in its other act)"""
    zone = ZONE[zone_of(act)]
    empty = lambda frames: [(name, []) for name, _ in frames]
    return (FRAMES + (BOSS_COMMON if act in BOSS_ACTS else empty(BOSS_COMMON)) + zone.FRAMES
            + (zone.BOSS_FRAMES if act == zone.BOSS_ACT else empty(zone.BOSS_FRAMES)))


def hud_colours(hud):
    return sorted({c for image in hud for c in image.values() if c is not None})


def hud_pixels(hud):
    """the HUD's tiles in no act's colours: for each tile, each of its rows, a byte for each of hud_colours: its pixels"""
    colours, data = hud_colours(hud), bytearray()
    for image in hud:                           # each at the 8x8 cell of its only piece
        rows = [bytearray(len(colours)) for _ in range(8)]
        for (x, y), c in image.items():
            if c is not None:
                rows[y + 7][colours.index(c)] |= 0x80 >> (x + 7)
        data += b"".join(rows)
    return bytes(data)


def act_frames(rom, folder, pictures, hud, tails):
    """an act's frames in its colours: its line 1 filled, the entries of the HUD's colours, (bytes, count) for each frame's 4 turns, and
    the colours that are farthest from their entry"""
    act = folder.name
    cram = (folder / "palette.bin").read_bytes()
    line = [int.from_bytes(cram[32 + 2 * i:34 + 2 * i], "little") for i in range(16)]
    if tails:
        for place, c in zip(TAILS_PLACES, [c for number in TAILS_PALETTES for c in palette_of(rom, number)]):
            line[10 + place] = c
    zone = ZONE[zone_of(act)]
    images = {name: pictures[zone.__name__, name] if layers and not name.startswith("HeldSonic" if tails else ("TailsTails", "HeldTails")) else {}
              for name, layers in frames_of(act)}
    own = {name: entries for name in images for start, entries in getattr(zone, "OWN_ENTRIES", {}).items() if name.startswith(start)}
    own |= {name: POWER_UP[tails] for name in images if name.startswith(("Shield", "Star_"))}
    line = fill_line(line, [*(image for name, image in images.items() if name not in own), *hud[:len(HUD)]])      # (the rest goes in the colours there are)
    usable = [e for e in range(1, 16) if (line[e] or e >= 10) and not (act == "aerobase" and e in (8, 9))]     # (its flames', which
                                                # change: tools/convert.py's FLAMES)
    entry_of = {c: min(usable, key=lambda e: (distance(c, line[e]), e))
                for image in [*(image for name, image in images.items() if name not in own), *hud] for c in image.values() if c is not None}
    fight, of_boss = [zone.BOSS_COLOURS.get(e, c) for e, c in enumerate(line)], {}
    boss_frames = {name for name, _ in BOSS_COMMON + zone.BOSS_FRAMES} if act == zone.BOSS_ACT else ()
    if zone.BOSS_COLOURS:                       # (9: the body's own black, src/boss.c; Silver Sonic's frames do use it, by a colour of its own)
        of_boss = {c: min((e for e in range(1, 16) if e != 9 or zone.BOSS_COLOURS.get(9)), key=lambda e: (distance(c, fight[e]), e))
                   for name in boss_frames for c in images[name].values() if c is not None}
    frames = []
    for name, image in images.items():
        turns = 1 if name.startswith((*AS_IT_IS, *zone.AS_IT_IS)) else 4 if name.startswith((*ALL_TURNS, *zone.ALL_TURNS)) else 2
        for number, turn in enumerate(ORIENTATIONS):
            kept = 0 if turns == 1 else number & 2 if turns == 2 else number
            if kept != number:
                frames.append(frames[kept - number])
                continue
            tiles, pieces = tiles_of(turn(image), own.get(name) or (of_boss if of_boss and name in boss_frames else entry_of),
                                     name.startswith(getattr(zone, "BY_COLUMN", ())))
            if len(pieces) > 96:
                sys.exit(f"{name}: a frame of {len(pieces) // 2} tiles: src/sprites.c takes 48 at most")
            frames.append((tiles + pieces, len(pieces) // 2))
    hud_entries = bytes(entry_of[c] for c in hud_colours(hud))
    far = sorted(((distance(c, line[e]), f"{c:03X}->{line[e]:03X}") for c, e in entry_of.items()), reverse=True)[:6]
    return line, hud_entries, frames, ", ".join(f"{t} ({d})" for d, t in far if d)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("acts", nargs="+", type=Path)
    parser.add_argument("--rom", default=str(SPA_DECOMP / "rom/sonic.ngc"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--holes", default="{}", help="JSON: a bank before these and the bytes it has already")
    args = parser.parse_args()
    ZONE.update((name, zone_frames(name)) for name in ZONES if name == "neo_south_island"      # (src/boss.c's)
                or any(zone_of(act.name) == name for act in args.acts))
    rom, out, first = Path(args.rom).read_bytes(), args.out, args.first_bank
    named = named_layouts(Path(args.rom).parents[1] / "assets" / "sprites")
    listed = {(ZONE[zone_of(act.name)].__name__, name): layers for act in args.acts for name, layers in frames_of(act.name) if layers}
    pictures = {name: picture(rom, layers, named) for name, layers in listed.items()}
    pictures |= {name: stacked(image) for name, image in pictures.items() if name[1] in ("GameOver", "TimeOver")}
    band = {(x - 7, y - 7): PAUSE_GREY for y in range(8) for x in range(8)}
    hud = ([picture(rom, [layer], named) for layer in HUD] + [band | letter(rom, at) for at in HUD_LETTERS]
           + [picture(rom, [layer], named) for layer in HUD_RED] + [band])
    work = [(act, tails) for act in args.acts for tails in (False, True)]
    with ThreadPoolExecutor(16) as pool:
        made = list(pool.map(lambda one: act_frames(rom, one[0], pictures, hud, one[1]), work))

    # the HUD's tiles, each act's frame table for each player, then the frames, each once however many tables have it
    pixels = hud_pixels(hud)
    sizes = [len(hud_entries) + 4 * len(frames) for _, hud_entries, frames, _ in made]
    tables, room = [], [len(pixels)]
    for size in sizes:
        n = next((n for n, used in enumerate(room) if used + size <= BANK_SIZE), len(room))
        if n == len(room):
            room.append(0)
        tables.append((first + n, 0x8000 + room[n]))
        room[n] += size
    banks, place = [bytearray(used) for used in room], {}       # (the tables' first: the frames go after them)
    holes = {int(bank): used for bank, used in json.loads(args.holes).items()}
    fills = {bank: bytearray() for bank in holes}
    for data in sorted(dict.fromkeys(data for _, _, frames, _ in made for data, _ in frames), key=len, reverse=True):
        bank = next((bank for bank, used in holes.items() if used + len(fills[bank]) + len(data) <= BANK_SIZE), None)
        if bank is not None:
            place[data] = bank, 0x8000 + holes[bank] + len(fills[bank])
            fills[bank] += data
            continue
        n = next((n for n, held in enumerate(banks) if len(held) + len(data) <= BANK_SIZE), len(banks))
        if n == len(banks):
            banks.append(bytearray())
        place[data] = first + n, 0x8000 + len(banks[n])
        banks[n] += data
    banks[0][:len(pixels)] = pixels
    for (bank, at), (_, hud_entries, frames, _) in zip(tables, made):
        table = hud_entries + b"".join(
            bytes((place[data][0],)) + place[data][1].to_bytes(2, "little") + bytes((count,)) for data, count in frames)
        banks[bank - first][at - 0x8000:at - 0x8000 + len(table)] = table
    out.mkdir(parents=True, exist_ok=True)
    for n, data in enumerate(banks, first):
        (out / f"object_sprites_bank{n}.bin").write_bytes(data)
    places = {}
    for (act, tails), (line, _, _, far), at in zip(work, made, tables):
        folder = out / act.name / ("tails" if tails else "")
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "object_palette.bin").write_bytes(b"".join(c.to_bytes(2, "little") for c in line))
        places.setdefault(act.name, []).extend(at)
        print(f"{act.name}{', Tails' if tails else ''}: the farthest colours: {far}")
    last = first + len(banks) - 1
    (out / "objects.json").write_text(json.dumps({"places": places, "last_bank": last, "fills": {bank: data.hex() for bank, data in fills.items() if data}}))
    names = {name: n for n, (name, _) in enumerate(FRAMES + BOSS_COMMON)}
    for zone, module in ZONE.items():
        (out / f"frames_{zone}.h").write_text(
            "/* tools/convert_objects.py: the zone's own frames (tools/frames), after object_sprites.h's */\n#include \"object_sprites.h\"\n"
            + "".join(f"#define FRAME_{name} {n}\n" for n, (name, _) in enumerate(module.FRAMES + module.BOSS_FRAMES, len(names))),
            encoding="utf-8", newline="\n")
    (out / "object_sprites.h").write_text(
        "/* tools/convert_objects.py: the objects' frames and the HUD's tiles (src/sprites.c) */\n"
        "#ifndef OBJECT_SPRITES_H\n#define OBJECT_SPRITES_H\n#include \"acts.h\"\n"
        f"#define HUD_TILES {len(hud)}\n"
        "/* its tiles, the same for all the acts: by tile and row, a byte of pixels for each of its colours */\n"
        f"#define HUD_COLOURS {len(hud_colours(hud))}\n#define HUD_BANK {first}\n#define hud_pixels ((const unsigned char *)0x8000)\n"
        + "".join(f"#define FRAME_{name} {n}\n" for name, n in names.items()) +
        "/* a frame: its bank, its tiles (then its pieces) and their count */\n"
        "typedef struct { unsigned char bank; const unsigned char *tiles; unsigned char count; } ObjectFrame;\n"
        "/* the act's, in OBJECT_DATA_BANK: the entries of the HUD's colours, then the table (frame * 4 + flip / 40h) */\n"
        "#define OBJECT_DATA_BANK act.object_bank\n#define hud_entries ((const unsigned char *)act.object_at)\n"
        f"#define object_frames ((const ObjectFrame *)(act.object_at + {len(hud_colours(hud))}))\n#endif\n", encoding="utf-8", newline="\n")
    print(f"{len(listed)} object frames in {len(args.acts)} acts: banks {first} to {last}, {len(room)} with tables, "
          f"{sum(map(len, fills.values())):,} bytes in the levels' banks")


if __name__ == "__main__":
    main()
