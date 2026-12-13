#!/usr/bin/env python3
"""Render a Neo Geo Pocket Color K2GE 16 KB video memory image to a 160x152 PNG.

Usage: py k2ge_view.py IMAGE OUT.png [--offset N]
"""
import argparse
import struct
import zlib


def main():
    ap = argparse.ArgumentParser(description="K2GE video memory to PNG")
    ap.add_argument("IMAGE")
    ap.add_argument("OUT")
    ap.add_argument("--offset", type=int, default=0)
    args = ap.parse_args()

    with open(args.IMAGE, "rb") as f:
        blob = f.read()
    k = blob[args.offset:args.offset + 0x4000]
    if len(k) < 0x4000:
        k = k + bytes(0x4000 - len(k))

    def w(x):
        return k[x] | (k[x + 1] << 8)

    # --- palette ---------------------------------------------------------
    palette = [0] * 0x200
    for entry in range(0x200):
        c = w(0x200 + 2 * entry) & 0x0FFF
        palette[entry] = (
            ((c & 15) * 17) << 16 |
            (((c >> 4) & 15) * 17) << 8 |
            ((c >> 8) & 15) * 17
        )

    # --- tiles -----------------------------------------------------------
    tiles = [None] * 512
    for t in range(512):
        rows = []
        for r in range(8):
            word = w(0x2000 + t * 16 + r * 2)
            rows.append(tuple((word >> (14 - 2 * j)) & 3 for j in range(8)))
        tiles[t] = rows

    # --- back colour -----------------------------------------------------
    bg = k[0x118]
    back_entry = 0xF0 + (bg & 7) if (bg & 0xC0) == 0x80 else 0xF0
    back_colour = palette[back_entry]

    # --- plane / sprite data --------------------------------------------
    # front plane is plane 2 when bit 7 of k[0x30] is set, else plane 1
    if k[0x30] & 0x80:
        front_map, front_base, front_sx, front_sy = 0x1800, 0x80, k[0x34], k[0x35]
        back_map, back_base, back_sx, back_sy = 0x1000, 0x40, k[0x32], k[0x33]
    else:
        front_map, front_base, front_sx, front_sy = 0x1000, 0x40, k[0x32], k[0x33]
        back_map, back_base, back_sx, back_sy = 0x1800, 0x80, k[0x34], k[0x35]

    planes = []
    for base, pbase, sx, sy in ((back_map, back_base, back_sx, back_sy), (front_map, front_base, front_sx, front_sy)):
        grid = []
        for row in range(32):
            line = []
            for col in range(32):
                e = w(base + row * 64 + col * 2)
                line.append((e & 0x1FF, (e >> 9) & 15, e & 0x4000, e & 0x8000))
            grid.append(line)
        planes.append((grid, pbase, sx, sy))

    sprites = []
    ax = ay = 0
    for i in range(64):
        data = w(0x800 + 4 * i)
        x = k[0x802 + 4 * i]
        y = k[0x803 + 4 * i]
        ax = (ax + x) & 255 if data & 0x0400 else (k[0x20] + x) & 255
        ay = (ay + y) & 255 if data & 0x0200 else (k[0x21] + y) & 255
        sprites.append((data, ax, ay))

    def draw_plane(buf, grid, base, sx, sy):
        for y in range(152):
            py = (y + sy) & 255
            line = py & 7
            row = grid[py >> 3]
            off = y * 160
            for x in range(160):
                px = (x + sx) & 255
                tile, p, vflip, hflip = row[px >> 3]
                trow = tiles[tile][7 - line if vflip else line]
                col = 7 - (px & 7) if hflip else px & 7
                value = trow[col]
                if value:
                    buf[off + x] = palette[(base + p * 4 + value) & 0x1FF]

    def draw_sprites(buf, priority):
        for i in range(63, -1, -1):
            data, ax, ay = sprites[i]
            if (data >> 11) & 3 != priority:
                continue
            tile = data & 0x1FF
            vflip = data & 0x4000
            hflip = data & 0x8000
            pbase = (k[0xC00 + i] & 15) * 4
            for j in range(8):
                trow = tiles[tile][7 - j if vflip else j]
                col = 7 - j if hflip else j
                value = trow[col]
                if not value:
                    continue
                colour = palette[(pbase + value) & 0x1FF]
                sx = (ax + j) & 255
                for dy in range(8):
                    sy = (ay + dy) & 255
                    if sx < 160 and sy < 152:
                        buf[sy * 160 + sx] = colour

    buf = [back_colour] * (160 * 152)
    draw_sprites(buf, 1)
    draw_plane(buf, *planes[0])
    draw_sprites(buf, 2)
    draw_plane(buf, *planes[1])
    draw_sprites(buf, 3)

    raw = bytearray()
    for y in range(152):
        raw.append(0)
        off = y * 160
        for x in range(160):
            c = buf[off + x]
            raw += bytes((c >> 16, (c >> 8) & 0xFF, c & 0xFF))

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", struct.pack(">IIBBBBB", 160, 152, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(bytes(raw), 9)) +
           chunk(b"IEND", b""))
    with open(args.OUT, "wb") as f:
        f.write(png)

    print(len(set(buf)))


if __name__ == "__main__":
    main()
