"""An act's objects (spa-decomp's assets/levels/ZONE/actN/objects.txt) as src/objects.c takes them: act_objects.h.

Usage: py tools/pack_objects.py ZONE/actN --out build/game/gen

object_cells[cell] is the first object of each 192x192 cell of spa's grid (by rows), its end the next one's first;
act_objects has 10 bytes an object, spa's (LevelObj): the type, the parameter, X, Y (bottom-up), its 4 arguments.
"""
import argparse
import sys
from pathlib import Path

LEVELS = Path("D:/vs-cheviman/spa-decomp/assets/levels")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    cells, wide, high, cell = {}, 0, 0, None
    for line in (LEVELS / args.act / "objects.txt").read_text(encoding="utf-8").splitlines():
        words = line.split()
        if not words:
            continue
        if words[0] == "grid":
            wide, high = int(words[1]), int(words[2])
        elif words[0] == "cell":
            cell = cells.setdefault((int(words[2]), int(words[1])), [])
        elif words[0] == "obj":
            kind, param, x, y = (int(word, 16) for word in words[1:5])
            cell.append(bytes((kind, param, x & 255, x >> 8, y & 255, y >> 8)) + bytes.fromhex(words[5]))
    count = sum(map(len, cells.values()))
    if count > 254:
        sys.exit(f"{args.act}: {count} objects, past a byte")
    first, objects = [], b""
    for row in range(high):
        for column in range(wide):
            first.append(len(objects) // 10)
            objects += b"".join(cells.get((row, column), []))
    first.append(count)
    text = lambda data: "".join("\t" + ", ".join(map(str, data[i:i + 20])) + ",\n" for i in range(0, len(data), 20))
    Path(args.out, "act_objects.h").write_text(
        f"/* tools/pack_objects.py: the objects of {args.act} */\n"
        f"#define ACT_OBJECTS {count}\n#define CELLS_WIDE {wide}\n#define CELLS_HIGH {high}\n"
        f"static const unsigned char object_cells[{len(first)}] = {{\n{text(first)}}};\n"
        f"static const unsigned char act_objects[] = {{\n{text(objects or bytes(1))}}};\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
