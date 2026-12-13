"""Converts spa's acts (spa-decomp's assets/levels) to the Game Gear's formats, and checks them by drawing.

Usage: py -u tools/convert.py [--decomp D:/vs-cheviman/spa-decomp] [--threads 13] [--out build/levels] [act ...]

An act's two planes become one: a cell where plane 1 shows is drawn from plane 1 over plane 2's pixels (plane 1 is
drawn over Sonic, plane 2 under him: ScrollPlane2 clears PF's bit 7), and that cell gets the priority bit when
plane 1 shows in half of it or more (PRIORITY_PIXELS), so its colour-0 pixels are the only ones a sprite shows
through (a mixed cell's plane 2 pixels go over Sonic too, and one with less of plane 1 goes under him: what the
one plane loses). Each cell is a 4-bit tile of its colours, kept once with its flips (the Game Gear's tile flips).
The colours (12-bit on both consoles) go in the two 16-colour lines, each cell's in one (pack): line 1 as small as
it can be, as it is the sprites' line too: its last entries are the sprites' colours (SPRITE_COLOURS, at entries
16 - len), which the level shares, and the level's other colours of line 1 take the entries before them; when an
act's colours do not fit, the two closest are made one until they do (info.json lists them, and the check draws the Pocket's picture with
them); colour 0 of both lines is
the backdrop (VDPBGColor on the Pocket; a stand-in, BACKDROP, until the act's own is read).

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
import gg_format  # noqa: E402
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


def distance(a, b):
    """How far two 0BGR colours are: the squares of their channels' differences"""
    return sum(((a >> k & 15) - (b >> k & 15)) ** 2 for k in (0, 4, 8))


def pack(sets, shared, tries=3000):
    """Two lines of colours that every cell's colours fit in one of: line 0 at most 15, line 1 at most 15 with the
    shared colours (the sprites') always in it, line 1's others as few as can be found. Only the sets no other set holds are placed; each, in a shuffled order
    (a fixed seed), goes where it adds the fewest colours. None when no try fits."""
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


# a cell gets the priority bit when plane 1 shows in half of its pixels or more: one where it shows less (an arc
# of a ring, the edge of a trunk) is drawn under Sonic, or its plane 2 pixels would hide him (all of his body, as
# he ran past a row of rings)
PRIORITY_PIXELS = 32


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

    # the merged cells: 64 colours each (BACKDROP where both planes are transparent), and whether plane 1 shows
    merged, shows = [], []
    for y in range(rows):
        for x in range(columns):
            f = cell_pixels(front[y][x], tiles, palettes[0], collection)
            b = cell_pixels(back[y][x], tiles, palettes[1], collection)
            merged.append([fp if fp is not None else bp if bp is not None else BACKDROP for fp, bp in zip(f, b)])
            shows.append(sum(p is not None for p in f) >= PRIORITY_PIXELS)

    # the two lines (pack); when the colours do not fit, the two closest are made one, the one fewer cells use
    # taking the other's (the merges are in info.json, and the Pocket's picture is drawn with them)
    use = Counter(c for cell in merged for c in set(cell) if c != BACKDROP)
    same = {c: c for c in use}
    while True:
        sets = [frozenset(same[c] for c in cell if c != BACKDROP) for cell in merged]
        packed = pack(set(sets), shared)
        if packed:
            break
        kept = sorted(set(same.values()))
        a, b = min(((a, b) for i, a in enumerate(kept) for b in kept[i + 1:]), key=lambda pair: (distance(*pair), pair))
        gone, into = (a, b) if (use[a], a) < (use[b], b) else (b, a)
        for c in same:
            if same[c] == gone:
                same[c] = into
    line0, line1 = packed
    held = set(line0)
    merged = [[same.get(c, c) for c in cell] for cell in merged]
    line1 = line1 + [0] * (15 - len(shared) - len(line1)) + list(shared)
    palette = [BACKDROP] + line0 + [0] * (15 - len(line0)) + [BACKDROP] + line1
    index = [{c: i + 1 for i, c in enumerate(line0)} | {BACKDROP: 0},
             {c: i + 1 for i, c in reversed(list(enumerate(line1)))} | {BACKDROP: 0}]

    # tiles kept once with their flips; cells as the act's entries; blocks kept once
    tile_ids, tile_data, entries = {}, [], []
    for cell, s, priority in zip(merged, sets, shows):
        line = 0 if s <= held else 1
        key, h, v = gg_format.canonical([index[line][c] for c in cell])
        if key not in tile_ids:
            tile_ids[key] = len(tile_ids)
            tile_data.append(gg_format.encode_tile(list(key)))
        entries.append(tile_ids[key] | h << 12 | v << 13 | line << 14 | priority << 15)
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
    (folder / "tiles.bin").write_bytes(b"".join(tile_data))
    (folder / "palette.bin").write_bytes(gg_format.cram_bytes(palette))
    (folder / "blocks.bin").write_bytes(b"".join(e.to_bytes(2, "little") for b in block_list for e in b))
    (folder / "map.bin").write_bytes(b"".join(n.to_bytes(2, "little") for n in block_map))

    # the check: both pictures from the files each console's side reads
    pocket = Image.new("RGB", (columns * 8, rows * 8))
    pocket.putdata([gg_format.rgb(merged[(y // 8) * columns + x // 8][(y % 8) * 8 + x % 8])
                    for y in range(rows * 8) for x in range(columns * 8)])
    decoded = [gg_format.decode_tile((folder / "tiles.bin").read_bytes()[i:i + 32])
               for i in range(0, len(tile_data) * 32, 32)]
    cram = (folder / "palette.bin").read_bytes()
    colours = [gg_format.rgb(int.from_bytes(cram[i:i + 2], "little")) for i in range(0, 64, 2)]
    stored = (folder / "blocks.bin").read_bytes()
    stored_blocks = [[int.from_bytes(stored[i + j:i + j + 2], "little") for j in range(0, 32, 2)]
                     for i in range(0, len(stored), 32)]
    stored_map = [int.from_bytes(m, "little") for m in
                  (lambda data: [data[i:i + 2] for i in range(0, len(data), 2)])((folder / "map.bin").read_bytes())]
    gg = Image.new("RGB", (columns * 8, rows * 8))
    pixels = []
    for y in range(rows * 8):
        for x in range(columns * 8):
            entry = stored_blocks[stored_map[(y // 32) * (columns // 4) + x // 32]][(y % 32 // 8) * 4 + x % 32 // 8]
            tile = gg_format.flip_tile(decoded[entry & 0xFFF], bool(entry & 0x1000), bool(entry & 0x2000))
            pixels.append(colours[(entry >> 14 & 1) * 16 + tile[(y % 8) * 8 + x % 8]])
    gg.putdata(pixels)
    differ = sum(a != b for a, b in zip(pocket.get_flattened_data(), gg.get_flattened_data()))
    if differ:
        pocket.save(folder / "pocket.png")
        gg.save(folder / "gg.png")
    info = {"act": level, "size": [columns * 8, rows * 8], "blocks wide": columns // 4, "tiles": len(tile_data),
            "blocks": len(block_list), "line 0": len(line0), "line 1": len(set(line1) - {0} - set(shared)),
            "line 1 shared": sorted(f"{c:03X}" for c in shared if any(c in cell for cell in merged)),
            "priority cells": sum(shows), "pixels that differ": differ,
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
