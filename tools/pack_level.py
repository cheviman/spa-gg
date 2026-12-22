"""Packs a converted act (tools/convert.py's folder) and its collision into 16 KB ROM banks for the game (src/level.c,
src/collision.c; --spa's ROM has pack.py's and pack_collision.py's). tools/pack_acts.py runs it for each act.

The areas, each from a bank of its own, one after another:
  tiles   512 a bank, 32 bytes each, in the order of their places in VRAM (slots.bin): the tile of slot s and variant
          v is slot_first[s] + v; then the ring tiles' 4 frames, one frame after another
  blocks  BLOCKS a bank: 16 cells of 2 bytes, the slot and a byte with the name table entry's flips, line and priority
          (bits 1-4) and the variant's bits 0-2 (5-7) and 3 (0); from COLL_AT on, 4 bytes a block: where plane 1's and
          plane 2's collision cells are in the cells' bank. Two places that look the same with another collision are two blocks
  map     2 bytes a block, rows of the act's width, as many rows as fit a bank: the block's bits 0-7; its bit 8 and,
          from bit 1 on, its bank after the blocks' first
  cells   the 16-byte cells of the collision (a byte for each 8x8: pack_collision.py's half), each kept once: one bank
          for both planes, or one each when they do not fit
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from measure import in_zone, read_words  # noqa: E402
from pack_collision import SPA  # noqa: E402
from slot_symbols import symbols  # noqa: E402

BANK, BLOCKS, COLL_AT = 16384, 448, 0x3800
RECORDS = 0x1B


def words(data):
    return [data[i] | data[i + 1] << 8 for i in range(0, len(data), 2)]


def collision_of(act):
    """each plane's blocks of the act as their 16 collision cells, by rows"""
    level = str(SPA / "assets" / "levels" / act)
    if act == "chaotic_space":                  # (no level in spa: nothing to run into)
        return [[bytes(16)] * (18 * 16)] * 2    # (tools/convert_chaotic_space.py's WIDE and HIGH)
    blocks, _ = read_words(in_zone(level, "blocks.txt"))
    collision, _ = read_words(in_zone(level, "collision.txt"))

    def half(tile):
        record = collision[tile & 0x1FF]
        assert record < RECORDS, f"{act}: a tile with no collision record"
        return record * 2 + (tile >> 15)

    planes = []
    for n in (1, 2):
        plane, _ = read_words(in_zone(level, f"plane{n}.txt"))
        made = {b: bytes(map(half, blocks[b * 16:b * 16 + 16])) for b in set(plane)}
        planes.append([made[b] for b in plane])
    return planes


def packed(folder):
    """(the act: act.json's, its banks counted from its first one; the banks' bytes)"""
    read = lambda name: (folder / name).read_bytes()
    info = json.loads((folder / "info.json").read_text())
    width, height, ring_tiles = info["blocks wide"], info["size"][1] // 32, info["ring tiles"]
    banks = []                                  # every bank's bytes

    def place(chunks):
        first = len(banks)
        banks.extend(chunks)
        return first

    # the tiles by slots
    tiles, slots = read("tiles.bin"), read("slots.bin")
    count = info["tiles"] - 3 * ring_tiles
    order = sorted(range(count), key=lambda t: (slots[2 * t], slots[2 * t + 1])) + list(range(count - ring_tiles, info["tiles"]))
    slot_first = [sum(slots[2 * t] < s for t in range(count)) for s in range(max(slots[::2]) + 1)]
    if max(slots[1::2]) > 15:
        sys.exit(f"{folder.name}: {max(slots[1::2]) + 1} tiles in one slot, past the cells' 16")
    data = b"".join(tiles[t * 32:t * 32 + 32] for t in order) + symbols(info["act"], read("palette.bin"), info.get("cycled", 0))     # (the slot machines')
    tiles_bank = place([data[i:i + BANK] for i in range(0, len(data), BANK)])

    def cells(entries):
        """convert.py's cells (tile, flips, line, priority) as the ROM's 2 bytes each"""
        out = bytearray()
        for entry in entries:
            slot, variant = slots[2 * (entry & 0xFFF):2 * (entry & 0xFFF) + 2]
            out += bytes((slot, entry >> 11 & 0x1E | (variant & 7) << 5 | variant >> 3))
        return bytes(out)

    # the blocks, apart by their collision too
    merged, blocks = words(read("map.bin")), words(read("blocks.bin"))
    planes = collision_of(info["act"])
    assert len(merged) == len(planes[0]) == len(planes[1]) == width * height
    numbers = {}
    block_map = [numbers.setdefault(key, len(numbers)) for key in zip(merged, *planes)]
    together = list(dict.fromkeys(cell for _, *pair in numbers for cell in pair))
    kept = [together, together] if len(together) * 16 <= BANK else [list(dict.fromkeys(key[n] for key in numbers)) for n in (1, 2)]
    if max(map(len, kept)) * 16 > BANK:
        sys.exit(f"{folder.name}: {max(map(len, kept))} collision cells of a plane, past a bank")
    at = [{cell: n for n, cell in enumerate(one)} for one in kept]
    listed, chunks = list(numbers), []
    for i in range(0, len(listed), BLOCKS):
        some = listed[i:i + BLOCKS]
        bank = b"".join(cells(blocks[b * 16:b * 16 + 16]) for b, *_ in some).ljust(COLL_AT, b"\0")
        chunks.append(bank + b"".join((0x8000 + at[n][pair[n]] * 16).to_bytes(2, "little") for _, *pair in some for n in (0, 1)))
    blocks_bank = place(chunks)
    data = b"".join(bytes((n % BLOCKS & 255, n % BLOCKS >> 8 | n // BLOCKS << 1)) for n in block_map)
    rows = min(BANK // (width * 2), 255)
    map_bank = place([data[i:i + rows * width * 2] for i in range(0, len(data), rows * width * 2)])
    cells_bank = [place([b"".join(kept[0])])] * 2
    if kept[0] is not kept[1]:
        cells_bank[1] = place([b"".join(kept[1])])

    # the rings, and the breakable walls' cells among them
    rings, places_at = read("rings.bin"), (width + 1) * 2
    starts, places, under = words(rings[:places_at]), rings[places_at:], words(read("ring_under.bin"))
    listed = [(column, places[n], under[n * 4:n * 4 + 4], 0)
              for column in range(width) for n in range(starts[column], starts[column + 1])]
    assert len(listed) == info["rings"]
    walls = read("walls.bin")
    listed += [(walls[i], walls[i + 1], words(walls[i + 2:i + 10]), 1) for i in range(0, len(walls), 10)]
    listed.sort(key=lambda one: one[0])         # (stable: a block column's rings keep their order)
    first = count - ring_tiles
    print(f"{folder.name}: {len(banks)} banks ({blocks_bank - tiles_bank} of tiles, {len(chunks)} of {len(numbers)} blocks), "
          f"{len(slot_first)} slots, {len(together)} collision cells")
    return {
        "act": info["act"], "width": width, "height": height, "tiles_bank": tiles_bank, "blocks_bank": blocks_bank,
        "map_bank": map_bank, "map_rows": rows, "cells_bank": cells_bank, "ring_frames": count, "ring_tiles_count": ring_tiles,
        "ring_columns": [sum(one[0] < column for one in listed) for column in range(width + 1)],
        "ring_places": [one[1] for one in listed],
        "wall_bits": [sum(one[3] << k for k, one in enumerate(listed[i:i + 8])) for i in range(0, len(listed), 8)],
        "slot_first": slot_first, "palette": read("palette.bin")[:32], "cycles": read("cycles.bin") if (folder / "cycles.bin").exists() else bytes(2), "ring_tiles": bytes(b for slot, variant in zip(slots[2 * first:2 * count:2], slots[2 * first + 1:2 * count:2])
                            for b in (slot, (variant & 7) << 5 | variant >> 3)),        # (the variant as variant_in has it)
        "ring_under": b"".join(cells(one[2]) for one in listed)}, banks
