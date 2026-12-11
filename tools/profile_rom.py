"""Cycles of each function of the ROM per step, in the runner (tools/ggrun.mjs): a run that counts a function's
instructions as idle ones is that much less busy.

Usage: py -u tools/profile_rom.py SCRIPT FIRST LAST [--frames N] [--threads 16]
The ROM is build/spa-gg.gg and its symbols build/rom/spa-gg.noi (only the functions that are not static are seen);
the busy cycles are averaged over frames FIRST to LAST and given per step (2 frames). SMS_waitForVBlank's loop is
idle in every run, as in the step's own count.
"""
import argparse
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("script")
    parser.add_argument("first", type=int)
    parser.add_argument("last", type=int)
    parser.add_argument("--frames", type=int)
    parser.add_argument("--threads", type=int, default=16)
    args = parser.parse_args()
    frames = args.frames or args.last + 1
    noi = [line.split() for line in (HERE / "build" / "rom" / "spa-gg.noi").read_text().splitlines()
           if line.startswith("DEF _")]
    symbols = sorted((int(address, 16), name[1:]) for _, name, address in noi if 0x100 <= int(address, 16) < 0x8000)
    ranges = {name: (address, symbols[i + 1][0]) for i, (address, name) in enumerate(symbols[:-1])
              if symbols[i + 1][0] - address <= 2048}
    wait = ranges["SMS_waitForVBlank"][0]
    waiting = {wait + 4, wait + 7, wait + 9}
    work = HERE / "build" / "profile"
    work.mkdir(parents=True, exist_ok=True)

    def busy(name):
        pcs = set(waiting) | (set(range(*ranges[name])) if name else set())
        out = work / f"{name or 'all'}.txt"
        subprocess.run(["node", HERE / "tools" / "ggrun.mjs", HERE / "build" / "spa-gg.gg", "--frames", str(frames),
                        "--script", args.script, "--cycles", out, "--idle", ",".join(f"{pc:X}" for pc in sorted(pcs))],
                       capture_output=True, check=True)
        rows = [line.split() for line in out.read_text().splitlines()]
        return sum(int(row[2]) for row in rows[args.first:args.last + 1]) * 2 / (args.last + 1 - args.first)

    took = time.perf_counter()
    names = [None] + sorted(ranges, key=lambda name: ranges[name][0])
    with ThreadPoolExecutor(args.threads) as pool:
        results = list(pool.map(busy, names))
    print(f"all: {results[0]:,.0f} busy cycles a step, frames {args.first}-{args.last}")
    for name, cycles in sorted(zip(names[1:], results[1:]), key=lambda pair: pair[1]):
        if results[0] - cycles >= 100:
            print(f"{name:<28} {results[0] - cycles:>9,.0f}")
    print(f"{time.perf_counter() - took:.0f} s", file=sys.stderr)


if __name__ == "__main__":
    main()
