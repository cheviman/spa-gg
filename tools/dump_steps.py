"""The player's record and the pad of every step from ngpref's dumps, in ref_trace.py's format (FRAME RECHEX PADHEX).

Usage: py tools/dump_steps.py DUMPS FIRST LAST -o REF
DUMPS holds ngpref --dump's work RAM (FRAME_main_ram.bin, 4000-6FFF); a step is every second frame (the odd ones in
spa's acts). RECHEX is the record at 6708 (0x4C bytes), PADHEX the pad (4D40-4D45: hold, press, ...).
"""
import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("dumps")
    parser.add_argument("first", type=int)
    parser.add_argument("last", type=int)
    parser.add_argument("-o", "--out", required=True)
    args = parser.parse_args()
    lines = []
    for frame in range(args.first, args.last + 1, 2):
        path = Path(args.dumps) / f"{frame}_main_ram.bin"
        if not path.exists():
            continue
        ram = path.read_bytes()
        lines.append(f"{frame} {ram[0x2708:0x2708 + 0x4C].hex().upper()} {ram[0xD40:0xD46].hex().upper()}")
    Path(args.out).write_text("\n".join(lines) + "\n")
    print(f"{args.out}: {len(lines)} steps")


if __name__ == "__main__":
    main()
