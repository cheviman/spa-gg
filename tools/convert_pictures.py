"""Converts whole screens of spa (the SEGA logo, the opening's ring, the title and its menu, the options, the acts' cards)
and the ChevimanPorts splash into Game Gear pictures, a bank a set.

Usage: py tools/convert_pictures.py ACT ... --out build/game/gen --first-bank N

The screens are ngpref's of the Pocket's game (build/pictures, 160x152: tools/grab_pictures.py), their middle
144 lines shown, as the act's. A set's pictures share two lines of colours (convert.py's pack) and their tiles, each kept once with
its flips. The title's PRESS "A" BUTTON is PRESS 1 here, from its own letters, and its menu's GO TO ROOM is OPTIONS
(assets/gg_edits.txt), which opens GAME OPTION: the rooms are not in the port, nor the console's AUTO POWER OFF; PLAY AS
is the port's.

A set's bank: its tiles' count and where they are (2 bytes each), the 2 lines (64 bytes), its first picture's 20x18 name table entries
(720 bytes), its strips (parts of other pictures, whole rows), what the set adds, the tiles. pictures_data.h says where each is.
The ring's set has a second bank, its steps (ring_steps). pictures_data.c has picture_first_bank; the sets' order is
src/pictures.c's.
"""
import argparse
import re
import sys
from collections import Counter
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gg_format  # noqa: E402
from convert import pack  # noqa: E402
from grab_pictures import FADE_FRAMES, RING_FRAMES  # noqa: E402

HERE = Path(__file__).resolve().parents[1]
PICTURES = HERE / "build" / "pictures"
SPLASH = HERE / "assets" / "chevimanports.png"     # 160x144, tools/make_splash.py's
TOP, TITLE_TOP, WIDTH, HEIGHT = 4, 7, 160, 144     # (the title from 3 lines lower: its last text is on the last lines)
PRESS_ROWS = range(126 - TITLE_TOP, 140 - TITLE_TOP)     # the lines PRESS "A" BUTTON is in
PRESS_WIDTH = 56                                # PRESS is in the first 56 pixels
ONE = ("..3331..", ".33331..", "333331..", "113331..", "..3331..", "..3331..", "..3331..", "..1111..")   # gg_edits.txt's 1
OPTIONS_TILES = ("1E37", "1E38", "1E39", "1E3A", "1E3B", "1E23", "1E25")     # gg_edits.txt's OPTIONS
MENU_ROWS = range(120 - TITLE_TOP, 142 - TITLE_TOP)      # the menu's lines; under them, the title's copyright
UNSIGNED = 9                                    # the last of FADE_FRAMES with no copyright
HAND_ROWS, TEXT_ROWS = (1, 7), (14, 4)          # the strips' first row and rows (src/pictures.c)
OPTION_ROWS = (3, 5, 7, 9, 15)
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


def menu_options(clean, menu):
    """clean with the title's menu: menu's START and arrow, and OPTIONS where its GO TO ROOM is"""
    text = (HERE / "assets" / "gg_edits.txt").read_text(encoding="utf-8")
    tiles = {name: rows.split() for name, rows in re.findall(r"^\[tile (\w+)\]\n((?:[.123]{8}\n){8})", text, re.M)}
    out = [list(row) for row in clean]
    spots = [(x, y) for y in MENU_ROWS for x in range(WIDTH - 32) if menu[y][x] != clean[y][x]]     # (TM is at the right)
    rows = sorted({y for _, y in spots})
    second = next(b for a, b in zip(rows, rows[1:]) if b > a + 1)       # GO TO ROOM's first line
    left = min(x for x, y in spots if y < second and menu[y][x] == text_colours(clean, menu, spots)[0])    # START's S
    white, dark = text_colours(clean, menu, spots)
    for x, y in spots:
        if y < second or x < left - 1:
            out[y][x] = menu[y][x]
    for n, name in enumerate(OPTIONS_TILES):
        for j, row in enumerate(tiles[name]):
            for i, c in enumerate(row):
                if c != ".":
                    out[second + j][left + n * 8 + i] = white if c == "3" else dark
    return out


def cells_of(screen, row=0, rows=18):
    return [tuple(screen[y + j][x + i] for j in range(8) for i in range(8))
            for y in range(row * 8, (row + rows) * 8, 8) for x in range(0, WIDTH, 8)]


class Set:
    """The colours and the tiles of a set's cells; entry() numbers a cell's tile."""

    def __init__(self, name, cells, back=None, menu=()):
        self.name = name
        self.back = Counter(c for cell in cells for c in cell).most_common(1)[0][0] if back is None else back     # in both lines' entry 0
        lines = pack({frozenset(cell) - {self.back} for cell in cells}, ())
        if not lines:
            sys.exit(f"{name}: its colours do not fit two lines")
        self.near, self.changed = {}, 0
        self.fit_menu(sorted(set(menu)), lines)
        self.index = [{c: i + 1 for i, c in enumerate(line)} | {self.back: 0} for line in lines]
        self.keys = [([self.back] + line + [None] * 15)[:16] for line in lines]
        self.tiles = {}
        self.known = {}

    def fit_menu(self, cells, lines):
        """the menu's cells, packed after the others: the entries left take the colours that help them most, and what still is
        in neither line shows in the nearest colour of the line that changes it least"""
        apart = lambda a, b: sum((3, 6, 1)[n] * ((a >> n * 4 & 15) - (b >> n * 4 & 15)) ** 2 for n in range(3))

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
            out += (self.tiles.setdefault(key, len(self.tiles)) | bits).to_bytes(2, "little")
        return out

    def palette(self, colour=lambda key: key):
        return b"".join((0 if key is None else colour(key)).to_bytes(2, "little") for line in self.keys for key in line)

    def bank(self, maps, palette=None):
        if len(self.tiles) > VRAM_TILES:
            sys.exit(f"{self.name}: {len(self.tiles)} tiles, past VRAM's {VRAM_TILES}")
        head = len(self.tiles).to_bytes(2, "little") + (0x8000 + 68 + len(maps)).to_bytes(2, "little")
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


def title():
    """The title: the picture with no text, the hand's 3 places, the text's 5 (none, the copyright, PRESS 1, the menu on START and
    on OPTIONS), the sky's palettes from black"""
    hands = [colours_of(PICTURES / f"title_{n}.bmp", TITLE_TOP) for n in (0, 1, 2)]
    pressed = colours_of(PICTURES / "title_press.bmp", TITLE_TOP)
    menus = [colours_of(PICTURES / f"menu_{n}.bmp", TITLE_TOP) for n in (0, 1)]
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
    screens = [clean, signed, press_one(signed, pressed), *(menu_options(clean, menu) for menu in menus)]
    parts = [cells_of(clean)] + [cells_of(s, *HAND_ROWS) for s in hands] + [cells_of(s, *TEXT_ROWS) for s in screens]
    made = Set("title", [cell for part in parts[:-2] for cell in part], menu=[cell for part in parts[-2:] for cell in part])
    maps = b"".join(made.entries(part) for part in parts)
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
    hand_cells, text_cells = HAND_ROWS[1] * 20, TEXT_ROWS[1] * 20
    return [(data, said)], {"TITLE_HANDS": 360, "TITLE_TEXTS": 360 + 3 * hand_cells, "TITLE_FADE": 0x8000 + 68 + len(maps),
                            "TITLE_FADES": len(steps)}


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
    # (row, picture): NORMAL, EASY; ON, OFF; 1, 3, 5; SONIC, TAILS; EXIT, first without the cursor
    strips = [(0, 1), (0, 3), (0, 0), (0, 2), (1, 0), (1, 5), (1, 1), (1, 4), (2, 9), (2, 0), (2, 7), (2, 8), (2, 5), (2, 6),
              (3, 11), (3, 12), (3, 13), (3, 14), (4, 0), (4, 10)]
    parts = [cells_of(shown[0])] + [cells_of(shown[n], OPTION_ROWS[row], 2) for row, n in strips]
    made = Set("options", [cell for part in parts for cell in part])
    return [made.bank(b"".join(made.entries(part) for part in parts))], {}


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
            options, *((lambda act=act: one_picture(act, PICTURES / f"{act}.bmp", TOP)) for act in args.acts)]
    # what was converted stays when nothing it comes from has changed
    sources = [*sorted(PICTURES.glob("*.bmp")), SPLASH, HERE / "assets" / "gg_edits.txt",
               *(Path(__file__).with_name(name) for name in ("convert_pictures.py", "convert.py", "gg_format.py"))]
    stamp = repr((args.acts, args.first_bank, [(path.name, path.stat().st_mtime_ns) for path in sources]))
    out, args.out = args.out, PICTURES / "converted"        # (--out is emptied by each build)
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
