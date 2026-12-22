"""Converts the frames of spa's objects and of its HUD (the Pocket's ROM) into Game Gear sprite tiles, in the ROM's banks.

Usage: py tools/convert_objects.py ACT_FOLDER [--rom sonic.ngc] --out build/game/gen --first-bank N

FRAMES (tools/object_frames.py) names each frame: spa's layout of 2-bit pieces (CopySprites reads it; the low word of
its address), one or more (layout, palette) layers, the first over the later ones, and the palette of PalCollection.
Each frame becomes a picture of 0BGR colours, kept four times by spa's flip bits as the player's are
(tools/convert_player.py), cut in 8x8 tiles.

The colours are the ones of the act's line 1 (the level's and Sonic's), each colour of a frame the closest entry; the
entries the act leaves free take the colours that are farthest from any.

Files: object_sprites_bankN.c (each frame's tiles, then its pieces), the first (--first-bank, OBJECT_DATA_BANK) with
object_frames[frame * 4 + flip / 40h] and hud_tiles; object_sprites.h: the banks and a FRAME_ name for each frame;
object_palette.bin: the act's line 1 with the free entries filled.
"""
import argparse
import json
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from convert_player import CARTRIDGE_BASE, ORIENTATIONS, BANK_SIZE, c_array, pieces_of, tile_pixels  # noqa: E402
from object_frames import BOSS_ACT, BOSS_COLOURS, BOSS_FRAMES, FRAMES, HUD, HUD_LETTERS  # noqa: E402

PAL_COLLECTION = 0x23C748
TAILS_PALETTES = (0x1B9, 0x1BA)                 # PlrPal_AWater's second pair


def palette_of(rom, number):
    at = PAL_COLLECTION - CARTRIDGE_BASE + number * 6
    return [int.from_bytes(rom[at + 2 * i:at + 2 * i + 2], "little") & 0xFFF for i in range(3)]


def named_layouts(folder):
    """The frames of assets/sprites by name: their pieces (tile, x, y), a column's tiles one under another"""
    layouts, pieces = {}, None
    for path in Path(folder).rglob("*.txt"):
        for line in path.read_text(encoding="utf-8").splitlines():
            if line.startswith("["):
                pieces = layouts.setdefault(line[1:line.index("]")], [])
            elif line.startswith("tile "):
                tile, x, y = line.split()[1:4]
                pieces.append((int(tile, 16), int(x), int(y)))
            elif line.startswith("column "):
                tile, x, y, count = line.split()[1:5]
                pieces += [(int(tile, 16) + k, int(x), int(y) + 8 * k) for k in range(int(count))]
    return layouts


def picture(rom, layers, named):
    """{(x, y): 0BGR} from the point spa draws at; the first layer, and in a layer the earlier piece, over the others"""
    image = {}
    for layout, palette in reversed(layers):
        colours = palette_of(rom, palette)
        for tile, x, y in reversed(named[layout] if isinstance(layout, str)
                                   else pieces_of(rom, CARTRIDGE_BASE | layout)):
            for r, row in enumerate(tile_pixels(rom, tile)):
                for c, colour in enumerate(row):
                    if colour:
                        image[(x + c, y + r)] = colours[colour - 1]
    return image


def distance(a, b):
    return sum(((a >> k & 15) - (b >> k & 15)) ** 2 for k in (0, 4, 8))


def fill_line(line, images):
    """The act's line 1 with its free entries (0, but the first and Sonic's black) given to the colours it lacks most"""
    line = list(line)
    use = Counter(c for image in images for c in image.values())
    for entry in [e for e in range(1, 10) if line[e] == 0]:
        held = [line[e] for e in range(1, 16) if e >= 10 or line[e]]
        worst = max(use, key=lambda c: (min(distance(c, h) for h in held) * use[c], c))
        if min(distance(worst, h) for h in held) == 0:
            break
        line[entry] = worst
    return line


def tiles_of(image, entry_of):
    """The picture cut into 8x8 tiles from its top-left pixel, the empty cells left out: (tiles, pieces)"""
    if not image:
        return b"", b""
    left, top = min(x for x, _ in image), min(y for _, y in image)
    right, bottom = max(x for x, _ in image), max(y for _, y in image)
    tiles, pieces = bytearray(), bytearray()
    for cell_y in range(top, bottom + 1, 8):
        for cell_x in range(left, right + 1, 8):
            data, any_pixel = bytearray(32), False
            for r in range(8):
                for c in range(8):
                    colour = image.get((cell_x + c, cell_y + r))
                    if colour is None:
                        continue
                    any_pixel = True
                    for plane in range(4):
                        if entry_of[colour] >> plane & 1:
                            data[4 * r + plane] |= 0x80 >> c
            if any_pixel:
                tiles += data
                pieces += bytes((cell_x & 0xFF, cell_y & 0xFF))
    return bytes(tiles), bytes(pieces)


def letter(rom, at):
    """A letter of the small font, white with its shadow, without the box's ground"""
    rows = [int.from_bytes(rom[at - CARTRIDGE_BASE + 2 * y:at - CARTRIDGE_BASE + 2 * y + 2], "little") for y in range(8)]
    return {(x - 7, y - 7): 0xFFF if value == 1 else 0 for y, row in enumerate(rows) for x in range(8)
            if (value := row >> (14 - 2 * x) & 3) in (1, 3)}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act")
    parser.add_argument("--rom", default="D:/vs-cheviman/spa-decomp/rom/sonic.ngc")
    parser.add_argument("--out", required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--tails", action="store_true", help="with Tails' colours where Sonic's are in the line (10 to 15)")
    args = parser.parse_args()
    rom, out = Path(args.rom).read_bytes(), Path(args.out)
    cram = Path(args.act, "palette.bin").read_bytes()
    line = [int.from_bytes(cram[32 + 2 * i:34 + 2 * i], "little") for i in range(16)]
    if args.tails:
        line[10:] = [c for number in TAILS_PALETTES for c in palette_of(rom, number)]
    named = named_layouts(Path(args.rom).parents[1] / "assets" / "sprites")
    images = {name: picture(rom, layers, named) for name, layers in FRAMES}
    images |= {name: picture(rom, layers, named) if Path(args.act).name == BOSS_ACT else {} for name, layers in BOSS_FRAMES}
    hud = [picture(rom, [layer], named) for layer in HUD] + [letter(rom, at) for at in HUD_LETTERS]
    line = fill_line(line, [*images.values(), *hud])
    usable = [e for e in range(1, 16) if line[e] or e >= 10]
    entry_of = {c: min(usable, key=lambda e: (distance(c, line[e]), e))
                for image in [*images.values(), *hud] for c in image.values()}

    fight = [BOSS_COLOURS.get(e, c) for e, c in enumerate(line)]
    of_boss = {c: min((e for e in range(1, 16) if e != 9), key=lambda e: (distance(c, fight[e]), e))
               for name, _ in BOSS_FRAMES for c in images[name].values()}

    first = args.first_bank
    banks, table, most = [bytearray()], [], 0
    for name, image in images.items():
        for turn in ORIENTATIONS:
            tiles, pieces = tiles_of(turn(image), of_boss if name in dict(BOSS_FRAMES) else entry_of)
            count = len(pieces) // 2
            most = max(most, count)
            if len(banks[-1]) + len(tiles) + len(pieces) > BANK_SIZE:
                banks.append(bytearray())
            table.append((first + len(banks), len(banks[-1]), count))
            banks[-1] += tiles + pieces
    if most > 48:
        sys.exit(f"a frame of {most} tiles: src/sprites.c takes 48 at most")
    hud_tiles = b""
    for image in hud:                           # each at the 8x8 cell of its only piece
        tiles, pieces = tiles_of({(-1000, -1000): next(iter(image.values()))} | image, entry_of)
        x, y = -7, -7
        cell = {(px, py): c for (px, py), c in image.items()}
        data = bytearray(32)
        for (px, py), c in cell.items():
            for plane in range(4):
                if entry_of[c] >> plane & 1:
                    data[4 * (py - y) + plane] |= 0x80 >> (px - x)
        hud_tiles += bytes(data)
    out.mkdir(parents=True, exist_ok=True)
    for n, data in enumerate(banks):
        number = first + 1 + n
        (out / f"object_sprites_bank{number}.c").write_text(
            f"/* tools/convert_objects.py: the objects' frames, bank {number} */\n"
            + c_array(f"object_sprites_{number}", data or bytes(1)), encoding="utf-8", newline="\n")
    body = [f"/* tools/convert_objects.py: the objects' frame table and the HUD's tiles, bank {first} */",
            '#include "object_sprites.h"']
    body += [f"extern const unsigned char object_sprites_{first + 1 + n}[];" for n in range(len(banks))]
    body.append(c_array(f"hud_tiles_{first}", hud_tiles).rstrip("\n"))
    body.append(f"const ObjectFrame object_frames_{first}[{len(table)}] = {{")
    body += [f"\t{{ {bank}, object_sprites_{bank} + {offset}, {count} }}," for bank, offset, count in table]
    body.append("};")
    (out / f"object_sprites_bank{first}.c").write_text("\n".join(body) + "\n", encoding="utf-8", newline="\n")
    names = "".join(f"#define FRAME_{name} {n}\n" for n, name in enumerate(images))
    (out / "object_sprites.h").write_text(
        "/* tools/convert_objects.py: the objects' frames and the HUD's tiles (src/sprites.c) */\n"
        "#ifndef OBJECT_SPRITES_H\n#define OBJECT_SPRITES_H\n"
        f"#define OBJECT_DATA_BANK {first}\n#define OBJECT_LAST_BANK {first + len(banks)}\n"
        f"#define HUD_TILES {len(HUD) + len(HUD_LETTERS)}\n#define OBJECT_FRAMES {len(images)}\n" + names +
        "/* a frame: its bank, its tiles (then its pieces) and their count */\n"
        "typedef struct { unsigned char bank; const unsigned char *tiles; unsigned char count; } ObjectFrame;\n"
        "/* OBJECT_DATA_BANK starts with them; an act of the game's ROM has its own (tools/pack_acts.py) */\n"
        "#define hud_tiles ((const unsigned char *)0x8000)\n"
        f"#define object_frames ((const ObjectFrame *)0x{0x8000 + len(hud_tiles):X})     /* frame * 4 + flip / 40h */\n"
        "#endif\n", encoding="utf-8", newline="\n")
    (out / "object_palette.bin").write_bytes(b"".join(c.to_bytes(2, "little") for c in line))
    far = sorted(((distance(c, line[e]), f"{c:03X}->{line[e]:03X}") for c, e in entry_of.items()), reverse=True)[:6]
    print(f"{len(images)} object frames, at most {most} tiles, banks {first} (data) to {first + len(banks)}; the "
          f"farthest colours: {', '.join(f'{t} ({d})' for d, t in far if d)}")


if __name__ == "__main__":
    main()
