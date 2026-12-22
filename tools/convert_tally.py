"""Converts the act clear's card and its tally (spa's LoadTitleCard) to the Game Gear: a bank for each act of the game.

Usage: py tools/convert_tally.py ACT_FOLDER ... --palettes FOLDER --out build/game/gen --first-bank N

Spa has the text on plane 1, over the level. The Game Gear has one plane: src/tally.c lays each 8x8 cell of the text over
the level's tile that is there, once the camera is still, and puts it in a slot the act has not (tools/slots.py). For
that a cell of the text is here 5 bytes a row, what of the level's stays and the 4 planes of the text, for each line of
colours the cell under it can have. The act's end is always at the same place (DoActClear fixes the camera at the act's
right end), so the entries of line 0 that nothing on that screen uses take the text's colours.

Files: tally_bankN.c, for each act: the first free slot, the text's cells, line 0 for the tally, each cell's place on the
Pocket's screen (x, y, in cells), and the glyphs: the cells' in their order, room to TALLY_CELLS, the digits, a blank; Sonic's (his line
1 and his name), then Tails'. tally_data.h: their places.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gg_format  # noqa: E402
from convert_objects import distance, named_layouts, picture  # noqa: E402
from convert_player import CARTRIDGE_BASE, c_array  # noqa: E402

SPA_LEVELS = Path("D:/vs-cheviman/spa-decomp/assets/levels")
WHITE, BLACK, YELLOW, ORANGE, BLUE, CYAN = 0xFFF, 0x000, 0x0FF, 0x08F, 0xD00, 0xFF0
NAME, TITLE, LABEL = (WHITE, ORANGE, BLUE), (WHITE, 0x00E, BLACK), (WHITE, YELLOW, BLACK)     # plane 1's palettes 15, 14, 13
# (the address of the tiles, how many across and down, the cell, the palette)
SONIC = [(0x25010E, 7, 2, 3, 4, NAME)]          # (his 8th tile is the first one mirrored)
TAILS = [(0x2501E0, 7, 2, 3, 4, NAME)]
TEXT = [(0x2503E2, 4, 2, 10, 4, TITLE), (0x2502C2, 9, 2, 3, 6, TITLE), (0x2406CA, 6, 1, 2, 10, LABEL)]
RING_BONUS = [(0x24072A, 3, 1, 2, 12, LABEL), (0x2406FA, 3, 1, 5, 12, LABEL), (0x24075A, 6, 1, 2, 15, LABEL)]
DIGITS = 0x23F8CA
ACT_CARDS, CARD_PALETTE, CARD_AT = (("TCard_f0", "TCard_f1"), ("TCard_f2", "TCard_f1")), 0x4D, (128, 64)
MIRROR_AT = 0x3F00                              # a page: each byte's bits the other way round
DIGIT_CELLS = 5 + 5 + 6                         # the most digits: 50000, 99900, 999900 (the acts' order: no more in the first)
CELLS = 72                                      # room for the text's cells
# the screen's top over the goal's point (its row on the Pocket's screen, as he stands by it)
GOALS = {"0F": 90, "10": 124}
SCREEN_END = 160 + 64                           # the camera's left at the act's end, from the act's right


def tile(rom, address, colours):
    """{(x, y): 0BGR} of a 2-bit tile"""
    rows = [int.from_bytes(rom[address - CARTRIDGE_BASE + 2 * y:][:2], "little") for y in range(8)]
    return {(x, y): colours[value - 1] for y, row in enumerate(rows) for x in range(8) if (value := row >> (14 - 2 * x) & 3)}


def text_picture(rom, named, tails, act):
    image = {}
    for address, wide, high, left, top, colours in (TAILS if tails else SONIC) + TEXT + RING_BONUS:
        for n in range(wide * high):
            mirrored = not tails and address == SONIC[0][0] and n == 6
            number = 0 if mirrored else n - 1 if not tails and address == SONIC[0][0] and n > 6 else n
            for (x, y), c in tile(rom, address + 16 * number, colours).items():
                image[(left + n % wide) * 8 + (7 - x if mirrored else x), (top + n // wide) * 8 + y] = c
    card = picture(rom, [(name, CARD_PALETTE) for name in ACT_CARDS[act & 1]], named)
    return image | {(CARD_AT[0] + x, CARD_AT[1] + y): c for (x, y), c in card.items()}


def cells_of(image):
    """the cells with a pixel, in the order they come: the two lines of the title, the card, the labels"""
    cells = {(x >> 3, y >> 3) for x, y in image}
    order = [(4, 5), (6, 7)]
    title = [sorted((c for c in cells if c[1] in rows and c[0] < 14 and not (c[1] > 5 and c[0] > 11))) for rows in order]
    card = sorted(c for c in cells if 5 <= c[1] <= 7 and c not in title[0] + title[1])
    return title[0] + title[1] + card + sorted((c for c in cells if c[1] >= 10), key=lambda c: (c[1], c[0]))


def on_screen(folder, info):
    """the entries of line 0 on the act's last screen"""
    wide, high = (n // 8 for n in info["size"])
    blocks, blocks_map, tiles, walls = ((folder / name).read_bytes() for name in ("blocks.bin", "map.bin", "tiles.bin", "walls.bin"))
    goal = [line.split() for line in (SPA_LEVELS / info["act"] / "objects.txt").read_text(encoding="utf-8").splitlines()
            if line.split()[:1] == ["obj"] and line.split()[1] in GOALS]
    if not goal:
        return set(range(16))
    top = (high * 8 - 1 - int(goal[-1][4], 16) - GOALS[goal[-1][1]]) // 8 - 1
    left = (wide * 8 - SCREEN_END) // 8 - 1
    rows, columns = range(max(top - 6, 0), min(top + 22, high)), range(left, left + 23)
    entries = set()
    for y in rows:
        for x in columns:
            block = int.from_bytes(blocks_map[(y // 4 * (wide // 4) + x // 4) * 2:][:2], "little")
            entries.add(int.from_bytes(blocks[block * 32 + (y % 4 * 4 + x % 4) * 2:][:2], "little"))
    for at in range(0, len(walls), 10):         # what is under the capsule's
        x, y = walls[at] * 4 + (walls[at + 1] & 1) * 2, walls[at + 1] >> 1 << 1
        if x in columns and y in rows:
            entries |= {int.from_bytes(walls[at + 2 + 2 * n:][:2], "little") for n in range(4)}
    return {c for e in entries if not e >> 14 & 1 for c in gg_format.decode_tile(tiles[(e & 0xFFF) * 32:][:32])}


def glyph(image, line):
    """5 bytes a row: the level's pixels that stay, the 4 planes"""
    entry_of = {c: min(range(1, 16), key=lambda e: (distance(c, line[e]), e)) for c in set(image.values())}
    data = bytearray()
    for y in range(8):
        row = [entry_of[image[x, y]] if (x, y) in image else None for x in range(8)]
        data.append(sum(0x80 >> x for x, e in enumerate(row) if e is None))
        data += bytes(sum(0x80 >> x for x, e in enumerate(row) if e is not None and e >> plane & 1) for plane in range(4))
    return bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("acts", nargs="+", type=Path)
    parser.add_argument("--rom", default="D:/vs-cheviman/spa-decomp/rom/sonic.ngc")
    parser.add_argument("--palettes", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    named = named_layouts(Path(args.rom).parents[1] / "assets" / "sprites")
    places = {}
    for number, folder in enumerate(args.acts):
        info = json.loads((folder / "info.json").read_text())
        cram = (folder / "palette.bin").read_bytes()
        line = [int.from_bytes(cram[2 * i:2 * i + 2], "little") for i in range(16)]
        used = on_screen(folder, info)
        free = [e for e in range(15, 0, -1) if e not in used]
        wanted = [c for c in (WHITE, BLACK, YELLOW, CYAN, ORANGE, BLUE) if c not in line[1:]]
        free = [e for e in free if line[e] not in (WHITE, BLACK, YELLOW, CYAN, ORANGE, BLUE)]
        for colour in wanted:
            if free:
                line[free.pop(0)] = colour
        first_slot = max((folder / "slots.bin").read_bytes()[::2]) + 1
        images = [text_picture(rom, named, tails, number) for tails in (0, 1)]
        cells = cells_of(images[0] | images[1])
        assert len(cells) <= CELLS
        data = bytes((first_slot, len(cells))) + b"".join(c.to_bytes(2, "little") for c in line)
        places["CELLS_AT"] = len(data)
        data += bytes(v for cell in cells for v in cell) + bytes(2 * (CELLS - len(cells)))
        places["GLYPHS_AT"] = len(data)
        for tails, image in enumerate(images):
            line1 = (args.palettes / folder.name / ("tails" if tails else "") / "object_palette.bin").read_bytes()
            line1 = [int.from_bytes(line1[2 * i:2 * i + 2], "little") for i in range(16)]
            glyphs = [{(x, y): image[cx * 8 + x, cy * 8 + y] for y in range(8) for x in range(8) if (cx * 8 + x, cy * 8 + y) in image}
                      for cx, cy in cells] + [{}] * (CELLS - len(cells))
            glyphs += [tile(rom, DIGITS + 16 * n, TITLE) for n in range(10)] + [{}]
            data += b"".join(glyph(g, colours) for g in glyphs for colours in (line, line1))
        assert len(data) <= MIRROR_AT and first_slot + len(cells) + DIGIT_CELLS <= 255, (folder.name, len(data), first_slot, len(cells))
        data += bytes(MIRROR_AT - len(data)) + bytes(int(f"{n:08b}"[::-1], 2) for n in range(256))
        bank = args.first_bank + number
        (args.out / f"tally_bank{bank}.c").write_text(
            f"/* tools/convert_tally.py: the tally over {folder.name}, bank {bank} */\n" + c_array(f"tally_data_{bank}", data),
            encoding="utf-8", newline="\n")
        off = {f"{c:03X}": f"{min(line[1:], key=lambda e: distance(c, e)):03X}" for c in (WHITE, BLACK, YELLOW, CYAN, ORANGE, BLUE)}
        print(f"the tally of {folder.name}: {len(cells)} cells, slots from {first_slot}, {len(data)} bytes, bank {bank}; not exact: "
              f"{ {c: e for c, e in off.items() if c != e} }")
    (args.out / "tally_data.h").write_text(
        "/* tools/convert_tally.py: the tally (src/tally.c) */\n#ifndef TALLY_DATA_H\n#define TALLY_DATA_H\n"
        f"#define TALLY_BANK {args.first_bank}      /* the first act's */\n#define TALLY_SLOT_AT 0x8000\n#define TALLY_COUNT_AT 0x8001\n"
        f"#define TALLY_LINE_AT 0x8002\n#define TALLY_MIRROR_PAGE 0x{(0x8000 + MIRROR_AT) >> 8:X}\n" + "".join(f"#define TALLY_{name} 0x{0x8000 + at:X}\n" for name, at in places.items())
        + f"#define TALLY_CELLS {CELLS}\n#define TALLY_GLYPHS {CELLS + 11}      /* Sonic's, then Tails' */\n"
        "#define TALLY_GLYPH_BYTES 80      /* over a cell of line 0, over one of line 1 */\n#endif\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
