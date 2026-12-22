"""Packs the acts of the game's ROM (src/acts.h): for each, its banks, one after another.

Usage: py tools/pack_acts.py ACT ... --dumps DUMP ... --out build/game/gen --first-bank N

An act's first bank is its own data at fixed places (PLACES); then pack.py's (tiles, blocks, map), pack_collision.py's
and convert_objects.py's (the objects' frames in the act's colours), each run on a folder of the act's, OUT/<act>.
OUT gets acts_data.c (act_banks), level_data.h, collision_data.h and object_sprites.h, the same for all the acts: what
changes with the act is in the struct `act`. The acts are packed in threads, each from the bank STRIDE after the last one's.
"""
import argparse
import json
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
SPA_LEVELS = Path("D:/vs-cheviman/spa-decomp/assets/levels")
STRIDE = 28
# what: (its place in the bank, the bytes it has); src/acts.h has the same
PLACES = {"ring_columns": (0x0000, 0x200), "ring_places": (0x0200, 0x200), "wall_bits": (0x0400, 0x40),
          "slot_first": (0x0440, 0x200), "palette": (0x0640, 0x40), "ring_tiles": (0x0680, 0x200), "act": (0x0880, 0x20),
          "start": (0x08A0, 0x80), "object_cells": (0x0920, 0x160), "act_objects": (0x0A80, 0xA00),
          "ring_under": (0x1480, 0x1800), "paths": (0x2C80, 0x1000), "palette_tails": (0x3C80, 0x20)}


def words(values):
    return b"".join(v.to_bytes(2, "little") for v in values)


def defines(path):
    return {name: int(value) for name, value in re.findall(r"#define (\w+) (\d+)\b", path.read_text(encoding="utf-8"))}


def objects_of(level):
    """spa-decomp's objects.txt: (the grid's width, its height, the first object of each 192x192 cell by rows and their
    count, the objects: 10 bytes each as spa's LevelObj: type, parameter, X, Y, 4 arguments)"""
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
    lines = (SPA_LEVELS / level / "paths.txt").read_text(encoding="utf-8").splitlines()[1:]
    return words([int(value, 16) for line in lines for value in line.split("#")[0].split()])


def start_of(dump):
    """src/acts.c's Start, from a RAM dump of spa's (4000-6FFF)"""
    ram = Path(dump).read_bytes()
    at = lambda address: ram[address - 0x4000]
    pair = lambda address: ram[address - 0x4000:address - 0x3FFE]
    return (ram[0x2708:0x2708 + 76] + ram[0x106C:0x106C + 22]
            + b"".join(map(pair, (0x67A4, 0x67A6, 0x67B8, 0x67BA, 0x67BC, 0x67BE, 0x67CE)))
            + bytes(map(at, (0x5088, 0x67B4, 0x67B5, 0x67D2, 0x67AE, 0x4000))))


def pack(folder, dump, out, first):
    """one act: (its last bank, what the programs printed)"""
    out.mkdir(parents=True, exist_ok=True)
    said = []

    def run(script, *arguments):
        done = subprocess.run([sys.executable, HERE / script, *map(str, arguments)], capture_output=True, text=True)
        if done.returncode:
            sys.exit(f"{script}, {folder.name}: {done.stderr[-600:]}{done.stdout[-300:]}")
        said.append(done.stdout.strip())

    run("pack.py", folder, "--out", out, "--first-bank", first + 1, "--slots")
    level = json.loads((out / "act.json").read_text())
    run("pack_collision.py", folder, "--out", out, "--first-bank", level["last_bank"] + 1)
    coll = defines(out / "collision_data.h")
    run("convert_objects.py", folder, "--out", out, "--first-bank", coll["COLL_LAST_BANK"] + 1)
    sprites = defines(out / "object_sprites.h")
    # the same frames in the line with Tails' colours: only their bank and the line are others
    run("convert_objects.py", folder, "--out", out / "tails", "--first-bank", sprites["OBJECT_LAST_BANK"] + 1, "--tails")
    tails = defines(out / "tails" / "object_sprites.h")
    name = json.loads((folder / "info.json").read_text())["act"]
    wide, high, cells, objects = objects_of(name)
    if len(objects) // 10 > 254:
        sys.exit(f"{folder.name}: {len(objects) // 10} objects, past a byte")
    header = bytes((level["width"], level["height"], level["tiles_bank"], level["map_bank"], level["map_rows"]))
    header += words([level["ring_frames"]]) + bytes((
        level["ring_tiles_count"], coll["COLL_PLANE1_BANK"], coll["COLL_PLANE2_BANK"], coll["COLL_CELLS_BANK"],
        coll["COLL_ROWS_PER_BANK"], sprites["OBJECT_DATA_BANK"], wide, high, len(objects) // 10,
        tails["OBJECT_DATA_BANK"]))
    assert level["width"] <= 200 and level["height"] <= 68
    data = {"ring_columns": words(level["ring_columns"]), "ring_places": bytes(level["ring_places"]),
            "wall_bits": bytes(level["wall_bits"]), "slot_first": words(level["slot_first"]),
            "palette": bytes(level["palette"][:32]) + (out / "object_palette.bin").read_bytes(),
            "ring_tiles": bytes(level["ring_tiles"]), "act": header, "start": start_of(dump), "object_cells": cells,
            "act_objects": objects, "ring_under": bytes(level["ring_under"]), "paths": paths_of(name),
            "palette_tails": (out / "tails" / "object_palette.bin").read_bytes()}
    bank = bytearray(max(at + len(data[name]) for name, (at, _) in PLACES.items()))
    for name, (at, room) in PLACES.items():
        if len(data[name]) > room:
            sys.exit(f"{folder.name}: {name} has {len(data[name])} bytes, its place {room}")
        bank[at:at + len(data[name])] = data[name]
    (out / f"act_bank{first}.c").write_text(
        f"/* tools/pack_acts.py: {folder.name}'s data (src/acts.h) */\nconst unsigned char act_bank{first}[{len(bank)}] = {{\n"
        + ",\n".join(", ".join(map(str, bank[i:i + 24])) for i in range(0, len(bank), 24)) + "\n};\n", encoding="utf-8")
    last = tails["OBJECT_LAST_BANK"]
    if last >= first + STRIDE:
        sys.exit(f"{folder.name}: {last - first + 1} banks, past the {STRIDE} of an act")
    return last, said


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("acts", nargs="+", type=Path, help="tools/convert.py's folders")
    parser.add_argument("--dumps", nargs="+", required=True, help="spa's RAM as each act starts")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    args = parser.parse_args()
    assert len(args.acts) == len(args.dumps)
    first = [args.first_bank + STRIDE * n for n in range(len(args.acts))]
    with ThreadPoolExecutor(8) as pool:
        packed = list(pool.map(pack, args.acts, args.dumps, [args.out / act.name for act in args.acts], first))
    for _, said in packed:
        print("\n".join(said))
    one = args.out / args.acts[0].name
    coll = defines(one / "collision_data.h")
    shared = [re.sub(r"#define OBJECT_(DATA|LAST)_BANK .*\n", "", (args.out / act.name / "object_sprites.h").read_text())
              for act in args.acts]
    assert all(text == shared[0] for text in shared)
    (args.out / "object_sprites.h").write_text(shared[0].replace(
        "#define HUD_TILES", "#include \"acts.h\"\n#define OBJECT_DATA_BANK act.object_bank\n#define HUD_TILES", 1), newline="\n")
    (args.out / "level_data.h").write_text(
        "/* tools/pack_acts.py: the act in RAM (src/acts.h) under the names of tools/pack.py */\n"
        "#ifndef LEVEL_DATA_H\n#define LEVEL_DATA_H\n#include \"acts.h\"\n"
        "#define LEVEL_WIDTH act.width\n#define LEVEL_HEIGHT act.height\n#endif\n", newline="\n")
    (args.out / "collision_data.h").write_text(
        "/* tools/pack_acts.py: the act in RAM (src/acts.h) under the names of tools/pack_collision.py */\n"
        "#ifndef COLLISION_DATA_H\n#define COLLISION_DATA_H\n#include \"acts.h\"\n"
        + "".join(f"#define {name} {coll[name]}\n" for name in ("COLL_TABLES_BANK", "COLL_MAPS", "COLL_SINE", "COLL_ATAN"))
        + "#define COLL_PLANE1_BANK act.plane1_bank\n#define COLL_PLANE2_BANK act.plane2_bank\n"
        "#define COLL_CELLS_BANK act.cells_bank\n#define COLL_ROWS_PER_BANK act.coll_rows\n#define COLL_WIDTH act.width\n"
        "#define COLL_HEIGHT act.height\n#define COLL_MAX_HEIGHT ACT_MAX_HEIGHT\n#define COLL_SIZE_Y (act.height * 32)\n"
        "#endif\n", newline="\n")
    (args.out / "acts_data.c").write_text(
        "/* tools/pack_acts.py */\n#include \"acts.h\"\n"
        f"const uint8_t act_banks[{len(first)}] = {{ {', '.join(map(str, first))} }};\n"
        f"const uint8_t acts_count = {len(first)};\n", newline="\n")


if __name__ == "__main__":
    main()
