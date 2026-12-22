"""The slot machines' symbols (Cosmic Casino's Obj4E): 6 of 3x3 tiles, in the act's colours, after the act's own tiles
(tools/pack_level.py), for src/zone_cosmic_casino.c to put in VRAM and in the reels' cells.

symbols(act, cram, cycled) gives their 54 tiles' bytes. Each has one of the act's two lines (LINES, as the C's symbol_line)."""
import gg_format
from convert_objects import CARTRIDGE_BASE, palette_of
from measure import in_zone, read_words
from pack_collision import SPA

SLOT_MACH_TILES, SYMBOL_PALS = 0x3D032A, 0x3D06D2       # spa's: 16 bytes a tile; the K2GE entry's palette bits of each symbol
LINES = {"cosmic_casino/act1": (0, 0, 0, 1, 1, 0), "cosmic_casino/act2": (0, 0, 0, 0, 0, 1)}


def distance(a, b):
    return sum(((a >> k & 15) - (b >> k & 15)) ** 2 for k in (0, 4, 8))


def symbols(act, cram, cycled):         # (line 0's first ones go round: convert.py's CYCLES)
    if act not in LINES:
        return b""
    rom = (SPA / "rom" / "sonic.ngc").read_bytes()
    word = lambda at: int.from_bytes(rom[at - CARTRIDGE_BASE:at - CARTRIDGE_BASE + 2], "little")
    numbers, _ = read_words(in_zone(str(SPA / "assets" / "levels" / act), "palettes_plane2.txt"))
    out = bytearray()
    for symbol, line in enumerate(LINES[act]):
        colours = [int.from_bytes(cram[line * 32 + 2 * e:line * 32 + 2 * e + 2], "little") for e in range(16)]
        entries = [0] + [min(range(1 if line else 1 + cycled, 16), key=lambda e: distance(c, colours[e])) for c in palette_of(rom, numbers[word(SYMBOL_PALS + symbol * 2) >> 9])]
        for tile in range(9):
            at = SLOT_MACH_TILES + (symbol * 9 + tile) * 16
            out += gg_format.encode_tile([entries[word(at + 2 * y) >> (14 - 2 * x) & 3] for y in range(8) for x in range(8)])
    return bytes(out)
