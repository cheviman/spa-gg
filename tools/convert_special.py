"""convert_special.py - The special stage out of the Pocket's ROM, for src/special_stage.c.

The tube is a film: 51 views (and the bend's ones mirrored) of 20x18 cells, each two planes of the Pocket's put in one picture. The
three kinds of colours of the stages are the same pictures with other colours: a pixel here is the three colours it has, and
gets one of the 16 entries of the background's line; each view has its line for each kind.

  tiles    the views' 8x8 tiles, one for those that are the same turned (or nearly: MERGED), then the sprites', by number: 512 a bank
  places   each tile of the views has its place in VRAM for good: two that can be there at once (a view and the one after it) never
           share it, so that the next view's come in while the one before is shown
  views    a view's tiles (their numbers) and its name table (20x18 words)
  objects  where an object is on the screen at each step of its way (30 of them), for each angle the stages use and each way the tube
           goes: spa's own sums (SSGetScrPos, SSTubeBend), done here; its size, or FFh when the tube hides it
  the rest the tube's and the stages' scripts, Sonic's places round the tube, the sprites' frames, the messages

  py -3.10 tools/convert_special.py OUT --first-bank N         (numpy: not the threads' Python)
Files: special_bankN.bin and special_data.h.
"""
import argparse
import math
import random
import sys
import time
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
from convert_objects import letter, named_layouts, palette_of, picture  # noqa: E402
from convert_player import CARTRIDGE_BASE, ORIENTATIONS, PLAYER_SPR_LIST, build_composite  # noqa: E402
from gg_format import encode_tile  # noqa: E402
from object_frames import HUD_LETTERS  # noqa: E402

DECOMP = SPA_DECOMP
PICTURES = Path(__file__).resolve().parents[1] / "build" / "pictures"
TABLES = DECOMP / "assets/tables/special_stage.txt"
SCRIPTS = DECOMP / "assets/scripts/special_stage.txt"
BANK = 0x4000
SIDE_ROOM = 9000                                # what goes after the last tiles: the bends' places and part of the results' tiles
TOP = 8                                         # the Pocket's line at the top of the Game Gear's screen (152 lines there, 144 here)
MERGED = 30                                     # two tiles this near (the sum of their channels' differences, squared) are one
# colours (of the three kinds) that go with a neighbour, so that a view fits a line: some of the sky's steps, and in the bend up's
# first views, where a second ramp comes in, that one's rarest
SAME = {(0xF90, 0xFFA, 0xFBF): (0xFA0, 0xFFC, 0xFCF), (0xFB0, 0xFFE, 0xFDF): (0xFC0, 0xFFF, 0xFEF),
        (0x139, 0x34A, 0x960): (0x35B, 0x45C, 0xA80), (0x24A, 0x34B, 0x970): (0x35B, 0x45C, 0xA80),
        (0x830, 0x405, 0x600): (0x950, 0x507, 0x800), (0x840, 0x506, 0x700): (0x950, 0x507, 0x800)}
KINDS = "ABC"
STAGE_KINDS = (0, 0, 1, 1, 2, 2, 0, 0)          # SSPalOfs_Main
EMERALDS = (0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x97, 0x99)
WAYS = {"straight": 0, "right": 1, "left": 2, "up": 3, "down": 4}
AGES = 30                                       # an object's steps, from depth 32h to FAh

# the sprites' line: 12 colours, the emerald's two and the green of the shoes in his last poses
WHITE, BLUE, BLACK, SKIN, RED, GOLD, YELLOW, BROWN, GREY, GREEN, DARK, ORANGE = (
    0xFFF, 0xF55, 0x000, 0x2CF, 0x00F, 0xFC5, 0x0FF, 0x04A, 0xDDD, 0x0E0, 0x060, 0x04F)
SPRITE_LINE = (WHITE, BLUE, BLACK, SKIN, RED, GOLD, YELLOW, BROWN, GREY, GREEN, DARK, ORANGE)
EMERALD, SHOES = 13, 15
# Tails, whom spa has no drawings of here: his act's ones. His run is his way up from a spring, seen from behind with his two tails,
# turned to the tube's side; his ball is Sonic's in his colours; then his pose with the emerald, and how he takes it when he fails.
# His colours: PlrPal_AWater's second pair, the orange in the entry of the green (SHOES; special_stage.c puts it there)
TAILS_RUN, TAILS_POSES = (0x4B, 0x4C, 0x4D, 0x4C, 0x4B), (0x53, 0x79, 0x7C, 0x7E)
TAILS_COLOURS = (0xFFF, 0x080, 0x000, 0x04F, 0xFC5, 0xF55)
TAILS_ORANGE = 0x08F
# the results' emeralds: their colours, which go in the second line
EMERALD_COLOURS = {(0, 0, 255), (0, 204, 255), (0, 136, 0), (0, 255, 0), (255, 0, 0), (255, 170, 170), (255, 136, 0), (238, 0, 238),
                   (255, 187, 255), (153, 153, 153), (221, 221, 221)}

# VRAM: the views' tiles from 0; the sprites' in what is left, by number from 256: before the second name table, and in the lines
# of both tables that the screen does not show
SPRITES_END = 390                               # the ones that stay from 10 after the views', then in the holes' rest
SHARED_AT, SHARED = 430, 24                     # what comes and goes: blast, flower, emerald, the messages'
SONIC_AT, SONIC = 490, 14
STATIC_HOLES = ((426, 430), (506, 508))


def word(rom, at):
    return rom[at] | rom[at + 1] << 8


def tubes():
    """{tube: [(command, arguments)]} and {palettes' list: {line: palette}}"""
    out, lists, at = {}, {}, None
    for line in TABLES.read_text(encoding="utf-8").splitlines():
        words = line.split()
        if not line.startswith("\t"):
            at = None
            if words[:1] == ["tube"]:
                at = out.setdefault(words[1], [])
            elif words[:1] == ["palettes"]:
                at = lists.setdefault(words[1], {})
        elif isinstance(at, dict) and words[0] == "palette":
            line_id, number = words[1].split(":")
            at[int(line_id)] = int(number, 16)
        elif isinstance(at, list):
            at.append((words[0], words[1:]))
    return out, lists


def plane(rom, tiles, layout):
    """rows of (palette, index) by pixel of a plane's view"""
    tiles, layout = (int(s.split("_")[1], 16) - CARTRIDGE_BASE for s in (tiles, layout))
    count, wide, high = word(rom, tiles), rom[layout], rom[layout + 1]
    rows = [[None] * (wide * 8) for _ in range(high * 8)]
    for n in range(wide * high):
        entry = word(rom, layout + 4 + 2 * n)
        tile, palette = entry & 0x1FF, entry >> 9 & 15
        assert tile < count, (tile, count)
        for y in range(8):
            bits = word(rom, tiles + 2 + tile * 16 + 2 * (7 - y if entry & 0x4000 else y))
            for x in range(8):
                index = bits >> 2 * (x if entry & 0x8000 else 7 - x) & 3
                rows[n // wide * 8 + y][n % wide * 8 + x] = (palette, index)
    return rows


def compose(rom, view, palettes):
    """the picture: the first plane over the second, and the backdrop"""
    front, back = plane(rom, view[1], view[3]), plane(rom, view[2], view[4])
    colours = {n: palette_of(rom, p) for n, p in palettes.items()}
    out = []
    for y in range(TOP, TOP + 144):
        row = []
        for x in range(160):
            p, i = front[y][x]
            c = colours[16 + p][i - 1] if i and 16 + p in colours else None
            if c is None and y < len(back) and x < len(back[0]):
                p, i = back[y][x]
                c = colours[32 + p][i - 1] if i else None
            row.append(colours[48][0] if c is None else c)
        out.append(row)
    return out


def turned(tile):
    """as it is, H, V, both: a tile's 64 pixels"""
    return (tile, tuple(tile[y * 8 + 7 - x] for y in range(8) for x in range(8)),
            tuple(tile[(7 - y) * 8 + x] for y in range(8) for x in range(8)), tile[::-1])


class Tube:
    """the views, by number, and the tube's scripts with them"""
    def __init__(self, rom):
        self.scripts, lists = tubes()
        self.views, self.nodes = {}, {}         # {(arguments, changed colours): number}; {(tube, line): (view, mirrored)}
        for tube, lines in self.scripts.items():
            changed = 0
            for n, (command, words) in enumerate(lines):
                if command == "palettes":
                    changed = int(words[1] == "SSPalOfs_1")
                elif command == "view":
                    key = (tuple(["0", *words[1:]]), changed)
                    self.nodes[tube, n] = (self.views.setdefault(key, len(self.views)), int(words[0]))
        self.pictures = []
        for (view, changed) in self.views:
            kinds = [compose(rom, view, lists["SSPalMain_" + k] | (lists["SSPal1_" + k] if changed else {})) for k in KINDS]
            self.pictures.append([[SAME.get(c, c) for c in zip(*(kind[y] for kind in kinds))] for y in range(144)])
        self.next = set()
        for at in self.nodes:
            for to in self.after(at[0], at[1] + 1, ()):
                self.next.add((self.nodes[at][0], self.nodes[to][0]))

    def after(self, tube, n, seen):
        """the views that can come after a line of a tube's script"""
        while (tube, n) not in seen:
            seen += ((tube, n),)
            if n == len(self.scripts[tube]):
                assert tube == "Tube_Straight1"
                tube, n = "Tube_Straight2", 0
                continue
            command, words = self.scripts[tube][n]
            if command == "view":
                yield tube, n
                return
            if command == "jump-if":
                yield from self.after(words[1], 0, seen)
            if command == "jump":
                tube, n = words[1], 0
            else:
                n += 1


def merged_tiles(pictures):
    """the views' tiles, those that are the same turned (or near) as one: [tile], and each view's cells (tile, turn)"""
    count, cells, there = defaultdict(int), [], {}
    for rows in pictures:
        look = {colour for row in rows for colour in row}
        cells.append([tuple(rows[y + j][x + i] for j in range(8) for i in range(8)) for y in range(0, 144, 8) for x in range(0, 160, 8)])
        for cell in cells[-1]:
            key = min(turned(cell))
            count[key] += 1
            there[key] = there.get(key, look) & look
    keys = sorted(count, key=lambda key: (-count[key], key))
    channels = lambda tile: [[c[0] >> s & 15 for s in (0, 4, 8)] for c in tile]
    turns = np.array([[channels(t) for t in turned(key)] for key in keys], np.int16)
    held, kept, to = np.zeros((len(keys), 64, 3), np.int16), [], {}
    for n, key in enumerate(keys):
        best = min(((int(d[i]), int(i)) for f in range(4) for d in [((held[:len(kept)] - turns[n][f]) ** 2).sum(axis=(1, 2))]
                    for i in np.nonzero(d <= MERGED)[0] if set(kept[i]) <= there[key]), default=None)   # (none of its colours new there)
        if best:
            to[key] = best[1]
        else:
            held[len(kept)] = turns[n][0]
            to[key] = len(kept)
            kept.append(key)
    out = []
    for view in cells:
        out.append([])
        for cell in view:
            tile, look = to[min(turned(cell))], np.array(channels(cell), np.int16)
            off = [int(((np.array(channels(t), np.int16) - look) ** 2).sum()) for t in turned(kept[tile])]
            assert min(off) <= MERGED
            out[-1].append((tile, off.index(min(off))))
    return kept, out


def coloured(near, seconds=0, first=None):
    """a number for each that no other near it has, few of them: by how many near ones they have, then again and again by the numbers'"""
    def greedy(order):
        out = {}
        for x in order:
            used = {out[y] for y in near[x] if y in out}
            out[x] = next(k for k in range(len(near)) if k not in used)
        return out
    best = now = greedy(first or sorted(near, key=lambda x: (-len(near[x]), x)))
    dice = random.Random(1)
    for _ in range(seconds):                    # (rounds: the same ROM every time)
        classes = defaultdict(list)
        for x, k in now.items():
            classes[k].append(x)
        classes, throw = list(classes.values()), dice.random()
        if throw < .4:
            classes.reverse()
        elif throw < .7:
            classes.sort(key=lambda c: -len(c))
        else:
            dice.shuffle(classes)
        now = greedy([x for c in classes for x in c])
        if max(now.values()) < max(best.values()):
            best = now
    return best


def planes(tile, entry):
    out = bytearray()
    for y in range(8):
        for plane in range(4):
            out.append(sum((entry[tile[y * 8 + x]] >> plane & 1) << 7 - x for x in range(8)))
    return bytes(out)


# ---- the sprites

def cells_of(image, grid=None):
    """{(x, y): 64 colours} of a picture, on the grid that needs the fewest 8x8 cells"""
    if not image:
        return {}
    left, top, best = min(x for x, _ in image), min(y for _, y in image), None
    for ox, oy in [grid] if grid else [(x, y) for y in range(8) for x in range(8)]:
        out = {}
        for (x, y), colour in image.items():
            cx, cy = (x - left + ox) // 8 * 8 + left - ox, (y - top + oy) // 8 * 8 + top - oy
            out.setdefault((cx, cy), [None] * 64)[(y - cy) * 8 + x - cx] = colour
        if best is None or len(out) < len(best):
            best = out
    return {at: tuple(best[at]) for at in sorted(best, key=lambda at: (at[1], at[0]))}


def grid(image):
    """{(column, row): 64 colours}: a picture by the screen's cells"""
    out = {}
    for (x, y), colour in image.items():
        out.setdefault((x // 8, y // 8), [None] * 64)[y % 8 * 8 + x % 8] = colour
    return out


def moved(image, dx, dy):
    return {(x + dx, y + dy): c for (x, y), c in image.items()}


def part(image, low, high):
    return {(x, y): c for (x, y), c in image.items() if low <= x < high}


def tilted(image, turns, centre, to):
    """the picture turned so many eighths to the right round its centre, which goes to another point"""
    a, out = turns * math.pi / 4, {}
    for y in range(-28, 29):
        for x in range(-28, 29):
            at = (round(x * math.cos(a) + y * math.sin(a) + centre[0]), round(-x * math.sin(a) + y * math.cos(a) + centre[1]))
            if at in image:
                out[x + to[0], y + to[1]] = image[at]
    return out


def middle(images):
    xs, ys = [x for image in images for x, _ in image], [y for image in images for _, y in image]
    return round((min(xs) + max(xs)) / 2), round((min(ys) + max(ys)) / 2)


class Sprites:
    def __init__(self, rom):
        named = named_layouts(DECOMP / "assets/sprites")
        pic = lambda *layers: picture(rom, layers, named)
        turn = lambda image, flip: ORIENTATIONS[flip](image)
        self.static, self.streams = {}, {}
        s = self.static                          # the ones that stay in VRAM
        for i in range(20):
            s[f"ring{i}"] = pic((f"SSLostRing_f{i}", 0x9D))
        for i in range(5):
            s[f"bomb{i}"] = pic((f"ssobj_f{i}", 0x9C))
        for i in range(15):                     # the shadows: under, on the left, on the right
            s[f"shadow{i}"] = turn(pic((f"ssobj_f{25 + (i if i < 10 else i - 5)}", 0)), 2 if i >= 10 else 0)
        for i in range(7):
            s[f"spark{i}"] = pic((f"ssobj_f{35 + i}", 0x9D))
        s["counter"] = pic(("SSRingCnt_f0", 8))
        t = self.streams                        # the ones that come when they are shown
        run = lambda pose, face: turn(pic((f"SpcStgSonic_f{pose * 6 + (0, 1, 2, 1)[face & 3]}", 1),
                                          (f"SpcStgSonic_f{pose * 6 + 3 + (0, 1, 2, 1)[face & 3]}", 0)), (3, 3, 3, 1, 0, 0, 0, 2)[face])
        for pose in range(5):
            for face in range(8):
                t[f"sonic{pose * 8 + face}"] = run(pose, face)
        for i in range(6):                      # the jump's two, the emerald's, the fail's three
            t[f"sonic{40 + i}"] = pic((f"SSSonic_f{2 * i}", 1), (f"SSSonic_f{2 * i + 1}", 0))
        def tails(fid):
            at = PLAYER_SPR_LIST + fid * 8 + 4 - CARTRIDGE_BASE
            return {xy: TAILS_COLOURS[c - 1] for xy, c in build_composite(rom, CARTRIDGE_BASE | word(rom, at), CARTRIDGE_BASE | word(rom, at + 2)).items()}
        runs = [tails(fid) for fid in TAILS_RUN]
        for pose, image in enumerate(runs):
            for face in range(8):               # (0 his head to the right, 1 up and right, 2 up: Sonic's pictures' ways, and turned as his)
                way = (0, 1, 2, 1)[face & 3]
                to = middle([pic((f"SpcStgSonic_f{p * 6 + way}", 1), (f"SpcStgSonic_f{p * 6 + 3 + way}", 0)) for p in range(5)])
                t[f"tails{pose * 8 + face}"] = turn(tilted(image, 2 - way, middle(runs), to), (3, 3, 3, 1, 0, 0, 0, 2)[face])
        for i in range(2):
            t[f"tails{40 + i}"] = {at: {BLUE: TAILS_COLOURS[1], GOLD: YELLOW}.get(c, c) for at, c in t[f"sonic{40 + i}"].items()}
        for i, fid in enumerate(TAILS_POSES):   # (his feet where Sonic's are)
            image, his = tails(fid), t[f"sonic{42 + i}"]
            t[f"tails{42 + i}"] = moved(image, middle([his])[0] - middle([image])[0], max(y for _, y in his) - max(y for _, y in image))
        faces = [((0, 1, 2, 1, 0, 1, 2, 1)[f], (3, 3, 3, 1, 0, 0, 0, 2)[f], at) for f, at in enumerate(
            ((15, 0), (11, -11), (0, -15), (-11, -11), (-15, 0), (-11, 11), (0, 15), (11, 11)))]
        for f, (n, flip, (dx, dy)) in enumerate(faces):     # his shadow by where he is round the tube, then in a jump
            t[f"under{f}"] = moved(turn(pic((f"SpcStgPlrShadow_f{n}", 0)), flip), dx, dy)
        for f, (n, flip) in enumerate(((0, 2), (1, 2), (2, 0), (1, 0), (0, 0))):
            t[f"under{8 + f}"] = turn(pic((f"SpcStgPlrShadow_f{n}", 0)), flip)
        for i in range(4):
            t[f"blast{i}"] = pic((f"BossExplodeLd_f{i}", 0x15C))
        for i in range(15):
            t[f"flower{i}"] = pic((f"ssobj_f{10 + i}", 0x9E))
        for i in range(5):
            t[f"emerald{i}"] = {at: {0xF00: EMERALD, 0xFC0: EMERALD + 1}.get(c, c) for at, c in pic((f"ssobj_f{5 + i}", 0x95)).items()}
        for i in range(10):
            t[f"digit{i}"] = pic((f"hud_f{61 + i}", 8))
        letter = lambda i: pic((f"SSMsg_f{i}", 0x90))
        for i, n in enumerate("STAR"):
            t["big" + n] = letter(i)
        flag = self.narrow(letter(4), [-40, 40], 16)     # (2 sprites wide, not 3: with the T and the R a line has 8)
        t["flag"], t["flag_back"] = turn(flag, 2), flag
        for i, n in enumerate("GETRINS"):
            t["small" + n] = letter(5 + i)
        t["bang"] = letter(12)
        for i in range(10):
            t[f"number{i}"] = letter(13 + i)
        t["clear"] = self.narrow(pic(("SSClrMsg1_f0", 0x90)), [-80, -31, -15, 1, 17, 38, 80], 64)    # CLEAR!, in a line's 8 sprites
        self.got = moved(pic(("SSClrMsg2_f0", 0x90)), 81, 8)     # GOT A CHAOS EMERALD!: in the name table, over the still tube
        few = moved(pic(("special_stage_f1", 0x7D)), 0, 30)      # NOT ENOUGH, 9 sprites wide, in 8, and RINGS... (under the hand)
        few = [self.narrow({at: c for at, c in few.items() if at[1] < 34}, [-39, -31, -23, -8, 1, 9, 17, 25, 33, 42], 64, {2: 4}),
               {at: c for at, c in few.items() if at[1] >= 34}]
        hand = pic(("special_stage_f2", 0x7D))
        t["cool"] = [hand, moved(pic(("special_stage_f0", 0x7D)), 0, 24)]
        hand = turn(hand, 1)                     # (its thumb in a cell of its own: 24 tiles in all)
        t["few"] = [{at: c for at, c in hand.items() if at[1] < 15}, {at: c for at, c in hand.items() if at[1] >= 15}, *few]
        self.build()

    @staticmethod
    def narrow(image, edges, width, gaps={}):
        """the picture with its letters, cut at the edges, made as many columns less wide as it takes: each time, from the widest one,
        the column most like the next; gaps: the empty columns after a letter"""
        letters = []
        for low, high in zip(edges, edges[1:]):
            letter = part(image, low, high)
            ys = range(min(y for _, y in image), max(y for _, y in image) + 1)
            xs = range(min(x for x, _ in letter), max(x for x, _ in letter) + 1)
            letters.append([tuple(letter.get((x, y)) for y in ys) for x in xs])
        while sum(map(len, letters)) + sum(gaps.values()) > width:
            letter = max(letters, key=len)
            n = min(range(1, len(letter) - 2), key=lambda n: (sum(a != b for a, b in zip(letter[n], letter[n + 1])), abs(n - len(letter) / 2)))
            del letter[n]
        for n, wide in gaps.items():
            letters[n] += [(None,) * len(ys)] * wide
        return {(x - width // 2, ys[n]): c for x, column in enumerate(column for letter in letters for column in letter)
                for n, c in enumerate(column) if c is not None}

    def build(self):
        self.entry = {c: n for n, c in enumerate(SPRITE_LINE, 1)} | {None: 0, EMERALD: EMERALD, EMERALD + 1: EMERALD + 1, 0x080: SHOES}
        self.entry[0x0DF] = self.entry[YELLOW]
        self.frames = {}                        # {name: [(dx, dy, tile's data)]}
        for name, image in {**self.static, **self.streams}.items():
            self.frames[name] = [(x, y, planes(tile, self.entry)) for each in (image if isinstance(image, list) else [image])
                                 for (x, y), tile in cells_of(each).items()]


# ---- where the objects are: spa's sums

def sine_table(rom):
    at = 0x291214 - CARTRIDGE_BASE
    return [(v ^ 0x8000) - 0x8000 for v in (word(rom, at + 2 * n) for n in range(320))]


def short(value):
    return (value & 0xFFFF ^ 0x8000) - 0x8000


def divided(a, b):                              # the 900H's: to 0
    return short(int(math.copysign(abs(a) // abs(b), a * b or 1)))


class Places:
    def __init__(self, rom):
        self.sine = sine_table(rom)

    def bend(self, way, x, y, depth):
        """SSTubeBend"""
        sine = self.sine
        if way in (1, 2):
            sign = 1 if way == 1 else -1
            at = ((0x100 - depth & 0xFF) * 0x4A >> 8) - 10 & 0xFF
            radius = 0xB4 - sign * x
            out = short(sine[at + 64] * (0x12C - sign * x) >> 8)
            along = short(sine[at] * radius >> 8)
            return short(sign * (0x12C - out)), y, short(0xFF - divided(along * 0xAA, 0x11C) - 0x1E)
        if way == 3:
            at = (0x100 - depth & 0xFF) * 0x40 >> 8
            out, along = short(sine[at + 64] * (0xFA - y) >> 8), short(sine[at] * (0xC8 - y) >> 8)
            return x, short(0xFA - out), short(0xFF - divided(along * 0xC8, 0x130) - 10)
        if way == 4:
            at = (0x100 - depth & 0xFF) * 0x40 >> 8
            out, along = short(sine[at + 64] * (0x113 + y) >> 8), short(sine[at] * (0xC8 + y) >> 8)
            return x, short(out - 0x113), short(0xFF - divided(along * 0xBE, 0x130) - 10)
        return x, y, depth

    def screen(self, way, angle, centre, depth):
        """SSGetScrPos: x, y, and the depth the bend leaves"""
        x, y = self.sine[(angle & 255) + 64] * centre >> 8, self.sine[angle & 255] * centre >> 8
        x, y, depth = self.bend(way, x, y, depth)
        far = 0xFA - depth + 0x32
        return divided(x * 0x32, far) + 0x50, 0x2C - (divided((y + 0x14) * 0x32, far) - 0x14), depth


def hidden(way, angle, depth):
    side = (170, 150, 120, 95, 50, 0, 0, 0, 0, 0, 0, 50, 95, 120, 150, 170)
    down = (50, 0, 0, 0, 0, 0, 0, 50, 90, 120, 144, 160, 160, 144, 120, 90)
    if way == 2:
        angle = -(angle + 0x40) - 0x40 & 255
    if way in (1, 2):
        return side[angle >> 4] > depth
    return way == 4 and down[angle >> 4] > depth


def size_of(depth):
    return next((n for n, limit in enumerate((58, 130, 178, 226)) if depth <= limit), 4)


def screen_byte(value):
    return max(0, min(255, value))


# ---- the stages' scripts

def scripts():
    out, at = {}, None
    for line in SCRIPTS.read_text(encoding="utf-8").splitlines():
        words = line.split()
        if line.startswith("spcstg "):
            at = out.setdefault(words[1], [])
        elif not line.startswith("\t"):
            at = None
        elif at is not None:
            at.append((words[0], words[1:]))
    return out


class Data:
    """a bank's bytes with the names of what is in it"""
    def __init__(self, bank):
        self.bank, self.bytes, self.names = bank, bytearray(), {}

    def put(self, name, data, align=1):
        while len(self.bytes) % align:
            self.bytes.append(0)
        at = 0x8000 + len(self.bytes)
        if name:
            self.names[name] = at
        self.bytes += data
        assert len(self.bytes) <= BANK, (self.bank, name, len(self.bytes))
        return at


def words_of(values):
    return b"".join((v & 0xFFFF).to_bytes(2, "little") for v in values)


def results():
    """The results' screen, out of the Pocket's (tools/grab_special.py): 20x18 words of its name table as it is with the emerald
    (all six in), then the rows that change: the title's 3 of a failed stage and of Tails (his name from SPECIAL STAGE's
    letters: he has no special stage there), CONTINUE +1's; the 10 digits' words; the two lines of colours; the tiles"""
    def screen(name):
        image = Image.open(PICTURES / f"special_{name}.bmp").convert("RGB")
        return [[image.getpixel((x, y)) for x in range(160)] for y in range(152)]
    got, failed = screen("got"), screen("failed")
    white, tails = (255,) * 3, [list(row) for row in got[8:32]]
    for y in range(24):
        tails[y][24:72] = [white] * 48
        x = 31
        for left, wide in ((98, 9), (65, 9), (59, 5), (73, 9), (25, 9)):      # T A I L S, their outlines one over the other
            for n in range(wide):
                if failed[y + 24][left + n] != white:
                    tails[y][x + n] = failed[y + 24][left + n]
            x += wide - 1 + (left in (65, 59)) * 2 - (left == 59)
    colours, tiles, numbers = [{white: 0}, {white: 0}], [], {}

    def cells(rows):
        out = []
        for y in range(0, len(rows), 8):
            for x in range(0, 160, 8):
                pixels = [rows[y + b][x + a] for b in range(8) for a in range(8)]
                line = int(any(c in EMERALD_COLOURS for c in pixels))
                tile = tuple(colours[line].setdefault(c, len(colours[line])) for c in pixels)
                for flip, turn in enumerate(turned(tile)):
                    if turn in numbers:
                        break
                else:
                    flip, numbers[tile] = 0, len(tiles)
                    tiles.append(tile)
                out.append(numbers[turned(tile)[flip]] | flip << 9 | line << 11)
        return out
    text = got[128:136]                 # (row 16 of its map; from its first line)
    whole = [list(row) for row in got[TOP:]]
    for y in range(80, 144):                    # without the numbers and CONTINUE +1
        for x in range(0 if y >= 120 else 88, 160):
            whole[y][x] = white
    maps = [cells(whole), cells(failed[24:48]), cells(tails), cells(text)]
    digits = {}
    for name, x, y, held in (("sum_7840", 112, 112, "13300"), ("sum_7860", 112, 112, "15300"), ("sum_7880", 112, 112, "17300"),
                             ("sum_7860", 120, 96, "6800"), ("sum_7880", 120, 96, "4800"), ("sum_7900", 120, 96, "2800"),
                             ("sum_7900", 112, 112, "19300")):
        rows = screen(name)
        for n, digit in enumerate(held):
            digits[digit] = [row[x + n * 8:x + n * 8 + 8] + [white] * 152 for row in rows[y:y + 8]]
    maps.append([cells(digits[str(n)])[0] for n in range(10)])
    lines = b"".join(words_of([*(c[0] // 17 | c[1] // 17 << 4 | c[2] // 17 << 8 for c in line), *[0xFFF] * (16 - len(line))]) for line in colours)
    assert max(map(len, colours)) <= 16 and len(tiles) <= 256, (colours, len(tiles))
    return maps, lines, b"".join(encode_tile(tile) for tile in tiles)


def main():
    parser = argparse.ArgumentParser(description="The special stage's data")
    parser.add_argument("out", type=Path)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--rom", type=Path, default=DECOMP / "rom/sonic.ngc")
    args = parser.parse_args()
    clock = time.time()
    def lap(text):
        nonlocal clock
        print(f"{text} ({time.time() - clock:.1f} s)", flush=True)
        clock = time.time()
    rom = args.rom.read_bytes()
    args.out.mkdir(parents=True, exist_ok=True)

    tube = Tube(rom)
    lap(f"{len(tube.views)} views, {len(tube.next)} pairs of them")
    tiles, cells = merged_tiles(tube.pictures)
    lap(f"{len(tiles)} tiles")
    used = [{tile for tile, _ in view} for view in cells]
    near = defaultdict(set)
    for group in [used[a] | used[b] for a, b in tube.next] + used:
        for tile in group:
            near[tile] |= group
    for tile in near:
        near[tile].discard(tile)
    slots = coloured(near, 250)
    slot_count = max(slots.values()) + 1
    order = sorted(range(len(tiles)), key=lambda tile: (next(n for n, view in enumerate(used) if tile in view), slots[tile]))
    number = {tile: n for n, tile in enumerate(order)}      # by the first view that has them and their place: they go in runs
    tiles, slots = [tiles[tile] for tile in order], {number[tile]: slot for tile, slot in slots.items()}
    cells = [[(number[tile], turn) for tile, turn in view] for view in cells]
    used = [{number[tile] for tile in view} for view in used]
    lap(f"{slot_count} places in VRAM; at most {max(len(used[a] | used[b]) for a, b in tube.next)} tiles in two views, "
        f"{max(len(used[b] - used[a]) for a, b in tube.next)} new in one")

    near = defaultdict(set)                     # the colours' entries
    looks = [{c for tile in view for c in tiles[tile]} for view in used]
    for look in looks:
        for colour in look:
            near[colour] |= look - {colour}
    entries = coloured(near, 200)
    assert max(entries.values()) < 16, (max(entries.values()) + 1, max(map(len, looks)))
    lines, line_of = [], []
    for look in looks:
        for kind in range(3):
            line = [0] * 16
            for colour in look:
                line[entries[colour]] = colour[kind]
            data = words_of(line)
            if data not in lines:
                lines.append(data)
            line_of.append(lines.index(data))
    lap(f"{len(entries)} colours in {max(entries.values()) + 1} entries, {len(lines)} lines")

    # the tiles' banks: a frame's do not go over a bank's end
    sprites = Sprites(rom)
    bank_tiles = [planes(tile, entries) for tile in tiles]
    known, first, order = {}, {}, {}
    def add(data):
        if len(bank_tiles) % 512 + len(data) > 512:
            bank_tiles.extend([bytes(32)] * (512 - len(bank_tiles) % 512))
        bank_tiles.extend(data)
        return len(bank_tiles) - len(data)
    static = {}
    for name in sprites.static:
        for _, _, data in sprites.frames[name]:
            static.setdefault(data, len(static))
    first["static"] = add(list(static))
    most = defaultdict(int)
    for name in sprites.streams:
        data = tuple(dict.fromkeys(data for _, _, data in sprites.frames[name]))
        order[name] = {tile: n for n, tile in enumerate(data)}
        if data not in known:
            known[data] = add(list(data))
        first[name] = known[data]
        most[name.rstrip("0123456789")] = max(most[name.rstrip("0123456789")], len(data))
    assert max(most["sonic"], most["tails"]) <= SONIC and most["under"] <= 4 and max(most[n] for n in ("blast", "cool", "few", "emerald")) <= SHARED
    under, digits, stay = slot_count, slot_count + 4, slot_count + 10
    runs = [(stay, SPRITES_END - stay), *((low, high - low) for low, high in STATIC_HOLES)]
    rest = [low + n for low, count in runs for n in range(count)]
    print(f"sprites: {len(static)} tiles stay, {len(rest)} places for them; the others at most {dict(most)}")
    assert len(static) <= len(rest)
    lap(f"{len(bank_tiles)} tiles with the sprites'")

    bank = args.first_bank
    out, header = [], []
    raw = b"".join(bank_tiles)
    for at in range(0, len(raw), BANK):
        out.append(raw[at:at + BANK])
    if len(out[-1]) + SIDE_ROOM > BANK:
        out.append(b"")
    define = lambda name, value: header.append(f"#define {name} {value}")
    define("SS_TILES_BANK", bank)
    views, places, view_bank, view_at = [Data(0)], [], [], []
    for number, view in enumerate(cells):
        held = sorted(used[number])
        record = bytes([len(held)]) + words_of(held) + words_of(slots[tile] | turn << 9 for tile, turn in view)
        if len(views[-1].bytes) + len(record) > BANK:
            views.append(Data(0))
        view_bank.append(len(views) - 1)
        view_at.append(views[-1].put(None, record))
    first_view = bank + len(out)
    out += [bytes(v.bytes) for v in views]

    # the objects' places
    where = Places(rom)
    commands = scripts()
    angles = sorted({(int(w[0], 16), 0x62 if "Flower" in c else 0x68) for lines_ in commands.values() for c, w in lines_
                     if c.startswith(("ssRing", "ssBomb", "ssFlower")) and w})
    depths = [0x32 + (age * 0x6AA >> 8) for age in range(1, AGES + 1)]
    fold = lambda angle: 0x80 - angle & 255 if (angle + 0x40 & 255) < 0x80 else angle      # the right half on the left one
    def way_of(way, angle, centre):
        data = bytearray()
        for depth in depths:
            x, y, after = where.screen(way, angle, centre, depth)
            data += bytes((screen_byte(x), screen_byte(y), 255 if hidden(way, angle, depth) else size_of(after)))
        return bytes(data)
    folded = sorted({(fold(a), c) for a, c in angles})
    sides = sorted({(a, c) for a, c in angles} | {(0x80 - a & 255, c) for a, c in angles})
    tail_bank = first_view - 1                  # (after the last tiles)
    level, side = Data(0), Data(0)
    side.bytes += out[-len(views) - 1]
    level_at = {key: level.put(None, b"".join(way_of(way, *key) for way in (0, 3, 4))) for key in folded}
    shade_at = {}
    for angle, centre in folded:                # an object's shadow, from its middle
        kind = (0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 1, 1, 3, 3, 3)[angle >> 4]
        if kind and not 8 <= angle <= 0x77:
            data = bytearray()
            for depth in depths:
                x, y, _ = where.screen(0, angle, centre, depth)
                sx, sy, _ = where.screen(0, angle, 0x7A, depth)
                data += bytes((sx - x & 255, sy - y & 255))
            shade_at[angle, centre] = level.put(None, data)
    side_at = {key: side.put(None, way_of(1, *key)) for key in sides}
    side.put("ss_slots", words_of(slots[n] * 2 for n in range(len(tiles))))
    level_bank = first_view + len(views)
    maps, lines_, pictures = results()          # (in what the places leave of their bank)
    for name, held in zip(("map", "failed", "tails", "continue", "digits"), maps):
        level.put("sr_" + name, words_of(held))
    level.put("sr_lines", lines_)
    here = (BANK - len(level.bytes)) // 32      # their tiles: what is left here, and the others after the sides
    level.put("sr_tiles", pictures[:here * 32])
    side.put("sr_tiles_2", pictures[here * 32:])
    define("SR_TILES_COUNT", here)
    define("SR_TILES_2_COUNT", len(pictures) // 32 - here)
    out += [level.bytes]
    out[tail_bank - bank] = side.bytes
    print(f"the sides: {len(side.bytes)} bytes, the level: {len(level.bytes)}")
    define("SS_LEVEL_BANK", level_bank)
    define("SS_SIDE_BANK", tail_bank)

    data = Data(level_bank + 1)
    data.put("ss_lines", b"".join(lines))
    data.put("ss_line_of", bytes(line_of))
    data.put("ss_views", b"".join(bytes((first_view + b,)) + words_of((a,)) for b, a in zip(view_bank, view_at)))
    data.put("ss_kinds", bytes(STAGE_KINDS))
    line = lambda n: words_of([0, *SPRITE_LINE, *(palette_of(rom, EMERALDS[n])[i] for i in (1, 2)), 0x080])
    data.put("ss_sprite_lines", b"".join(line(n) for n in range(8)))

    records = b""
    for angle, centre in angles:
        mirrored = fold(angle) != angle
        kind = (0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 1, 1, 3, 3, 3)[angle >> 4]
        shade = shade_at.get((fold(angle), centre), 0) if kind else 0
        records += words_of((level_at[fold(angle), centre], side_at[angle, centre], side_at[0x80 - angle & 255, centre], shade))
        records += bytes((mirrored, kind * 5 - 5 if shade else 0))
    data.put("ss_angles", records)

    # Sonic round the tube: by his angle, straight, right, up and down; the jump's speeds; in the air, his shadow by his x
    def sonic(way):
        spots = [where.screen(way, angle, 0x68, 0xE1) for angle in range(256)]
        return bytes(screen_byte(x) for x, _, _ in spots) + bytes(screen_byte(y) for _, y, _ in spots)
    data.put("ss_sonic_places", b"".join(sonic(way) for way in (0, 1, 3, 4)), 1)
    sine = where.sine
    data.put("ss_sine", words_of(sine))
    shade = bytearray()
    for x in range(160):
        angle = round(math.acos(max(-1, min(1, (x - 80) / 0x5B))) * 128 / math.pi) & 255
        sx, sy, _ = where.screen(0, -angle & 255, 0x77, 0xE1 + 5)
        shade += bytes((screen_byte(sx), screen_byte(sy), 8 + (angle + 0x10 >> 5)))
    side.put("ss_jump_shades", shade)
    out[tail_bank - bank] = side.bytes

    # the frames: how many pieces, then each one's dx, dy and tile; a stream's: its first tile's
    # number, how many of them, then as the others, each one's tile from the first
    stays = {tile: rest[n] - 256 for tile, n in static.items()}
    names, spots = [], []
    for name in sprites.static:
        frame = sprites.frames[name]
        names.append(name)
        spots.append(data.put(None, bytes([len(frame)]) + b"".join(bytes((x & 255, y & 255, stays[t])) for x, y, t in frame)))
    data.put("ss_frames", words_of(spots))
    for n, name in enumerate(names):
        if name.rstrip("0123456789") + "0" == name or not name[-1].isdigit():
            define("SSF_" + name.rstrip("0123456789").upper(), n)
    names, spots, records_at = [], [], {}
    for name in sprites.streams:
        frame = sprites.frames[name]
        names.append(name)
        record = words_of((first[name],)) + bytes((len(order[name]), len(frame))) + b"".join(
            bytes((x & 255, y & 255, order[name][t])) for x, y, t in frame)
        if record not in records_at:            # (Tails' run goes back through its pictures)
            records_at[record] = data.put(None, record)
        spots.append(records_at[record])
    data.put("ss_streams", words_of(spots))
    for n, name in enumerate(names):
        stem = name.rstrip("0123456789")
        if stem + "0" == name or not name[-1].isdigit():
            define("SSS_" + stem.upper(), n)
    # GOT A CHAOS EMERALD!, by cells of two rows: the cell, then by lines where it has something and where it is white; its two colours go in
    # entries that the straight tube's views leave free
    straight = {entries[c] for (name, _), (view, _) in tube.nodes.items() if "Straight" in name for c in looks[view]}
    assert max(straight) < 10, straight         # (special_stage.c has them: 10 white, 11 black)
    text = bytearray()
    for (x, y), cell in sorted(grid(sprites.got).items()):
        bits = lambda test: bytes(sum(test(cell[row * 8 + b]) << 7 - b for b in range(8)) for row in range(8))
        text += bytes((x + y * 20,)) + bits(lambda c: c is not None) + bits(lambda c: c == WHITE)
    define("SS_GOT_COUNT", len(text) // 17)
    data.put("ss_got_cells", text)

    # the pause's band: PAUSE over 6 cells, half a cell in, and one without anything (the sprites' line: 0 is the band's grey)
    word = {(x + 4 + 8 * n, y): c for n, at in enumerate(HUD_LETTERS) for (x, y), c in letter(rom, at).items()}
    low, left = min(y for _, y in word), min(x for x, _ in word) - 4
    index = {None: 0, WHITE: 1, BLACK: 3}
    word = {(x - left, y - low): index[c] for (x, y), c in word.items()}
    data.put("ss_pause_tiles", b"".join(encode_tile([word.get((n * 8 + x, y), 0) for y in range(8) for x in range(8)]) for n in range(7)))
    define("SS_TAILS_ORANGE", f"0x{TAILS_ORANGE:03X}")
    define("SS_STATIC_FIRST", first["static"])
    define("SS_STATIC_RUNS", ", ".join(f"{{ {low}, {count} }}" for low, count in runs))
    define("SS_SLOT_COUNT", slot_count)
    for name, at in (("UNDER", under), ("DIGIT", digits), ("BIG", stay), ("SHARED", SHARED_AT), ("SONIC", SONIC_AT)):
        define(f"SS_{name}_TILE", at)
    define("SS_BIG_COUNT", SPRITES_END - stay)
    way = []                                    # the emerald's: its y and size until it stops
    for n in range(1, 99):
        depth = 0x32 + (n * 0x355 >> 8)
        _, y, after = where.screen(0, 0xC0, 0x62, min(depth, 0xE0))
        way.append(bytes((y, 4 if depth >= 0xE0 else size_of(after))))
        if depth >= 0xE0:
            break
    define("SS_EMERALD_STEPS", len(way))
    data.put("ss_emerald_way", b"".join(way))
    data.put("ss_atan", bytes(round(math.atan(n / 64) * 128 / math.pi) for n in range(65)))

    # the messages' letters: frame, x, y, whether it slides in, and the speed it leaves with
    stream = {name: n for n, name in enumerate(names)}
    def letters(rows):
        text = bytes([len(rows)])
        for name, x, y, slides, angle in rows:
            speed = 6 if slides else 8
            text += bytes((stream[name], x, y, slides)) + words_of((sine[angle + 64] * speed, -sine[angle] * speed))
        return text
    data.put("ss_start_message", letters([
        ("flag", 32, 72, 1, 0x80), ("bigS", 48, 56, 1, 0x6B), ("bigT", 64, 72, 1, 0x55), ("bigA", 80, 56, 1, 0x40),
        ("bigR", 96, 72, 1, 0x2A), ("bigT", 112, 56, 1, 0x15), ("flag_back", 132, 72, 1, 0x00)]))
    get = [("smallG", 56, 56, 0, 0x80), ("smallE", 64, 56, 0, 0x77), ("smallT", 72, 56, 0, 0x6E)]
    rings = [("smallR", 60, 74, 0, 0xD3), ("smallI", 68, 74, 0, 0xDC), ("smallN", 76, 74, 0, 0xE5), ("smallG", 84, 74, 0, 0xEE),
             ("smallS", 92, 74, 0, 0xF7), ("bang", 100, 74, 0, 0x00)]
    data.put("ss_goal_message", letters(get + rings))
    data.put("ss_goal_digits", words_of(v for a in (0x4A, 0x53, 0x5C) for v in (sine[a + 64] * 8, -sine[a] * 8)))

    # the tube's script: a view (its number, 40h mirrored); 90h and the way it goes from the next one on; the jumps when the stage goes
    # another way, 80h and the way, where to; FFh, where to
    script, at_node, fixes = bytearray(), {}, []
    for name, lines_ in tube.scripts.items():
        at_node[name] = len(script)
        for n, (command, words) in enumerate(lines_):
            if command == "view":
                number, mirrored = tube.nodes[name, n]
                script.append(number | mirrored << 6)
            elif command == "direction":
                script.append(0x90 | {0: 0, 0x10: 1, 0x20: 2, 0x30: 3, 0x40: 4}[int(words[0], 16)])
            elif command in ("jump-if", "jump"):
                script.append(0x80 | WAYS[words[0]] if command == "jump-if" else 0xFF)
                fixes.append((len(script), words[1]))
                script += b"\0\0"
    base = 0x8000 + len(data.bytes)
    for at, name in fixes:
        script[at:at + 2] = words_of((base + at_node[name],))
    data.put("ss_tube_script", script)
    define("SS_TUBE_FIRST", hex(base + at_node["Tube_Straight1"]))

    # the stages': SSC_
    index = {key: n for n, key in enumerate(angles)}
    script, labels, fixes = bytearray(), {}, []
    codes = {"ssWait": 0, "ssInit": 13, "ssTubeDir": 1, "ssRing": 2, "ssRingWait": 3, "ssBomb": 4, "ssBombWait": 5, "ssFlower": 6,
             "ssFlowerWait": 7, "ssJump": 8, "ssCheckpoint": 9, "ssEnd": 10, "ssCall": 11, "ssReturn": 12}
    for name, lines_ in commands.items():
        labels[name] = len(script)
        for command, words in lines_:
            script.append(codes[command])
            if command == "ssTubeDir":
                script.append(WAYS[words[0].replace("ssTube", "").lower()])
            elif command in ("ssJump", "ssCall"):
                fixes.append((len(script), words[0]))
                script += b"\0\0"
            else:
                numbers = [int(w, 0) for w in words]
                if command.startswith(("ssRing", "ssBomb", "ssFlower")):
                    numbers[0] = index[numbers[0], 0x62 if "Flower" in command else 0x68]
                script += bytes(numbers)
    base = 0x8000 + len(data.bytes)
    for at, name in fixes:
        script[at:at + 2] = words_of((base + labels[name],))
    data.put("ss_stage_scripts", script)
    data.put("ss_stages", words_of(base + labels["SpcStg_" + n] for n in ("1", "2", "3", "4", "5", "6", "Test1", "Test2")))
    out.append(data.bytes)
    define("SS_DATA_BANK", data.bank)
    for name, at in (data.names | side.names | level.names).items():
        define(name.upper(), hex(at))
    define("SS_LAST_BANK", args.first_bank + len(out) - 1)
    for n, held in enumerate(out):
        (args.out / f"special_bank{args.first_bank + n}.bin").write_bytes(held)
    (args.out / "special_data.h").write_text("/* tools/convert_special.py's: where the special stage's data are */\n" + "\n".join(header) + "\n",
                                             encoding="utf-8")
    lap(f"banks {args.first_bank} to {args.first_bank + len(out) - 1}: {sum(map(len, out)):,} bytes; the last of each kind: "
        f"tiles {len(raw):,}, views {sum(len(v.bytes) for v in views):,}, places {len(level.bytes):,} + {len(side.bytes):,}, the rest {len(data.bytes):,}")


if __name__ == "__main__":
    main()
