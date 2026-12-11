"""Game Gear VDP formats: tile encoding/decoding, name table entries,
palette cramming, and full-screen rendering via Pillow."""

from PIL import Image


def encode_tile(pixels):
    """Encode 64 pixel indices (0-15, row-by-row y*8+x) into 32 bytes.

    For each row y: 4 bytes (bitplanes 0-3).
    Each byte: bit 7 = pixel x=0, bit 0 = pixel x=7.
    Bitplane k holds bit k of every pixel in that row.
    """
    data = bytearray(32)
    for y in range(8):
        for x in range(8):
            p = pixels[y * 8 + x]
            for k in range(4):
                if p & (1 << k):
                    data[y * 4 + k] |= 1 << (7 - x)
    return bytes(data)


def decode_tile(data):
    """Decode 32 bytes (encode_tile format) into a list of 64 pixel indices."""
    pixels = [0] * 64
    for y in range(8):
        for x in range(8):
            p = 0
            for k in range(4):
                if data[y * 4 + k] & (1 << (7 - x)):
                    p |= 1 << k
            pixels[y * 8 + x] = p
    return pixels


def flip_tile(pixels, h, v):
    """Return a new list: h mirrors each row (x -> 7-x), v mirrors rows (y -> 7-y)."""
    result = [0] * 64
    for y in range(8):
        for x in range(8):
            sx = 7 - x if h else x
            sy = 7 - y if v else y
            result[y * 8 + x] = pixels[sy * 8 + sx]
    return result


def canonical(pixels):
    """Return (key, h, v) where key is the smallest tuple of the 4 flips,
    and h, v are the flips that turn key back into pixels."""
    best = None
    bh = bv = False
    for h, v in [(False, False), (True, False), (False, True), (True, True)]:
        t = tuple(flip_tile(pixels, h, v))
        if best is None or t < best:
            best = t
            bh, bv = h, v
    return best, bh, bv


def encode_entry(tile, hflip, vflip, line, priority):
    """Pack a name table entry: bits 0-8 tile, 9 hflip, 10 vflip, 11 line, 12 priority."""
    return (tile & 0x1FF) | (int(hflip) << 9) | (int(vflip) << 10) | \
           (int(line) << 11) | (int(priority) << 12)


def decode_entry(word):
    """Unpack a name table entry into (tile, hflip, vflip, line, priority)."""
    return (
        word & 0x1FF,
        bool(word & (1 << 9)),
        bool(word & (1 << 10)),
        bool(word & (1 << 11)),
        bool(word & (1 << 12)),
    )


def cram_bytes(colours):
    """Pack 12-bit 0BGR colour words as 2 bytes little-endian each."""
    out = bytearray()
    for c in colours:
        out.append(c & 0xFF)
        out.append((c >> 8) & 0xFF)
    return bytes(out)


def rgb(colour):
    """Expand a 12-bit 0BGR colour to (r, g, b), each 4-bit channel * 17."""
    return (colour & 0xF) * 17, ((colour >> 4) & 0xF) * 17, ((colour >> 8) & 0xF) * 17


def render(tiles, palette, blocks, block_map, map_width):
    """Render a full screen image.

    tiles: iterable of bytes (32 per tile, encode_tile format).
    palette: list of 32 0BGR colours (line 0 = 0-15, line 1 = 16-31).
    blocks: list of blocks, each a list of 16 entries (4x4 cells, row-by-row).
    block_map: list of block indices; map_width blocks per row.
    Returns PIL Image RGB of size (map_width*32, rows*32).
    """
    rows = len(block_map) // map_width
    img = Image.new('RGB', (map_width * 32, rows * 32))
    px = img.load()

    tile_cache = {}

    def get_tile(idx):
        if idx not in tile_cache:
            tile_cache[idx] = decode_tile(tiles[idx * 32:(idx + 1) * 32])
        return tile_cache[idx]

    pal_rgb = [rgb(c) for c in palette]

    for i, block_idx in enumerate(block_map):
        bx = i % map_width
        by = i // map_width
        block = blocks[block_idx]
        for cell in range(16):
            cx = cell % 4
            cy = cell // 4
            tile_idx, hflip, vflip, line, _priority = decode_entry(block[cell])
            tdata = get_tile(tile_idx)
            if hflip or vflip:
                tdata = flip_tile(tdata, hflip, vflip)
            ox = bx * 32 + cx * 8
            oy = by * 32 + cy * 8
            for py in range(8):
                for pxx in range(8):
                    p = tdata[py * 8 + pxx]
                    px[ox + pxx, oy + py] = pal_rgb[line * 16 + p]

    return img
