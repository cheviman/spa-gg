"""Converts whole screens of spa (the SEGA logo, the opening's ring, the title and its menu, the options, the acts' cards, the
ZONE SELECT and the SOUND TEST) and the ChevimanPorts splash into Game Gear pictures, a bank a set; the last two go where the others'
banks have room (in_the_rest).

Usage: py tools/convert_pictures.py ACT ... --out build/game/gen --first-bank N

The screens are ngpref's of the Pocket's game (build/pictures, 160x152: tools/grab_pictures.py), their middle
144 lines shown, as the act's. A set's pictures share two lines of colours (convert.py's pack) and their tiles, each kept once with
its flips. The title's PRESS "A" BUTTON is PRESS 1 here, from its own letters, and its menu's GO TO ROOM is OPTIONS
(assets/gg_edits.txt), which opens GAME OPTION: the rooms are not in the port, nor the console's AUTO POWER OFF; PLAY AS
and LEVEL SELECT, with its screen, are the port's. SOUND TEST is always there: spa opens it with the puzzles.

A set's bank: its tiles' count and where they are (2 bytes each), the 2 lines (64 bytes), its first picture's 20x18 name table entries
(720 bytes), its strips (parts of other pictures, whole rows), what the set adds, the tiles. pictures_data.h says where each is.
The ring's set has a second bank, its steps (ring_steps). pictures_data.c has picture_first_bank; the sets' order is
src/pictures.c's.
"""
import argparse
import re
import sys
from collections import Counter
from itertools import product
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
import gg_format  # noqa: E402
from convert import pack  # noqa: E402
from convert_objects import named_layouts, palette_of, picture  # noqa: E402
from convert_player import pieces_of, tile_pixels  # noqa: E402
from grab_pictures import FADE_FRAMES, RING_FRAMES  # noqa: E402

HERE = Path(__file__).resolve().parents[1]
PICTURES = HERE / "build" / "pictures"
FONT = SPA_DECOMP / "assets/tiles/fonts/Font_Tiles.png"     # the options' letters, a tile each, by their ASCII codes
SPLASH = HERE / "assets" / "chevimanports.png"     # 160x144, tools/make_splash.py's
TOP, TITLE_TOP, WIDTH, HEIGHT = 4, 7, 160, 144     # (the title from 3 lines lower: its last text is on the last lines)
PRESS_ROWS = range(126 - TITLE_TOP, 140 - TITLE_TOP)     # the lines PRESS "A" BUTTON is in
PRESS_WIDTH = 56                                # PRESS is in the first 56 pixels
ONE = ("..3331..", ".33331..", "333331..", "113331..", "..3331..", "..3331..", "..3331..", "..1111..")   # gg_edits.txt's 1
OPTIONS_TILES = ("1E37", "1E38", "1E39", "1E3A", "1E3B", "1E23", "1E25")     # gg_edits.txt's OPTIONS
MENU_ROWS = range(120 - TITLE_TOP, 142 - TITLE_TOP)      # spa's menu's lines; under them, the title's copyright
PUZZLE = ("3333331.33313331333333313333333133310000333333310", "3331333133313331111133311111333133310000333111110",
          "3331333133313331000333110003331133310000333333100", "3333331133313331003331100033311033310000333111100",
          "3331111033313331033311000333110033310000333100000", "3331000033313331333110003331100033310000333100000",
          "3331000013333311333333313333333133333310333333310", "1111000001111110111111111111111111111110111111110")   # in the menu's letters
MENU_X, LINE_ROWS = 48, 8                       # where the menu's lines begin, and the rows of one with its shadow
SAVED_LINES = {"START": 116 - TITLE_TOP, "CONTINUE": 126 - TITLE_TOP}      # menu_saved_0's
MENUS = ((("START", 113), ("PUZZLE", 123), ("OPTIONS", 133)),
         (("START", 109), ("CONTINUE", 118), ("PUZZLE", 127), ("OPTIONS", 136)))      # the port's two: with no save and with one
UNSIGNED = 9                                    # the last of FADE_FRAMES with no copyright
HAND_ROWS, TEXT_ROWS = (1, 7), (13, 5)          # the strips' first row and rows (src/pictures.c)
OPTION_ROWS = (3, 5, 7, 9, 11, 13, 15)
VRAM_TILES = 448
CELLS_AT = 0x3800                               # the name table; the picture is at column 6, row 3
VBLANK_BYTES = 560                              # what a step of the ring sends in a VBLANK at most (otir, 21 cycles a byte, and
CHUNK_BYTES = 14                                # each chunk's start, as these many bytes)
BLACK = 0


def lines_of(path):
    image = Image.open(path).convert("RGB")
    data = image.tobytes()
    assert image.width == WIDTH
    return [[data[i] // 17 | (data[i + 1] // 17) << 4 | (data[i + 2] // 17) << 8 for i in range(y * 480, y * 480 + 480, 3)]
            for y in range(image.height)]


def colours_of(path, top=TOP):
    return lines_of(path)[top:top + HEIGHT]


def text_colours(clean, texted, spots):
    white = Counter(texted[y][x] for x, y in spots).most_common(1)[0][0]
    return white, Counter(texted[y][x] for x, y in spots if texted[y][x] != white).most_common(1)[0][0]


def press_one(clean, pressed):
    """clean with PRESS 1: pressed's PRESS moved to the middle, and the 1 beside it"""
    out = [list(row) for row in clean]
    letters = [(x, y) for y in PRESS_ROWS for x in range(PRESS_WIDTH) if pressed[y][x] != clean[y][x]]
    left, right = min(x for x, _ in letters), max(x for x, _ in letters)
    bottom = max(y for _, y in letters)
    white, dark = text_colours(clean, pressed, letters)
    wide = right - left + 1
    to = (WIDTH - wide - 12) // 2
    for x, y in letters:
        out[y][x - left + to] = pressed[y][x]
    for j, row in enumerate(ONE):
        for i, c in enumerate(row):
            if c != ".":
                out[bottom - len(ONE) + 1 + j][to + wide + 5 + i] = white if c == "3" else dark
    return out


def menu_words(clean, saved):
    """each line of the title's menu, as LINE_ROWS texts of 3 (white), 1 (its shadow) and others (none): START and CONTINUE are saved's
    (menu_saved_0), OPTIONS assets/gg_edits.txt's; and their two colours"""
    text = (HERE / "assets" / "gg_edits.txt").read_text(encoding="utf-8")
    tiles = {name: rows.split() for name, rows in re.findall(r"^\[tile (\w+)\]\n((?:[.123]{8}\n){8})", text, re.M)}
    spots = [(x, y) for top in SAVED_LINES.values() for y in range(top, top + LINE_ROWS) for x in range(MENU_X, WIDTH - 32)
             if saved[y][x] != clean[y][x]]
    white, dark = text_colours(clean, saved, spots)
    words = {name: [""] * LINE_ROWS for name in SAVED_LINES}
    for name, top in SAVED_LINES.items():
        words[name] = ["".join("." if (x, y) not in spots else "3" if saved[y][x] == white else "1" for x in range(MENU_X, WIDTH - 32))
                       for y in range(top, top + LINE_ROWS)]
    words["OPTIONS"] = ["".join(tiles[tile][j] for tile in OPTIONS_TILES) for j in range(LINE_ROWS)]
    words["PUZZLE"] = PUZZLE
    return words, white, dark


def menu_of(clean, lines, words, white, dark):
    """clean with one of MENUS"""
    out = [list(row) for row in clean]
    for name, top in lines:
        for j, row in enumerate(words[name]):
            for i, c in enumerate(row):
                if c in "13":
                    out[top + j][MENU_X + i] = white if c == "3" else dark
    return out


def menu_arrow(made, clean, saved):
    """the menu's arrow, as sprites' tiles (8 wide, ARROW_TILES high) of made's second line"""
    left, top = MENU_X - 8, 115 - TITLE_TOP
    colours = {saved[y][x] for y in range(top, top + 9) for x in range(left, MENU_X) if saved[y][x] != clean[y][x]}
    line = {c: i for i, c in enumerate(made.keys[1]) if i and c is not None}
    near = {c: line[min(line, key=lambda h: (apart(c, h), h))] for c in colours}
    return [tuple(near[saved[y][x]] if y < top + 9 and saved[y][x] != clean[y][x] else 0 for y in range(at, at + 8) for x in range(left, MENU_X))
            for at in (top, top + 8)]


def cells_of(screen, row=0, rows=18):
    return [tuple(screen[y + j][x + i] for j in range(8) for i in range(8))
            for y in range(row * 8, (row + rows) * 8, 8) for x in range(0, WIDTH, 8)]


def apart(a, b):
    return sum((3, 6, 1)[n] * ((a >> n * 4 & 15) - (b >> n * 4 & 15)) ** 2 for n in range(3))


class Set:
    """The colours and the tiles of a set's cells; entry() numbers a cell's tile."""

    first = 0                                   # its first tile's number

    def __init__(self, name, cells, back=None, menu=()):
        self.name = name
        self.back = Counter(c for cell in cells for c in cell).most_common(1)[0][0] if back is None else back     # in both lines' entry 0
        lines = pack({frozenset(cell) - {self.back} for cell in cells}, ())
        if not lines:
            sys.exit(f"{name}: its colours do not fit two lines")
        self.near, self.changed = {}, 0
        self.fit_menu(sorted(set(menu)), lines)
        self.number(lines)

    @classmethod
    def of(cls, name, cells, lines, first=0):
        """a set of these lines of colours (after black): what is in neither line shows in the nearest colour of the line that changes it least"""
        made = cls.__new__(cls)
        made.name, made.back, made.first, made.near, made.changed = name, BLACK, first, {}, 0
        for cell in set(cells):
            fits = []
            for line in lines:
                to = {c: min([BLACK, *line], key=lambda h: (apart(c, h), h)) for c in set(cell)}
                fits.append((sum(apart(c, to[c]) for c in cell), tuple(to[c] for c in cell)))
            made.near[cell] = min(fits)[1]
        made.number(lines)
        return made

    def number(self, lines):
        self.index = [{c: i + 1 for i, c in enumerate(line)} | {self.back: 0} for line in lines]
        self.keys = [([self.back] + line + [None] * 15)[:16] for line in lines]
        self.tiles = {}
        self.known = {}

    def fit_menu(self, cells, lines):
        """the menu's cells, packed after the others: the entries left take the colours that help them most, and what still is
        in neither line shows in the nearest colour of the line that changes it least"""
        def nearest(cell, line):
            has = {self.back, *line}
            to = {c: c if c in has else min(has, key=lambda h: (apart(c, h), h)) for c in set(cell)}
            return sum(apart(c, to[c]) for c in cell), tuple(to[c] for c in cell)
        while cells:
            fits = [min(nearest(cell, line) for line in lines) for cell in cells]
            options = [(sum(min(fit[0], nearest(cell, line + [c])[0]) for cell, fit in zip(cells, fits)), n, c)
                       for n, line in enumerate(lines) if len(line) < 15 for c in {c for cell in cells for c in cell} - {self.back, *line}]
            if not options or min(options)[0] >= sum(fit[0] for fit in fits):
                break
            _, n, c = min(options)
            lines[n].append(c)
        for cell in cells:
            self.near[cell] = min(nearest(cell, line) for line in lines)[1]
            self.changed += sum(a != b for a, b in zip(cell, self.near[cell]))

    def turned(self, cell):
        """(the tile, the entry's bits but its number)"""
        if cell not in self.known:
            cell_was, cell = cell, self.near.get(cell, cell)
            line = 0 if all(c in self.index[0] for c in cell) else 1
            key, h, v = gg_format.canonical([self.index[line][c] for c in cell])
            self.known[cell_was] = key, h << 9 | v << 10 | line << 11
            cell = cell_was
        return self.known[cell]

    def entries(self, cells):
        out = b""
        for cell in cells:
            key, bits = self.turned(cell)
            out += (self.first + self.tiles.setdefault(key, len(self.tiles)) | bits).to_bytes(2, "little")
        return out

    def palette(self, colour=lambda key: key):
        return b"".join((0 if key is None else colour(key) & 0xFFF).to_bytes(2, "little") for line in self.keys for key in line)

    def bank(self, maps, palette=None, at=0):
        if self.first + len(self.tiles) > VRAM_TILES:
            sys.exit(f"{self.name}: {len(self.tiles)} tiles, past VRAM's {VRAM_TILES}")
        head = len(self.tiles).to_bytes(2, "little") + (0x8000 + at + 68 + len(maps)).to_bytes(2, "little")
        out = head + (palette or self.palette()) + maps + b"".join(bytes(gg_format.encode_tile(list(key))) for key in self.tiles)
        return checked(self.name, out), f"{self.name}: {len(self.tiles)} tiles, {len(out)} bytes"


def checked(name, data):
    if len(data) > 16384:
        sys.exit(f"{name}: {len(data)} bytes, past a bank")
    return data


def one_picture(name, path, top):
    cells = cells_of(colours_of(path, top))
    made = Set(name, cells)
    return [made.bank(made.entries(cells))], {}


# CONTINUE's screen (continue.c's ContSel). It is 4 lines lower in the name table than on the screen, for spa's cells to be the Game Gear's
ZONE_ROWS, ZONE_BOX = 19, (1, 4, 9, 14)         # the zone's picture: its first column and row, columns and rows
ZONE_ACTS = {"ZONE_ACT1": (12, 4, 8, 2), "ZONE_ACT2": (12, 6, 8, 3), "ZONE_CURSOR": (10, 4, 2, 5)}
ZONE_REDS = [0x004, 0x006, 0x008, 0x00A, 0x00C, 0x00F]                  # the 13 of the chequer
ZONE_LINE = [0x5FF, 0x0BF, 0xF00, 0xFF6, 0xFFF, *ZONE_REDS]             # what all of them have, in line 0
ZONE_ORDER = (0, 2, 4, 6, 8, 9, 10, 12, 13)     # the acts whose picture there is


def part_of(cells, place):
    column, row, columns, rows = place
    return [cells[(row + j) * 20 + column + i] for j in range(rows) for i in range(columns)]


def fit_lines(cells, lines):
    """two lines of colours for cells, from the entries lines has already: the ones that help most, then changed while it gets better;
    and how far off that leaves them"""
    counts = [Counter(cell) for cell in sorted(set(cells))]
    colours = sorted({c for one in counts for c in one})
    fixed, lines = [len(line) for line in lines], [list(line) for line in lines]

    def cost(line):
        off = {c: min(apart(c, h) for h in (BLACK, *line)) for c in colours}
        return [sum(off[c] * n for c, n in one.items()) for one in counts]

    def best(options):
        """the cheapest of (the line, it changed)"""
        now = [cost(line) for line in lines]
        return min(((sum(map(min, cost(line), now[1 - n])), n, line) for n, line in options), default=(total, 0, []))
    total = sum(map(min, *map(cost, lines)))
    for more in (lambda n: [lines[n] + [c] for c in colours if len(lines[n]) < 15],
                 lambda n: [lines[n][:i] + [c] + lines[n][i + 1:] for i in range(fixed[n], len(lines[n])) for c in colours]):
        while total:
            now, n, line = best((n, line) for n in (0, 1) for line in more(n))
            if now >= total:
                break
            total, lines[n] = now, line
    return lines, total


def zones():
    """ZONE SELECT: what all the zones have (the picture without the zone's and the acts' lines; ACT SELECT's 3 rows; each act's line
    dark, lit and not there; the cursor's columns with none, then at act 1 and at act 2 in its 2 colours), and for each zone its
    picture's cells and tiles, after those, with its two lines of colours"""
    seen = {name: cells_of(lines_of(PICTURES / f"zone_{name}.bmp"), 0, ZONE_ROWS)
            for name in (*ZONE_ORDER, "only", 1, *(f"{n}_dim" for n in (0, 1, 2)))}
    bare = list(seen[8])
    column, row, columns, rows = ZONE_BOX
    inside = {(row + j) * 20 + column + i for j in range(rows) for i in range(columns)}
    acts = {(y + j) * 20 + x + i for x, y, w, h in ZONE_ACTS.values() for j in range(h) for i in range(w)}
    for name in ZONE_ORDER:
        if any(a != b for n, (a, b) in enumerate(zip(seen[name], bare)) if n not in inside and n not in acts):
            sys.exit(f"zones: {name} has something else out of its picture")
    for n in inside:
        bare[n] = (BLACK,) * 64
    line = lambda name, *sources: [part_of(seen[source], ZONE_ACTS[name]) for source in sources]
    strips = [("ZONE_ONLY", seen["only"][:60]), ("ZONE_ACT1", sum(line("ZONE_ACT1", "0_dim", 0, 8), [])),
              ("ZONE_ACT2", sum(line("ZONE_ACT2", "1_dim", 1, 8), [])),
              ("ZONE_CURSOR", sum(line("ZONE_CURSOR", 8, "0_dim", 0, "1_dim", 1), []))]
    cells = bare + [cell for _, strip in strips for cell in strip]
    made = Set.of("zones", cells, [ZONE_LINE, []])
    out, where, maps = [], {}, b""
    for name, strip in [("", bare), *strips]:
        if name:
            where[name] = len(maps) // 2
        maps += made.entries(strip)
    out.append((made, maps))
    for name in ZONE_ORDER:
        box = part_of(seen[name], ZONE_BOX)
        lines, off = fit_lines(box, [ZONE_LINE, []])
        zone = Set.of(f"zone_{name}", box, lines, len(made.tiles))
        out.append((zone, zone.entries(box)))
        print(f"zone_{name}: {len({c for cell in box for c in cell})} colours, {off / len(box) / 64:.2f} off a pixel")
    return out, where


# SOUND TEST (sound_test.c's SndTest): 4 lines of nothing over the buttons and one under them are left out, for the rest to fit
SOUND_OUT = (117, 118, 119, 120, 139)
SOUND_UP = 4                                    # what the hand goes up with them
SOUND_GREEN = 0x0B0                             # entry 0 of both lines: orange while a song plays
SOUND_TITLE = (5, 1, 8, 2)
SOUND_BUTTONS = [(1, 15, 3, 3), (4, 15, 4, 3), (8, 15, 4, 3), (12, 15, 3, 3), (15, 14, 4, 4)]
SOUND_ORANGE, SOUND_HOT, SOUND_PRESSED = 0x0AF, {0x00C: 0x08F}, {0x999: 0x555, 0xDDD: 0x000, 0x555: 0x999}
SOUND_NEAR = {0x777: 0x666, 0x69E: 0x36A}
SOUND_HAND = ((0x3462, 0xC7),)


def sound_test():
    """SOUND TEST: the picture without its hand, then strips: the 33 titles, Sonic's other 2 poses and this one where they are not the
    same, each button lit and pressed; the hand's pieces and its tiles (sprites)"""
    def seen(name):
        rows = [[{SOUND_ORANGE: SOUND_GREEN}.get(c, SOUND_NEAR.get(c, c)) for c in row] for row in lines_of(PICTURES / f"{name}.bmp")]
        return [row for y, row in enumerate(rows) if y not in SOUND_OUT][:HEIGHT]
    play, other = seen("sound_play"), seen("sound_rew")
    for y in range(124, HEIGHT):                # (the hand is at PLAY)
        play[y][70:100] = other[y][70:100]
    base = cells_of(play)
    titles = [part_of(cells_of(seen(f"sound_title_{n}")), SOUND_TITLE) for n in range(33)]
    poses = [cells_of(seen(f"sound_pose_{n}"))[:14 * 20] for n in range(3)]
    changed = [(n % 20, n // 20) for n in range(14 * 20) if len({pose[n] for pose in poses}) > 1]
    left, top = min(x for x, _ in changed), min(y for _, y in changed)
    pose_place = left, top, max(x for x, _ in changed) - left + 1, max(y for _, y in changed) - top + 1
    if part_of(poses[0], pose_place) != part_of(base, pose_place):
        sys.exit("sound test: Sonic's first pose is not the picture's")
    turned = lambda cells, to: [tuple(to.get(c, c) for c in cell) for cell in cells]
    buttons = [part_of(base, place) for place in SOUND_BUTTONS]
    parts = [base, *titles, *(part_of(pose, pose_place) for pose in poses)]
    for button in buttons:
        parts += [button, turned(button, SOUND_HOT), turned(button, SOUND_PRESSED)]
    rom = (SPA_DECOMP / "rom/sonic.ngc").read_bytes()
    hand = {at: SOUND_NEAR.get(c, c) for at, c in pose_picture(rom, SOUND_HAND).items()}
    his = tuple((sorted(set(hand.values())) * 64)[:64])
    made = Set("sound test", [cell for part in parts for cell in part] + [his], SOUND_GREEN)
    if not all(c in made.index[1] for c in his):
        made.index.reverse()
        made.keys.reverse()
    maps, where = b"", {}
    for name, some in (("", parts[:1]), ("SOUND_TITLES", parts[1:34]), ("SOUND_POSES", parts[34:37]), ("SOUND_BUTTONS", parts[37:])):
        if name:
            where[name] = len(maps) // 2
        maps += b"".join(made.entries(part) for part in some)
    where["SOUND_POSE"] = "{{ {}, {}, {}, {} }}".format(*pose_place)
    where["SOUND_BUTTON_PLACES"] = ", ".join("{{ {}, {}, {}, {} }}".format(*place) for place in SOUND_BUTTONS)
    x0, y0 = min(x for x, _ in hand), min(y for _, y in hand)
    pieces = sorted({((x - x0) // 8, (y - y0) // 8) for x, y in hand}, key=lambda at: (at[1], at[0]))
    where["SOUND_HAND"], where["SOUND_HAND_COUNT"] = len(maps), len(pieces)
    maps += b"".join(bytes((x0 + x * 8 & 255, y0 + y * 8 - SOUND_UP & 255)) for x, y in pieces)
    maps += b"".join(bytes(gg_format.encode_tile([made.index[1][hand[at]] if (at := (x0 + x * 8 + i, y0 + y * 8 + j)) in hand else 0
                                                  for j in range(8) for i in range(8)])) for x, y in pieces)
    return made, maps, where


# the cards' sprites: Sonic standing, raising his hand and with it up, then ACT 1 and ACT 2 (the number's place from the word's:
# title_cards.txt's scripts); his place and the word's when they are in (TitleCard_Slide, TCardAct_In)
CARD_SONIC, CARD_ACT = (0x14, 0x60), (0x38, 0x62)
CARD_IMAGES = ((("title_cards_f0", 0x4E, 0, 0),), (("TitleCard_f0", 0x4E, 0, 0),), (("TitleCard_f1", 0x4E, 0, 0),),
               (("TCardAct_f0", 0x4F, 0, 0), ("TCard_f0", 0x4D, 18, 4)), (("TCardAct_f0", 0x4F, 0, 0), ("TCard_f2", 0x4D, 20, 4)))


def card_images():
    rom, named = (SPA_DECOMP / "rom/sonic.ngc").read_bytes(), named_layouts(str(SPA_DECOMP / "assets/sprites"))
    out = []
    for layers in CARD_IMAGES:
        image = {}
        for name, colours, dx, dy in reversed(layers):
            image |= {(x + dx, y + dy): c for (x, y), c in picture(rom, [(name, colours)], named).items()}
        out.append(image)
    return out


def cuts_of(image):
    """image cut in sprites for each of the 8 heights its rows of tiles can be at; in a row each is at the leftmost pixel left"""
    out = []
    for dy in range(8):
        cut = []
        for top in range(-64 - dy, 64, 8):
            columns = sorted({x for x, y in image if top <= y < top + 8})
            while columns:
                cut.append((columns[0], top))
                columns = [x for x in columns if x >= columns[0] + 8]
        out.append(cut)
    return out


def card_sprites(images, line, at):
    """The tiles' count and the tiles' address; for each image its pieces' count and address; the pieces (x, y, tile); the tiles.
    The cuts are the ones with the fewest lines with over 8 sprites when all is in its place, then the fewest sprites"""
    entry_of = {c: line.index(c, 1) for c in {c for image in images for c in image.values()}}
    cuts = [cuts_of(image) for image in images]
    lines = [[Counter((CARD_SONIC if n < 3 else CARD_ACT)[1] + top + j for _, top in cut for j in range(8)) for cut in cuts[n]]
             for n in range(len(images))]
    over = lambda one, other: sum(max(0, one[y] + other[y] - 8) for y in one)
    worst, chosen = None, None
    for one, two in product(range(8), repeat=2):
        numbers = [lines[3][one], lines[4][two]]
        poses = [min((sum(over(lines[n][dy], number) for number in numbers), len(cuts[n][dy]), dy) for dy in range(8)) for n in range(3)]
        found = sum(p[0] for p in poses), sum(p[1] for p in poses) + len(cuts[3][one]) + len(cuts[4][two])
        if worst is None or found < worst:
            worst, chosen = found, [p[2] for p in poses] + [one, two]
    tiles, pieces = {}, []
    for image, cut in zip(images, (cuts[n][dy] for n, dy in enumerate(chosen))):
        left_over, piece = dict(image), b""
        for left, top in cut:
            tile = tuple(entry_of.get(left_over.pop((left + i, top + j), None), 0) for j in range(8) for i in range(8))
            piece += bytes((left & 255, top & 255, tiles.setdefault(tile, len(tiles))))
        pieces.append(piece)
        if left_over:
            sys.exit("the cards' sprites: some pixels are in no sprite")
    out, place = b"", 0x8000 + at + 4 + 3 * len(images)
    for piece in pieces:
        out += bytes((len(piece) // 3,)) + place.to_bytes(2, "little")
        place += len(piece)
    data = len(tiles).to_bytes(2, "little") + place.to_bytes(2, "little") + out + b"".join(pieces)
    return data + b"".join(bytes(gg_format.encode_tile(list(tile))) for tile in tiles), \
        f"the cards' sprites: {len(tiles)} tiles, {worst[0]} past 8 on a line"


def cards(acts):
    """The acts' cards, as many as fit in each bank: the zone's name, and Sonic and the act's number as sprites, which come in and
    go (src/pictures.c). CARD_PLACES: each one's bank, its place in it and its number (0 ACT 1, 1 ACT 2, 2 none); CARD_SPRITES"""
    banks, places, images = [], [], card_images()

    def drawn(screen, image, at, colour=lambda c: c):
        for (x, y), c in image.items():
            if 0 <= at[0] + x < WIDTH and 0 <= at[1] + y < len(screen):
                screen[at[1] + y][at[0] + x] = colour(c)

    def add(n, data, said):
        banks[n] = banks[n][0] + data, "; ".join(filter(None, (banks[n][1], said)))
    sprite_line = None
    for act in acts:
        kind = {"act1": 0, "act2": 1}.get(act.rsplit("_", 1)[-1], 2)
        screen = lines_of(PICTURES / f"{act}_name.bmp")
        drawn(screen, images[0], CARD_SONIC, lambda c: 0xFFF)
        whole = [list(row) for row in screen]
        if kind < 2:
            drawn(whole, images[3 + kind], CARD_ACT)
        drawn(whole, images[2], CARD_SONIC)
        if whole != lines_of(PICTURES / f"{act}.bmp"):
            sys.exit(f"{act}: its card is not its name, Sonic and its number")
        cells = cells_of(screen[TOP:TOP + HEIGHT])
        made = Set(act, cells)
        if any(key is not None for key in made.keys[1][1:]):
            sys.exit(f"{act}: its name's colours are in both lines")
        his = sorted({c for image in images for c in image.values()})
        sprite_line = made.keys[1] = ([made.back] + his + [None] * 15)[:16]
        maps = made.entries(cells)
        size = len(made.bank(maps)[0])
        if not banks or len(banks[-1][0]) + size > 16384:
            banks.append((b"", ""))
        at = len(banks[-1][0])
        add(-1, *made.bank(maps, at=at))
        places.append((len(banks) - 1, at, kind))
    size = len(card_sprites(images, sprite_line, 0)[0])
    room = [n for n, (data, _) in enumerate(banks) if len(data) + size <= 16384]
    if not room:
        banks.append((b"", ""))
        room = [len(banks) - 1]
    at = len(banks[room[0]][0])
    add(room[0], *card_sprites(images, sprite_line, at))
    return banks, {"CARD_PLACES": ", ".join(f"{{ {bank}, 0x{0x8000 + at:X}, {kind} }}" for bank, at, kind in places),
                   "CARD_SPRITES_BANK": room[0], "CARD_SPRITES": f"0x{0x8000 + at:X}"}


def title():
    """The title: the picture with no text, the hand's 3 places, the text's 5 (none, the copyright, PRESS 1, the menu, the one with
    CONTINUE), the menu's arrow, the sky's palettes from black"""
    hands = [colours_of(PICTURES / f"title_{n}.bmp", TITLE_TOP) for n in (0, 1, 2)]
    pressed = colours_of(PICTURES / "title_press.bmp", TITLE_TOP)
    saved = colours_of(PICTURES / "menu_saved_0.bmp", TITLE_TOP)
    signed = hands[0]
    steps = [colours_of(PICTURES / f"opening_{n}.bmp", TITLE_TOP) for n in FADE_FRAMES]
    # the lines under the menu, from the last step with no copyright yet, in the colours that come of its
    early = steps[UNSIGNED]
    comes = {}
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if signed[y][x] == steps[-1][y][x]:
                comes.setdefault(early[y][x], Counter())[signed[y][x]] += 1
    clean = signed[:MENU_ROWS.stop] + [[comes[c].most_common(1)[0][0] for c in row] for row in early[MENU_ROWS.stop:]]
    words = menu_words(signed, saved)
    screens = [clean, signed, press_one(signed, pressed), *(menu_of(clean, lines, *words) for lines in MENUS)]
    parts = [cells_of(clean)] + [cells_of(s, *HAND_ROWS) for s in hands] + [cells_of(s, *TEXT_ROWS) for s in screens]
    made = Set("title", [cell for part in parts[:-2] for cell in part], menu=[cell for part in parts[-2:] for cell in part])
    for tile in menu_arrow(made, signed, saved):                # (the first two)
        made.tiles[tile] = len(made.tiles)
    maps = made.entries(parts[0])
    strips = b"".join(made.entries(part) for part in parts[1:])      # (after the SEGA logo's: the title's bank is full)
    # the sky comes up in the palette: a colour in each step is what most of its pixels that do not change place are then
    seen = [{} for _ in steps]
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if steps[-1][y][x] == clean[y][x]:
                for step, found in zip(steps, seen):
                    found.setdefault(clean[y][x], Counter())[step[y][x]] += 1
    palettes = b"".join(made.palette(lambda c: found[c].most_common(1)[0][0] if c in found else c) for found in seen)
    first = min(range(3), key=lambda n: sum(a != b for y in range(56) for a, b in zip(hands[n][y], steps[-1][y])))
    data, said = made.bank(maps + palettes)
    said += f", {made.changed} of the menu's pixels in the nearest colour, the fade's hand is {first}"
    return [(data, said)], {"strips": strips, "TITLE_TEXTS": 3 * HAND_ROWS[1] * 20, "TITLE_FADE": 0x8000 + 68 + len(maps),
                            "TITLE_FADES": len(steps), "MENU_TOPS": "{ %s }, { %s }" % tuple(", ".join(str(top) for top in ([top for _, top in lines] + [0])[:4]) for lines in MENUS)}


def options():
    """GAME OPTION: the picture, then a strip of 2 rows for each option's value without the cursor and with it"""
    def screen(n):
        s = lines_of(PICTURES / f"option_{n}.bmp")
        s = s[:68] + s[84:]                     # AUTO POWER OFF's 16 lines
        return s[:1] * 4 + s + s[:-5:-1]        # the options on whole rows
    shown = {n: screen(n) for n in range(11)}
    # PLAY AS, which spa does not have, from the letters of the others: (picture, line, first column, columns), with the cursor
    letters = {"P": (5, 56, 8, 8), "L": (5, 56, 16, 8), "A": (5, 56, 24, 8), "Y": (5, 56, 32, 8), "S": (2, 24, 136, 8),
               "O": (1, 40, 40, 8), "N": (0, 24, 104, 8), "I": (0, 24, 16, 4), "C": (0, 24, 40, 8), "T": (1, 40, 8, 8)}
    bar = shown[0][25][90]

    def put(rows, text, x, yellow):
        for letter in text:
            if letter == " ":
                x += 4
                continue
            n, top, left, wide = letters[letter]
            for j in range(8):
                for i in range(wide):
                    c = shown[n][top + 4 + j][left + i]
                    if c != bar:
                        rows[4 + j][x + i] = {0xFFF: 0x8FF, 0xFF8: 0x0DF}.get(c, c) if yellow else {0x8FF: 0xFFF, 0x0DF: 0xFF8}.get(c, c)
            x += wide

    def play_as(name, wide, on):
        rows = [list(row) for row in shown[0][72:88]]
        if on:
            for row in rows:
                row[4:156] = [bar] * 152
        put(rows, "PLAY AS", 8, False)
        put(rows, name, 152 - wide, True)
        return shown[0][:72] + rows + shown[0][88:]
    for n, (name, wide, on) in enumerate((("SONIC", 36, 0), ("TAILS", 36, 0), ("SONIC", 36, 1), ("TAILS", 36, 1))):
        shown[11 + n] = play_as(name, wide, on)
    # SOUND TEST, always there; and LEVEL SELECT, the port's too, where spa has SPECIAL STAGE
    for n in range(4):
        top = 88 + 16 * (n >> 1)
        shown[15 + n] = [list(row) for row in shown[0]]
        if n & 1:
            for row in shown[15 + n][top:top + 16]:
                row[4:156] = [bar] * 152
        write(shown[15 + n], ("SOUND TEST", "LEVEL SELECT")[n >> 1], 8, top + 4)
    # EXIT comes with its strip, as the last rows' others; without the cheat LEVEL SELECT is not there, and it goes in its place
    back = backdrop()[1]
    back = back[:68] + back[84:]
    back = (back[:1] * 4 + back)[120:136]
    bare = [list(row) for row in shown[0]]
    bare[120:136] = [list(row) for row in back]
    for n in range(2):
        shown[19 + n] = [list(row) for row in bare]
        if n:
            for row in shown[19 + n][104:120]:
                row[4:156] = [bar] * 152
        write(shown[19 + n], "EXIT", 8, 108)
    # (row, picture): NORMAL, EASY; ON, OFF; 1, 3, 5; SONIC, TAILS; EXIT, first without the cursor
    strips = [(0, 1), (0, 3), (0, 0), (0, 2), (1, 0), (1, 5), (1, 1), (1, 4), (2, 9), (2, 0), (2, 7), (2, 8), (2, 5), (2, 6),
              (3, 11), (3, 12), (3, 13), (3, 14), (6, 0), (6, 10), (4, 15), (4, 16), (5, 17), (5, 18), (5, 19), (5, 20)]
    parts = [cells_of(bare)] + [cells_of(shown[n], OPTION_ROWS[row], 2) for row, n in strips]
    made = Set("options", [cell for part in parts for cell in part])
    return [made.bank(b"".join(made.entries(part) for part in parts))], {}


TEXT_COLOURS = (0xFFF, 0xFF8), (0x8FF, 0x0DF)    # a name's and a value's, the light and the dark
LEVEL_NAMES = [("NEO SOUTH ISLAND", 1), ("NEO SOUTH ISLAND", 2), ("SECRET PLANT", 1), ("SECRET PLANT", 2), ("COSMIC CASINO", 1),
               ("COSMIC CASINO", 2), ("AQUATIC RELIX", 1), ("AQUATIC RELIX", 2), ("SKY CHASE", 0), ("AEROBASE", 0), ("GIGANTIC ANGEL", 1),
               ("GIGANTIC ANGEL", 2), ("LAST UTOPIA", 0), ("CHAOTIC SPACE", 0)] + [("SPECIAL STAGE", n) for n in range(1, 7)]
LEVEL_ACTS = 14                                 # the first page's; the special stages are the second's, every other row


def write(rows, text, x, y, colours=TEXT_COLOURS[0], high=1):
    """text over rows in the options' letters (the space, half a letter), each line of them high times"""
    font = Image.open(FONT).convert("L")
    for letter in text:
        if letter == " ":
            x += 4
            continue
        left, top = ord(letter) % 16 * 8, ord(letter) // 16 * 8
        for j in range(8 * high):
            for i in range(8):
                line = j // high
                ink = font.getpixel((left + i, top + line))
                if ink != 255:                  # white: nothing; black: the shadow; grey: the letter, light and then dark
                    light = line < 3 or line == 3 and i & 1 or line == 4 and not i & 1
                    rows[y + j][x + i] = 0 if not ink else colours[not light]
        x += 8


def backdrop():
    """GAME OPTION's, without its texts: what they cover, from another picture or its mirrored side"""
    shown = [lines_of(PICTURES / f"option_{n}.bmp") for n in range(11)]
    texts, high = {0xF80, *TEXT_COLOURS[0], *TEXT_COLOURS[1]}, len(shown[0])

    def clear(s, x, y):
        return not any(s[b][a] in texts for b in range(max(y - 1, 0), min(y + 2, high)) for a in range(max(x - 1, 0), min(x + 2, WIDTH)))
    seen = {(x, y): s[y][x] for y in range(16, high) for x in range(WIDTH) for s in shown[:1] + shown[1:] if clear(s, x, y)}
    return shown[0], [[seen.get((x, y), seen.get((WIDTH - 1 - x, y), seen.get((x, 151 - y), seen.get((WIDTH - 1 - x, 151 - y), 0))))
                       for x in range(WIDTH)] for y in range(high)]


def levels():
    """LEVEL SELECT, the port's, as GAME OPTION: its two pages, then each level's row with the cursor on it"""
    head, back = backdrop()
    red = Counter(head[2]).most_common(1)[0][0]
    clean = ([[red] * WIDTH for _ in range(20)] + back[16:])[:HEIGHT]
    bar = 0xF80
    write(clean, "LEVEL SELECT", 34, 2, (0x0FF, 0x0FF), 2)

    def named(rows, n, y):
        name, number = LEVEL_NAMES[n]
        write(rows, name, 8, y)
        if number:
            write(rows, str(number), 144, y, TEXT_COLOURS[1])
    places = [(0, 3 + n) if n < LEVEL_ACTS else (1, 3 + (n - LEVEL_ACTS) * 2) for n in range(len(LEVEL_NAMES))]
    pages, lit = [[list(row) for row in clean] for _ in range(2)], []
    for n, (page, row) in enumerate(places):
        named(pages[page], n, row * 8)
        rows = [line[:4] + [bar] * 152 + line[156:] for line in clean[row * 8:row * 8 + 8]]
        named(rows, n, 0)
        lit.append(rows)
    parts = [cells_of(page) for page in pages] + [cells_of(rows, 0, 1) for rows in lit]
    made = Set("levels", [cell for part in parts for cell in part])
    return [made.bank(b"".join(made.entries(part) for part in parts))], {"LEVEL_ACTS": LEVEL_ACTS, "LEVEL_COUNT": len(LEVEL_NAMES)}


def ring():
    """The opening's ring: it comes down a line every 2 frames (the scroll), its sparkles on it, then the logo comes up and Sonic
    out of the ring. The tiles of the pictures from where it stops on are in VRAM from the start; the ones of the
    sparkles before go to the tiles that are left as they are shown.

    The steps' bank: for each, the VBLANKs since the last (0: the end), the scroll, how many chunks, and each chunk: its
    place in VRAM (2 bytes), its bytes (0: 256), them."""
    frames = {n: colours_of(PICTURES / f"opening_{n}.bmp", TITLE_TOP) for n in RING_FRAMES}
    black = [BLACK] * WIDTH
    bare = frames[1016][:85] + [black] * (HEIGHT - 85)
    if any(frames[1016][y] != black for y in range(74, 85)):
        sys.exit("opening: the ring is not where it was")
    scroll = {}
    for n in RING_FRAMES:
        scroll[n] = min(range(74), key=lambda s: sum(frames[n][y] != bare[y + s] for y in range(70))) if n < 1016 else 0
    space = {n: [frames[n][y - s] if y >= s else bare[y] for y in range(HEIGHT)] for n, s in scroll.items()}
    stops = next(n for n in RING_FRAMES if not scroll[n])
    cells = {n: cells_of(s) for n, s in space.items()}
    base = cells_of(bare)
    made = Set("ring", list({cell for one in (base, *cells.values()) for cell in one}), BLACK)
    maps = made.entries(base)
    for n in RING_FRAMES:
        if n >= stops:
            made.entries(cells[n])
    stay, room = len(made.tiles), {}            # room: the tile in each place after those
    data, said = made.bank(maps)
    next_place, shown, steps, last, sent, late = stay, base, [], RING_FRAMES[0], None, 0
    for n in RING_FRAMES:
        if n > RING_FRAMES[0] and scroll[n] == sent and cells[n] == shown:
            continue
        held = {number for number, key in room.items() if key in {made.turned(c)[0] for c in shown}}
        where = {key: number for number, key in room.items()}
        need = []
        for cell in cells[n]:
            key = made.turned(cell)[0]
            if key in made.tiles or key in need:
                continue
            if key in where:
                held.add(where[key])
            else:
                need.append(key)
        chunks = []
        if need:
            if next_place + len(need) > VRAM_TILES or any(next_place + i in held for i in range(len(need))):
                next_place = stay
                while any(next_place + i in held for i in range(len(need))):
                    next_place += 1
            if next_place + len(need) > VRAM_TILES:
                sys.exit(f"ring: no room for frame {n}'s {len(need)} tiles after the {stay} that stay")
            for i in range(0, len(need), 7):
                chunks.append((next_place * 32 + i * 32, b"".join(bytes(gg_format.encode_tile(list(k))) for k in need[i:i + 7])))
            for i, key in enumerate(need):
                room[next_place + i] = where[key] = next_place + i
                room[next_place + i] = key
            next_place += len(need)
        tile_chunks = len(chunks)
        entry = lambda cell: (made.tiles.get(made.turned(cell)[0], where.get(made.turned(cell)[0])) | made.turned(cell)[1]).to_bytes(2, "little")
        for row in range(18):
            changed = [x for x in range(20) if cells[n][row * 20 + x] != shown[row * 20 + x]]
            while changed:
                first = end = changed.pop(0)
                while changed and changed[0] <= end + 4:
                    end = changed.pop(0)
                chunks.append((CELLS_AT + ((row + 3) * 32 + 6 + first) * 2,
                               b"".join(entry(cells[n][row * 20 + x]) for x in range(first, end + 1))))
        cost = lambda some: sum(len(d) + CHUNK_BYTES for _, d in some)
        parts, at = [chunks], n
        if cost(chunks) > VBLANK_BYTES:         # the tiles a frame before, with the scroll of then
            parts, at = [chunks[:tile_chunks], chunks[tile_chunks:]], n - 1
        for part in parts:
            if cost(part) > VBLANK_BYTES or at < last or at == last and steps:
                late = max(late, cost(part))
            steps.append(bytes((max(at - last, 1), scroll[n] if at == n else sent, len(part)))
                         + b"".join(a.to_bytes(2, "little") + bytes((len(d) & 255,)) + d for a, d in part))
            last = at
            at = n
        sent, shown = scroll[n], cells[n]
    steps.append(bytes((RING_FRAMES.stop - last, 0, 0)))
    stream = checked("ring's steps", b"".join(steps) + b"\0")
    said += f", {stay} of them stay" + (f"; a step sends {late} bytes in a VBLANK" if late else "")
    return [(data, said), (stream, f"ring's steps: {len(steps)}, {len(stream)} bytes")], {"RING_SCROLL": scroll[RING_FRAMES[0]]}


# the continue screen's Sonic: a pose's layers (layout, palette), the first over the others, as spa's two sprites have them.
# Waiting: each body with each foot; worried; the time out; running, 3 steps to start and the 5 that go round with them
CONTINUE_BODIES = [((0x7860, 0x360), (0x78E8, 0x362)), ((0x789E, 0x360), (0x7906, 0x362))]
CONTINUE_FEET = [((0x792C, 0x361), (0x7996, 0x363)), ((0x7952, 0x361), (0x7BAC, 0x363)), ((0x7974, 0x361), (0x7996, 0x363))]
CONTINUE_POSES = ([body + foot for body in CONTINUE_BODIES for foot in CONTINUE_FEET]
                  + [((a, 0x360), (b, 0x362), (c, 0x361)) for a, b, c in
                     ((0x7A5E, 0x7B86, 0x7AFE), (0x7A18, 0x7B60, 0x7AE0), (0x79DA, 0x7B3A, 0x7AC2), (0x79A0, 0x7B1C, 0x7AA4))]
                  + [((a, 0x360), (b, 0x362)) for a, b in
                     ((0x7BB6, 0x7C16), (0x7CCA, 0x7D3A), (0x7E0E, 0x7E8A), (0x7F42, 0x7F9A), (0x804E, 0x80CA), (0x818A, 0x81FE),
                      (0x8748, 0x86FC), (0x8880, 0x8848))])
CONTINUE_OUT, CONTINUE_OUT_AT = ((0x8E10, 0x360), (0x8E6C, 0x362), (0x8E52, 0x361)), (0x4A, 0x7C - TOP)
CONTINUE_TIME, CONTINUE_LEFT, CONTINUE_LAID = (4, 3), (15, 3), (8, 8)      # the strips' first row and rows (src/pictures.c)
POSE_TILES = 40
SPRITE_BLACK = 0x1000                           # black in an entry that is not the first
CONTINUE_NEAR = {0x003: 0x004, 0x06E: 0x08F, 0x00F: 0x00E}      # 18 colours and Sonic's 8 are 3 too many: the ones seen least


def pose_picture(rom, layers):
    image = {}
    for layout, palette in reversed(layers):
        colours = palette_of(rom, palette)
        for tile, x, y in reversed(pieces_of(rom, 0x200000 | layout)):
            for r, row in enumerate(tile_pixels(rom, tile)):
                image |= {(x + c, y + r): colours[v - 1] for c, v in enumerate(row) if v}
    return image


def continue_screen():
    """CONTINUE ?: the picture with OK and no Sonic, then strips: the time's 9 to 0, the continues left (0 to 9), Sonic lying down
    when the time is out (he is too wide for the 8 sprites of a line). His other poses are sprites, in line 1's colours, in
    two banks after: for each pose its address (0: in the second bank), how many tiles, its tiles, its pieces (x and y each)"""
    rom = (SPA_DECOMP / "rom/sonic.ngc").read_bytes()
    seen = lambda name: [[CONTINUE_NEAR.get(c, c) for c in row] for row in colours_of(PICTURES / f"continue_{name}.bmp")]
    left = [seen(f"left_{n}") for n in range(9)]
    times = [seen(f"time_{n}") for n in range(9, -1, -1)]
    laid = [list(row) for row in left[0]]
    for (x, y), c in pose_picture(rom, CONTINUE_OUT).items():
        laid[CONTINUE_OUT_AT[1] + y][CONTINUE_OUT_AT[0] + x] = c
    poses = [pose_picture(rom, layers) for layers in CONTINUE_POSES]
    his = sorted({c for pose in poses for c in pose.values()})
    # the cells at his edge have his colours and the ground's, in no line together: there the ground is black
    lying = [tuple(c if c in his else BLACK for c in cell) if set(cell) & (set(his) - {BLACK}) else cell
             for cell in cells_of(laid, *CONTINUE_LAID)]
    parts = ([cells_of(left[0])] + [cells_of(s, *CONTINUE_TIME) for s in times] + [cells_of(s, *CONTINUE_LEFT) for s in left]
             + [lying])
    made = Set("continue", [cell for part in parts for cell in part] + [tuple(((his + [SPRITE_BLACK]) * 8)[:64])], BLACK)
    his.append(SPRITE_BLACK)                    # (entry 0 of a sprite is not drawn)
    if not all(c in made.index[1] for c in his):
        made.index.reverse()
        made.keys.reverse()
    if not all(c in made.index[1] for c in his):
        sys.exit("continue: Sonic's colours are not in a line")
    entry_of = {c & 0xFFF: made.index[1][c] for c in his}
    data, said = made.bank(b"".join(made.entries(part) for part in parts))
    banks = [bytearray(3 * len(poses))]
    for n, pose in enumerate(poses):
        x0, y0 = min(x for x, _ in pose), min(y for _, y in pose)
        best = None
        for dx in range(8):
            for dy in range(8):
                cells = sorted({((x - x0 + dx) // 8, (y - y0 + dy) // 8) for x, y in pose}, key=lambda c: (c[1], c[0]))
                best = min(best or (99, 99), (max(max(Counter(c[1] for c in cells).values()), 8), len(cells), dx, dy, cells))
        if best[0] > 8 or best[1] > POSE_TILES:
            sys.exit(f"continue: pose {n} has {best[0]} sprites on a line, {best[1]} in all")
        _, count, dx, dy, cells = best
        tiles, pieces = b"", b""
        for cx, cy in cells:
            left_x, top_y = x0 - dx + cx * 8, y0 - dy + cy * 8
            tiles += bytes(gg_format.encode_tile([entry_of.get(pose.get((left_x + i, top_y + j)), 0) for j in range(8) for i in range(8)]))
            pieces += bytes((left_x & 255, top_y & 255))
        if len(banks[-1]) + len(tiles) + len(pieces) > 16384:
            banks.append(bytearray())
        banks[0][3 * n:3 * n + 3] = (0x8000 + len(banks[-1])).to_bytes(2, "little") + bytes((count | (len(banks) - 1) << 7,))
        banks[-1] += tiles + pieces
    if len(banks) != 2:
        sys.exit(f"continue: {len(banks)} banks of poses")
    return ([(data, said)] + [(bytes(b), f"continue's poses, bank {n}: {len(b)} bytes") for n, b in enumerate(banks)],
            {"CONTINUE_TIMES": 360, "CONTINUE_LEFTS": 360 + 10 * CONTINUE_TIME[1] * 20,
             "CONTINUE_LAID": 360 + 10 * CONTINUE_TIME[1] * 20 + 9 * CONTINUE_LEFT[1] * 20})


def in_the_rest(done):
    """ZONE SELECT and SOUND TEST, in what the other sets leave of their banks: ZONE_PLACES has each zone's own bank and place, as a set's
    (convert.py's bank); of the two pictures' tiles there are runs, wherever they fit (ZONE_RUNS, SOUND_RUNS: bank, place, tiles)"""
    banks = [bank for some, _ in done for bank in some]
    room = lambda n: 16384 - len(banks[n][0])

    def add(size, data, said):
        """data(place) in the bank with the least room that has size"""
        n = min((n for n in range(len(banks)) if room(n) >= size), key=room, default=None)
        if n is None:
            sys.exit(f"{said}: no bank has {size} bytes left")
        at = len(banks[n][0])
        banks[n] = banks[n][0] + data(at), f"{banks[n][1]}; {said}"
        return n, 0x8000 + at
    said = lambda place: "{{ {}, 0x{:X} }}".format(*place)
    where, runs = {}, []
    (common, *each), places = zones()
    sound, sound_maps, sound_places = sound_test()
    own = [add(len(made.bank(maps)[0]), lambda at: made.bank(maps, at=at)[0], made.name) for made, maps in each]
    where["ZONE_PLACES"] = ", ".join(map(said, own))
    where["ZONE_PICTURES"] = ", ".join(str(max(n for n, act in enumerate(ZONE_ORDER) if act <= at)) for at in range(14))
    for name, made, maps in (("ZONE", *common), ("SOUND", sound, sound_maps)):
        where[f"{name}_SET"] = said(add(68 + len(maps), lambda at: bytes(4) + made.palette() + maps, made.name))
        runs.append((name, made))
    where |= {"ZONE_TILES": len(common[0].tiles), "SOUND_HAND_TILE": len(sound.tiles), **places, **sound_places}
    for name, made in runs:
        tiles, some = [bytes(gg_format.encode_tile(list(key))) for key in made.tiles], []
        while tiles:
            count = min(len(tiles), max(map(room, range(len(banks)))) // 256 * 8)
            if not count:
                sys.exit(f"{made.name}: no room for its last {len(tiles)} tiles")
            run, tiles = b"".join(tiles[:count]), tiles[count:]
            some.append((*add(len(run), lambda at: run, f"{count} tiles of {made.name}"), count))
        where[f"{name}_RUNS"] = ", ".join("{{ {}, 0x{:X}, {} }}".format(*run) for run in some)
    left = iter(banks)
    return [([next(left) for _ in some], places) for some, places in done] + [([], where)]


def copy_all(kept, out):
    for path in kept.glob("picture*.[ch]"):
        (out / path.name).write_bytes(path.read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("acts", nargs="+")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    jobs = [lambda: one_picture("sega", PICTURES / "sega.bmp", TOP), lambda: one_picture("chevimanports", SPLASH, 0), title, ring,
            options, continue_screen, levels, lambda: cards(args.acts)]
    # what was converted stays when nothing it comes from has changed
    sources = [*sorted(PICTURES.glob("*.bmp")), SPLASH, FONT, HERE / "assets" / "gg_edits.txt",
               *(Path(__file__).with_name(name) for name in ("convert_pictures.py", "convert.py", "gg_format.py", "convert_objects.py", "convert_player.py"))]
    stamp = repr((args.acts, args.first_bank, [(path.name, path.stat().st_mtime_ns) for path in sources]))
    out, args.out = args.out, PICTURES / f"converted_{args.first_bank}"        # (--out is emptied by each build)
    args.out.mkdir(exist_ok=True)
    kept = args.out / "pictures.stamp"
    if kept.exists() and kept.read_text(encoding="utf-8") == stamp:
        print("the pictures: as they were")
        copy_all(args.out, out)
        return
    for path in args.out.glob("picture*.[ch]"):
        path.unlink()
    kept.unlink(missing_ok=True)
    done = [job() for job in jobs]              # (one after the other: 12 s, in 8 threads 31)
    strips, (logo, said) = done[2][1].pop("strips"), done[0][0][0]
    done[0] = [(checked("sega", logo + strips), said)], {"TITLE_STRIPS": 0x8000 + len(logo)}
    done = in_the_rest(done)
    bank, places = args.first_bank, {}
    for banks, where in done:
        places |= where
        for data, said in banks:
            (args.out / f"picture_bank{bank}.c").write_text(
                f"/* tools/convert_pictures.py: {said} */\nconst unsigned char picture_bank{bank}[{len(data)}] = {{\n"
                + ",\n".join(", ".join(map(str, data[i:i + 24])) for i in range(0, len(data), 24)) + "\n};\n", encoding="utf-8")
            print(said)
            bank += 1
    (args.out / "pictures_data.c").write_text(
        f"/* tools/convert_pictures.py */\nconst unsigned char picture_first_bank = {args.first_bank};\n", encoding="utf-8")
    (args.out / "pictures_data.h").write_text(
        "/* tools/convert_pictures.py */\n" + "".join(f"#define {name} {value}\n" for name, value in places.items())
        + f"#define PICTURES_LAST_BANK {bank - 1}\n", encoding="utf-8")
    kept.write_text(stamp, encoding="utf-8")
    copy_all(args.out, out)


if __name__ == "__main__":
    main()
