"""Converts Last Utopia's boss (spa's boss 6) to the Game Gear: its body as background tiles (src/zone_last_utopia.c).

Usage: py tools/convert_boss_last_utopia.py ACT_FOLDER --out build/game/gen --bank N

Spa draws the body on plane 1 (Boss6_FrameMaps, 152x56 pixels) and its arm, its fist and Eggman over it as sprites. Here
it goes in the name table over the act's cells, as Neo South Island's (tools/convert_boss.py), but in line 0: the act has
most of its colours there and leaves five entries free (tools/frames/last_utopia.py's LINE_0). Its transparent pixels are
the act's backdrop, the clouds' colour; in the rows over the sky, the sky's blue, which is what it has behind in the
fight. As it comes in, lower, and as it falls, they are the clouds' still: those tiles go twice in the data.

Its side moves by 4 pixels, with tiles at 0 and at 4 pixels of a cell across. For its bob it also has tiles 4 lines
lower, over 8 rows, at 0 or at 4 across: one of the two at a time, since it bobs in its place. The spin has spa's 6
pictures (mirrored, its 8 turns), at 0 only; the front's and the back's arms are 8 pixels shorter each side.

The arena leaves ~147 slots, ~161 while the camera is held in the fight. The spin's 5 pictures have ~230 tiles: the ones
that are most alike are made one until they fit (merge: a few pixels of each), and the bob's in what the others leave.
The sixth, only at the spin's start and at its end, has the slots of the ones that the spin shows last.

Files: boss6_bankN.c: the tiles, the poses' maps (rows of name table entries with 80h in the high byte, 0 where the act's
cell shows), the act's own entries around the arena, and the lists of tiles that src/zone_last_utopia.c sends at each
moment: their numbers (words), then their slots; boss6_data.h.
"""
import argparse
import json
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from convert_objects import distance, palette_of  # noqa: E402
from convert_player import CARTRIDGE_BASE, c_array  # noqa: E402
from object_frames import zone_frames  # noqa: E402
import gg_format  # noqa: E402

MAPS = (0x271DB4, 0x271EC2, 0x271FD0, 0x2720DE, 0x2721EC, 0x2722FA, 0x272408)     # Boss6_FrameMaps: width, height, a word, the entries
GFX = (0x270294, 0x270596, 0x270868, 0x270C5A, 0x270F7C, 0x27137E, 0x271680)      # Boss6_FrameGfx: a word, the tiles from 17Ch on
PALETTES = {15: 0x1E7, 14: 0x1E8, 13: 0x1E9, 12: 0x1EA, 11: 0x1EB, 10: 0x1EC, 9: 0x1ED, 8: 0x1EE, 7: 0x1DF}   # Boss6_PalLst
FIRST_TILE = 0x17C
WIDE, ROWS = 19, 7
SIDE, FRONT, BACK, TURNING = 0, 1, 5, 6         # the body's frames (CollPlane's low bits): 1 to 5 turn round and round, 6 is
FIRST_LAP = (6, 5, 4, 3, 2, 1)                  # the spin's first and its last; as Boss6sScript shows them the first time
ARM_ENDS = 48, 104                              # the front's and the back's arms are out of these columns of pixels
TOP = 16                                        # the act's row of its first one in the fight (one more at its lowest)
SKY_ROW, SKY_CELL = 18, (60, 16)                # the act's rows before this one are the sky; a cell of it
UNDER_X, UNDER_WIDE, UNDER_Y, UNDER_HIGH = 51, 35, 14, 11       # the act's cells it can be over, to the ground
USED_X, USED_WIDE = 48, 40                      # and the ones the window can have meanwhile (UNDER_X's in the spin)
SEE_THROUGH = 8                                 # merge: a transparent pixel against one that is not, at least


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


def merge(cells, fixed, room, line):
    """Makes the most alike tiles one, until ROOM are left besides the FIXED ones, which stay. cells: {tile: how many cells
    have it}. Returns {tile: (the one that shows instead, h, v)}"""
    apart = [[distance(a, b) ** 0.5 for b in line] for a in line]
    for entry in range(1, 16):
        apart[0][entry] = apart[entry][0] = max(apart[0][entry], SEE_THROUGH)
    onto = list(dict.fromkeys([*fixed, *cells]))
    number = {tile: n for n, tile in enumerate(onto)}
    turns = [[(gg_format.flip_tile(list(tile), h, v), h, v) for h in (0, 1) for v in (0, 1)] for tile in onto]

    def costs(tile):
        rows = [apart[entry] for entry in tile]
        return [min((sum([row[entry] for row, entry in zip(rows, turned)]), h, v) for turned, h, v in of) for of in turns]

    with ThreadPoolExecutor(16) as threads:
        cost = dict(zip(cells, threads.map(costs, cells)))
    groups = {tile: [tile] for tile in onto}
    total = {tile: [cost[tile][n][0] * cells[tile] for n in range(len(onto))] for tile in cells if tile not in fixed}
    left = set(range(len(onto)))
    while len(total) > room:
        worth, tile, to = None, None, None
        for candidate, sums in total.items():
            own = number[candidate]
            best = min((sums[n], n) for n in left if n != own)
            if worth is None or best[0] < worth:
                worth, tile, to = best[0], candidate, onto[best[1]]
        left.discard(number[tile])
        groups[to] += groups.pop(tile)
        lost = total.pop(tile)
        if to in total:
            total[to] = [a + b for a, b in zip(total[to], lost)]
    return {member: (tile, *cost[member][number[tile]][1:]) if member != tile else (tile, 0, 0)
            for tile, members in groups.items() for member in members if member in cells or member == tile}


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

    def free(first, columns):
        used = {slots[2 * (cell(x, y) & 0xFFF)] for y in range(high) for x in range(first, first + columns)}
        return [slot for slot in range(255) if slot not in used]

    always = free(USED_X, USED_WIDE)            # the slots free all the time, then the ones in the spin only
    slot_list = always + [slot for slot in free(UNDER_X, UNDER_WIDE) if slot not in always]

    sky = set(gg_format.decode_tile(tiles[(cell(*SKY_CELL) & 0xFFF) * 32:][:32]))
    assert len(sky) == 1
    sky = sky.pop()
    line = [int.from_bytes(cram[2 * i:2 * i + 2], "little") for i in range(16)]
    own = zone_frames("last_utopia").LINE_0
    for entry, colour in own.items():
        line[entry] = colour
    entry_of = {0: next(e for e, c in own.items() if c == 0), None: 0}      # (its own black: it turns white when hit)

    def picture(image, across=0, down=0, rows=ROWS, top=TOP):
        """Its cells by rows: None, or (the tile with the sky, h, v, the tile with the clouds)"""
        cells = []
        for row in range(rows):
            for column in range(WIDE + 1):
                pixels = [image.get((column * 8 + x - across, row * 8 + y - down)) for y in range(8) for x in range(8)]
                if not any(p is not None for p in pixels):
                    cells.append(None)
                    continue
                for c in {p for p in pixels if p not in entry_of}:
                    entry_of[c] = min(range(1, 16), key=lambda e: (distance(c, line[e]), e))
                plain = [entry_of[p] for p in pixels]
                key, h, v = gg_format.canonical([sky if p is None else entry_of[p] for p in pixels] if top + row < SKY_ROW else plain)
                cells.append((tuple(key), h, v, tuple(gg_format.flip_tile(plain, h, v))))
        return cells

    data, numbers = bytearray(), {}             # the tiles, each once: {tile: its number}

    def number(tile):
        if tile not in numbers:
            numbers[tile] = len(numbers)
            data.extend(gg_format.encode_tile(list(tile)))
        return numbers[tile]

    bodies = [body(rom, frame) for frame in range(len(MAPS))]
    for frame in (FRONT, BACK):
        bodies[frame] = shorter(bodies[frame])
    side, half = picture(bodies[SIDE]), picture(bodies[SIDE], 4)
    # the side's tiles have their slots for good, by the two that each can be; then the ones at 4 pixels, then the ones of
    # both a row lower, where the second row is over the clouds
    both = {}
    for cells in (side, half):
        for found in cells:
            if found:
                both.setdefault((found[0], found[3]), slot_list[len(both)])
        if cells is side:
            side_count = len(both)
    slot_of = {}                                # in the fight: {tile: slot}
    for (tile, _), slot in both.items():
        slot_of.setdefault(tile, slot)
    low, used = [], len(both)
    for cells in (side, half):
        low.append([])
        for at, found in enumerate(cells):
            if found and TOP + 1 + at // (WIDE + 1) >= SKY_ROW and found[0] != found[3]:
                tile, h, v = gg_format.canonical(gg_format.flip_tile(list(found[3]), found[1], found[2]))
                if (tile := tuple(tile)) not in slot_of:
                    slot_of[tile] = slot_list[used]
                    used += 1
                found = tile, h, v, tile
            low[-1].append(found)

    maps, lists = [], {}                        # the poses': rows, cells of (slot, h, v); a list: [(tile, slot)]
    maps += [(ROWS, [found and (both[found[0], found[3]], *found[1:3]) for found in cells]) for cells in (side, half)]
    maps += [(ROWS, [found and (both.get((found[0], found[3])) or slot_of[found[0]], *found[1:3]) for found in cells]) for cells in low]
    changing = [pair for pair in both if pair[0] != pair[1]]
    lists["COMING"] = [(pair[1], slot) for pair, slot in both.items()]
    lists["FALLING"] = [(pair[1], both[pair]) for pair in changing]
    lowest = [(tile, slot) for tile, slot in slot_of.items() if slot in slot_list[len(both):used]]
    lists["FIGHT"] = [(pair[0], both[pair]) for pair in changing] + lowest
    lists["HALF"] = [(pair[0], slot) for pair, slot in both.items() if slot in slot_list[side_count:len(both)]] + lowest

    def show(cells, instead, places):
        shown = []
        for found in cells:
            if found:
                tile, h, v = instead[found[0]]
                found = places[tile], found[1] ^ h, found[2] ^ v
            shown.append(found)
        return shown

    # the bob's, 4 lines lower, in the slots that are left
    for name, across in (("DOWN", 0), ("HALF_DOWN", 4)):
        cells = picture(bodies[SIDE], across, 4, ROWS + 1)
        count = Counter(found[0] for found in cells if found)
        instead = merge(count, set(slot_of), len(always) - used, line)
        kept = [tile for tile in dict.fromkeys(instead[tile][0] for tile in count) if tile not in slot_of]
        places = slot_of | {tile: slot_list[used + n] for n, tile in enumerate(kept)}
        maps.append((ROWS + 1, show(cells, instead, places)))
        lists[name] = [(tile, places[tile]) for tile in kept]
        print(f"boss 6: {name}: {len(count)} tiles, {len(kept)} sent")

    # the spin's: all but the side's slots
    turning = {frame: picture(bodies[frame]) for frame in FIRST_LAP}
    stay = {tile: slot for (tile, _), slot in list(both.items())[:side_count][::-1]}
    count = Counter(found[0] for frame in FIRST_LAP[1:] for found in turning[frame] if found)
    own_tiles = Counter(found[0] for found in turning[TURNING] if found)
    instead = merge(count + Counter({tile: n for tile, n in own_tiles.items() if tile in count}), set(stay), len(slot_list) - side_count, line)
    frames_of = {}                              # {a tile that stays: the frames that show it}
    for frame in FIRST_LAP[1:]:
        for found in turning[frame]:
            if found:
                frames_of.setdefault(instead[found[0]][0], set()).add(frame)
    last = sorted((tile for tile in frames_of if tile not in stay and frames_of[tile] <= {2, 1}), key=lambda tile: 2 in frames_of[tile])
    only = Counter({tile: n for tile, n in own_tiles.items() if tile not in count})
    more = merge(only, set(stay) | set(frames_of), len(last), line)
    turning_own = [tile for tile in dict.fromkeys(more[tile][0] for tile in only) if tile not in stay and tile not in frames_of]
    lent = last[:len(turning_own)]              # their slots are the first and last picture's, then these ones'
    order = lambda tile: min(FIRST_LAP.index(frame) for frame in frames_of[tile])
    in_turning = {instead[tile][0] for tile in own_tiles if tile in count} | {more[tile][0] for tile in only}
    rest = sorted((tile for tile in frames_of if tile not in stay and tile not in lent), key=lambda tile: (tile not in in_turning, order(tile)))
    room = slot_list[side_count:]
    # (the ones that are at their places already come out of the list on their own: H's slots go to others)
    places = stay | {tile: room[n] for n, tile in enumerate(lent + rest)}
    turning_places = places | {tile: room[n] for n, tile in enumerate(turning_own)}
    send = [(tile, turning_places[tile]) for tile in turning_own] + [(tile, places[tile]) for tile in rest]
    first = len(send)
    send += [(tile, places[tile]) for tile in sorted(lent, key=order)]
    lists["SPIN"], lists["TURNING"] = send, send[:len(turning_own)]
    sent_at = {tile: n + 1 for n, (tile, _) in enumerate(send)}
    needs = []
    for frame in FIRST_LAP:
        shown = in_turning if frame == TURNING else {tile for tile in frames_of if frame in frames_of[tile]}
        needs.append(max([sent_at.get(tile, 0) for tile in shown] + needs[-1:]))
    for frame in range(1, 7):
        maps.append((ROWS, show(turning[frame], instead | more if frame == TURNING else instead, turning_places if frame == TURNING else places)))
    print(f"boss 6: the spin: {len(count)} tiles, {len(frames_of)} left; the turning's own {len(only)}, {len(turning_own)}")
    if max(len(pairs) for pairs in lists.values()) > 255:
        sys.exit("boss 6: a list of more than 255 tiles")

    list_of = {name: [(number(tile), slot) for tile, slot in pairs] for name, pairs in lists.items()}
    places = {}
    for name, pairs in list_of.items():
        places[name] = len(data), len(pairs)
        data += b"".join(tile.to_bytes(2, "little") for tile, _ in pairs) + bytes(slot for _, slot in pairs)
        data += bytes(len(data) & 1)
    poses = []                                  # the first column, how many, the rows, where
    for rows, cells in maps:
        columns = [n % (WIDE + 1) for n, found in enumerate(cells) if found]
        left, across = min(columns), max(columns) + 1 - min(columns)
        poses.append((left, across, rows, f"0x{0x8000 + len(data):X}"))
        for row in range(rows):
            for found in cells[row * (WIDE + 1) + left:][:across]:
                word = 0
                if found:
                    slot, h, v = found
                    word = slot | (0x80 | h << 1 | v << 2) << 8
                data += word.to_bytes(2, "little")
    under = len(data)
    data += b"".join((slots[2 * (entry & 0xFFF)] | (entry >> 12 << 1) << 8).to_bytes(2, "little")
                     for y in range(UNDER_Y, UNDER_Y + UNDER_HIGH) for x in range(UNDER_X, UNDER_X + UNDER_WIDE)
                     for entry in (cell(x, y),))
    if len(data) > 0x4000:
        sys.exit(f"boss 6's data has {len(data)} bytes, past a bank")
    (args.out / f"boss6_bank{args.bank}.c").write_text(
        f"/* tools/convert_boss_last_utopia.py: boss 6's tiles, lists and maps, bank {args.bank} */\n"
        + c_array(f"boss6_data_{args.bank}", bytes(data)), encoding="utf-8", newline="\n")
    listed = lambda values: ", ".join(str(value) for value in values)
    (args.out / "boss6_data.h").write_text(
        "/* tools/convert_boss_last_utopia.py: boss 6 (src/zone_last_utopia.c) */\n#ifndef BOSS6_DATA_H\n#define BOSS6_DATA_H\n"
        f"#define BOSS6_BANK {args.bank}\n/* the lists: where, how many */\n"
        + "".join(f"#define BOSS6_{name} {{ 0x{0x8000 + at:X}, {many} }}\n" for name, (at, many) in places.items())
        + f"#define BOSS6_SPIN_FIRST {first}     /* the ones that the turning's do not hold back */\n"
        f"#define BOSS6_SPIN_NEEDS {listed(needs)}     /* the ones each picture of the first lap needs */\n"
        "/* the poses: the side at 0 and at 4 pixels, the two a row lower, the two 4 lines lower, the spin's 1 to 6: the first\n"
        "   column, how many, the rows, the map */\n"
        + "".join(f"#define BOSS6_{name} {listed(pose[n] for pose in poses)}\n" for n, name in enumerate(("FIRST", "WIDE", "HIGH", "MAP")))
        + "/* the act's cells under it */\n"
        f"#define BOSS6_UNDER_AT 0x{0x8000 + under:X}\n"
        f"#define BOSS6_UNDER_X {UNDER_X}\n#define BOSS6_UNDER_WIDE {UNDER_WIDE}\n#define BOSS6_UNDER_Y {UNDER_Y}\n"
        f"#define BOSS6_UNDER_HIGH {UNDER_HIGH}\n#endif\n", encoding="utf-8", newline="\n")
    print(f"boss 6: {side_count} tiles, {len(both) - side_count} at 4 pixels, {used - len(both)} a row lower (the arena leaves {len(always)} slots, "
          f"{len(slot_list)} in the spin), {len(numbers)} in all, {len(data)} bytes, bank {args.bank}")


if __name__ == "__main__":
    main()
