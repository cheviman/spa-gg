"""Converts spa's acts (spa-decomp's assets/levels) to the Game Gear's formats, and checks them by drawing.

Usage: py -u tools/convert.py [--decomp D:/vs-cheviman/spa-decomp] [--threads 13] [--out build/levels] [act ...]

An act's two planes become one: a cell where plane 1 shows is drawn from plane 1 over plane 2's pixels (plane 1 is
drawn over Sonic, plane 2 under him: ScrollPlane2 clears PF's bit 7), and that cell gets the priority bit when
plane 1 shows in more than half of it (PRIORITY_PIXELS), so its colour-0 pixels are the only ones a sprite shows
through (a mixed cell's plane 2 pixels go over Sonic too, and one with less of plane 1 goes under him: what the
one plane loses). Each cell is a 4-bit tile of its colours, kept once with its flips (the Game Gear's tile flips).
The colours (12-bit on both consoles) go in the two 16-colour lines, each cell's in one (pack): line 1 as small as
it can be, as it is the sprites' line too: its last entries are the sprites' colours (SPRITE_COLOURS, at entries
16 - len), which the level shares, and the level's other colours of line 1 take the entries before them; when an
act's colours do not fit, the two closest are made one until they do (info.json lists them, and the check draws the Pocket's picture with
them); colour 0 of both lines is
the backdrop (the first colour of LevelTable's BgPal palette; BACKDROP stands for it in the cells).

The rings are plane 1's tiles 1 to 4 (spa's BreakFGCell takes them away, DoRingAnimation turns them). A cell with one
is a tile of its own for each plane 2 cell under it, never flipped or shared: the act's tiles end with the ring tiles
as they stand, then their 3 other frames in the same order; ring_gone.bin has each one's entry once the ring is
taken, and rings.bin where the rings are; walls.bin the same for the blocks spa's breakable walls (Obj1C) take away, and
their cells. ring_under.bin has each ring's 4 cells once taken, slots.bin each tile's place in
VRAM and its number there.

Files of an act (in OUT/<zone>_<act>/): tiles.bin (32 bytes a tile, the VDP's 4 bitplanes), palette.bin (the 32
colours, the CRAM's 2 bytes each), blocks.bin (32x32 blocks of 4x4 cells, 2 bytes a cell: bits 0-11 the act's tile,
12 H flip, 13 V flip, 14 line, 15 priority; the tile cache of stage 2 puts the act's tiles in VRAM), map.bin (the
blocks' numbers, 2 bytes each, width blocks a row), info.json. The act's tiles can be more than VRAM's 448.

Check: each act is drawn from the Pocket's data (plane 1 over plane 2 over the backdrop) and from the converted
files, and the two pictures must be the same pixel for pixel; OUT/<act>/pocket.png and gg.png are written when they
are not, with the count of pixels that differ.
"""
import argparse
import json
import os
import random
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import slots as slots_of_tiles  # noqa: E402
import gg_format  # noqa: E402
from convert_objects import named_layouts, palette_of, picture  # noqa: E402
from measure import LEVELS, in_zone, read_tiles, read_words  # noqa: E402

BACKDROP = 0x0F0F
# the sprites' colours, line 1's last entries (10 to 15): Sonic's two palettes on the Pocket (PalSlot 4 and 5, read
# from a K2GE dump), white, blue, black over skin, red, green; tools/convert_player.py's --map puts them there
SPRITE_COLOURS = (0xFFF, 0xF55, 0x000, 0x2CF, 0x00F, 0x080)
HERE = Path(__file__).resolve().parents[1]


def cells_of(map_words, map_width, blocks):
    """A plane's cells from its map of 32x32 blocks: (tile, palette, h, v) per cell (the K2GE's entry: bit 15 H,
    14 V, 12-9 palette, 8-0 tile)"""
    rows = len(map_words) // map_width
    grid = [[None] * (map_width * 4) for _ in range(rows * 4)]
    for by in range(rows):
        for bx in range(map_width):
            block = blocks[map_words[by * map_width + bx]]
            for c in range(16):
                entry = block[c]
                grid[by * 4 + c // 4][bx * 4 + c % 4] = (entry & 0x1FF, (entry >> 9) & 15, bool(entry & 0x8000),
                                                         bool(entry & 0x4000))
    return grid


def cell_pixels(cell, tiles, palette_ids, collection):
    """A plane's cell as 64 colours (None where it is transparent)"""
    tile, palette, h, v = cell
    pixels = gg_format.flip_tile(tiles[tile], h, v)
    colours = collection[palette_ids[palette]] if palette < len(palette_ids) else (None, None, None)
    return [colours[p - 1] if p else None for p in pixels]


# Aerobase's rocket flames (plane 2's palette 2): their yellow and red are entries 8 and 9 of line 1, which nothing else
# uses there and src/zone_aerobase.c changes as they burn and go out (spa's ABTimerPals). A colour of theirs has a bit over
# the 12; the others of their cells, and line 1 with them, make do with the colours it has
FLAMES = "aerobase", 2
FLAME_ENTRY = 8
FLAME_COLOURS = {0x0CF: 0x10CF, 0x00F: 0x200F, 0x04A: 0x00A, 0x0FF: 0x2CF}
FLAMES_MADE_ONE = {0x970: 0xEDA, 0x9A0: 0x670}             # (a window's, 60 cells; so line 1 has the greys the objects need)



def in_flames(cell):
    return [FLAME_COLOURS.get(c, c) for c in cell]


def distance(a, b):
    """How far two 0BGR colours are: the squares of their channels' differences"""
    return sum(((a >> k & 15) - (b >> k & 15)) ** 2 for k in (0, 4, 8))


def pack(sets, shared, tries=3000):
    """Two lines of colours that every cell's colours fit in one of: line 0 at most 15, line 1 at most 15 with the
    shared colours (the sprites') always in it, line 1's others as few as can be found. Only the sets no other set holds are placed; each, in a shuffled order
    (a fixed seed), goes where it adds the fewest colours. None when no try fits."""
    if len(set().union(*sets) - set(shared)) > 15 + 15 - len(shared):
        return None                             # more colours than the two lines hold, however they are placed
    maximal = sorted((s for s in sets if not any(s < t for t in sets)), key=lambda s: (-len(s), sorted(s)))
    shuffle = random.Random(1).shuffle
    best = None
    for attempt in range(tries):
        order = list(maximal)
        if attempt:
            shuffle(order)
        lines = [set(), set(shared)]
        for s in order:
            options = [(len(s - lines[n]), n) for n in (0, 1) if len(lines[n] | s) <= 15]
            if not options:
                break
            lines[min(options)[1]] |= s
        else:
            if best is None or len(lines[1]) < len(best[1]):
                best = (sorted(lines[0]), sorted(lines[1] - set(shared)))
                if len(lines[1]) == len(shared):
                    break
    return best


# a cell gets the priority bit when plane 1 shows in more than half of its pixels: a waterfall is a mesh of half of them,
# through which the Pocket shows him, and here he would not be seen at all; and one where it shows less (an arc
# of a ring, the edge of a trunk) is drawn under Sonic, or its plane 2 pixels would hide him (all of his body, as
# he ran past a row of rings)
PRIORITY_PIXELS = 33

ROM_BASE = 0x200000
LEVEL_TABLE = 0x39DE1A          # LevelTable: 14 bytes an act, BgPal at 10
RING_TILES = (1, 2, 3, 4)       # plane 1's ring, left to right and top to bottom
RING_TILE_DATA = 0x242442       # RingTileData: 4 frames of those 4 tiles, 16 bytes each


def ring_frames(rom):
    """The ring's 4 frames: {tile: its 64 colour numbers}, as read_tiles gives a tile"""
    frames = []
    for n in range(4):
        frame = {}
        for k, tile in enumerate(RING_TILES):
            at = RING_TILE_DATA - ROM_BASE + n * 64 + k * 16
            rows = [int.from_bytes(rom[at + 2 * y:at + 2 * y + 2], "little") for y in range(8)]
            frame[tile] = [row >> (14 - 2 * x) & 3 for row in rows for x in range(8)]
        frames.append(frame)
    return frames


BOSS_ACT = "neo_south_island/act2"
BOSS_PLANE1 = range(338, 340), range(39, 42)    # its 16x16 cells: src/boss.c takes them away as the boss comes


def wall_places(level_dir, rows):
    """the 16x16 cells (x, y down) of the breakable walls (Obj1C: 32x32 blocks, as many as argument 1, one after another
    toward argument 2: right, up, left, down)"""
    places = set()
    for line in Path(level_dir, "objects.txt").read_text(encoding="utf-8").splitlines():
        words = line.split()
        if words[:2] != ["obj", "1C"]:
            continue
        x, y = int(words[3], 16) >> 4, rows // 2 - (int(words[4], 16) >> 4)     # the block's: (x - 1, y - 1) to (x, y)
        count, way = bytes.fromhex(words[5])[:2]
        for n in range(count or 1):
            left, top = x + (2, 0, -2, 0)[way] * n, y + (0, -2, 0, 2)[way] * n
            places |= {(left - i, top - j) for i in (0, 1) for j in (0, 1)}
    level = "/".join(Path(level_dir).parts[-2:])
    if level == BOSS_ACT:                       # plane 1 in the boss's arena, which spa clears (InitBossPlane)
        places |= {(x, y) for x in BOSS_PLANE1[0] for y in BOSS_PLANE1[1]}
    if level in CAPSULES:
        columns, lines = capsule_places(level, rows)
        places |= {(x, y) for x in columns for y in lines}
    return sorted(places)


# An act 2's capsule (Obj10): spa has its roof, column and base on plane 1 (Obj10_Cells1, in tiles and a palette the object loads) and
# its button and doors as sprites. Here all of it is the act's cells, as it stands closed; what the 16x16 cells of capsule_places
# show once it is open (the button down, no doors: src/goal.c takes them as a breakable wall's) is in the walls' list.
# Each act's: its point (y bottom-up), its tiles (Obj10_Tiles1, or 2 with the sky's palette for the cells marked a), and its
# colours that become another the act's lines have (the yellow, the dark grey)
CAPSULES = {"neo_south_island/act2": ((0x1773, 0x200), 0x25003C, (0xE60, 0xAAA, 0x000), {0x0EE: 0x2CF, 0x333: 0x000}),
            "secret_plant/act2": ((0x14F3, 0x320), 0x24FF6A, None, {0x0EE: 0x0ED, 0x000: 0x333}),
            "cosmic_casino/act2": ((0x14F3, 0x058), 0x24FF6A, None, {0x0EE: 0x0FF, 0x333: 0x000})}
# plane 1's cells as spa's VRAM has them (Obj10_Cells1, Obj10_Cells2), from its top left: the tile, a the sky's palette or b
# the grey one, - mirrored; the act's map does not have them
CAPSULE_CELLS = ("0a 1a 2b 1a- 0a-", "3a 4a 5b 4a- 3a-", ". . 6b . .", ". . 6b . .", "7b 8b 9b 8b- 7b-", "Aa Bb Cb Bb- Aa-")
CAPSULE_YELLOW, CAPSULE_GREY = 0x163, 0x15F
CAPSULE_CLOSED = [(f"Capsule_f{n}", (CAPSULE_GREY, CAPSULE_YELLOW)[n in (0, 2, 5, 7)]) for n in range(9)]
CAPSULE_OPEN = [("Capsule_f9", CAPSULE_YELLOW), ("Capsule_f10", CAPSULE_GREY)]
CAPSULE_ENTRY = 9                               # where BOSS_ACT's yellow is put once the boss is over (src/goal.c)


def capsule_places(level, rows):
    """its 16x16 cells: columns and rows (src/goal.c works them out the same way)"""
    x, y = CAPSULES[level][0]
    bottom = rows * 8 - 1 - y
    return range(x // 16 - 2, x // 16 + 2), range((bottom - 63) // 16, bottom // 16 + 1)


def capsule_pictures(decomp, rom, rows, level):
    """the capsule closed and open: {(x, y): colour} in the act's pixels, y down"""
    named = named_layouts(Path(decomp, "assets", "sprites"))
    (point_x, point_y), tiles, sky, changed = CAPSULES[level]
    y0 = rows * 8 - 1 - point_y
    left, top = (point_x - 0x13) // 8, (y0 - 0x2F) // 8
    plane = {}
    for y, row in enumerate(CAPSULE_CELLS):
        for x, cell in enumerate(row.split()):
            if cell == ".":
                continue
            colours = sky if sky and cell[1] == "a" else palette_of(rom, CAPSULE_GREY)
            at = tiles - ROM_BASE + int(cell[0], 16) * 16
            lines = [int.from_bytes(rom[at + 2 * r:at + 2 * r + 2], "little") for r in range(8)]
            pixels = gg_format.flip_tile([line >> (14 - 2 * k) & 3 for line in lines for k in range(8)], cell.endswith("-"), False)
            plane |= {((left + x) * 8 + n % 8, (top + y) * 8 + n // 8): colours[p - 1] for n, p in enumerate(pixels) if p}
    return [{at: changed.get(c, c) for at, c in (plane | {
        (point_x + x, y0 + y): c for (x, y), c in picture(rom, layers, named).items()}).items()}
        for layers in (CAPSULE_CLOSED, CAPSULE_OPEN)]


def ramp_cells(level_dir, rows, columns):
    """the 8x8 cells, by rows, along the ramps he runs up (object 14h's paths): he is in front of plane 1 there (PathMove_InitWk's
    SPR_FRONT), so they get no priority"""
    points = []
    for line in Path(level_dir, "paths.txt").read_text(encoding="utf-8").splitlines()[1:]:
        points += [tuple(int(v, 16) for v in line.split("#")[0].split())]
    cells = set()
    for line in Path(level_dir, "objects.txt").read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if parts[:2] != ["obj", "14"] or parts[5] != "point":
            continue
        n = int(parts[6])
        while points[n + 1][0]:
            (x0, y0), (x1, y1) = points[n], points[n + 1]
            steps = max(abs(x1 - x0), abs(y1 - y0), 1)
            for i in range(0, steps + 1, 4):
                x, y = x0 + (x1 - x0) * i // steps, rows * 8 - 1 - (y0 + (y1 - y0) * i // steps)
                cells |= {r * columns + c for r in range((y - 18) // 8, (y + 18) // 8 + 1)
                          for c in range((x - 18) // 8, (x + 18) // 8 + 1) if 0 <= r < rows and 0 <= c < columns}
            n += 1
    return cells


def convert(decomp, collection, level, out, shared=SPRITE_COLOURS):
    took = time.perf_counter()
    level_dir = os.path.join(decomp, "assets", "levels", *level.split("/"))
    block_words, _ = read_words(in_zone(level_dir, "blocks.txt"))
    blocks = [block_words[i:i + 16] for i in range(0, len(block_words), 16)]
    tiles = read_tiles(in_zone(level_dir, "tiles.png"))
    planes, palettes, width = [], [], None
    for n in (1, 2):
        words, width = read_words(os.path.join(level_dir, f"plane{n}.txt"))
        planes.append(cells_of(words, width, blocks))
        ids, _ = read_words(in_zone(level_dir, f"palettes_plane{n}.txt"))
        palettes.append(ids[:ids.index(0xFFFF)] if 0xFFFF in ids else ids)
    front, back = planes
    rows, columns = len(front), len(front[0])
    rom = Path(decomp, "rom", "sonic.ngc").read_bytes()
    at = LEVEL_TABLE - ROM_BASE + LEVELS.index(level) * 14 + 10
    backdrop = collection[int.from_bytes(rom[at:at + 2], "little")][0]
    frames = ring_frames(rom)

    # the merged cells: 64 colours each (BACKDROP where both planes are transparent), and whether plane 1 shows
    merged, shows, made = [], [], {}            # made: a pair of plane cells is worked out once
    for y in range(rows):
        for x in range(columns):
            pair = (front[y][x], back[y][x])
            if pair not in made:
                f = cell_pixels(pair[0], tiles, palettes[0], collection)
                b = cell_pixels(pair[1], tiles, palettes[1], collection)
                if (level, pair[1][1]) == FLAMES:
                    f, b = in_flames(f), in_flames(b)
                made[pair] = (tuple(fp if fp is not None else bp if bp is not None else BACKDROP
                                    for fp, bp in zip(f, b)),
                              sum(p is not None for p in f) >= PRIORITY_PIXELS)
            merged.append(made[pair][0])
            shows.append(made[pair][1])

    for cell in ramp_cells(level_dir, rows, columns):
        shows[cell] = False
    opened = {}                                 # the capsule's cells once open: their 64 colours
    if level in CAPSULES:
        closed, burst = capsule_pictures(decomp, rom, rows, level)
        across, down = capsule_places(level, rows)
        for y in range(down.start * 2, down.stop * 2):
            for x in range(across.start * 2, across.stop * 2):
                under = [BACKDROP if p is None else p for p in cell_pixels(back[y][x], tiles, palettes[1], collection)]
                if level != BOSS_ACT and back[y][x][0] in range(320, 333):      # (the map has its cells, in what VRAM's tiles were)
                    under = [BACKDROP] * 64
                cells = [tuple(image.get((x * 8 + n % 8, y * 8 + n // 8), under[n]) for n in range(64)) for image in (closed, burst)]
                merged[y * columns + x], opened[x, y] = cells
                shows[y * columns + x] = False

    # the ring cells: a kind for each pair of ring tile and plane 2 cell; each kind's 4 frames and the cell without
    # the ring go after the grid's cells, so that the colours are packed with them
    ring_kinds, ring_cell = {}, {}
    for y in range(rows):
        for x in range(columns):
            if front[y][x][0] in RING_TILES:
                pair = (front[y][x], back[y][x])
                ring_cell[y * columns + x] = ring_kinds.setdefault(pair, len(ring_kinds))
    grid_cells = len(merged)
    for f_cell, b_cell in ring_kinds:
        under = [BACKDROP if p is None else p for p in cell_pixels(b_cell, tiles, palettes[1], collection)]
        for frame in frames:
            over = cell_pixels(f_cell, frame, palettes[0], collection)
            if (level, b_cell[1]) == FLAMES:
                over, under = in_flames(over), in_flames(under)
            merged.append(tuple(fp if fp is not None else bp for fp, bp in zip(over, under)))
        merged.append(tuple(under))
    # what the breakable walls' cells show once broken: plane 2's
    walls = wall_places(level_dir, rows)
    wall_kinds, wall_first = {}, len(merged)

    def under_wall(x, y):                       # (the capsule's as they are, another's by plane 2's cell)
        return opened.get((x, y)) or back[y][x]

    for x, y in walls:
        for j, i in ((0, 0), (0, 1), (1, 0), (1, 1)):
            wall_kinds.setdefault(under_wall(x * 2 + i, y * 2 + j), len(wall_kinds))
    for b_cell in wall_kinds:
        merged.append(b_cell if len(b_cell) == 64 else tuple(BACKDROP if p is None else p for p in cell_pixels(b_cell, tiles, palettes[1], collection)))
    if any(merged[c] != merged[grid_cells + k * 5] for c, k in ring_cell.items()):
        sys.exit(f"{level}: RingTileData's first frame is not the act's ring")

    # the two lines (pack); when the colours do not fit, the two closest are made one, the one fewer cells use
    # taking the other's (the merges are in info.json, and the Pocket's picture is drawn with them)
    colours_of = {cell: frozenset(cell) - {BACKDROP} for cell in set(merged)}
    use = Counter(c for cell in merged for c in colours_of[cell])
    same = {c: FLAMES_MADE_ONE.get(c, c) if level == FLAMES[0] else c for c in use}
    while True:
        made_one = {cell: frozenset(same[c] for c in held) for cell, held in colours_of.items()}
        sets = [made_one[cell] for cell in merged]
        for k in range(len(ring_kinds)):        # a ring's frames share a line
            at = grid_cells + k * 5
            sets[at:at + 4] = [frozenset().union(*sets[at:at + 4])] * 4
        for c, k in ring_cell.items():
            sets[c] = sets[grid_cells + k * 5]
        packed = pack(set(sets), shared)
        if packed:
            break
        kept = sorted(c for c in set(same.values()) if c < 0x1000)
        a, b = min(((a, b) for i, a in enumerate(kept) for b in kept[i + 1:]), key=lambda pair: (distance(*pair), pair))
        gone, into = (a, b) if (use[a], a) < (use[b], b) else (b, a)
        for c in same:
            if same[c] == gone:
                same[c] = into
    line0, line1 = packed
    held = set(line0)
    made_one = {cell: tuple(same.get(c, c) for c in cell) for cell in colours_of}
    merged = [made_one[cell] for cell in merged]
    flames = [c for c in line1 if c >= 0x1000]
    assert max(line0, default=0) < 0x1000, "the flames' colours are in line 0"
    line1 = [c for c in line1 if c < 0x1000]
    line1 += [None] * (15 - len(shared) - len(line1) - len(flames)) + flames + list(shared)
    assert not flames or line1[FLAME_ENTRY - 1:FLAME_ENTRY + 1] == flames
    palette = [backdrop] + line0 + [0] * (15 - len(line0)) + [backdrop] + line1
    index = [{c: i + 1 for i, c in enumerate(line0)} | {BACKDROP: 0},
             {c: i + 1 for i, c in reversed(list(enumerate(line1)))} | {BACKDROP: 0}]
    palette = [(c or 0) & 0xFFF for c in palette]
    if level == BOSS_ACT:                       # its yellow has an entry the level leaves free
        assert line1[CAPSULE_ENTRY - 1] is None and all(c >= wall_first or opened.get((c % columns, c // columns)) for c, cell in
                                                        enumerate(merged) if CAPSULES[level][3][0x0EE] in cell), "2CF is not the capsule's only"
        index[1][CAPSULES[level][3][0x0EE]] = CAPSULE_ENTRY
    line1 = [c or 0 for c in line1]

    # tiles kept once with their flips; cells as the act's entries; blocks kept once
    tile_ids, tile_data, entries = {}, [], []
    ring_tiles, gone, wall_gone, turned = [[] for _ in frames], [], [], {}
    for number, (cell, s) in enumerate(zip(merged, sets)):
        line = 0 if s <= held else 1
        priority = number < grid_cells and shows[number]
        if number in ring_cell:                 # its tile's number is known once the others are counted
            entries.append((ring_cell[number], line << 14 | priority << 15))
            continue
        if grid_cells <= number < wall_first and (number - grid_cells) % 5 < 4:
            ring_tiles[(number - grid_cells) % 5].append(gg_format.encode_tile([index[line][c] for c in cell]))
            continue
        if (cell, line) not in turned:
            turned[cell, line] = gg_format.canonical([index[line][c] for c in cell])
        key, h, v = turned[cell, line]
        if key not in tile_ids:
            tile_ids[key] = len(tile_ids)
            tile_data.append(gg_format.encode_tile(list(key)))
        entry = tile_ids[key] | h << 12 | v << 13 | line << 14 | priority << 15
        (wall_gone if number >= wall_first else gone if number >= grid_cells else entries).append(entry)
    ring_first = len(tile_data)
    entries = [ring_first + e[0] | e[1] if isinstance(e, tuple) else e for e in entries]
    for frame in ring_tiles:
        tile_data += frame
    # each block column's rings: where they start in the list, then (row of 16 pixels) * 2 + (right half)
    places = sorted({(c % columns // 2, c // columns // 2) for c in ring_cell})
    seen = {y for _, y in places} | {y for _, y in walls}
    if seen and max(seen) - min(seen) > 127:    # (a byte has the row less 128 when it is past: no two may be the same)
        sys.exit(f"{level}: rings on rows {min(seen)} to {max(seen)}, more than a byte counts")
    starts = [sum(x // 2 < column for x, _ in places) for column in range(columns // 4 + 1)]
    ring_under = [[gone[ring_cell[cell]] for cell in ((y * 2 + j) * columns + x * 2 + i for j in (0, 1) for i in (0, 1))]
                  for x, y in places]           # each ring's 4 cells once it is taken
    wall_under = [[wall_gone[wall_kinds[under_wall(x * 2 + i, y * 2 + j)]] for j in (0, 1) for i in (0, 1)] for x, y in walls]
    # each tile's place in VRAM (tools/slots.py)
    shown = [[1 << (entries[y * columns + x] & 0xFFF) for x in range(columns)] for y in range(rows)]
    for c, k in ring_cell.items():
        shown[c // columns][c % columns] |= 1 << (gone[k] & 0xFFF)
    for (x, y), cells in zip(walls, wall_under):
        for n, entry in enumerate(cells):
            shown[y * 2 + (n >> 1)][x * 2 + (n & 1)] |= 1 << (entry & 0xFFF)
    slots = slots_of_tiles.assign(shown, ring_first + len(ring_kinds))
    block_ids, block_list, block_map = {}, [], []
    for by in range(rows // 4):
        for bx in range(columns // 4):
            block = tuple(entries[(by * 4 + c // 4) * columns + bx * 4 + c % 4] for c in range(16))
            if block not in block_ids:
                block_ids[block] = len(block_list)
                block_list.append(block)
            block_map.append(block_ids[block])

    name = level.replace("/", "_")
    folder = Path(out) / name
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "rings.bin").write_bytes(b"".join(n.to_bytes(2, "little") for n in starts)
                                     + bytes((y << 1 | x & 1) & 255 for x, y in places))
    (folder / "ring_gone.bin").write_bytes(b"".join(e.to_bytes(2, "little") for e in gone))
    (folder / "ring_under.bin").write_bytes(b"".join(e.to_bytes(2, "little") for ring in ring_under for e in ring))
    (folder / "walls.bin").write_bytes(b"".join(                 # the block column, ring_places' byte, the 4 cells
        bytes((x // 2, (y << 1 | x & 1) & 255)) + b"".join(e.to_bytes(2, "little") for e in cells)
        for (x, y), cells in zip(walls, wall_under)))
    (folder / "slots.bin").write_bytes(bytes(v for pair in slots for v in pair))
    (folder / "tiles.bin").write_bytes(b"".join(tile_data))
    (folder / "palette.bin").write_bytes(gg_format.cram_bytes(palette))
    (folder / "blocks.bin").write_bytes(b"".join(e.to_bytes(2, "little") for b in block_list for e in b))
    (folder / "map.bin").write_bytes(b"".join(n.to_bytes(2, "little") for n in block_map))

    # the check: each cell of the Pocket's picture and the same cell read from the files, pixel for pixel (a pair of
    # them is compared once); the two pictures are drawn when they differ
    stored = (folder / "tiles.bin").read_bytes()
    decoded = [gg_format.decode_tile(stored[i:i + 32]) for i in range(0, len(stored), 32)]
    cram = (folder / "palette.bin").read_bytes()
    colours = [int.from_bytes(cram[i:i + 2], "little") for i in range(0, 64, 2)]
    if level == BOSS_ACT:
        colours[16 + CAPSULE_ENTRY] = CAPSULES[level][3][0x0EE]
    stored = (folder / "blocks.bin").read_bytes()
    stored_blocks = [[int.from_bytes(stored[i + j:i + j + 2], "little") for j in range(0, 32, 2)]
                     for i in range(0, len(stored), 32)]
    stored = (folder / "map.bin").read_bytes()
    stored_map = [int.from_bytes(stored[i:i + 2], "little") for i in range(0, len(stored), 2)]

    def pocket_cell(cell):
        return [backdrop if c == BACKDROP else c & 0xFFF for c in cell]

    def stored_cell(entry):
        tile = gg_format.flip_tile(decoded[entry & 0xFFF], bool(entry & 0x1000), bool(entry & 0x2000))
        return [colours[(entry >> 14 & 1) * 16 + p] for p in tile]

    read = [stored_blocks[stored_map[(y // 4) * (columns // 4) + x // 4]][y % 4 * 4 + x % 4]
            for y in range(rows) for x in range(columns)]
    differs = {pair: sum(a != b for a, b in zip(pocket_cell(pair[0]), stored_cell(pair[1])))
               for pair in set(zip(merged, read))}
    differ = sum(differs[pair] for pair in zip(merged, read))
    if differ:
        for picture, cells in (("pocket.png", map(pocket_cell, merged[:grid_cells])), ("gg.png", map(stored_cell, read))):
            image = Image.new("RGB", (columns * 8, rows * 8))
            for number, cell in enumerate(cells):
                for p, c in enumerate(cell):
                    image.putpixel((number % columns * 8 + p % 8, number // columns * 8 + p // 8), gg_format.rgb(c))
            image.save(folder / picture)
    info = {"act": level, "size": [columns * 8, rows * 8], "blocks wide": columns // 4, "tiles": len(tile_data),
            "blocks": len(block_list), "rings": len(places), "ring tiles": len(ring_kinds), "line 0": len(line0), "line 1": len(set(line1) - {0} - set(shared)),
            "line 1 shared": sorted(f"{c:03X}" for c in shared if any(c in cell for cell in made_one.values())),
            "backdrop": f"{backdrop:03X}", "priority cells": sum(shows), "pixels that differ": differ,
            "colours made one": {f"{c:03X}": f"{into:03X}" for c, into in sorted(same.items()) if c != into}}
    (folder / "info.json").write_text(json.dumps(info, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{name}: {time.perf_counter() - took:.1f} s", flush=True)
    return info


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--decomp", default="D:/vs-cheviman/spa-decomp")
    parser.add_argument("--threads", type=int, default=13)
    parser.add_argument("--out", default=str(HERE / "build" / "levels"))
    parser.add_argument("acts", nargs="*", default=LEVELS)
    args = parser.parse_args()
    words, _ = read_words(os.path.join(args.decomp, "assets", "palettes", "PalCollection.txt"))
    collection = [tuple(words[i:i + 3]) for i in range(0, len(words), 3)]
    took = time.perf_counter()
    with ThreadPoolExecutor(args.threads) as pool:
        infos = list(pool.map(lambda act: convert(args.decomp, collection, act, args.out), args.acts))
    print(f"{'act':<24} {'size':>11} {'tiles':>5} {'blocks':>6} {'line0':>5} {'line1':>5} {'prio':>5} {'differ':>6}"
          " merged")
    for i in infos:
        print(f"{i['act']:<24} {'x'.join(map(str, i['size'])):>11} {i['tiles']:>5} {i['blocks']:>6} {i['line 0']:>5}"
              f" {i['line 1']:>5} {i['priority cells']:>5} {i['pixels that differ']:>6} {len(i['colours made one']):>6}")
    print(f"all: {time.perf_counter() - took:.1f} s")
    sys.exit(1 if any(i["pixels that differ"] for i in infos) else 0)


if __name__ == "__main__":
    main()
