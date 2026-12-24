"""Packs the acts of the game's ROM (src/acts.h): for each, its banks, one after another.

Usage: py tools/pack_acts.py ACT ... --dumps DUMP ... --out build/game/gen --first-bank N

The first bank is the collision's tables (pack_collision.py's), the same for all. An act's first bank is its own data at fixed
places (PLACES); then pack_level.py's (tiles, blocks, map, collision cells). After the acts, convert_objects.py's (the objects'
frames in each act's colours) and the tally's text (convert_tally.py).
OUT gets acts_data.c (act_banks), level_data.h, collision_data.h and object_sprites.h, the same for all the acts: what
changes with the act is in the struct `act`. The banks are .bin files: tools/build.py puts them in the ROM.
"""
import argparse
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from places import SPA_DECOMP  # noqa: E402
import pack_level  # noqa: E402
from convert_tally import Tally  # noqa: E402
from object_frames import ZONES, zone_frames, zone_of  # noqa: E402
from pack_collision import rom_bytes, tables  # noqa: E402

RECORDS = pack_level.RECORDS
SPA_LEVELS = SPA_DECOMP / "assets/levels"
# PlayLevelBGM's sounds
SONGS = {"neo_south_island/act1": 0x32, "neo_south_island/act2": 0x33, "secret_plant/act1": 0x34, "secret_plant/act2": 0x35,
         "cosmic_casino/act1": 0x36, "cosmic_casino/act2": 0x37, "aquatic_relix/act1": 0x38, "aquatic_relix/act2": 0x39,
         "sky_chase": 0x3A, "aerobase": 0x3B, "gigantic_angel/act1": 0x3C, "gigantic_angel/act2": 0x3D, "last_utopia": 0x40, "chaotic_space": 0x3F}
# what: (its place in the bank, the bytes it has); src/acts.h has the same
PLACES = {"ring_columns": (0x0000, 0x200), "ring_places": (0x0200, 0x200), "wall_bits": (0x0400, 0x40),
          "slot_first": (0x0440, 0x200), "palette": (0x0640, 0x40), "ring_tiles": (0x0680, 0x200), "act": (0x0880, 0x20),
          "start": (0x08A0, 0x80), "object_cells": (0x0920, 0x160), "act_objects": (0x0A80, 0xA00),
          "ring_under": (0x1480, 0x1800), "paths": (0x2C80, 0x1000), "palette_tails": (0x3C80, 0x20), "tally": (0x3CA0, 0x140),
          "cycles": (0x3DE0, 0x80)}


def with_own(act, line):
    """the act's line 0 with what its zone's tools/frames puts in free entries (LINE_0)"""
    own = getattr(zone_frames(zone_of(act)), "LINE_0", {})
    return b"".join(own[n].to_bytes(2, "little") if n in own else line[2 * n:2 * n + 2] for n in range(16))


def words(values):
    return b"".join(v.to_bytes(2, "little") for v in values)


def objects_of(level):
    """spa-decomp's objects.txt: (the grid's width, its height, the first object of each 192x192 cell by rows and their
    count, the objects: 10 bytes each as spa's LevelObj: type, parameter, X, Y, 4 arguments)"""
    if level == "chaotic_space":                # (none: src/zone_chaotic_space.c makes them)
        return 3, 3, bytes(10), b""
    cells, wide, high, cell = {}, 0, 0, None
    for line in (SPA_LEVELS / level / "objects.txt").read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "grid":
            wide, high = int(parts[1]), int(parts[2])
        elif parts[0] == "cell":
            cell = cells.setdefault((int(parts[2]), int(parts[1])), [])
        elif parts[0] == "obj":
            kind, param, x, y = (int(part, 16) for part in parts[1:5])
            # (`point N M`: point N of the act's paths.txt, a pointer in spa, and the way in)
            arguments = int(parts[6]).to_bytes(3, "little") + bytes((int(parts[7], 16),)) if parts[5] == "point" else bytes.fromhex(parts[5])
            cell.append(bytes((kind, param, x & 255, x >> 8, y & 255, y >> 8)) + arguments)
    first, objects = [], b""
    for row in range(high):
        for column in range(wide):
            first.append(len(objects) // 10)
            objects += b"".join(cells.get((row, column), []))
    first.append(len(objects) // 10)
    return wide, high, bytes(first), objects


def paths_of(level):
    """spa-decomp's paths.txt: its points, X and Y"""
    if level == "chaotic_space":
        return b""
    lines = (SPA_LEVELS / level / "paths.txt").read_text(encoding="utf-8").splitlines()[1:]
    return words([int(value, 16) for line in lines for value in line.split("#")[0].split()])


def start_of(dump, act):
    """src/acts.c's Start, from a RAM dump of spa's (4000-6FFF)"""
    ram = bytearray(Path(dump).read_bytes())
    if act == "chaotic_space":                  # no player: his state 0 does nothing (src/zone_chaotic_space.c has its own)
        ram[0x2708:0x2708 + 76] = bytes(76)
        ram[0x106C:0x106C + 22] = bytes(22)
        for address, value in ((0x67A4, 0), (0x67A6, 0), (0x67B8, 0), (0x67BA, 0), (0x67BC, 0), (0x67BE, 0), (0x67CE, 0)):
            ram[address - 0x4000:address - 0x3FFE] = value.to_bytes(2, "little")
        for address in (0x5088, 0x67B4, 0x67B5, 0x67AE):
            ram[address - 0x4000] = 0
        ram[0x27D2] = 0x0D
    if ram[0x27D2] == 8:                        # Sky Chase: the dump is of the plane already in its place; it comes in from the
        for address, value in ((0x671A, 60), (0x6748, 0), (0x506C, 85), (0x67BC, 85), (0x4000, 66)):      # left, with him held on it
            ram[address - 0x4000:address - 0x3FFE] = value.to_bytes(2, "little")
        ram[0x2708:0x270B] = bytes.fromhex("11AA39")
        ram[0x2714] = 0
    at = lambda address: ram[address - 0x4000]
    pair = lambda address: ram[address - 0x4000:address - 0x3FFE]
    return (ram[0x2708:0x2708 + 76] + ram[0x106C:0x106C + 22]
            + b"".join(map(pair, (0x67A4, 0x67A6, 0x67B8, 0x67BA, 0x67BC, 0x67BE, 0x67CE)))
            + bytes(map(at, (0x5088, 0x67B4, 0x67B5, 0x67D2, 0x67AE, 0x4000))))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("acts", nargs="+", type=Path, help="tools/convert.py's folders")
    parser.add_argument("--dumps", nargs="+", required=True, help="spa's RAM as each act starts")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--room-after", help="an act a bank is left free after, for its boss's tiles (its number: tiles_banks.json's room)")
    parser.add_argument("--layout", action="store_true", help="only print the first bank after the acts' own")
    parser.add_argument("--text-bank", type=int, help="the tally's text's")
    parser.add_argument("--frames-first", type=int, help="the first bank of the objects' frames that fit in no other's end")
    parser.add_argument("--holes", default="{}", help="JSON: the other banks with room at their end, and the bytes they have; what goes there: fills.json")
    args = parser.parse_args()
    assert len(args.acts) == len(args.dumps)
    args.out.mkdir(parents=True, exist_ok=True)
    data, offsets = tables(rom_bytes(), RECORDS)
    banks = [data]                              # the collision's tables, all the acts'
    with ThreadPoolExecutor(16) as pool:
        packed = list(pool.map(pack_level.packed, args.acts))
    firsts, boss_room = [], None
    for folder, (level, level_banks) in zip(args.acts, packed):
        firsts.append(args.first_bank + len(banks))
        banks += [None, *level_banks]
        if folder.name == args.room_after:
            boss_room = args.first_bank + len(banks)
            banks.append(None)
    own_last = args.first_bank + len(banks) - 1
    if args.layout:
        print(own_last + 1)
        return
    holes = {n: len(data) for n, data in enumerate(banks, args.first_bank) if data is not None}      # (the acts' own banks go to their end)
    holes |= {int(bank): used for bank, used in json.loads(args.holes).items()}
    done = subprocess.run([sys.executable, HERE / "convert_objects.py", *args.acts, "--out", args.out, "--first-bank", str(args.frames_first),
                           "--holes", json.dumps(holes)],
                          capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"convert_objects.py: {done.stderr[-600:]}{done.stdout[-300:]}")
    print(done.stdout.strip())
    sprites = json.loads((args.out / "objects.json").read_text())

    fills = {}                                  # the other banks': where, and what
    for n, data in sprites["fills"].items():
        if int(n) <= own_last and banks[int(n) - args.first_bank] is not None:       # (None: the first boss's, a bank of C)
            banks[int(n) - args.first_bank] += bytes.fromhex(data)
        else:
            fills[n] = holes[int(n)], data
    (args.out / "fills.json").write_text(json.dumps(fills))

    texts = Tally()
    for folder, dump, (level, _), first in zip(args.acts, args.dumps, packed, firsts):
        wide, high, cells, objects = objects_of(level["act"])
        count, own = len(objects) // 10, first + 1
        palettes = [(args.out / folder.name / who / "object_palette.bin").read_bytes() for who in ("", "tails")]
        at = sprites["places"][folder.name]
        header = bytes((level["width"], level["height"], own + level["tiles_bank"], own + level["blocks_bank"],
                        own + level["map_bank"], level["map_rows"])) + words([level["ring_frames"]])
        header += bytes((level["ring_tiles_count"], *(own + bank for bank in level["cells_bank"]), wide, high, count,
                         SONGS[level["act"]], at[0])) + words([at[1]]) + bytes((at[2],)) + words([at[3]]) + bytes((ZONES.index(zone_of(folder.name)),))
        data = {"ring_columns": words(level["ring_columns"]), "ring_places": bytes(level["ring_places"]),
                "wall_bits": bytes(level["wall_bits"]), "slot_first": words(level["slot_first"]),
                "palette": with_own(folder.name, level["palette"]) + palettes[0], "ring_tiles": level["ring_tiles"], "act": header,
                "start": start_of(dump, level["act"]), "object_cells": cells, "act_objects": objects, "ring_under": level["ring_under"],
                "paths": paths_of(level["act"]), "palette_tails": palettes[1], "tally": texts.act(folder, palettes),
                "cycles": level.get("cycles", bytes(2))}
        bank = bytearray(max(at + len(data[name]) for name, (at, _) in PLACES.items()))
        for name, (at, room) in PLACES.items():
            if len(data[name]) > room:
                sys.exit(f"{folder.name}: {name} has {len(data[name])} bytes, its place {room}")
            bank[at:at + len(data[name])] = data[name]
        banks[first - args.first_bank] = bytes(bank)
    for n, data in enumerate(banks, args.first_bank):
        if n != boss_room:
            (args.out / f"level_bank{n}.bin").write_bytes(data)
    (args.out / "tiles_banks.json").write_text(json.dumps({"room": boss_room} | {
        folder.name: first + 1 + level["tiles_bank"] for folder, (level, _), first in zip(args.acts, packed, firsts)}), newline="\n")
    text_bank = args.text_bank
    (args.out / f"tally_bank{text_bank}.bin").write_bytes(texts.glyphs())
    (args.out / "tally_data.h").write_text(texts.header(text_bank, PLACES["tally"][0]), newline="\n")
    (args.out / "level_data.h").write_text(
        "/* tools/pack_acts.py: the act in RAM (src/acts.h) under the names of tools/pack.py */\n"
        "#ifndef LEVEL_DATA_H\n#define LEVEL_DATA_H\n#include \"acts.h\"\n"
        "#define LEVEL_WIDTH act.width\n#define LEVEL_HEIGHT act.height\n#endif\n", newline="\n")
    (args.out / "collision_data.h").write_text(
        "/* tools/pack_acts.py: the collision's tables, all the acts', and the act in RAM (src/acts.h) */\n"
        "#ifndef COLLISION_DATA_H\n#define COLLISION_DATA_H\n#include \"acts.h\"\n"
        f"#define COLL_TABLES_BANK {args.first_bank}\n" + "".join(f"#define {name} {value}\n" for name, value in offsets.items())
        + "#define COLL_SIZE_Y (act.height * 32)\n#endif\n", newline="\n")
    (args.out / "acts_data.c").write_text(
        "/* tools/pack_acts.py */\n#include \"acts.h\"\n"
        f"const uint8_t act_banks[{len(firsts)}] = {{ {', '.join(map(str, firsts))} }};\n"
        f"const uint8_t acts_count = {len(firsts)};\n", newline="\n")
    print(f"{len(firsts)} acts: banks {args.first_bank} to {own_last}, the tally's text {text_bank}; {sum(len(data) // 2 for _, data in fills.values()):,} bytes of frames in {len(fills)} other banks, the rest in {args.frames_first} to {sprites['last_bank']}")


if __name__ == "__main__":
    main()
