"""The end of Chaotic Space for src/ending.c (spa's zone_chaotic_space.c from LvlCS_EndCam on, player_scenes.c's Plr_CSEnd* and CSEmld_*,
zone_sky_chase.c's TlsPln_CS*): the view goes down to the clouds, Tails's plane comes, Super Sonic is Sonic again on it and the seven
emeralds go round him. For tools/convert_ending.py, from spa's ROM: its picture (LvlCS_TileMap), frames and palettes.

The emeralds are before and behind the plane, which has a line's 8 sprites: src/ending.c draws them itself in two rows of the picture's
cells, which are before the sprites, with holes where the plane and Sonic are. What it has for that:
- the two rows' own pixels, a routine for each column that pushes them (its 2 planes and 2 of 0) and goes back to IY;
- the holes, for each of the 8 places of the plane in a cell: for each of its 9 columns the first line (times 4), how many lines and
  their bits (0: a hole);
- an emerald in each of the 8 places too: for each of its 3 columns the first line (times 4), how many, and for each what of the cell
  stays, its white, and that with each of its other two colours.
"""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
import gg_format  # noqa: E402
from convert_chaotic_space import PICTURE_PALETTES, ROM, map_rows, pixels  # noqa: E402
from convert_objects import named_layouts, palette_of, picture  # noqa: E402
from frames import sky_chase  # noqa: E402

FIRST_ROW, LAST_ROW, STRIP = 6, 41, 32          # the picture's rows that are seen, the emeralds' first one
END_ROW = 23                                    # the first one when the view is down
# line 0: the clouds' four, the ones only above them, which are the emeralds' later
SKY = [0xB00, 0xDDC, 0xF30, 0xFA0, 0xF70, 0x900, 0x400, 0xD30]
EMERALD_COLOURS = [0xF00, 0x0F0, 0x080, 0x07F, 0x00B, 0x0FF, 0xDCF, 0x97E, 0x999, 0xF9C, 0xC09, 0xFFF]
# line 1, from its second entry on: Super Sonic's are where the act has them (convert_chaotic_space.py's LINE_1), whose colours it has at first
SPRITES = [0x9AA, 0x0CF, 0x0DF, 0x0AF, 0x03F, 0x4AF, 0x04F, 0x00A, 0x000, 0xFFF, 0xF55, 0x000, 0x2CF, 0x00F, 0x080]
AS = {0x08F: 0x07F, 0xFC0: 0xFA0, 0xDDD: 0xDDC}         # what line 0 has no room for
CLOUDS_AS = {0xF70: 0xF30}                      # (8 pixels)
EMERALDS = range(0x1A0, 0x1A7)                  # CSEmeraldPals
EMERALD_X, EMERALD_LINES = -7, 14               # its left side; its lines, from the strip's first
SUPER = 0x112, 0x110
SONIC = (36, 40, 44, 452)                       # PlrAni_CSEndLnd's and Lp's, PlrAni_CSEndW4's
SONIC_PALETTES = 0, 7
PROPELLERS = 0, 2, 3
PLANE_LEFT, PLANE_RIGHT, PROPELLER_X = -42, 22, 14
SPRITES_FROM = 256


def scenery():
    """the picture, 256 wide, a colour a pixel"""
    rom, rows = Path(ROM).read_bytes(), map_rows("chaotic_space", "LvlCS_TileMap")
    out = np.zeros((len(rows) * 8, 256), int)
    for r, row in enumerate(rows):
        for c, entry in enumerate(row):
            colours = [0xDDC, *palette_of(rom, PICTURE_PALETTES[entry >> 9 & 7])]
            out[r * 8:r * 8 + 8, c * 8:c * 8 + 8] = np.array(colours)[pixels(rom, entry)]
    return out


def frames():
    """Super Sonic's two, Sonic's, the plane's without its propeller, and its propeller's: {(x, y): colour} from their points"""
    rom, named = Path(ROM).read_bytes(), named_layouts(str(SPA_DECOMP / "assets/sprites"))
    plane = lambda *a: sky_chase.plane(*a)[0][0](rom, named)
    return ([picture(rom, [(f"Plr_f{n}", SUPER[0]), (f"Plr_f{n + 1}", SUPER[1])], named) for n in (1, 3)],
            [picture(rom, [(f"Player_f{n + k}", SONIC_PALETTES[k]) for k in (1, 0)], named) for n in SONIC],
            plane(PLANE_LEFT, PROPELLER_X), [plane(PROPELLER_X, PLANE_RIGHT, n) for n in PROPELLERS],
            [picture(rom, [("CSEmld_f0", n)], named) for n in EMERALDS])


def cut(image, entry, left, top):
    """its pieces on the grid that has (left, top): {(x, y): the tile}"""
    cells = {}
    for (x, y), colour in image.items():
        at = x - (x - left) % 8, y - (y - top) % 8
        cells.setdefault(at, [0] * 64)[(y - at[1]) * 8 + x - at[0]] = entry[colour]
    return {at: tuple(cell) for at, cell in cells.items()}


def best_grid(images, entry):
    """the grid with the fewest tiles for all of the images"""
    return min((len({cell for image in images for cell in cut(image, entry, left, top).values()}),
                sum(len(cut(image, entry, left, top)) for image in images), left, top) for left in range(8) for top in range(8))[2:]


def planes(tile, count):
    """the first planes of a tile, line by line"""
    data = gg_format.encode_tile(list(tile))
    return bytes(data[line * 4 + plane] for line in range(8) for plane in range(count))


# TlsPln_CSFly in steps, from a recording of spa's: how much farther right, and higher, the plane is in each
PLANE_X = "000010001000100010001000100100010001000100010001000100100010001000100100010001001000100010010001000100100010010001001001"
PLANE_Y = "011011011010110110101101101101011011010110110110101101101011011010110110110101101101011011010110110101101011011010110110"
PLANE_BELOW = 1                                 # its map is a line lower than its point says
BIAS_X, BIAS_Y = 48, 24                         # what the pieces' places have more, not to be negative
PLACES_FROM, SUPER_FROM = 64, 160               # the sprites' tiles: the first 64 are one of the two rows' places. Super Sonic's are where the
                                                # act had its HUD's


def closing(out):
    scene = scenery()
    clouds = scene[END_ROW * 8:]
    for was, now in CLOUDS_AS.items():
        clouds[clouds == was] = now
    index = {colour: n for n, colour in enumerate(SKY)}
    cell = lambda r, c: tuple(index[v] for v in scene[r * 8:r * 8 + 8, c * 8:c * 8 + 8].ravel().tolist())
    cells = {(r, c): cell(r, c) for r in range(FIRST_ROW, LAST_ROW + 1) for c in range(32)}
    # the tiles, from 1 on: the ones that stay once the emeralds' rows are drawn, the rest of 2 planes, the ones of 3
    stay = {tile for (r, _), tile in cells.items() if r >= END_ROW and r not in (STRIP, STRIP + 1)}
    tiles = sorted(dict.fromkeys(cells.values()), key=lambda tile: (max(tile) > 3, tile not in stay))
    flat = sum(max(tile) <= 3 for tile in tiles)
    if len(tiles) > 255 or len(stay) > 191 or any(tile not in stay for tile in tiles[:len(stay)]):
        sys.exit(f"closing: {len(tiles)} tiles, {len(stay)} to stay")
    place = {tile: n + 1 for n, tile in enumerate(tiles)}
    out.pieces["CLOSING_TILES"] = b"".join(planes(tile, 2 if n < flat else 3) for n, tile in enumerate(tiles))
    out.pieces["CLOSING_MAP"] = bytes(place[cells[r, c]] for r in range(FIRST_ROW, LAST_ROW + 1) for c in range(32))

    # the sprites: Super Sonic's; the plane alone and with each of Sonic's under it, about his point; the propeller's
    supers, sonics, plane, propellers, emeralds = frames()
    entry = {colour: n + 1 for n, colour in enumerate(SPRITES)}
    lower = lambda image: {(x, y + PLANE_BELOW): colour for (x, y), colour in image.items()}
    bodies = [lower(plane), *({**sonic, **lower(plane)} for sonic in sonics)]
    propellers = [lower(image) for image in propellers]
    places, shapes = {}, []
    for group, start in ((bodies, PLACES_FROM), (propellers, PLACES_FROM), (supers, SUPER_FROM)):
        start -= len(places) if start == SUPER_FROM else 0
        left, top = best_grid(group, entry)
        for image in group:
            pieces = []
            for (x, y), tile in sorted(cut(image, entry, left, top).items(), key=lambda item: item[0][::-1]):
                pieces.append((x + BIAS_X, y + BIAS_Y, places.setdefault(tile, start + len(places))))
            shapes.append(bytes((len(pieces),)) + bytes(v for piece in pieces for v in piece))
    out.pieces["CLOSING_POSES"] = b"".join((2 * len(shapes) + sum(map(len, shapes[:n]))).to_bytes(2, "little") for n in range(len(shapes))) + b"".join(shapes)
    others = sum(at < SUPER_FROM for at in places.values())
    out.pieces["CLOSING_SPRITES"] = b"".join(planes(tile, 4) for tile in places)

    # the emeralds' two rows
    rows = [cells[STRIP + k, c] for c in range(32) for k in (0, 1)]
    holes = {(x, y) for image in (*bodies, *propellers) for x, y in image if -3 <= y < 13}
    covers, covers_at = bytearray(), []
    for shift in range(8):
        covers_at.append(len(covers))
        for column in range(9):
            lines = [0xFF & ~sum(0x80 >> x for x in range(8) if (column * 8 + x - shift + PLANE_LEFT, y - 3) in holes) for y in range(16)]
            there = [y for y, bits in enumerate(lines) if bits != 0xFF]
            covers += bytes((there[0] * 4, there[-1] - there[0] + 1, *lines[there[0]:there[-1] + 1])) if there else bytes(2)
    spans, gems, gems_at = bytearray(), bytearray(), []
    parts = [None, *(palette_of(Path(ROM).read_bytes(), EMERALDS[0]))]
    gem = {at: parts.index(colour) for at, colour in emeralds[0].items()}
    if any({at: palette_of(Path(ROM).read_bytes(), n).index(c) + 1 for at, c in image.items()} != gem for n, image in zip(EMERALDS, emeralds)):
        sys.exit("closing: the emeralds are not alike")
    for shift in range(8):
        gems_at.append(len(gems))
        for column in range(3):
            lines = []
            for y in range(EMERALD_LINES):
                bits = [0, 0, 0, 0]
                for x in range(8):
                    bits[gem.get((column * 8 + x - shift + EMERALD_X, y - 3), 0)] |= 0x80 >> x
                lines.append(bits)
            there = [y for y, bits in enumerate(lines) if bits[0] != 0xFF]
            spans += bytes((there[0] * 4, there[-1] - there[0] + 1)) if there else bytes(2)
            for clear, white, light, dark in lines[there[0]:there[-1] + 1] if there else ():
                gems += bytes((clear, white, white | light, white | dark))
    routines, routines_at = bytearray(), []
    for column in range(32):
        routines_at.append(len(routines))
        pixels_2, held = b"".join(planes(tile, 2) for tile in rows[column * 2:column * 2 + 2]), None
        for line in range(30, -2, -2):
            word = pixels_2[line:line + 2]
            if any(word) and word != held:
                routines += b"\x21" + word                  # ld hl
                held = word
            routines += b"\xD5\xE5" if any(word) else b"\xD5\xD5"      # push de, push hl
        routines += b"\xFD\xE9"                            # jp (iy)
    tables, strip = b"", b""
    for ats, data in ((routines_at, routines), (covers_at, covers), (gems_at, gems)):
        tables += b"".join((96 + len(spans) + len(strip) + at).to_bytes(2, "little") for at in ats)
        strip += data
    out.pieces["CLOSING_STRIP"] = tables + bytes(spans) + strip
    line_0 = SKY[:4] + EMERALD_COLOURS
    looks = []
    for n in EMERALDS:
        white, light, dark = (line_0.index(AS.get(c, c)) for c in palette_of(Path(ROM).read_bytes(), n))
        if white != 15:
            sys.exit("closing: the emeralds' white is not entry 15")
        looks.append(f"EMERALD_COLUMN({n - EMERALDS[0]}, " + ", ".join("WLDB"[(light >> p & 1) + 2 * (dark >> p & 1)] for p in range(4)) + ")")
    colours = lambda line: ", ".join(f"0x{c:03X}" for c in line + [0] * (16 - len(line)))
    x, y, way = 80 - 32, 0, bytearray()
    for right, up in zip(PLANE_X, PLANE_Y):
        x, y = x + int(right), y + int(up)
        way += bytes((x, y))
    out.pieces["CLOSING_WAY"] = bytes(way)
    out.defines |= {"CLOSING_FLAT": flat, "CLOSING_COUNT": len(tiles), "CLOSING_ROW": FIRST_ROW, "CLOSING_ROWS": LAST_ROW - FIRST_ROW + 1,
                    "CLOSING_STRIP_ROW": STRIP, "CLOSING_SKY": colours(SKY), "CLOSING_LATER": colours(line_0), "CLOSING_LINE": colours([0] + SPRITES),
                    "CLOSING_GLOW": SPRITES.index(0x0DF) + 1, "CLOSING_BIAS_X": BIAS_X, "CLOSING_BIAS_Y": BIAS_Y, "CLOSING_FROM": PLACES_FROM,
                    "CLOSING_OTHERS": others, "CLOSING_SUPER": SUPER_FROM, "CLOSING_SUPERS": len(places) - others, "CLOSING_WAY_STEPS": len(way) // 2,
                    "CLOSING_HOLE_LEFT": 80 + PLANE_LEFT, "CLOSING_EMERALD_LEFT": 80 + EMERALD_X, "CLOSING_EMERALDS": " ".join(looks)}
    out.said.append(f"the end of Chaotic Space: {len(tiles)} tiles, {len(stay)} to the end, the sprites' {len(places)} ({len(places) - others} Super Sonic's); "
                    f"{sum(len(out.pieces[name]) for name in out.pieces if name.startswith('CLOSING_'))} bytes")
