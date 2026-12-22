#!/usr/bin/env python3
"""How far Sonic Pocket Adventure is from the Game Gear: tiles, colours, sprites, RAM and cartridge.

Reads what spa-decomp extracted (assets/levels, assets/sprites, assets/palettes, assets.txt, symbols.txt) and
prints each act's needs next to the Game Gear's limits. Every number comes from the cartridge's data; the CPU
is not measured here (see docs/cuts.md).

    py -u tools/measure.py [--decomp ../spa-decomp] [--threads 16]
"""
import argparse
import os
import re
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

from PIL import Image

# ---- the Game Gear (SMS mode 4 VDP, Z80) -----------------------------------------------------------------------
GG_WINDOW_CELLS = (21, 19)                  # 160x144 and a cell more each way while it scrolls by pixels
GG_VRAM_TILES = (16384 - 0x700 - 0x100) // 32   # 448 tiles of 4 bits a pixel
GG_SPRITE_TILES = 192                       # the sprites' half, less the name and sprite tables at its top
GG_SPRITES_PER_LINE = 8
GG_RAM = 8192
# ---- the Neo Geo Pocket Color (K2GE, TLCS-900/H), console-decomp/ngp/docs/hardware.md ----------------------------
NGP_CHARACTERS = 512                        # 8x8 tiles of 2 bits a pixel, planes and sprites together
NGP_GAME_RAM = (0x4000, 0x6C00)             # the work RAM below the BIOS's area (6C00 on)

# in the order of spa's CurLevel
LEVELS = ["neo_south_island/act1", "neo_south_island/act2", "secret_plant/act1", "secret_plant/act2",
          "cosmic_casino/act1", "cosmic_casino/act2", "aquatic_relix/act1", "aquatic_relix/act2", "sky_chase", "aerobase",
          "gigantic_angel/act1", "gigantic_angel/act2", "last_utopia"]


def read_words(path):
    """A words file of the decomp's assets: 'words N width W', then rows of hex words (a '# ...' after them)"""
    lines = [line for line in open(path, encoding="utf-8").read().splitlines() if not line.startswith("#")]
    width = int(re.match(r"words \d+ width (\d+)", lines[0]).group(1))
    words = [int(w, 16) for line in lines[1:] for w in line.split("#")[0].split()]
    return words, width


def in_zone(level_dir, name):
    """An act's own file, or its zone's (the acts of a zone share blocks, tiles, palettes and collision)"""
    for d in (level_dir, os.path.dirname(level_dir)):
        if os.path.exists(os.path.join(d, name)):
            return os.path.join(d, name)
    raise FileNotFoundError(os.path.join(level_dir, name))


def read_tiles(path):
    """Each 8x8 tile of the sheet (16 a row) as its 64 pixels, 0-3"""
    image = Image.open(path)
    w, h = image.size
    pixels = image.load()
    tiles = []
    for ty in range(h // 8):
        for tx in range(w // 8):
            tiles.append([pixels[tx * 8 + x, ty * 8 + y] for y in range(8) for x in range(8)])
    return tiles


def plane_cells(map_words, map_width, blocks):
    """The plane cell by cell from its map of 32x32 blocks: (tile, palette) per cell, flips dropped (both
    consoles flip a tile for nothing)"""
    rows = len(map_words) // map_width
    grid = [[None] * (map_width * 4) for _ in range(rows * 4)]
    for by in range(rows):
        for bx in range(map_width):
            block = blocks[map_words[by * map_width + bx]]
            for cy in range(4):
                for cx in range(4):
                    entry = block[cy * 4 + cx]
                    grid[by * 4 + cy][bx * 4 + cx] = (entry & 0x1FF, (entry >> 9) & 15)
    return grid


def window_counts(keys, width, height):
    """Over every place of a width x height window (cell steps): the most distinct keys in it, and the most that
    come in on one step right or down (what VRAM must hold, what VBLANK must send). None is no key"""
    most = most_new = 0
    for transpose in (False, True):
        k = keys if not transpose else [list(col) for col in zip(*keys)]
        w, h = (width, height) if not transpose else (height, width)
        for y in range(len(k) - h + 1):
            count = Counter()
            for x in range(w):
                for yy in range(y, y + h):
                    count[k[yy][x]] += 1
            most = max(most, len(count) - (None in count))
            for x in range(w, len(k[0])):
                new = 0
                for yy in range(y, y + h):
                    key = k[yy][x]
                    count[key] += 1
                    new += count[key] == 1 and key is not None
                    gone = k[yy][x - w]
                    count[gone] -= 1
                    if not count[gone]:
                        del count[gone]
                most = max(most, len(count) - (None in count))
                most_new = max(most_new, new)
    return most, most_new


def measure_level(decomp, level, collection):
    started = time.time()
    level_dir = os.path.join(decomp, "assets", "levels", *level.split("/"))
    block_words, _ = read_words(in_zone(level_dir, "blocks.txt"))
    blocks = [block_words[i:i + 16] for i in range(0, len(block_words), 16)]
    tiles = read_tiles(in_zone(level_dir, "tiles.png"))
    kind = ["empty" if set(t) == {0} else "opaque" if 0 not in t else "partial" for t in tiles]
    colours_of = [set(t) - {0} for t in tiles]
    planes, palettes = [], []
    for n in (1, 2):
        words, width = read_words(os.path.join(level_dir, f"plane{n}.txt"))
        planes.append(plane_cells(words, width, blocks))
        ids, _ = read_words(in_zone(level_dir, f"palettes_plane{n}.txt"))
        palettes.append(ids[:ids.index(0xFFFF)] if 0xFFFF in ids else ids)
    front, back = planes
    top_tile = max(t for row in front + back for t, p in row)
    assert top_tile < len(tiles), (level, top_tile, len(tiles))

    def shown(t):
        return kind[t] != "empty"
    # plane 1 is drawn over Sonic and plane 2 under him (ScrollPlane2 clears PF's bit 7): plane 2 is the level,
    # plane 1 what passes in front. One plane on the Game Gear: each cell as one 4-bit tile, a 2-bit tile with
    # its palette being a tile of its own, and plane 1's see-through cells over plane 2 a mixed tile
    def merge(f, b):
        if kind[f[0]] == "opaque" or (shown(f[0]) and not shown(b[0])):
            return ("1",) + f
        if not shown(f[0]):
            return ("2",) + b if shown(b[0]) else None
        return ("mix",) + f + b
    level_keys = [[(t, p) if shown(t) else None for t, p in row] for row in back]
    merged = [[merge(f, back[y][x]) for x, f in enumerate(row)] for y, row in enumerate(front)]
    pairs_front = {(t, p) for row in front for t, p in row if shown(t)}
    pairs_back = {k for row in level_keys for k in row if k}
    pairs_mixed = {k for row in merged for k in row if k and k[0] == "mix"}
    win_level = window_counts(level_keys, *GG_WINDOW_CELLS)
    win_merged = window_counts(merged, *GG_WINDOW_CELLS)

    def colours(pairs, ids):
        return {collection[ids[p]][c - 1] for t, p in pairs for c in colours_of[t] if p < len(ids)}
    front_colours, back_colours = colours(pairs_front, palettes[0]), colours(pairs_back, palettes[1])
    cells = len(front) * len(front[0])
    empty = sum(1 for row in front for t, p in row if kind[t] == "empty")
    partial = sum(1 for row in front for t, p in row if kind[t] == "partial")
    return {
        "level": level, "seconds": time.time() - started,
        "size": (len(front[0]) * 8, len(front) * 8), "tiles": len(tiles), "blocks": len(blocks),
        "pairs_front": len(pairs_front), "pairs_back": len(pairs_back), "pairs_mixed": len(pairs_mixed),
        "win_level": win_level, "win_merged": win_merged,
        "front_colours": len(front_colours), "back_colours": len(back_colours),
        "all_colours": len(front_colours | back_colours),
        "empty": empty * 100 // cells, "partial": partial * 100 // cells,
    }


def sprite_frames(decomp):
    """Per set of sprites, each frame's 8x8 tiles as (x, y): 'tile ID X Y', and 'column ID X Y N' (N tiles down)"""
    sets = {}
    root = os.path.join(decomp, "assets", "sprites")
    for name in sorted(os.listdir(root)):
        folder = os.path.join(root, name)
        if not os.path.isdir(folder):
            continue
        frames = sets.setdefault(name, [])
        for file in sorted(os.listdir(folder)):
            if not file.endswith(".txt"):
                continue
            frame = None
            for line in open(os.path.join(folder, file), encoding="utf-8"):
                f = line.split()
                if line.startswith("["):
                    frame = []
                    frames.append(frame)
                elif f and f[0] == "tile" and frame is not None:
                    frame.append((int(f[2]), int(f[3])))
                elif f and f[0] == "column" and frame is not None:
                    frame.extend((int(f[2]), int(f[3]) + 8 * i) for i in range(int(f[4])))
    return sets


def per_line(frame):
    """The most 8x8 sprites a frame puts on one line"""
    lines = Counter()
    for x, y in frame:
        for line in range(y, y + 8):
            lines[line] += 1
    return max(lines.values()) if lines else 0


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--decomp", default=os.path.join(here, "..", "..", "spa-decomp"))
    ap.add_argument("--threads", type=int, default=min(16, len(LEVELS)))
    args = ap.parse_args()
    decomp = os.path.abspath(args.decomp)

    words, _ = read_words(os.path.join(decomp, "assets", "palettes", "PalCollection.txt"))
    collection = [words[i:i + 3] for i in range(0, len(words), 3)]

    print(f"Game Gear: 160x144, one plane, {GG_VRAM_TILES} tiles of 4 bits ({GG_SPRITE_TILES} for sprites at most), "
          f"64 sprites of 8x8 or 8x16, {GG_SPRITES_PER_LINE} a line, 2 lines of 16 colours, {GG_RAM} bytes of RAM")
    print(f"Neo Geo Pocket Color: 160x152, two planes, {NGP_CHARACTERS} tiles of 2 bits (planes and sprites), "
          f"64 sprites of 8x8, 16 palettes of 3 colours per plane and for the sprites, 12 KB of RAM and 4 KB the Z80's\n")

    started = time.time()
    with ThreadPoolExecutor(max_workers=args.threads) as pool:
        results = list(pool.map(lambda level: measure_level(decomp, level, collection), LEVELS))
    for r in results:
        w, h = r["size"]
        print(f"== {r['level']}: {w}x{h} pixels ({w / 160:.0f} x {h / 144:.1f} screens)  [{r['seconds']:.1f} s]")
        print(f"  on the Pocket: {r['tiles']} tiles of 2 bits, {r['blocks']} blocks. As 4-bit tiles (a tile with "
              f"its palette each): the level (plane 2) {r['pairs_back']}, what passes in front (plane 1) "
              f"{r['pairs_front']}, mixed where plane 1 is see-through {r['pairs_mixed']}: "
              f"{r['pairs_back'] + r['pairs_front'] + r['pairs_mixed']} against {GG_VRAM_TILES}")
        print(f"  plane 1 covers {100 - r['empty']}% of the cells ({r['partial']}% partly)")
        print(f"  a Game Gear screen while scrolling (21x19 cells): the level alone up to {r['win_level'][0]} tiles, "
              f"{r['win_level'][1]} new on one 8-pixel step; both planes in one up to {r['win_merged'][0]}, "
              f"{r['win_merged'][1]} new")
        print(f"  colours shown: the level {r['back_colours']}, plane 1 {r['front_colours']}, {r['all_colours']} "
              f"together (the Game Gear's background: 16, and the sprites' 16 to share)")
    print(f"  [the acts in {time.time() - started:.1f} s with {args.threads} threads]\n")

    print("== sprites (8x8 on both; the Game Gear shows 8 on a line)")
    for name, frames in sprite_frames(decomp).items():
        frames = [f for f in frames if f]
        if not frames:
            continue
        counts, lines = sorted(len(f) for f in frames), sorted(per_line(f) for f in frames)
        over = sum(1 for n in lines if n > GG_SPRITES_PER_LINE)
        print(f"  {name}: {len(frames)} frames; sprites a frame {counts[len(counts) // 2]} (median) / {counts[-1]} "
              f"(most); on one line {lines[len(lines) // 2]} / {lines[-1]}; {over} frames over 8 on a line")

    print("\n== RAM")
    variables = sorted({int(line.split()[0], 16) for line in open(os.path.join(decomp, "symbols.txt"), encoding="utf-8")
                        if re.match(r"^00[4-6][0-9A-F]{3}\s+var\s", line)})
    game = [a for a in variables if NGP_GAME_RAM[0] <= a < NGP_GAME_RAM[1]]
    print(f"  {len(game)} named variables from {game[0]:04X} to {game[-1]:04X}: the game's RAM spans "
          f"{game[-1] - NGP_GAME_RAM[0] + 1} bytes of {NGP_GAME_RAM[1] - NGP_GAME_RAM[0]}, the Game Gear has {GG_RAM} "
          f"for everything (the sound driver's and the stack's included)")
    spans = sorted(((b - a, a) for a, b in zip(game, game[1:])), reverse=True)[:6]
    names = {}
    for line in open(os.path.join(decomp, "symbols.txt"), encoding="utf-8"):
        f = line.split()
        if len(f) >= 3 and f[1] == "var" and re.fullmatch(r"00[4-6][0-9A-F]{3}", f[0]):
            names.setdefault(int(f[0], 16), f[2])
    print("  the widest gaps after a named variable (its table, or what has no name): " +
          ", ".join(f"{names[a]} {a:04X} {size}" for size, a in spans))

    print("\n== cartridge (assets.txt: the binary files of the disassembly, by folder)")
    parts = Counter()
    for line in open(os.path.join(decomp, "assets.txt"), encoding="utf-8"):
        f = line.split()
        if len(f) >= 3 and re.fullmatch(r"[0-9A-F]+", f[0]):
            folder = f[2].split("/")[0]
            if folder == "level":
                folder += " " + re.sub(r"^.*?_|\.bin$", "", f[2].split("/")[-1])
            parts[folder] += int(f[1])
    for what, size in parts.most_common():
        print(f"  {what}: {size}")
    print(f"  in all: {sum(parts.values())} of the cartridge's {os.path.getsize(os.path.join(decomp, 'rom', 'sonic.ngc'))}")


if __name__ == "__main__":
    main()
