"""Converts spa's PUZZLE ROOM: the 96 parts, the stock and the six boards, the six finished pictures, the room's menu and RESET DATA.

Usage: py -3.10 tools/convert_puzzle.py --out build/game/gen --first-bank N

It reads the screens of build/pictures/puzzle_*.bmp (tools/grab_pictures.py) and, from the cartridge, the places its cursor goes through.

The build screen (src/puzzle.c) has the 18 to 24 colours of the six pictures' parts at once, wherever the player puts them, so its two lines of
colours are laid out by hand (LINE_0, LINE_1): a picture's colours are together, and a part is kept as in the cartridge, 2 bits a pixel, which
says which of the picture's colours it is: 256 bytes a part. The rest (the frame, the tabs) is drawn with what that leaves.
The other screens are Sets of convert_pictures.py.

The banks: the parts first, 64 a bank; then each screen's data (its colours and its rows of the name table, never cut) and its tiles, in as many
runs as they need. puzzle_data.h says where each is, by banks from the first.
"""
import argparse
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
import gg_format  # noqa: E402
from convert import pack  # noqa: E402
from convert_pictures import PICTURES, Set, apart, lines_of  # noqa: E402

BANK, ROWS, COLUMNS, WORLD = 16384, 19, 20, 30          # a screen's cells; the boards' with their tabs at the left
PICTURE_COUNT, PAGES, PART_CELLS = 6, 11, 4
BOARD_AT = (16, 8)                              # a board's first part, in pixels of its screen
CURSORS = {"STOCK": (0x3D5AFE, 28), "BOARD": (0x3D5BB4, 23)}      # Puzzle_CurStock and Puzzle_CurBoard: X, Y, where up, right, down and left go
SPRITE_TILES = 40                               # the held part's and the glove's come before the screens' (HELD_TILES of them the part's)
HELD_TILES = 25

# The build screen's colours. A picture's are by their value in a part's pixels, 0 to 3: its darker line first, the light, the middle and the
# dark. Only the Tornado has the first; in the others it is the letters' edge, which goes to the dark. LINE_1's 8 to 11 are the held part's.
rgb = lambda text: int(text[0], 16) | int(text[1], 16) << 4 | int(text[2], 16) << 8
PARTS = [[rgb(c) for c in line.split()] for line in ("57A 9BF 79C 357", "CA0 FFA ED5 A70", "474 BEB 7A7 474", "A53 FA8 D86 500", "963 FC9 C96 630",
                                                      "85A DAF B8D 527")]
BLUE, YELLOW, GREEN, RED, TORNADO, PURPLE = range(PICTURE_COUNT)
BLOCKS = [(0, 0), (0, 4), (0, 8), (0, 12), (1, 4), (1, 0)]       # each picture's line and its first entry there
BLACK, WHITE, SKIN, DARK_1 = 12, 13, 14, 15     # LINE_1's own
BASE, LIGHT, DARK, EMPTY = 0, 4, 8, 12          # LINE_0's between the pictures' colours: the frame's
STOCK_FRAME = {rgb("CB9"): BASE, rgb("FEC"): LIGHT, rgb("986"): DARK, rgb("777"): DARK}
STOCK_COLOURS = [rgb(c) for c in "CB9 FEC 986 A69".split()]             # BASE, LIGHT, DARK, EMPTY: here, the purple tabs'
# the stock's tabs: spa's colours (the main one, its light edge and its dark one) and the entries of LINE_0 they are shown with
STOCK_TABS = {"69B 9CE 368": (2, 1, 3), "5B8 8EB 285": (10, 9, 11), "CB6 EE9 983": (6, 5, 7), "C95 FC8 962": (7, 6, 15),
              "C67 F9A 934": (14, 13, 15), "A69 D9C 736": (EMPTY, LIGHT, 15)}
BOARD_TABS = ("00E 06F 00B", "FD0 FF8 D80", "094 5B4 062", "F00 F76 A00", "F90 FB0 E60", "A0A D4C 606")     # the boards', by picture


def screen(name):
    return lines_of(PICTURES / f"puzzle_{name}.bmp")


def cells_of(image, columns=COLUMNS, rows=ROWS):
    return [tuple(image[r * 8 + y][c * 8 + x] for y in range(8) for x in range(8)) for r in range(rows) for c in range(columns)]


def words(values):
    return b"".join(value.to_bytes(2, "little") for value in values)


class Banks:
    """The banks' bytes, one after another"""

    def __init__(self):
        self.data = [b""]

    def add(self, data):
        """data whole in one bank: (the bank, its place)"""
        if len(self.data[-1]) + len(data) > BANK:
            self.data.append(b"")
        self.data[-1] += data
        return len(self.data) - 1, 0x8000 + len(self.data[-1]) - len(data)

    def tiles(self, keys):
        """tiles in runs (bank, place, how many): 8 are what the screen is sent at a time"""
        left, runs = [bytes(gg_format.encode_tile(list(key))) for key in keys], []
        while left:
            count = (BANK - len(self.data[-1])) // 256 * 8
            if not count:
                self.data.append(b"")
                continue
            runs.append((*self.add(b"".join(left[:count])), len(left[:count])))
            left = left[count:]
        return runs


class Drawn:
    """The build screen's tiles, with its fixed colours: a cell's colours are given an entry of each line, or None"""

    def __init__(self, colours):
        self.tiles, self.colours = {}, colours      # (the two lines' own colours, by entry: what is in neither line goes to the nearest)

    def entry(self, cell, entries):
        """the name table's entry; entries: colour: (LINE_0's, LINE_1's)"""
        ways = []
        for line in (0, 1):
            to, far = {}, 0
            for colour, pixels in Counter(cell).items():
                to[colour] = entries[colour][line]
                if to[colour] is None:
                    to[colour] = min((n for n, c in enumerate(self.colours[line]) if c is not None), key=lambda n: (apart(colour, self.colours[line][n]), n))
                    far += pixels * (1 + apart(colour, self.colours[line][to[colour]]))
            ways.append((far, line, to))
        _, line, to = min(ways, key=lambda way: way[:2])
        key, h, v = gg_format.canonical([to[c] for c in cell])
        return SPRITE_TILES + self.tiles.setdefault(key, len(self.tiles)) | h << 9 | v << 10 | line << 11


def build_lines():
    """LINE_0 and LINE_1, the frame's and the held part's entries as they are not known (None)"""
    lines = [[None] * 16, [None] * 16]
    for colours, (line, first) in zip(PARTS, BLOCKS):
        for value in range(1, 4) if (line, first) != BLOCKS[TORNADO] else range(4):
            lines[line][first + value] = colours[value]
    lines[1][BLACK], lines[1][WHITE], lines[1][SKIN] = rgb("000"), rgb("FFF"), rgb("FDB")
    return lines


def with_frame(lines, frame):
    """the 64 bytes of both lines with a frame's colours (base, light, dark, empty)"""
    first, second = list(lines[0]), list(lines[1])
    for entry, colour in zip((BASE, LIGHT, DARK, EMPTY), frame):
        first[entry] = colour
    second[0], second[DARK_1] = frame[0], frame[2]
    return [first, second]


def packed_parts():
    """the 96 parts' 256 bytes: 16 tiles by rows, each of its 8 rows the two bits' bytes"""
    out = b""
    for picture in range(PICTURE_COUNT):
        image, value = screen(f"parts_{picture}"), {}
        for n, colour in enumerate(PARTS[picture]):
            value[colour] = n
        if picture != TORNADO:
            value[PARTS[picture][0]] = 3
        for colour in {c for row in image[BOARD_AT[1]:BOARD_AT[1] + 128] for c in row[BOARD_AT[0]:BOARD_AT[0] + 128]} - set(value):
            value[colour] = min((1, 2, 3), key=lambda n: apart(colour, PARTS[picture][n]))      # (2 pixels of spa's third picture)
        for part in range(16):
            left, top = BOARD_AT[0] + part % 4 * 32, BOARD_AT[1] + part // 4 * 32
            for cell in range(16):
                for y in range(8):
                    row = [value[image[top + cell // 4 * 8 + y][left + cell % 4 * 8 + x]] for x in range(8)]
                    out += bytes(sum((v >> bit & 1) << 7 - x for x, v in enumerate(row)) for bit in (0, 1))
    assert len(out) == 96 * 256
    return out


def glove():
    """the glove's sprites (X and Y from the cursor's place, tile) and their tiles"""
    on, off, (left, top) = screen("glove"), screen("stock_0"), (48 - 4, 40 + 3)
    entry = {rgb("000"): BLACK, rgb("FFF"): WHITE, rgb("FDB"): SKIN}
    pieces, tiles = [], []
    for y in range(top, top + 32, 8):
        for x in range(left, left + 24, 8):
            key = tuple(entry[on[y + j][x + i]] if on[y + j][x + i] != off[y + j][x + i] else 0 for j in range(8) for i in range(8))
            if any(key):
                pieces.append((x - 48, y - 40, HELD_TILES + len(tiles)))
                tiles.append(key)
    assert HELD_TILES + len(tiles) <= SPRITE_TILES
    return pieces, tiles


def stock(banks, lines):
    """the stock's: both lines, its first page's cells, then each page's tabs (4 columns, by rows)"""
    entries, shown = {colour: (entry, None) for colour, entry in STOCK_FRAME.items()}, with_frame(lines, STOCK_COLOURS)
    for colours, places in STOCK_TABS.items():
        entries |= {rgb(colour): (entry, None) for colour, entry in zip(colours.split(), places)}
    drawn = Drawn(shown)
    pages = [[drawn.entry(cell, entries) for cell in cells_of(screen(f"stock_{page}"))] for page in range(PAGES)]
    tabs = [[page[r * COLUMNS + c] for r in range(ROWS) for c in range(4)] for page in pages]
    assert all(page[r * COLUMNS + c] == pages[0][r * COLUMNS + c] for page in pages for r in range(ROWS) for c in range(4, COLUMNS))
    data = words(c or 0 for line in shown for c in line) + words(pages[0]) + b"".join(map(words, tabs))
    return banks.add(data), banks.tiles(drawn.tiles)


def boards(banks, lines):
    """the boards': both lines, each board's 4 colours of the frame, the cells of the tabs and a board (WORLD a row), each board's tabs
    (5 columns from the 5th), the arrow to the right and the one to the left (2 columns, 3 rows), a picture not finished yet"""
    frames, worlds, arrows, blanks = [], [], [], []
    drawn = None
    for board in range(PICTURE_COUNT):
        at, tabs = screen(f"board_{board}"), screen(f"tabs_{board}")
        empty, base, dark, dots, light = (colour for colour, _ in Counter(c for row in at for c in row).most_common(5))
        frames.append((base, light, dark, empty))
        drawn = drawn or Drawn(with_frame(lines, frames[0]))
        entries = {base: (BASE, 0), light: (LIGHT, None), dark: (DARK, DARK_1), empty: (EMPTY, None), dots: (DARK, DARK_1), rgb("777"): (DARK, DARK_1)}
        for picture, colours in enumerate(BOARD_TABS):
            line, first = BLOCKS[picture]
            values = (3, 2, 3) if picture == board else (2, 1, 3)       # the one that is open, darker
            for colour, value in zip(colours.split(), values):
                entries[rgb(colour)] = (first + value, None) if not line else (None, first + value)
        world = [tab[:80] + row for tab, row in zip(tabs, at)]
        worlds.append([drawn.entry(cell, entries) for cell in cells_of(world, WORLD)])
        blanks.append([drawn.entry(cell, entries) for cell in cells_of(screen(f"none_{board}"))])
        if not board:
            right = [row[80:96] for row in screen("arrow")[64:88]]
            arrows = [drawn.entry(cell, entries) for cell in cells_of(right, 2, 3)]
    tab_cells = [r * WORLD + c for r in range(ROWS) for c in range(5, 10)]
    assert all(world[n] == worlds[0][n] for world in worlds for n in range(ROWS * WORLD) if n not in tab_cells), "the boards' frames are not the same"
    assert all(blank == blanks[0] for blank in blanks)
    arrows += [worlds[0][r * WORLD + c] for r in range(8, 11) for c in (10, 11)]
    data = (words(c or 0 for line in drawn.colours for c in line) + b"".join(map(words, frames)) + words(worlds[0])
            + b"".join(words(world[n] for n in tab_cells) for world in worlds) + words(arrows) + words(blanks[0]))
    return banks.add(data), banks.tiles(drawn.tiles)


def fewer_colours(image):
    """the image with the colours that two lines cannot hold in the nearest of the others, the ones seen least first"""
    while not pack({frozenset(cell) - {back_of(image)} for cell in cells_of(image)}, ()):
        seen = Counter(c for row in image for c in row)
        least = min(seen, key=lambda c: (seen[c], c))
        to = min((c for c in seen if c != least), key=lambda c: (apart(c, least), c))
        image = [[to if c == least else c for c in row] for row in image]
    return image


def back_of(image):
    return Counter(c for row in image for c in row).most_common(1)[0][0]


def pictures(banks, name, images):
    """screens that share their colours and tiles: both lines and each one's cells; and the Set"""
    cells = [cells_of(image) for image in images]
    made = Set(name, [cell for some in cells for cell in some])
    maps = b"".join(made.entries(some) for some in cells)
    return banks.add(made.palette() + maps), banks.tiles(made.tiles), made


def room(banks):
    """the room's menu: and for each of its three lines the entries of its colour (FFh: no other) and the colour it is lit with"""
    dim, lit = screen("room"), [screen(f"room_{n}") for n in range(3)]
    found = []
    for image in lit:
        changes = Counter((a, b) for row, other in zip(dim, image) for a, b in zip(row, other) if a != b)
        found.append(changes.most_common(1)[0][0])
    place, tiles, made = pictures(banks, "puzzle room", [dim])
    places = [([line * 16 + entry for line, keys in enumerate(made.keys) for entry, key in enumerate(keys) if key == colour] + [0xFF, 0xFF])[:2]
              for colour, _ in found]
    assert not any(place[0] == 0xFF for place in places)
    return (place, tiles), ", ".join("{{ {{ {}, {} }}, 0x{:03X}, 0x{:03X} }}".format(*place, *colours) for place, colours in zip(places, found))


def cursor(rom, at, count):
    base, out = at - 0x200000, []
    for n in range(count):
        entry = base + int.from_bytes(rom[base + n * 2:base + n * 2 + 2], "little")
        out.append("{{ {}, {}, {{ {} }} }}".format(rom[entry], rom[entry + 1], ", ".join(map(str, rom[entry + 2:entry + 6]))))
    return ", ".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    rom = (SPA_DECOMP / "rom" / "sonic.ngc").read_bytes()
    banks, lines, parts = Banks(), build_lines(), packed_parts()
    for at in range(0, len(parts), BANK):
        banks.add(parts[at:at + BANK])
    pieces, tiles = glove()
    screens = {"GLOVE": ((0, 0), banks.tiles(tiles)), "STOCK": stock(banks, lines), "BOARD": boards(banks, lines)}
    for picture in range(PICTURE_COUNT):
        screens[f"VIEW_{picture}"] = pictures(banks, f"puzzle view {picture}", [fewer_colours(screen(f"view_{picture}"))])[:2]
    screens["ROOM"], lit = room(banks)
    screens["RESET"] = pictures(banks, "reset data", [screen(f"reset_{name}") for name in ("no", "yes", "done")])[:2]
    runs, said = [], []
    for name, (place, some) in screens.items():
        said.append("{{ {}, 0x{:04X}, {}, {} }}".format(*place, len(runs), len(some)))
        runs += some
    defines = {"PUZZLE_SCREENS": ", ".join(said), "PUZZLE_RUNS": ", ".join("{{ {}, 0x{:04X}, {} }}".format(*run) for run in runs),
               "PUZZLE_GLOVE": ", ".join("{{ {}, {}, {} }}".format(*piece) for piece in pieces),
               "PUZZLE_ROOM_LIT": lit, "PUZZLE_FRAME_TILES": SPRITE_TILES,
               **{f"PUZZLE_{name}_CURSOR": cursor(rom, at, count) for name, (at, count) in CURSORS.items()},
               "PUZZLE_LAST_BANK": args.first_bank + len(banks.data) - 1}
    args.out.mkdir(parents=True, exist_ok=True)
    for n, data in enumerate(banks.data):
        (args.out / f"puzzle_bank{args.first_bank + n}.c").write_text(
            f"/* tools/convert_puzzle.py */\nconst unsigned char puzzle_bank{args.first_bank + n}[{len(data)}] = {{\n"
            + ",\n".join(", ".join(map(str, data[i:i + 24])) for i in range(0, len(data), 24)) + "\n};\n", encoding="utf-8")
    (args.out / "puzzle_data.h").write_text("/* tools/convert_puzzle.py */\n" + "".join(f"#define {name} {value}\n" for name, value in defines.items()),
                                            encoding="utf-8")
    (args.out / "puzzle_data.c").write_text(f"/* tools/convert_puzzle.py */\nconst unsigned char puzzle_first_bank = {args.first_bank};\n", encoding="utf-8")
    for name, (_, some) in screens.items():
        print(f"puzzle, {name.lower()}: {sum(count for *_, count in some)} tiles")
    print(f"puzzle: {sum(map(len, banks.data))} bytes in {len(banks.data)} banks")


if __name__ == "__main__":
    main()
