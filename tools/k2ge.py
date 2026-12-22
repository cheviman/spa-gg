"""The Pocket's video chip from a dump of its memory (ngpref's FRAME_k2ge.bin, 8000-BFFF): its planes and its sprites apart, as
arrays of 12-bit colours, -1 where they are clear."""
import numpy as np


class K2ge:
    def __init__(self, path):
        self.memory = m = np.fromfile(path, np.uint8)
        self.palettes = [[[self.word(0x200 + kind * 0x80 + p * 8 + c * 2) & 0xFFF for c in range(4)] for p in range(16)] for kind in range(3)]
        tiles = (m[0x2000:0x4000:2].astype(int) | m[0x2001:0x4000:2].astype(int) << 8).reshape(512, 8)
        self.tiles = np.stack([tiles >> (14 - 2 * x) & 3 for x in range(8)], -1)
        self.back = self.word(0x3E0 + (int(m[0x118]) & 7) * 2) & 0xFFF if m[0x118] & 0xC0 == 0x80 else 0

    def word(self, at):
        return int(self.memory[at]) | int(self.memory[at + 1]) << 8

    def scroll(self, number):
        return int(self.memory[0x32 + 2 * (number - 1)]), int(self.memory[0x33 + 2 * (number - 1)])

    def plane(self, number, scroll=None):
        """plane 1 or 2, 256x256 from the screen's corner on (or from scroll)"""
        x0, y0 = self.scroll(number) if scroll is None else scroll
        full = np.full((256, 256), -1)
        for i in range(1024):
            e = self.word(0x1000 + (number - 1) * 0x800 + 2 * i)
            tile = self.tiles[e & 511]
            if not tile.any():
                continue
            tile = tile[:, ::-1] if e & 0x8000 else tile
            tile = tile[::-1] if e & 0x4000 else tile
            y, x = i // 32 * 8, i % 32 * 8
            full[y:y + 8, x:x + 8] = np.array([-1] + self.palettes[number][e >> 9 & 15][1:])[tile]
        return np.roll(full, (-y0, -x0), (0, 1))

    def sprites(self, keep=lambda x, y: True):
        """the sprites whose place keep takes, 256x256"""
        full, placed, x, y = np.full((256, 256), -1), [], 0, 0
        for i in range(64):
            tile, flags, to_x, to_y = map(int, self.memory[0x800 + 4 * i:0x804 + 4 * i])
            x = x + to_x & 255 if flags & 4 else to_x
            y = y + to_y & 255 if flags & 2 else to_y
            if flags & 0x18 and keep(x, y):
                placed.append((x, y, tile | (flags & 1) << 8, flags, int(self.memory[0xC00 + i]) & 15))
        for x, y, tile, flags, palette in reversed(placed):
            g = self.tiles[tile]
            g = g[:, ::-1] if flags & 0x80 else g
            g = g[::-1] if flags & 0x40 else g
            for j in range(8):
                for i in range(8):
                    if g[j, i]:
                        full[y + j & 255, x + i & 255] = self.palettes[0][palette][g[j, i]]
        return full


def over(*layers):
    """the layers one on the other, the first at the bottom"""
    out = layers[0]
    for layer in layers[1:]:
        out = np.where(layer >= 0, layer, out)
    return out
