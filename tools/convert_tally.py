"""Converts the act clear's card and its tally (spa's LoadTitleCard) to the Game Gear: a bank for each act of the game.

Spa has the text on plane 1, over the level. The Game Gear has one plane: src/tally.c lays each 8x8 cell of the text over
the level's tile that is there, once the camera is still, and puts it in a slot the act has not (tools/slots.py). A cell of the
text is here a list of its colours with the pixels of each; an act says which entry each colour is, in line 0 and in
line 1. The act's end is always at the same place (DoActClear fixes the camera at the act's right end), so the entries of
line 0 that nothing on that screen uses take the text's colours.

tools/pack_acts.py runs it: the text is in one bank, the acts' data in theirs.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from places import SPA_DECOMP  # noqa: E402
import gg_format  # noqa: E402
from convert_objects import distance, named_layouts, picture  # noqa: E402
from convert_player import CARTRIDGE_BASE  # noqa: E402
from measure import LEVELS  # noqa: E402

SPA_ROM = str(SPA_DECOMP / "rom/sonic.ngc")
SPA_LEVELS = SPA_DECOMP / "assets/levels"
WHITE, BLACK, YELLOW, ORANGE, BLUE, CYAN = 0xFFF, 0x000, 0x0FF, 0x08F, 0xD00, 0xFF0
NAME, TITLE, LABEL = (WHITE, ORANGE, BLUE), (WHITE, 0x00E, BLACK), (WHITE, YELLOW, BLACK)     # plane 1's palettes 15, 14, 13
# (the address of the tiles, how many across and down, the cell, the palette)
SONIC = [(0x25010E, 7, 2, 3, 4, NAME)]          # (his 8th tile is the first one mirrored)
TAILS = [(0x2501E0, 7, 2, 3, 4, NAME)]
TEXT = [(0x2503E2, 4, 2, 10, 4, TITLE), (0x2502C2, 9, 2, 3, 6, TITLE), (0x2406CA, 6, 1, 2, 10, LABEL)]
RING_BONUS = [(0x24072A, 3, 1, 2, 12, LABEL), (0x2406FA, 3, 1, 5, 12, LABEL), (0x24075A, 6, 1, 2, 15, LABEL)]
DIGITS = 0x23F8CA
# TCard_Act1Scr, Act2Scr, FinalScr, ExtraScr (TCard_LvlAnis), and which each act has (TCard_LvlAni, by spa's number of the act)
ACT_CARDS, CARD_PALETTE, CARD_AT = (("TCard_f0", "TCard_f1"), ("TCard_f2", "TCard_f1"), ("TCard_f3",), ("TCard_f4",)), 0x4D, (128, 64)
CARD_OF_ACT = 0x3CEA58
COLOURS = (WHITE, BLACK, YELLOW, CYAN, ORANGE, BLUE)
MIRROR_AT, GLYPHS_AT = 0x500, 0x600             # a page: each byte's bits the other way round; after it, the glyphs
DIGIT_CELLS = 5 + 5 + 6                         # the most digits: 50000, 99900, 999900 (the acts' order: no more in the first)
CELLS = 72                                      # room for the text's cells
# the screen's top over the goal's point (its row on the Pocket's screen, as he stands by it)
GOALS = {"0F": 90, "10": 124}
SCREEN_END = 160 + 64                           # the camera's left at the act's end, from the act's right
# an act that ends after its boss, with no such thing: the columns and the rows its last screen can have
ENDS = {"chaotic_space": (range(20), range(20)), "last_utopia": (range(96, 144), range(4, 30)), "aquatic_relix/act2": (range(790, 820), range(60, 83)),
        "aerobase": (range(534, 562), range(26, 50)), "gigantic_angel/act2": (range(480, 512), range(26, 50))}


def tile(rom, address, colours):
    """{(x, y): 0BGR} of a 2-bit tile"""
    rows = [int.from_bytes(rom[address - CARTRIDGE_BASE + 2 * y:][:2], "little") for y in range(8)]
    return {(x, y): colours[value - 1] for y, row in enumerate(rows) for x in range(8) if (value := row >> (14 - 2 * x) & 3)}


def text_picture(rom, named, tails, card):
    image = {}
    for address, wide, high, left, top, colours in (TAILS if tails else SONIC) + TEXT + RING_BONUS:
        for n in range(wide * high):
            mirrored = not tails and address == SONIC[0][0] and n == 6
            number = 0 if mirrored else n - 1 if not tails and address == SONIC[0][0] and n > 6 else n
            for (x, y), c in tile(rom, address + 16 * number, colours).items():
                image[(left + n % wide) * 8 + (7 - x if mirrored else x), (top + n // wide) * 8 + y] = c
    card = picture(rom, [(name, CARD_PALETTE) for name in ACT_CARDS[card]], named)
    return image | {(CARD_AT[0] + x, CARD_AT[1] + y): c for (x, y), c in card.items()}


def cells_of(image):
    """the cells with a pixel, in the order they come: the two lines of the title, the card, the labels"""
    cells = {(x >> 3, y >> 3) for x, y in image}
    order = [(4, 5), (6, 7)]
    title = [sorted((c for c in cells if c[1] in rows and c[0] < 14 and not (c[1] > 5 and c[0] > 11))) for rows in order]
    card = sorted(c for c in cells if 5 <= c[1] <= 7 and c not in title[0] + title[1])
    return title[0] + title[1] + card + sorted((c for c in cells if c[1] >= 10), key=lambda c: (c[1], c[0]))


def on_screen(folder, info):
    """the entries of line 0 and the slots on the act's last screen (None: the act has no such end)"""
    wide, high = (n // 8 for n in info["size"])
    blocks, blocks_map, tiles, walls = ((folder / name).read_bytes() for name in ("blocks.bin", "map.bin", "tiles.bin", "walls.bin"))
    listed = SPA_LEVELS / info["act"] / "objects.txt"      # (Chaotic Space has none)
    goal = [line.split() for line in (listed.read_text(encoding="utf-8") if listed.exists() else "").splitlines()
            if line.split()[:1] == ["obj"] and line.split()[1] in GOALS]
    if not goal and info["act"] not in ENDS:
        return None
    top = 0 if not goal else (high * 8 - 1 - int(goal[-1][4], 16) - GOALS[goal[-1][1]]) // 8 - 1
    left = (wide * 8 - SCREEN_END) // 8 - 1
    rows, columns = range(max(top - 6, 0), min(top + 22, high)), range(left, left + 23)
    if not goal:
        columns, rows = ENDS[info["act"]]
    entries = set()
    for y in rows:
        for x in columns:
            block = int.from_bytes(blocks_map[(y // 4 * (wide // 4) + x // 4) * 2:][:2], "little")
            entries.add(int.from_bytes(blocks[block * 32 + (y % 4 * 4 + x % 4) * 2:][:2], "little"))
    for at in range(0, len(walls), 10):         # what is under the capsule's
        x, y = walls[at] * 4 + (walls[at + 1] & 1) * 2, walls[at + 1] >> 1 << 1
        if x in columns and y in rows:
            entries |= {int.from_bytes(walls[at + 2 + 2 * n:][:2], "little") for n in range(4)}
    slots = (folder / "slots.bin").read_bytes()
    return ({c for e in entries if not e >> 14 & 1 for c in gg_format.decode_tile(tiles[(e & 0xFFF) * 32:][:32])},
            {slots[2 * (e & 0xFFF)] for e in entries})


class Tally:
    """the text's glyphs, the same for all the acts, and what each act has of its own"""

    def __init__(self, rom=SPA_ROM):
        self.rom = Path(rom).read_bytes()
        named = named_layouts(Path(rom).parents[1] / "assets" / "sprites")
        self.sets = []                          # by card: the cells, each player's glyphs
        self.data, self.at = bytearray(), {}
        for card in range(len(ACT_CARDS)):
            images = [text_picture(self.rom, named, tails, card) for tails in (0, 1)]
            cells = cells_of(images[0] | images[1])
            assert len(cells) <= CELLS
            self.sets.append((cells, [[self.glyph({(x, y): image[cx * 8 + x, cy * 8 + y] for y in range(8) for x in range(8)
                                                   if (cx * 8 + x, cy * 8 + y) in image}) for cx, cy in cells] for image in images]))
        self.digits = [self.glyph(tile(self.rom, DIGITS + 16 * n, TITLE)) for n in range(10)] + [self.glyph({})]

    def glyph(self, image):
        """the place of a cell's picture: how many colours, then each one's number in COLOURS and its 8 rows of pixels"""
        used = sorted({COLOURS.index(c) for c in image.values()})
        data = bytes((len(used),)) + b"".join(
            bytes((n, *(sum(0x80 >> x for x in range(8) if image.get((x, y)) == COLOURS[n]) for y in range(8)))) for n in used)
        if data not in self.at:
            self.at[data] = len(self.data)
            self.data += data
        return self.at[data]

    def act(self, folder, palettes):
        """the act's: its text's cells' count, its card, line 0 for the tally, the entries of COLOURS in it and in line 1
        with Sonic's and with Tails' colours, the cells' places"""
        info = json.loads((folder / "info.json").read_text())
        cram = (folder / "palette.bin").read_bytes()
        line = [int.from_bytes(cram[2 * i:2 * i + 2], "little") for i in range(16)]
        taken = max((folder / "slots.bin").read_bytes()[::2]) + 1
        used, seen = on_screen(folder, info) or (set(range(16)), set())
        free = [e for e in range(15, 0, -1) if e not in used]
        wanted = [c for c in COLOURS if c not in [line[e] for e in used if e]]
        for colour in wanted:
            if free:
                line[free.pop(0)] = colour
        card = self.rom[CARD_OF_ACT - CARTRIDGE_BASE + [*LEVELS, "chaotic_space"].index(info["act"])]
        cells = self.sets[card][0]
        # the slots the act has not, then the ones its last screen does not show
        slots = [*range(taken, 255), *(n for n in range(taken) if n not in seen)][:len(cells) + DIGIT_CELLS]
        if len(slots) < len(cells) + DIGIT_CELLS:
            raise SystemExit(f"{folder.name}: its last screen leaves {len(slots)} slots, the tally needs {len(cells) + DIGIT_CELLS}")
        lines = [line] + [[int.from_bytes(palette[2 * i:2 * i + 2], "little") for i in range(16)] for palette in palettes]
        entries = [min(range(1, 16), key=lambda e: (distance(c, colours[e]), e)) for colours in lines for c in COLOURS]
        off = {f"{c:03X}": f"{line[entries[n]]:03X}" for n, c in enumerate(COLOURS) if line[entries[n]] != c}
        print(f"the tally of {folder.name}: {255 - taken} slots of no tile" + (f", not exact: {off}" if off else ""))
        return (bytes((len(cells), card)) + b"".join(c.to_bytes(2, "little") for c in line) + bytes(entries)
                + bytes(slots).ljust(CELLS + DIGIT_CELLS, b"\xFF") + bytes(v for cell in cells for v in cell))

    def tables(self):
        """each player's glyphs by card (CELLS each), then the digits' and the blank's: where they are"""
        listed = []
        for cells, players in self.sets:
            for places in players:
                listed += places + [self.digits[10]] * (CELLS - len(cells))
        return listed + self.digits

    def glyphs(self):
        """the bank: the tables, the mirror's page, the glyphs"""
        listed = self.tables()
        data = b"".join((0x8000 + GLYPHS_AT + at).to_bytes(2, "little") for at in listed)
        assert len(data) <= MIRROR_AT and GLYPHS_AT + len(self.data) <= 0x4000
        return data.ljust(MIRROR_AT, b"\0") + bytes(int(f"{n:08b}"[::-1], 2) for n in range(256)) + self.data

    def header(self, bank, act_at):
        at = 0x8000 + act_at
        slots = at + 34 + 3 * len(COLOURS)
        return ("/* tools/convert_tally.py: the tally (src/tally.c) */\n#ifndef TALLY_DATA_H\n#define TALLY_DATA_H\n"
                f"/* in the act's bank */\n#define TALLY_COUNT_AT 0x{at:X}\n#define TALLY_CARD_AT 0x{at + 1:X}\n#define TALLY_LINE_AT 0x{at + 2:X}\n"
                f"#define TALLY_ENTRIES_AT 0x{at + 34:X}      /* of line 0, of line 1, of line 1 with Tails' colours */\n"
                f"#define TALLY_COLOURS {len(COLOURS)}\n#define TALLY_SLOTS_AT 0x{slots:X}      /* the text's cells', the numbers' */\n"
                f"#define TALLY_CELLS_AT 0x{slots + CELLS + DIGIT_CELLS:X}\n"
                f"/* the text's */\n#define TALLY_BANK {bank}\n#define TALLY_GLYPHS_AT 0x8000\n#define TALLY_CELLS {CELLS}\n"
                f"#define TALLY_DIGITS {2 * len(ACT_CARDS) * CELLS}\n#define TALLY_MIRROR_PAGE 0x{(0x8000 + MIRROR_AT) >> 8:X}\n#endif\n")
