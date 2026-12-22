"""Converts spa's endings and credits for src/ending.c.

Usage: py -3.10 tools/convert_ending.py --out build/game/gen --first-bank N

From spa's video memory (tools/grab_ending.py's build/ending), its planes and sprites apart (k2ge.py), the middle 144 of the 152 lines.
What comes out is pieces, as many as fit in each bank (ending_bankN.bin), and ending_data.h, which says the bank and the place of each:
- a set: its tiles' count (2 bytes), the 2 lines of colours (64), the picture's 20x18 entries (720), its tiles, packed (packed()), of
  24 bytes each (their colours are the first 8 of a line: the high bit of the count) or 32;
- a stream: for each VBLANK how many chunks (STREAM_END: over, STREAM_NEXT: it goes on in the next bank) and each chunk: its place
  in VRAM (2 bytes), its bytes (0: 256), them;
- the tracks of the scenes in the ruin and before Chaotic Space: convert_ruin.py, convert_chaos.py;
- sprites: each frame's pieces (how many, then each one's x, y and tile).
"""
import argparse
import sys
from collections import Counter
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gg_format  # noqa: E402
from convert import pack  # noqa: E402
from grab_ending import (BLAST, CROSS, EGGMAN, FALL, FRAMES, JUMP, OUT as DUMPS, PLANE, POSE, ROLL, SKY, STILLS, THANKS, WORDLESS)  # noqa: E402
from k2ge import K2ge, over  # noqa: E402

TOP, HEIGHT, WIDTH = 4, 144, 160
VRAM_TILES, SPRITES_FROM = 448, 256             # the sprites' tiles are from 256 on
CELLS_AT = 0x3800                               # the name table; the picture is at column 6, row 3
VBLANK_BYTES, CHUNK_BYTES = 528, 22             # what a VBLANK of a stream sends at most; a chunk's start, as these many bytes
TEXT_BYTES = 360                                # and one of the credits' text, whose plane has 53 sprites
STREAM_END, STREAM_NEXT = 0xFF, 0xFE
BANK = 16384


def dump(name, frame, kept={}):
    if (name, frame) not in kept:
        kept[name, frame] = K2ge(DUMPS / f"{name}_{frame}.bin")
    return kept[name, frame]


def shown(name, frame):                         # (none of these screens has its planes the other way round, nor sprites behind them)
    k = dump(name, frame)
    return over(np.full((256, 256), k.back), k.plane(2), k.plane(1), k.sprites())[TOP:TOP + HEIGHT, :WIDTH]


def cells_of(screen):
    """each 8x8 cell, row by row, as a tuple of its 64 colours"""
    height, width = screen.shape[:2]
    return [tuple(screen[y:y + 8, x:x + 8].ravel().tolist()) for y in range(0, height, 8) for x in range(0, width, 8)]


class Lines:
    """The two lines of 16 colours: back in both lines' entry 0, the cells' packed, the sprites' in the second; keys, colours
    that go in the same entry of both: [(line 0's, line 1's)]; near: a colour more than they hold becomes another one"""

    def __init__(self, name, cells, back, sprites=(), pairs=(), near=False):
        self.name, self.back, self.merged = name, back, {}
        count = Counter(c for cell in cells for c in cell) if near else ()
        while True:
            to = lambda c: self.merged.get(c, c)
            sets = {frozenset(map(to, cell)) - {back} for cell in cells}
            lines = pack(sets | {frozenset(a for a, _ in pairs)}, sorted(set(sprites) | {b for _, b in pairs}), 3000 if not near else 200)
            if lines or not near:
                break
            # the colour whose pixels change least as another
            here = sorted({c for one in sets for c in one} | {back})
            apart = lambda a, b: sum((3, 6, 1)[n] * ((a >> n * 4 & 15) - (b >> n * 4 & 15)) ** 2 for n in range(3))
            _, a, b = min((apart(a, b) * sum(count[c] for c in count if to(c) == a), a, b) for a in here for b in here
                          if a != b and a != back and a not in sprites)
            self.merged = {c: b if d == a else d for c, d in self.merged.items()} | {a: b}
        if not lines:
            sys.exit(f"{name}: its colours do not fit two lines")
        lines = [list(lines[0]), sorted(set(sprites) | {b for _, b in pairs}) + list(lines[1])]
        for n, (a, b) in enumerate(pairs):
            for line, c in zip(lines, (a, b)):
                line.remove(c)
                line.insert(n, c)
        self.index = [{c: i + 1 for i, c in enumerate(line)} | {back: 0} for line in lines]
        self.keys = [([back] + line + [back] * 15)[:16] for line in lines]
        self.sprite = {c: i + 1 for i, c in enumerate(lines[1])}
        self.known = {}

    def turned(self, cell):
        """(the tile, the entry's bits but its number)"""
        if cell not in self.known:
            seen = [self.merged.get(c, c) for c in cell]
            line = 0 if all(c in self.index[0] for c in seen) else 1
            key, h, v = gg_format.canonical([self.index[line][c] for c in seen])
            self.known[cell] = key, h << 9 | v << 10 | line << 11
        return self.known[cell]

    def bytes(self, colour=lambda c: c):
        return b"".join((colour(c) & 0xFFF).to_bytes(2, "little") for line in self.keys for c in line)


def tile_bytes(key):
    return bytes(gg_format.encode_tile(list(key)))


def words(values):
    return b"".join(int(value).to_bytes(2, "little") for value in values)


class Vram:
    """What is in each tile of VRAM as a scene goes on"""

    def __init__(self, places):
        self.free, self.at, self.held = list(places), {}, {}

    def put(self, key, at):
        self.at[key] = at
        self.held[at] = key

    def need(self, keys, keep=()):
        """places for the keys that have none, never one of keep's: [(place, key)]"""
        keys = list(keys)
        keep, new = {self.at[k] for k in {*keep, *keys} if k in self.at}, [k for k in dict.fromkeys(keys) if k not in self.at]
        places = [p for p in self.free if p not in self.held] + [p for p in self.free if p in self.held and p not in keep]
        if len(places) < len(new):
            sys.exit(f"VRAM: {len(new)} tiles more, room for {len(places)}")
        out = []
        for place, key in zip(sorted(places[:len(new)]), new):
            if place in self.held:
                del self.at[self.held[place]]
            self.put(key, place)
            out.append((place, key))
        return out


def tile_chunks(new, most=7):
    """[(place, key)], by place, to chunks of VRAM; most: the tiles a chunk has at most"""
    out = []
    for place, key in new:
        if out and out[-1][0] + len(out[-1][1]) == place * 32 and len(out[-1][1]) < most * 32:
            out[-1][1].extend(tile_bytes(key))
        else:
            out.append((place * 32, bytearray(tile_bytes(key))))
    return [(at, bytes(data)) for at, data in out]


def cell_chunks(before, after, entry, columns=20, column=0, row=0):
    """the entries that change, as chunks (a few that do not between two that do go with them)"""
    out = []
    for y in range(len(after) // columns):
        changed = [x for x in range(columns) if before is None or before[y * columns + x] != after[y * columns + x]]
        while changed:
            first = end = changed.pop(0)
            while changed and changed[0] <= end + 4:
                end = changed.pop(0)
            out.append((CELLS_AT + ((y + row + 3) * 32 + 6 + column + first) * 2, words(entry(after[y * columns + x]) for x in range(first, end + 1))))
    return out


def by_vblank(chunks, most=VBLANK_BYTES):
    """the chunks in as few VBLANKs as they need, in order; one of tiles goes in two when the first part fits"""
    out, room, left = [], 0, list(chunks)
    while left:
        at, data = left.pop(0)
        fits = (room - CHUNK_BYTES) // 32 * 32
        if at < CELLS_AT and 0 < fits < len(data):
            left.insert(0, (at + fits, data[fits:]))
            data = data[:fits]
        cost = len(data) + CHUNK_BYTES
        if not out or cost > room:
            out.append([])
            room = most
        out[-1].append((at, data))
        room -= cost
    return out


def step(chunks, frames, name, cells=(), most=VBLANK_BYTES):
    """a step's chunks in so many VBLANKs, the last ones on the last; the name table's (cells) in one, when they fit"""
    parts = by_vblank(chunks, most)
    if cells:
        whole = by_vblank([*chunks, *cells])
        parts = whole if cells[0] in whole[-1] else parts + by_vblank(cells)
    if len(parts) > frames:
        sys.exit(f"{name}: a step needs {len(parts)} VBLANKs, not {frames}")
    return [[]] * (frames - len(parts)) + parts


def stream(vblanks):
    return [bytes((len(chunks),)) + b"".join(at.to_bytes(2, "little") + bytes((len(data) & 255,)) + data for at, data in chunks)
            for chunks in vblanks] + [bytes((STREAM_END,))]


def packed(data, window=1024, longest=65):
    """The tiles packed (src/ending.c's unpack): a byte of 8 flags, the lowest first, before what they are for: 1 a byte as it is, 0 two
    bytes, how far back (10 bits, the high 2 in the second byte) and how many (6 bits: 1 to 63 are 3 to 65); 0 is the end"""
    size, places = len(data), {}
    best = []
    for i in range(size):
        most, back = 0, 0
        for j in reversed(places.get(data[i:i + 3], ())):
            if i - j >= window or most == longest:
                break
            n = 3
            while n < longest and i + n < size and data[j + n] == data[i + n]:
                n += 1
            if n > most:
                most, back = n, i - j
        best.append((most, back))
        places.setdefault(data[i:i + 3], []).append(i)
    cost, take = [0] * (size + 1), [1] * size
    for i in range(size - 1, -1, -1):
        cost[i] = 9 + cost[i + 1]
        for n in range(3, best[i][0] + 1):
            if 17 + cost[i + n] < cost[i]:
                cost[i], take[i] = 17 + cost[i + n], n
    parts, i = [], 0
    while i < size:
        n = take[i]
        parts.append((1, data[i:i + 1]) if n == 1 else (0, bytes((best[i][1] & 255, best[i][1] >> 8 << 6 | n - 2))))
        i += n
    parts.append((0, b"\0\0"))
    return b"".join(bytes((sum(flag << k for k, (flag, _) in enumerate(parts[i:i + 8])),)) + b"".join(d for _, d in parts[i:i + 8])
                    for i in range(0, len(parts), 8))


def set_bytes(name, lines, cells, tiles, colour=lambda c: c):
    """a set's: tiles is a dict, tile to place, filled here"""
    entries = []
    for cell in cells:
        key, bits = lines.turned(cell)
        entries.append(tiles.setdefault(key, len(tiles)) | bits)
    eight = all(max(key) < 8 for key in tiles)
    data = b"".join(tile_bytes(key) for key in tiles)
    if eight:
        data = bytes(b for i, b in enumerate(data) if i & 3 != 3)
    return words([len(tiles) | eight << 15]) + lines.bytes(colour) + words(entries) + packed(data)


def cut(image, left, top, wide, high):
    """the image's 8x8 pieces that are not clear: {(x, y): its 64 colours}"""
    out = {}
    for y in range(0, high, 8):
        for x in range(0, wide, 8):
            piece = image[top + y:top + y + 8, left + x:left + x + 8]
            if (piece >= 0).any():
                out[x, y] = tuple(piece.ravel().tolist())
    return out


class Sprites:
    """frames of 8x8 pieces, their tiles from first on, each kept once"""

    def __init__(self, lines, first=SPRITES_FROM):
        self.lines, self.first, self.tiles, self.frames = lines, first, {}, []

    def frame(self, pieces):
        out, rows = bytearray((len(pieces),)), Counter()
        for (x, y), piece in pieces.items():
            key = tuple(0 if c == -1 else self.lines.sprite[c] for c in piece)
            out += bytes((x, y, self.tiles.setdefault(key, self.first + len(self.tiles)) - SPRITES_FROM))
            rows[y] += 1
        if rows and max(rows.values()) > 8:
            sys.exit(f"{self.lines.name}: {max(rows.values())} sprites in a line")
        self.frames.append(bytes(out))
        return len(self.frames) - 1

    def bytes(self):
        head, out = b"", b"".join(self.frames)
        at = len(self.frames) * 2
        for frame in self.frames:
            head += words([at])
            at += len(frame)
        return head + out

    def chunks(self):
        return tile_chunks([(n, key) for key, n in self.tiles.items()], 8)


def alone(images):
    """the different images among them, in the order they come: (them, each one's number)"""
    kept, numbers = [], []
    for image in images:
        same = [n for n, other in enumerate(kept) if other.shape == image.shape and (other == image).all()]
        if not same:
            kept.append(image)
        numbers.append(same[0] if same else len(kept) - 1)
    return kept, numbers


def boxed(layer, left, top, wide, high):
    return layer[top:top + high, left:left + wide]


def pieces_of(image):
    high, wide = image.shape
    return cut(np.pad(image, ((0, -high % 8), (0, -wide % 8)), constant_values=-1), 0, 0, wide, high)


class Out:
    def __init__(self):
        self.pieces, self.streams, self.defines, self.said = {}, {}, {}, []

    def write(self, out, first):
        """the streams one after the other, over as many banks as they need; the pieces where there is room"""
        banks, places = [bytearray()], {}
        for name, parts in self.streams.items():
            if len(banks[-1]) + len(parts[0]) + 1 > BANK:
                banks.append(bytearray())
            places[name] = len(banks) - 1, len(banks[-1])
            for part in parts:
                if len(banks[-1]) + len(part) + 1 > BANK:
                    banks[-1] += bytes((STREAM_NEXT,))
                    banks.append(bytearray())
                banks[-1] += part
        for name, data in sorted(self.pieces.items(), key=lambda item: -len(item[1])):
            if len(data) > BANK:
                sys.exit(f"ending: {name} is {len(data)} bytes")
            n = next((n for n, bank in enumerate(banks) if len(bank) + len(data) <= BANK), len(banks))
            if n == len(banks):
                banks.append(bytearray())
            places[name] = n, len(banks[n])
            banks[n] += data
        for n, bank in enumerate(banks):
            (out / f"ending_bank{first + n}.bin").write_bytes(bank)
        (out / "ending_data.h").write_text(
            "/* tools/convert_ending.py */\n" + "".join(f"#define {name}_BANK {first + bank}\n#define {name}_AT 0x{0x8000 + at:X}\n"
                                                        for name, (bank, at) in places.items())
            + "".join(f"#define {name} {value}\n" for name, value in self.defines.items()), encoding="utf-8")
        for line in self.said:
            print(line)
        print(f"the endings: {len(banks)} banks, {', '.join(str(len(bank)) for bank in banks)} bytes")


def stills(out):
    for name, frames in STILLS.items():
        for n, frame in enumerate(frames):
            cells = cells_of(shown(name, frame))
            lines = Lines(name, cells, 0)
            tiles = {}
            out.pieces[f"STILL_{name.upper()}_{n}"] = set_bytes(name, lines, cells, tiles)
            out.said.append(f"{name}'s picture {n}: {len(tiles)} tiles")


def fall(out):
    """the bad ending's fire coming down through the night, a cell every 4 frames, and Sonic and Tails's plane going past"""
    left = lambda x, y: x < 96 or x >= 240
    night = dump("bad", FALL[0])
    bare = over(np.full((256, 256), night.back), night.plane(2))[TOP:TOP + HEIGHT, :WIDTH]
    # its light on the ground, which spa shows every other time, by half of its points
    half = np.where((np.add.outer(np.arange(256), np.arange(256)) % 2 == 0) | (np.arange(256)[:, None] < 108), 0, -1)
    screens = [over(np.full((256, 256), k.back), k.plane(2), k.plane(1), np.where(half == 0, k.sprites(left), -1))[TOP:TOP + HEIGHT, :WIDTH]
               for k in (dump("bad", frame) for frame in FALL)]
    right = lambda x, y: 96 <= x < 240
    planes, order = alone([boxed(dump("bad", frame).sprites(right), 111 - (frame - 1500 + 1) // 2, 7, 47, 48) for frame in CROSS])
    all_cells = [cells_of(screen) for screen in [bare, *screens]]
    lines = Lines("fall", {cell for cells in all_cells for cell in cells}, night.back, {int(c) for p in planes for c in p.ravel()} - {-1})
    sprites, tiles = Sprites(lines), {}
    for plane in planes:
        sprites.frame(pieces_of(plane))
    out.pieces["NIGHT"] = set_bytes("fall", lines, all_cells[0], tiles)
    out.pieces["NIGHT_PLANE"] = sprites.bytes()
    vram = Vram([*range(len(tiles), SPRITES_FROM), *range(SPRITES_FROM + len(sprites.tiles), VRAM_TILES)])
    for key, at in tiles.items():
        vram.put(key, at)
    entry = lambda cell: vram.at[lines.turned(cell)[0]] | lines.turned(cell)[1]
    parts, sent = [], 0
    for before, after in zip(all_cells, all_cells[1:]):
        keys = lambda cells: [lines.turned(cell)[0] for cell in cells]
        new = vram.need(keys(after), {*keys(before), *tiles})
        sent += len(new)
        parts += step(tile_chunks(new), 4, "fall", cell_chunks(before, after, entry))
    out.streams["NIGHT_FIRE"] = stream(parts)
    out.streams["NIGHT_SPRITES"] = stream(by_vblank(sprites.chunks(), 10000))
    out.said.append(f"the fire: {len(tiles)} tiles and {sent} more, the plane's {len(sprites.tiles)} in {len(planes)} frames {order}")


def blast(out):
    """the explosion, its light in two colours by turns: a colour here is what it is in each"""
    low = lambda x, y: y >= 60
    high = lambda x, y: y < 60
    a, b = (dump("bad", BLAST[n]) for n in (0, 2))
    see = lambda k, keep: over(np.full((256, 256), k.back), k.plane(2), k.plane(1), k.sprites(keep))
    pair = lambda one, two: np.where((one >= 0) & (two >= 0), one | two << 12, -1)
    both = pair(see(a, low), see(b, low))[TOP:TOP + HEIGHT, :WIDTH]
    planes = alone([boxed(dump("bad", frame).sprites(high), 41 - (frame - BLAST[0] + 1) // 2, 7, 47, 48) for frame in BLAST])[0]
    # the plane's propeller has 3 steps and it is lit by turns too: planes are step 0 in the first light, 1 in each, 2 in the second
    first, second = {}, {}
    for c, d in zip(planes[2].ravel().tolist(), planes[1].ravel().tolist()):
        first.setdefault(c, Counter())[d] += 1
        second.setdefault(d, Counter())[c] += 1
    whole = lambda p, light: np.array([[-1 if c == -1 else (first[c].most_common(1)[0][0] << 12 | c if light == 0 else c << 12 | second[c].most_common(1)[0][0])
                                        for c in row] for row in p.tolist()])
    planes = [whole(planes[0], 0), whole(planes[2], 0), whole(planes[3], 1)]
    cells = cells_of(both)
    lines = Lines("blast", cells, Counter(c for cell in cells for c in cell).most_common(1)[0][0], {int(c) for p in planes for c in p.ravel()} - {-1})
    sprites, tiles = Sprites(lines), {}
    for plane in planes:
        sprites.frame(pieces_of(plane))
    out.pieces["BLAST"] = set_bytes("blast", lines, cells, tiles, lambda c: c & 0xFFF)
    out.pieces["BLAST_FLASH"] = lines.bytes(lambda c: c >> 12)
    out.pieces["BLAST_PLANE"] = sprites.bytes()
    out.streams["BLAST_SPRITES"] = stream(by_vblank(sprites.chunks(), 10000))
    out.said.append(f"the blast: {len(tiles)} tiles, the plane's {len(sprites.tiles)}")


PANEL = 10                                      # the credits' text is in the columns from this one on, a column of black first
TEXT_COLUMNS = 9
SKY_FLOWN, SKY_END = 48, 72                     # how far the sky has gone right when the panel comes, and when the word does
ROLL_STEP = 2                                   # pixels
WORD_FRAMES = 5                                 # the word comes up a cell in these


def roll_text():
    """The credits' text, whole: the panel's lines one under the other, 72 wide, on rows of 8"""
    found, last, high = {}, None, 0
    for frame in ROLL:
        k = dump("bad", frame)
        y0 = k.scroll(1)[1]
        high += 0 if last is None else (y0 - last) % 256
        last = y0
        for y, line in enumerate(k.plane(1)[:152, 84:84 + TEXT_COLUMNS * 8]):
            if (line > 0).any():
                found[high + y] = np.maximum(line, 0)
    rows = range(min(found) // 8 * 8 if 0 else min(found), max(found) + 1)
    out = np.zeros((len(rows), TEXT_COLUMNS * 8), int)
    for y, line in found.items():
        out[y - rows[0]] = line
    return np.pad(out, ((0, -len(out) % 8), (0, 0)))


def centred(image):
    high, wide = image.shape
    top, left = (20 - high) // 2, (20 - wide) // 2
    return np.pad(image, ((top, 20 - high - top), (left, 20 - wide - left)), constant_values=-1)


def credits(out):
    sky_of = dump("bad", SKY)
    turned = lambda gone: over(np.full((256, 256), sky_of.back), sky_of.plane(2, (-gone % 256, 0)))[TOP:TOP + HEIGHT]
    text = roll_text()
    # the plane with Sonic on it, the plane alone in the same box, and him in a ball
    riding = alone([boxed(dump("bad", frame).sprites(), dump_left(frame), 46, 63, 58) for frame in PLANE])[0]
    low = lambda x, y: y >= 96
    alone_ = alone([np.pad(boxed(dump("bad", frame).sprites(), 12, 103, 63, 41), ((17, 0), (0, 0)), constant_values=-1) for frame in JUMP])[0]
    balls = []
    for frame in JUMP:
        layer = dump("bad", frame).sprites()[:102]
        ys, xs = np.nonzero(layer >= 0)
        balls.append(centred(layer[ys.min():ys.max() + 1, xs.min():xs.max() + 1]))
    balls = alone(balls)[0][:4]
    used = {int(c) for p in (*riding, *alone_, *balls) for c in p.ravel()} - {-1}
    flown, end = turned(SKY_FLOWN), turned(SKY_END)[:, :WIDTH]
    left = cells_of(flown[:, :PANEL * 8])
    word_layer = dump("bad", JUMP[-1]).plane(1)[TOP:TOP + HEIGHT, :WIDTH]
    ys = np.nonzero((word_layer >= 0).any(1))[0]
    top_row, rows = int(ys.min()) // 8, int(ys.max()) // 8 - int(ys.min()) // 8 + 1
    word = np.full((HEIGHT + rows * 8, WIDTH), -1)
    word[HEIGHT:] = word_layer[top_row * 8:(top_row + rows) * 8]
    screens = [over(end, np.roll(word, -8 * n, 0)[:HEIGHT]) for n in range(18 - top_row + 1)]
    whole_sky = cells_of(turned(0))              # its 32 columns
    phases = [cells_of(np.pad(text, ((8, 8), (0, 0)))[p:p + len(text) + 8]) for p in range(0, 8, ROLL_STEP)]
    black = (0,) * 64
    every = {*whole_sky, *(cell for screen in screens for cell in cells_of(screen)), *(cell for phase in phases for cell in phase)}
    lines = Lines("credits", every, sky_of.back, used, [(0xFFF, 0x08F), (0, 0)])
    out.said.append(f"the credits: {len(text)} lines, {len(riding)}, {len(alone_)} and {len(balls)} frames; the word from row {top_row}, {rows} rows")
    key_of = lambda cell: lines.turned(cell)[0]
    # the sky: what the text leaves of it first
    tiles = {}
    for cell in left:
        tiles.setdefault(key_of(cell), len(tiles))
    tiles.setdefault(key_of(black), len(tiles))
    stay = len(tiles)
    first_view = [whole_sky[y * 32 + x] for y in range(18) for x in range(20)]
    for cell in whole_sky:
        tiles.setdefault(key_of(cell), len(tiles))
    sky_tiles = dict(tiles)
    entry = lambda cell: tiles[lines.turned(cell)[0]] | lines.turned(cell)[1]
    out.pieces["SKY"] = set_bytes("credits", lines, first_view, tiles)
    out.pieces["SKY_CELLS"] = words(entry(cell) for cell in whole_sky)
    out.defines["BLACK_CELL"] = entry(black)
    sprites = Sprites(lines)
    for image in (*riding, *alone_, *balls):
        sprites.frame(pieces_of(image))
    out.pieces["RIDE"] = sprites.bytes()
    out.streams["RIDE_TILES"] = stream(by_vblank(sprites.chunks(), 10000))
    out.defines |= {"RIDE_ALONE": len(riding), "RIDE_BALLS": len(riding) + len(alone_), "RIDE_BALL_COUNT": len(balls)}
    # the text over the rest
    after = SPRITES_FROM + len(sprites.tiles)
    room = [*range(stay, SPRITES_FROM), *range(after, VRAM_TILES)]
    # a row at a time, before it comes in at the bottom: its tiles in each of its places, over the ones no row on the screen has
    count = len(phases[0]) // TEXT_COLUMNS
    row_cells = [[phase[row * TEXT_COLUMNS + x] for phase in phases for x in range(TEXT_COLUMNS)] for row in range(count)]
    vram = Vram(room)
    for key, at in tiles.items():
        if at < stay:
            vram.put(key, at)
    parts, entries, most, sent = [], [], 0, 0
    for row, cells in enumerate(row_cells):
        near = {key_of(cell) for other in row_cells[max(row - 18, 0):row] for cell in other}
        new = vram.need(map(key_of, cells), near)
        most, sent = max(most, len(near)), sent + len(new)
        parts += step(tile_chunks(new), len(phases) * 2, "the credits' text", most=TEXT_BYTES)
        entries += [vram.at[key_of(cell)] | lines.turned(cell)[1] for cell in cells]
    out.streams["TEXT_TILES"] = stream(parts)
    out.pieces["TEXT"] = words(entries)
    text_said = f"{sent}, {most} at a time at most, in {len(room)}"
    out.defines |= {"TEXT_ROWS": count, "TEXT_COLUMNS": TEXT_COLUMNS, "TEXT_PLACES": len(phases), "PANEL": PANEL, "SKY_FLOWN": SKY_FLOWN,
                    "SKY_END": SKY_END}
    out.streams["SKY_TILES"] = stream(by_vblank(tile_chunks([(n, k) for k, n in sky_tiles.items() if n >= stay])))
    # the word comes up
    vram = Vram([*range(0, SPRITES_FROM), *range(after, VRAM_TILES)])
    for key, at in sky_tiles.items():
        vram.put(key, at)
    views = [cells_of(screen) for screen in screens]
    always = {key_of(cell) for cell in views[0]}
    entry = lambda cell: vram.at[key_of(cell)] | lines.turned(cell)[1]
    parts, sent = [], 0
    column = SKY_END // 8                       # the picture's place in the name table, scrolled
    for before, now in zip(views, views[1:]):
        new = vram.need([key_of(cell) for cell in now], {*map(key_of, before), *always})
        sent += len(new)
        cells = []
        for at, data in cell_chunks(before, now, entry):
            row_at, x = (at - CELLS_AT) // 64, (at - CELLS_AT) % 64 // 2 - column
            for first, wide in ((x % 32, min(len(data) // 2, 32 - x % 32)), (0, len(data) // 2 - min(len(data) // 2, 32 - x % 32))):
                if wide:
                    cells.append((CELLS_AT + row_at * 64 + first * 2, data[:wide * 2]))
                    data = data[wide * 2:]
        parts += step(tile_chunks(new), WORD_FRAMES, "the word", cells)
    out.streams["WORD"] = stream(parts)
    out.said.append(f"the sky: {len(sky_tiles)} tiles, {stay} with the text; the text's {text_said}, the sprites' {len(sprites.tiles)}, "
                    f"the word's {sent} in {len(views) - 1} steps")


def dump_left(frame):
    layer = dump("bad", frame).sprites()
    return int(np.nonzero((layer >= 0).any(0))[0].min())


def poses(out):
    """how each ending ends: the picture with the word, its rows without it, its rows with THANKS FOR YOUR PLAYING, which comes up as
    sprites, half of them at a time (it is 12 wide)"""
    sky = dump("bad", SKY)
    base = over(np.full((256, 256), sky.back), sky.plane(2, (-SKY_END % 256, 0)))
    screens, thanks = {}, np.full((HEIGHT, WIDTH), -1)
    for name in ("bad", "good"):
        views = [over(base, *planes)[TOP:TOP + HEIGHT, :WIDTH] for k, end in ((dump(name, POSE[name]), dump(name, THANKS[name])),)
                 for planes in ((k.plane(1), k.sprites()), (end.plane(1), end.sprites()), (dump(name, WORDLESS[name]).plane(1), k.sprites()))]
        screens[name] = views
        thanks = np.where(views[0] != views[1], views[1], thanks)
    ys, xs = np.nonzero(thanks >= 0)
    left, top = int(xs.min()), int(ys.min())
    thanks = thanks[top:ys.max() + 1, left:xs.max() + 1]
    halves = [{at: c for at, c in pieces_of(thanks).items() if at[0] // 8 % 2 == n} for n in (0, 1)]
    out.defines |= {"THANKS_X": left, "THANKS_Y": top, "THANKS_ROW": top // 8, "THANKS_ROWS": ys.max() // 8 - top // 8 + 1}
    ys = np.nonzero(np.any([full != wordless for full, _, wordless in screens.values()], (0, 2)))[0]
    word = int(ys.min()) // 8, int(ys.max()) // 8 + 1
    for name, (full, with_text, wordless) in screens.items():
        cells = cells_of(full) + cells_of(with_text[top // 8 * 8:(top // 8 + out.defines["THANKS_ROWS"]) * 8]) + cells_of(wordless[word[0] * 8:word[1] * 8])
        out.defines |= {"WORD_ROW": word[0], "WORD_ROWS": word[1] - word[0]}
        lines, tiles = Lines(name + "'s end", cells, sky.back, {0xFFF, 0}, near=True), {}
        out.pieces[f"POSE_{name.upper()}"] = set_bytes(name, lines, cells, tiles)
        sprites = Sprites(lines, max(len(tiles), SPRITES_FROM))
        for half in halves:
            sprites.frame(half)
        out.pieces[f"THANKS_{name.upper()}"] = sprites.bytes()
        out.streams[f"THANKS_{name.upper()}_TILES"] = stream(by_vblank(sprites.chunks(), 10000))
        out.said.append(f"{name}'s end: {len(tiles)} tiles and {len(sprites.tiles)}, "
                        + ", ".join(f"{a:03X} as {b:03X}" for a, b in lines.merged.items()))


def get_more(out):
    k = dump("bad", EGGMAN[0])
    text = over(np.full((256, 256), k.back), k.plane(2), k.plane(1))[TOP:TOP + HEIGHT, :WIDTH]
    eggman = alone([boxed(dump("bad", frame).sprites(), 67, 38, 27, 43) for frame in EGGMAN])[0]
    cells = cells_of(text)
    lines, tiles = Lines("get more", cells, k.back, {int(c) for e in eggman for c in e.ravel()} - {-1}), {}
    sprites = Sprites(lines)
    for image in eggman:
        sprites.frame(pieces_of(image))
    out.pieces["MORE"] = set_bytes("get more", lines, cells, tiles)
    out.pieces["EGGMAN"] = sprites.bytes()
    out.streams["EGGMAN_TILES"] = stream(by_vblank(sprites.chunks(), 10000))
    out.said.append(f"get more: {len(tiles)} tiles, Eggman's {len(sprites.tiles)} in {len(eggman)} frames")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    out = Out()
    stills(out)
    fall(out)
    blast(out)
    credits(out)
    poses(out)
    get_more(out)
    import convert_ruin                         # (it uses this file's)
    convert_ruin.ruin(out)
    convert_ruin.plane(out)
    import convert_chaos
    convert_chaos.chaos(out)
    out.write(args.out, args.first_bank)


if __name__ == "__main__":
    main()
