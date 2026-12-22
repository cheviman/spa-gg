"""The Pocket's screens the converters read, made from the cartridge's dump: no emulator and no BIOS.

make(rom, pictures, ending) writes pictures/NAME.bmp (what tools/grab_pictures.py and grab_special.py take from the reference emulator)
and ending/NAME.bin (tools/grab_ending.py: the video chip's memory, 8000-BFFF). captures.dat says how: for each one, the capture it starts
from (its memory) and what is written over it. It has no picture in it: the tiles are places in the cartridge, the maps too (with what the
game adds to them), the colours are numbers of the game's palettes and how far its fades are; the rest are numbers: where the sprites are, the
scrolls, the texts' letters in the maps. tools/make_captures.py makes it; tools/check_captures.py compares what comes out with the emulator's.

captures.dat is JSON, compressed (LZMA): a list of captures, each a list of
- its name: "pictures/NAME.bmp" or "ending/NAME.bin";
- the capture it starts from, as how many before it (0: the memory all zeros);
- its writes, by kind (WRITES has the kinds), each kind's numbers in one list.
"""
import json
import lzma
from pathlib import Path

import numpy as np

SIZE, TILES, LINES = 0x4000, 0x2000, 0x200
WIDTH, HEIGHT = 160, 152
PALETTES, BLENDS, FONT_FLIP = 0x3C748, 0x3DF48, 0x5555          # PalCollection and PalBlendLUT, in the cartridge
PEN_BACK, PEN_OUTSIDE = 216, 217


def tiles(m, rom, place, count, source):
    """count tiles from place on, as they are in the cartridge at source (-1: clear)"""
    at, size = TILES + place * 16, count * 16
    m[at:at + size] = rom[source:source + size] if source >= 0 else bytes(size)


def letters(m, rom, place, count, source):
    """the same with the game's CopyNumTilesInv: the letters' colours 0 and 1 are 2 and 3 where the font has 0 and 1"""
    at = TILES + place * 16
    for n in range(0, count * 16, 2):
        word = rom[source + n] | rom[source + n + 1] << 8
        m[at + n:at + n + 2] = ((word ^ FONT_FLIP) * 2 & 0xFFFF | word).to_bytes(2, "little")


def cells(m, rom, place, count, source, more):
    """count of the maps' entries (0-1023 plane 1's, 1024-2047 plane 2's), the cartridge's at source and more"""
    at = 0x1000 + place * 2
    for n in range(0, count * 2, 2):
        m[at + n:at + n + 2] = ((rom[source + n] | rom[source + n + 1] << 8) + more & 0xFFFF).to_bytes(2, "little")


def row(m, rom, place, count, first, step):
    """count entries that go up by step: a clear row (0), a picture's tiles one after the other (1), a letter"""
    at = 0x1000 + place * 2
    for n in range(count):
        m[at + n * 2:at + n * 2 + 2] = (first + n * step & 0xFFFF).to_bytes(2, "little")


def channels(rom, number):
    return [word >> shift & 15 for at in range(PALETTES + number * 6, PALETTES + number * 6 + 6, 2)
            for word in (rom[at] | rom[at + 1] << 8,) for shift in (0, 4, 8)]


def colours(m, rom, line, number, more):
    """the 3 colours of a line (0-15 the sprites', 16-31 plane 1's, 32-47 plane 2's): a palette, with the whole screen's fade"""
    put(m, line, [min(max(c + more, 0), 15) for c in channels(rom, number)])


def blended(m, rom, line, number, to, state):
    """a line on its way from a palette to another: BlendColour"""
    out = []
    for a, b in zip(channels(rom, number), channels(rom, to)):
        out.append(a + rom[BLENDS + (b - a + 15) * 16 + state] & 15)
    put(m, line, out)


def put(m, line, nine):
    for n in range(3):
        at = LINES + line * 8 + 2 + n * 2
        m[at], m[at + 1] = nine[n * 3] | nine[n * 3 + 1] << 4, nine[n * 3 + 2]


def number(m, rom, place, value):
    """a byte: a sprite's place, tile and palette, a register"""
    m[place] = value


# each kind of write: the name it has in captures.dat, what does it and how many numbers it takes
WRITES = {"tiles": (tiles, 3), "letters": (letters, 3), "cells": (cells, 4), "row": (row, 4), "colours": (colours, 3), "blended": (blended, 4),
          "numbers": (number, 2)}


def memories(rom, recipe):
    """(name, its video memory) of each capture"""
    done = []
    for name, before, writes in recipe:
        m = bytearray(done[-before]) if before else bytearray(SIZE)
        for kind, numbers in writes.items():
            write, size = WRITES[kind]
            for at in range(0, len(numbers), size):
                write(m, rom, *numbers[at:at + size])
        if len(m) != SIZE:
            raise ValueError(f"{name}: a write goes past the video memory")
        done.append(bytes(m))
        yield name, done[-1]


def pens(memory):
    """the pen of each of the screen's 152x160 pixels, as the chip draws them (spa-decomp's k2ge.c)"""
    m = np.frombuffer(memory, np.uint8).astype(int)
    words = m[TILES::2] | m[TILES + 1::2] << 8
    shapes = np.stack([words >> (14 - 2 * x) & 3 for x in range(8)], -1).reshape(512, 8, 8)
    out = np.full((256, 256), PEN_BACK)

    def plane(at, x, y, base):
        e = m[at:at + 0x800:2] | m[at + 1:at + 0x800:2] << 8
        g = shapes[e & 511]
        g = np.where((e & 0x8000 > 0)[:, None, None], g[:, :, ::-1], g)
        g = np.where((e & 0x4000 > 0)[:, None, None], g[:, ::-1], g)
        p = np.where(g > 0, (base + ((e & 0x1E00) >> 7))[:, None, None] + g, 0).reshape(32, 32, 8, 8).transpose(0, 2, 1, 3).reshape(256, 256)
        p = np.roll(p, (-y, -x), (0, 1))
        out[p > 0] = p[p > 0]

    def sprites(priority):
        for flags, tile, x, y, base in reversed(placed):
            if flags >> 3 & 3 == priority:
                g = shapes[tile]
                g = g[:, ::-1] if flags & 0x80 else g
                g = g[::-1] if flags & 0x40 else g
                for j, i in zip(*np.nonzero(g)):
                    out[y + j & 255, x + i & 255] = base + g[j, i]

    placed, x, y = [], 0, 0
    for n in range(64):
        tile, flags, to_x, to_y = m[0x800 + 4 * n:0x804 + 4 * n].tolist()
        x = (x if flags & 4 else int(m[0x20])) + to_x & 255
        y = (y if flags & 2 else int(m[0x21])) + to_y & 255
        placed.append((flags, tile | (flags & 1) << 8, x, y, int(m[0xC00 + n] & 15) << 2))
    planes = [(0x1000, m[0x32], m[0x33], 0x40), (0x1800, m[0x34], m[0x35], 0x80)]
    for priority, one in enumerate(planes if m[0x30] & 0x80 else planes[::-1], 1):
        sprites(priority)
        plane(*one)
    sprites(3)
    left, top, width, height = m[2:6].tolist()
    outside = np.ones((256, 256), bool)
    outside[top:top + height, left:left + width] = False
    out[outside] = PEN_OUTSIDE
    return out[:HEIGHT, :WIDTH]


def bmp(memory):
    """the screen as ngpref writes it: 24 bits, from the bottom line up"""
    m = np.frombuffer(memory, np.uint8).astype(int)
    if m[0x7E2] & 0x80:
        raise ValueError("a screen of the black and white Pocket's")
    entry = np.arange(PEN_OUTSIDE + 1)
    entry[PEN_BACK] = 0xF0 + (m[0x118] & 7 if m[0x118] & 0xC0 == 0x80 else 0)
    entry[PEN_OUTSIDE] = 0xF8 + (m[0x12] & 7)
    colour = (m[LINES:0x400:2] | m[LINES + 1:0x400:2] << 8)[entry[pens(memory)]]
    image = np.stack([(colour >> shift & 15) * 17 for shift in (8, 4, 0)], -1).astype(np.uint8)
    size = WIDTH * HEIGHT * 3
    head = b"BM" + b"".join(n.to_bytes(4, "little") for n in (54 + size, 0, 54, 40, WIDTH, HEIGHT, 1 | 24 << 16, 0, 0, 0, 0, 0, 0))
    return head + image[::-1].tobytes()


def make(rom, pictures, ending):
    """every capture's file, from the cartridge's dump; how many"""
    recipe = json.loads(lzma.decompress(Path(__file__).with_name("captures.dat").read_bytes()))
    folders = {"pictures": Path(pictures), "ending": Path(ending)}
    for folder in folders.values():
        folder.mkdir(parents=True, exist_ok=True)
    for name, memory in memories(rom, recipe):
        kind, file = name.split("/")
        (folders[kind] / file).write_bytes(bmp(memory) if file.endswith(".bmp") else memory)
    return len(recipe)
