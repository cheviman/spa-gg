"""Converts Last Utopia's boss (spa's boss 6) to the Game Gear: its body as background tiles (src/zone_last_utopia.c).

Usage: py tools/convert_boss_last_utopia.py ACT_FOLDER --out build/game/gen --bank N

Spa draws the body on plane 1 (Boss6_TMap0, 152x56 pixels) and its arm, its fist and Eggman over it as sprites. Here it
goes in the name table over the act's cells, as Neo South Island's (tools/convert_boss.py), but in line 0: the act has
most of its colours there and leaves five entries free (tools/frames/last_utopia.py's LINE_0). It moves by 4 pixels:
two sets of tiles, at 0 and at 4 pixels of a cell. Its spin has 4 turns, of spa's 8 (front, side, back, side), at 0
only, with the arms 8 pixels shorter each side. Its transparent pixels are the act's backdrop, the clouds' colour; in
its two top rows, the sky's blue, which is what it has behind in the fight. As it comes in, lower, they are the clouds'
still: the tiles of the side go twice in the data.

The arena leaves ~147 slots: the tiles of the place at 4 pixels and the front's and the back's share theirs, and
src/zone_last_utopia.c sends the ones it needs before each spin and after it.

Files: boss6_bankN.c: the tiles (BOSS6_SIDE, then BOSS6_HALF, then BOSS6_SPIN of them, then the first two's as it
comes in), their slots, the poses' maps
(ROWS rows of name table entries with 80h in the high byte, 0 where the act's cell shows) and the act's own entries
around the arena; boss6_data.h.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from convert_objects import distance, palette_of  # noqa: E402
from convert_player import CARTRIDGE_BASE, c_array  # noqa: E402
from object_frames import zone_frames  # noqa: E402
import gg_format  # noqa: E402

MAPS = (0x271DB4, 0x271EC2, 0x271FD0, 0x2720DE, 0x2721EC, 0x2722FA)     # Boss6_FrameMaps: width, height, a word, the entries
GFX = (0x270294, 0x270596, 0x270868, 0x270C5A, 0x270F7C, 0x27137E)      # Boss6_FrameGfx: a word, the tiles from 17Ch on
PALETTES = {15: 0x1E7, 14: 0x1E8, 13: 0x1E9, 12: 0x1EA, 11: 0x1EB, 10: 0x1EC, 9: 0x1ED, 8: 0x1EE, 7: 0x1DF}   # Boss6_PalLst
FIRST_TILE = 0x17C
WIDE, ROWS = 19, 7
SIDE, FRONT, SPIN_SIDE, BACK = 0, 1, 3, 5       # the body's frames (CollPlane's low bits)
ARM_ENDS = 48, 104                              # the front's and the back's arms are out of these columns of pixels
SKY_ROWS, SKY_CELL = 2, (60, 16)                # the body's rows over the sky, a cell of it
UNDER_X, UNDER_WIDE, UNDER_Y, UNDER_HIGH = 51, 35, 14, 11       # the act's cells it can be over, to the ground
USED_X, USED_WIDE = 48, 40                      # and the ones the window can have meanwhile


def body(rom, frame):
    at, data, image = MAPS[frame] - CARTRIDGE_BASE + 4, GFX[frame] - CARTRIDGE_BASE + 2, {}
    for row in range(ROWS):
        for column in range(WIDE):
            entry = int.from_bytes(rom[at + (row * WIDE + column) * 2:][:2], "little")
            colours = palette_of(rom, PALETTES[entry >> 9 & 15])
            for y in range(8):
                bits = int.from_bytes(rom[data + ((entry & 0x1FF) - FIRST_TILE) * 16 + 2 * y:][:2], "little")
                for x in range(8):
                    if colour := bits >> (14 - 2 * x) & 3:
                        image[column * 8 + (7 - x if entry & 0x8000 else x),
                              row * 8 + (7 - y if entry & 0x4000 else y)] = colours[colour - 1]
    return image


def shorter(image):
    low, high = ARM_ENDS
    arms = {(x + 8 if x < low else x - 8, y): c for (x, y), c in image.items() if not low <= x < high}
    return arms | {(x, y): c for (x, y), c in image.items() if low <= x < high}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act", type=Path)
    parser.add_argument("--rom", default="D:/vs-cheviman/spa-decomp/rom/sonic.ngc")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--bank", type=int, required=True)
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    info = json.loads((args.act / "info.json").read_text())
    wide, high = (n // 8 for n in info["size"])
    blocks, blocks_map, slots, cram = ((args.act / name).read_bytes() for name in ("blocks.bin", "map.bin", "slots.bin", "palette.bin"))
    tiles = (args.act / "tiles.bin").read_bytes()

    def cell(x, y):
        block = int.from_bytes(blocks_map[(y // 4 * (wide // 4) + x // 4) * 2:][:2], "little")
        return int.from_bytes(blocks[block * 32 + (y % 4 * 4 + x % 4) * 2:][:2], "little")

    used = {slots[2 * (cell(x, y) & 0xFFF)] for y in range(high) for x in range(USED_X, USED_X + USED_WIDE)}
    free = [slot for slot in range(255) if slot not in used]

    sky = set(gg_format.decode_tile(tiles[(cell(*SKY_CELL) & 0xFFF) * 32:][:32]))
    assert len(sky) == 1
    sky = sky.pop()
    line = [int.from_bytes(cram[2 * i:2 * i + 2], "little") for i in range(16)]
    own = zone_frames("last_utopia").LINE_0
    for entry, colour in own.items():
        line[entry] = colour
    entry_of = {0: next(e for e, c in own.items() if c == 0), None: 0}      # (its own black: it turns white when hit)

    poses = [(body(rom, SIDE), 0, "side"), (body(rom, SIDE), 4, "half"), (body(rom, SPIN_SIDE), 0, "side"),
             (shorter(body(rom, FRONT)), 0, "spin"), (shorter(body(rom, BACK)), 0, "spin")]
    sets, maps = {"side": {}, "half": {}, "spin": {}}, []
    for image, shift, to in poses:
        entries = []
        for row in range(ROWS):
            for column in range(WIDE + 1):
                pixels = [image.get((column * 8 + x - shift, row * 8 + y)) for y in range(8) for x in range(8)]
                if not any(p is not None for p in pixels):
                    entries.append(None)
                    continue
                for c in {p for p in pixels if p not in entry_of}:
                    entry_of[c] = min(range(1, 16), key=lambda e: (distance(c, line[e]), e))
                plain = [entry_of[p] for p in pixels]
                if row < SKY_ROWS:
                    pixels = [sky if p is None else entry_of[p] for p in pixels]
                else:
                    pixels = plain
                key, h, v = gg_format.canonical(pixels)
                key = tuple(key), tuple(gg_format.flip_tile(plain, h, v)) if to != "spin" else tuple(key)
                name = "side" if key in sets["side"] else to
                entries.append((name, sets[name].setdefault(key, len(sets[name])), h, v))
        columns = [n % (WIDE + 1) for n, entry in enumerate(entries) if entry]
        maps.append((min(columns), max(columns) + 1 - min(columns), entries))
    side, half, spin = (len(sets[name]) for name in ("side", "half", "spin"))
    if side + max(half, spin) > len(free):
        sys.exit(f"boss 6 has {side} tiles and {max(half, spin)} that change, the arena leaves {len(free)}")
    first = {"side": 0, "half": side, "spin": side}
    data = b"".join(gg_format.encode_tile(list(key[0])) for name in sets for key in sets[name])
    plain_at = len(data) // 32
    data += b"".join(gg_format.encode_tile(list(key[1])) for name in ("side", "half") for key in sets[name])
    places = {"SLOTS": len(data)}
    data += bytes(free[:side] + free[side:side + half] + free[side:side + spin])
    data += bytes(len(data) & 1)
    pose_at = []
    for left, across, entries in maps:
        pose_at.append(0x8000 + len(data))
        for row in range(ROWS):
            for entry in entries[row * (WIDE + 1) + left:][:across]:
                word = 0
                if entry:
                    name, number, h, v = entry
                    word = free[first[name] + number] | (0x80 | h << 1 | v << 2) << 8
                data += word.to_bytes(2, "little")
    places["UNDER"] = len(data)
    data += b"".join((slots[2 * (entry & 0xFFF)] | (entry >> 12 << 1) << 8).to_bytes(2, "little")
                     for y in range(UNDER_Y, UNDER_Y + UNDER_HIGH) for x in range(UNDER_X, UNDER_X + UNDER_WIDE)
                     for entry in (cell(x, y),))
    if len(data) > 0x4000:
        sys.exit(f"boss 6's data has {len(data)} bytes, past a bank")
    (args.out / f"boss6_bank{args.bank}.c").write_text(
        f"/* tools/convert_boss_last_utopia.py: boss 6's tiles and maps, bank {args.bank} */\n"
        + c_array(f"boss6_data_{args.bank}", data), encoding="utf-8", newline="\n")
    listed = lambda values: ", ".join(str(value) for value in values)
    (args.out / "boss6_data.h").write_text(
        "/* tools/convert_boss_last_utopia.py: boss 6 (src/zone_last_utopia.c) */\n#ifndef BOSS6_DATA_H\n#define BOSS6_DATA_H\n"
        f"#define BOSS6_BANK {args.bank}\n#define BOSS6_SIDE {side}\n#define BOSS6_HALF {half}\n#define BOSS6_SPIN {spin}\n"
        f"#define BOSS6_COMING {plain_at}      /* the first two's as it comes in: from this one */\n"
        + "".join(f"#define BOSS6_{name}_AT 0x{0x8000 + at:X}\n" for name, at in places.items())
        + f"#define BOSS6_ROWS {ROWS}\n#define BOSS6_WIDEST {max(across for _, across, _ in maps)}\n"
        "/* the poses: the side at 0 and at 4 pixels, the spin's side, front, back: the first column, how many, the map */\n"
        f"#define BOSS6_FIRST {listed(left for left, _, _ in maps)}\n#define BOSS6_WIDE {listed(across for _, across, _ in maps)}\n"
        f"#define BOSS6_MAP {listed(f'0x{at:X}' for at in pose_at)}\n"
        "/* the act's cells under it */\n"
        f"#define BOSS6_UNDER_X {UNDER_X}\n#define BOSS6_UNDER_WIDE {UNDER_WIDE}\n#define BOSS6_UNDER_Y {UNDER_Y}\n"
        f"#define BOSS6_UNDER_HIGH {UNDER_HIGH}\n#endif\n", encoding="utf-8", newline="\n")
    print(f"boss 6: {side} tiles, {half} at 4 pixels, {spin} of its spin (the arena leaves {len(free)} slots), {len(data)} bytes, bank {args.bank}")


if __name__ == "__main__":
    main()
