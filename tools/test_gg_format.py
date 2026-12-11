"""Checks tools/gg_format.py (py tools/test_gg_format.py [path of gg_format.py])."""
import importlib.util, sys
path = sys.argv[1] if len(sys.argv) > 1 else "tools/gg_format.py"
spec = importlib.util.spec_from_file_location("gg_format", path)
g = importlib.util.module_from_spec(spec); spec.loader.exec_module(g)
# a tile: pixel (x, y) = (x + y) % 16
px = [(x + y) % 16 for y in range(8) for x in range(8)]
b = g.encode_tile(px)
assert isinstance(b, bytes) and len(b) == 32
# row 0: pixels 0..7 -> plane0 bits (msb = x0): values 0,1,..7 -> plane0 = 01010101b = 0x55, plane1 = 00110011b, plane2 = 00001111b, plane3 = 0
assert b[0:4] == bytes([0x55, 0x33, 0x0F, 0x00]), b[0:4].hex()
assert g.decode_tile(b) == px
assert g.flip_tile(px, True, False)[0:8] == [7, 6, 5, 4, 3, 2, 1, 0]
assert g.flip_tile(px, False, True)[0:8] == px[56:64]
assert g.flip_tile(g.flip_tile(px, True, True), True, True) == px
assert g.encode_entry(0x1FF, True, False, 1, True) == 0x1FF | 0x200 | 0x800 | 0x1000
assert g.decode_entry(0x1E05) == (5, True, True, 1, True)
assert g.cram_bytes([0x0F55, 0x0ABC]) == bytes([0x55, 0x0F, 0xBC, 0x0A])
assert g.rgb(0x0F50) == (0, 85, 255)          # 0BGR: B=F, G=5, R=0
# canonical: the same key for a tile and its flips, and the flips that turn the canonical one into it
for h in (False, True):
    for v in (False, True):
        f = g.flip_tile(px, h, v)
        key, fh, fv = g.canonical(f)
        assert key == g.canonical(px)[0]
        assert g.flip_tile(list(key), fh, fv) == f
# render: one 1x1 map of one block whose 16 entries all show tile 0 on line 0 / line 1
tiles = g.encode_tile(px)
palette = [0x0000] * 32
palette[1] = 0x000F
palette[17] = 0x00F0
block = [g.encode_entry(0, False, False, 0, False)] * 8 + [g.encode_entry(0, True, False, 1, False)] * 8
im = g.render(tiles, palette, [block], [0], 1)
assert im.size == (32, 32) and im.mode == "RGB"
assert im.getpixel((1, 0)) == (255, 0, 0)        # x=1,y=0 -> colour 1 of line 0 = red
assert im.getpixel((6, 16)) == (0, 255, 0)       # row 2 of cells (line 1, h-flipped): x=6 -> tile x=1, colour 1 -> palette[17]
print("ok")
