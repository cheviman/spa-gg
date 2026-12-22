"""generator/captures.dat: how generator/captures.py makes, from the cartridge's dump, the captures that tools/grab_pictures.py,
grab_special.py and grab_ending.py take from the reference emulator. For who develops: a player needs neither this nor the emulator.

Usage: py -3.10 tools/make_captures.py [--raw FOLDER]

The endings' are build/ending's, whole. For the pictures it runs the emulator again with the same scripts, for the video memory at the same
frames (kept in --raw), of which it only looks for what is seen: the rest stays as it was in the capture that this one starts from. Each byte
to write is then looked for in the cartridge (captures.py's WRITES are the ways it can be there); what is not is a number, and what is
printed at the end says how many of each there are. A tile that is not in the cartridge stops it: no picture may go in captures.dat.
"""
import argparse
import json
import lzma
import subprocess
import sys
import tempfile
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERE / "tools"), str(HERE / "generator")]
import captures  # noqa: E402
from captures import BLENDS, FONT_FLIP, LINES, PALETTES, SIZE, TILES  # noqa: E402
from grab_ending import FRAMES, OUT as ENDING  # noqa: E402
from grab_pictures import OUT as PICTURES, RUNS, SPA  # noqa: E402
from grab_special import runs as special_runs  # noqa: E402

OUT = HERE / "generator" / "captures.dat"
MAPS, SPRITES, SPRITE_LINES = 0x1000, range(0x800, 0x900), range(0xC00, 0xC40)
REGISTERS = (*range(2, 6), 0x12, 0x20, 0x21, 0x30, *range(0x32, 0x36), 0x118, 0x7E2)      # the ones that a picture hangs on
KEY = 4                                         # a run of the maps' entries is looked for from this many on
FAR = 0.75                                      # a capture starts from an older one than the last only with this much less to write


def grab(script, frames, raw):
    """raw/NAME.bin, the video memory at each picture's frame"""
    wanted = {frame: name for frame, name in frames.items() if not (raw / f"{name}.bin").exists()}
    if not wanted:
        return
    with tempfile.TemporaryDirectory(dir=raw) as folder:
        keys = []
        if script:
            path = SPA / "tests" / "controls" / f"{script}.txt"
            if "\n" in script:
                path = Path(folder) / "keys.txt"
                path.write_text(script, encoding="utf-8", newline="\n")
            keys = ["--script", path]
        subprocess.run([SPA / "build" / "bin" / "ngpref.exe", "--nvram", SPA / "build" / "setup.nv", *keys, "--frames", str(max(wanted) + 1),
                        "--dump", *map(str, wanted), "--dump-dir", folder], check=True, cwd=SPA, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for frame, name in wanted.items():
            (raw / f"{name}.bin").write_bytes(Path(folder, f"{frame}_k2ge.bin").read_bytes())


def seen(memory):
    """which bytes of the memory the picture hangs on"""
    m, care = np.frombuffer(memory, np.uint8).astype(int), np.zeros(SIZE, bool)
    care[[*REGISTERS, *SPRITES, *SPRITE_LINES]] = True
    care[0x3E0:0x400] = True                    # the background's and the window's colours
    tiles, lines, x, y = set(), set(), 0, 0
    for plane in (0, 1):
        columns = {(int(m[0x32 + plane * 2]) + x >> 3) % 32 for x in range(captures.WIDTH)}
        rows = {(int(m[0x33 + plane * 2]) + y >> 3) % 32 for y in range(captures.HEIGHT)}
        for at in (MAPS + plane * 0x800 + row * 64 + column * 2 for row in rows for column in columns):
            care[at:at + 2] = True
            tiles.add(int(m[at] | m[at + 1] << 8) & 511)
            lines.add(16 + plane * 16 + (int(m[at + 1]) >> 1 & 15))
    for n in range(64):
        tile, flags = m[0x800 + n * 4:0x802 + n * 4].tolist()
        if flags & 0x18:
            tiles.add(tile | (flags & 1) << 8)
            lines.add(int(m[0xC00 + n]) & 15)
    for tile in tiles:
        care[TILES + tile * 16:TILES + 16 + tile * 16] = True
    for line in lines:
        care[LINES + line * 8:LINES + 8 + line * 8] = True
    return care


class Cartridge:
    """Where in the cartridge the tiles, the maps' entries and the colours of all the captures are"""

    def __init__(self, rom, memories):
        self.rom = rom
        flip = lambda at: b"".join(((w ^ FONT_FLIP) * 2 & 0xFFFF | w).to_bytes(2, "little") for w in (rom[at + n] | rom[at + n + 1] << 8 for n in range(0, 16, 2)))
        wanted = {m[at:at + 16] for m in memories for at in range(TILES, SIZE, 16)}
        self.tiles, self.letters = defaultdict(list), {}
        for at in range(len(rom) - 15):
            if rom[at:at + 16] in wanted:
                self.tiles[rom[at:at + 16]].append(at)
        lost = wanted - {bytes(16)} - set(self.tiles)
        for at in range(0, len(rom) - 15, 2) if lost else ():
            if flip(at) in lost:
                self.letters.setdefault(flip(at), at)
        self.lost = lost - set(self.letters)
        # the maps' entries by how each KEY of them go up from one to the next, at even places and at odd ones
        self.words = [np.frombuffer(rom[odd:len(rom) - odd], "<u2").astype(np.int64) for odd in (0, 1)]
        packed = lambda w: sum((np.diff(w)[n:len(w) - KEY + 1 + n] & 0xFFFF) << 16 * n for n in range(KEY - 1))
        keys = {k for m in memories for k in packed(np.frombuffer(m, "<u2", 2048, MAPS).astype(np.int64)).tolist()} - {0}
        there, sought = [packed(w) for w in self.words], np.array(sorted(keys))
        self.runs = defaultdict(list)
        for odd in (0, 1):
            for at in np.nonzero(np.isin(there[odd], sought))[0].tolist():
                self.runs[int(there[odd][at])].append((odd, at))
        self.packed = packed
        self.find_colours({m[LINES + 2 + line * 8:LINES + 8 + line * 8] for m in memories for line in range(48)})

    def find_colours(self, wanted):
        """for each line's 3 colours the palettes that give them, (number, the fade), and else (from, to, how far)"""
        shifts = np.array([0, 4, 8])
        c = (np.frombuffer(self.rom, "<u2", 3072, PALETTES).astype(int).reshape(1024, 3, 1) >> shifts & 15)
        pack = lambda c: ((c << shifts).sum(-1) << np.array([0, 16, 32])).sum(-1)
        code = {int.from_bytes(w, "little"): w for w in wanted}
        self.palettes, self.blends = defaultdict(list), defaultdict(list)
        for more in range(-15, 16):
            for n, k in enumerate(pack(np.clip(c + more, 0, 15)).tolist()):
                if k in code:
                    self.palettes[code[k]].append((n, more))
        left = np.array(sorted(k for k, w in code.items() if w not in self.palettes))
        table = np.frombuffer(self.rom, np.int8, 31 * 16, BLENDS).reshape(31, 16).astype(int)
        for state in range(16) if len(left) else ():
            for first in range(0, 1024, 128):
                a = c[first:first + 128, None]
                k = pack(a + table[c[None] - a + 15, state] & 15)
                for n, to in zip(*np.nonzero(np.isin(k, left))):
                    self.blends[code[int(k[n, to])]].append((int(n) + first, int(to), state))


def tile_writes(cart, m, off, out):
    """off: which bytes of the memory have to be written; the same in the next ones"""
    dirty = off[TILES:].reshape(512, 16).any(1).tolist()
    whole = lambda n: m[TILES + n * 16:TILES + 16 + n * 16]
    n = 0                                       # (a run may go over tiles that need not be written: they come out as they are)
    while n < 512:
        if not dirty[n]:
            n += 1
            continue
        if whole(n) == bytes(16):
            kind, source, last = "tiles", -1, n + 1
            while last < 512 and dirty[last] and whole(last) == bytes(16):
                last += 1
        elif whole(n) in cart.tiles:
            kind, best = "tiles", (0, 0)
            for at in cart.tiles[whole(n)]:
                count = 1
                while n + count < 512 and cart.rom[at + count * 16:at + 16 + count * 16] == whole(n + count):
                    count += 1
                best = max(best, (count, -at))
            source, last = -best[1], n + best[0]
            while not dirty[last - 1]:
                last -= 1
        elif whole(n) in cart.letters:
            kind, source, last = "letters", cart.letters[whole(n)], n + 1
            while last < 512 and dirty[last] and cart.letters.get(whole(last)) == source + (last - n) * 16:
                last += 1
        else:
            sys.exit(f"tile {n} is not in the cartridge: {whole(n).hex()}")
        out[kind] += [n, last - n, source]
        n = last


def cell_writes(cart, m, off, out):
    w = np.frombuffer(m, "<u2", 2048, MAPS).astype(np.int64)
    dirty = off[MAPS:TILES].reshape(2048, 2).any(1).tolist()
    keys, n = cart.packed(w).tolist(), 0
    while n < 2048:
        if not dirty[n]:
            n += 1
            continue
        step, count = 0, 1
        if n + 1 < 2048 and abs(int(w[n + 1] - w[n])) <= 1:
            step = int(w[n + 1] - w[n])
            while n + count < 2048 and w[n + count] - w[n + count - 1] == step:
                count += 1
        best = (0, 0, 0)
        for odd, at in cart.runs.get(keys[n], ())[:4000] if n < len(keys) else ():
            words = cart.words[odd]
            size = min(2048 - n, len(words) - at)
            same = (words[at:at + size] - words[at] - w[n:n + size] + w[n]) & 0xFFFF == 0
            run = size if same.all() else int(same.argmin())
            best = max(best, (run, -(at * 2 + odd), int(w[n] - words[at]) & 0xFFFF))
        if best[0] > max(count, KEY - 1):
            count = best[0]
            while not dirty[n + count - 1]:
                count -= 1
            out["cells"] += [n, count, -best[1], best[2]]
        else:
            while not dirty[n + count - 1]:
                count -= 1
            out["row"] += [n, count, int(w[n]), step if count > 1 else 0]
        n += count


def colour_writes(cart, m, off, before, out):
    """before: {line: the palette it had}, to keep to the same one where many give the same colours"""
    line_of = lambda n: m[LINES + 2 + n * 8:LINES + 8 + n * 8]
    dirty = np.nonzero(off[LINES:LINES + 0x180].reshape(48, 8)[:, 2:].any(1))[0].tolist()
    fades = Counter(more for n in dirty for more in {more for _, more in cart.palettes.get(line_of(n), ())})
    for n in dirty:
        ways = cart.palettes.get(line_of(n))
        if ways:
            number, more = min(ways, key=lambda way: (-fades[way[1]], abs(way[1]), way[0] != before.get(n), way[0]))
            out["colours"] += [n, number, more]
        elif line_of(n) in cart.blends:
            number, to, state = min(cart.blends[line_of(n)], key=lambda way: (way[0] != before.get(n), way))
            out["blended"] += [n, number, to, state]
        else:
            sys.exit(f"line {n}'s colours are not the cartridge's: {line_of(n).hex()}")
        before[n] = number


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--raw", type=Path, default=HERE / "local" / "gen" / "captures" / "memory")
    args = parser.parse_args()
    args.raw.mkdir(parents=True, exist_ok=True)
    runs = [*RUNS.items(), *special_runs().items()]
    with ThreadPoolExecutor(16) as pool:
        list(pool.map(lambda run: grab(*run, args.raw), runs))
    wanted = [(f"pictures/{name}.bmp", (args.raw / f"{name}.bin").read_bytes(), True) for _, frames in runs for _, name in sorted(frames.items())]
    wanted += [(f"ending/{name}_{frame}.bin", (ENDING / f"{name}_{frame}.bin").read_bytes(), False) for name, frames in FRAMES.items() for frame in frames]
    rom = (SPA / "rom" / "sonic.ngc").read_bytes()
    # what a picture does not hang on is out from the start, so that nothing of it is even looked for
    clean = lambda m: bytes(np.where(seen(m), np.frombuffer(m, np.uint8), 0).astype(np.uint8))
    cares = [seen(m) if picture else np.ones(SIZE, bool) for _, m, picture in wanted]
    wanted = [(name, clean(m) if picture else m) for name, m, picture in wanted]
    cart = Cartridge(rom, [m for _, m in wanted])
    if cart.lost:
        sys.exit(f"{len(cart.lost)} tiles are not in the cartridge: {[t.hex() for t in cart.lost]}")
    recipe, done, had = [], np.zeros((len(wanted) + 1, SIZE), np.uint8), [{}]       # (done's first is the clear memory)
    for i, ((name, m), care) in enumerate(zip(wanted, cares)):
        target = np.frombuffer(m, np.uint8)
        away = np.count_nonzero((done[:i + 1].view(np.uint64) ^ target.view(np.uint64)) & (care * np.uint8(255)).view(np.uint64), axis=1)
        source = int(away.argmin())
        source = i if away[source] >= away[i] * FAR else source
        off, out, before = (done[source] != target) & care, defaultdict(list), dict(had[source])
        tile_writes(cart, m, off, out)
        cell_writes(cart, m, off, out)
        colour_writes(cart, m, off, before, out)
        for at in np.nonzero(off[:MAPS])[0].tolist():
            if not (LINES <= at < LINES + 0x180 and at & 7 >= 2):
                out["numbers"] += [at, m[at]]
        now = bytearray(done[source].tobytes())
        for kind, numbers in out.items():
            write, size = captures.WRITES[kind]
            for at in range(0, len(numbers), size):
                write(now, rom, *numbers[at:at + size])
        done[i + 1] = np.frombuffer(bytes(now), np.uint8)
        had.append(before)
        if ((done[i + 1] != target) & care).any() or name.endswith(".bmp") and captures.bmp(bytes(now)) != (HERE / "build" / name).read_bytes():
            sys.exit(f"{name}: it does not come out the same")
        recipe.append([name, i + 1 - source if source else 0, out])
    data = json.dumps(recipe, separators=(",", ":")).encode()
    OUT.write_bytes(lzma.compress(data, preset=9 | lzma.PRESET_EXTREME))
    print(f"{len(recipe)} captures, {OUT.stat().st_size} bytes ({len(data)} before compressing)")
    report(recipe, rom)


def report(recipe, rom):
    """what is in captures.dat: of each kind of write how many there are and the bytes they make"""
    for kind, (_, size) in captures.WRITES.items():
        writes = [numbers[at:at + size] for _, _, all_ in recipe for numbers in (all_.get(kind, []),) for at in range(0, len(numbers), size)]
        each = {"tiles": 16, "letters": 16, "cells": 2, "row": 2}.get(kind)
        made = sum(w[1] for w in writes) * each if each else len(writes) * (1 if kind == "numbers" else 6)
        print(f"  {kind}: {len(writes)} writes, {made} bytes of video memory")
        if kind == "numbers":
            where = Counter("sprites" if w[0] in SPRITES else "sprites' lines" if w[0] in SPRITE_LINES else
                            "background and window colours, the greys of the black and white" if LINES <= w[0] < 0x400 else
                            "tiles (!)" if w[0] >= TILES else "maps (!)" if w[0] >= MAPS else "registers" for w in writes)
            print("   ", dict(where))
        if kind == "row":
            print("   ", {f"{name}": sum(w[1] for w in writes if test(w)) for name, test in
                          (("one entry", lambda w: w[1] == 1), ("the same again", lambda w: w[1] > 1 and w[3] == 0), ("one after the other", lambda w: w[3]))})
        if kind == "tiles":
            print("    clear:", sum(w[1] for w in writes if w[2] < 0), "tiles; different places:", len({w[2] for w in writes}))


if __name__ == "__main__":
    main()
