"""Checks the generator's last step (generator/assemble.py, generator/program.dat) against a build: the ROM that comes out of the
converters' files with no compiler is the build's, byte for byte, and program.dat has none of the game's data.

Usage: py tools/check_assemble.py [NAME] [--program generator/program.dat] [--rom CARTRIDGE]      (NAME: nat33, whose program.dat it is)
1. assemble() out of build/game-NAME/gen against local/base/NAME/r.gg.
2. bank_size() of each generated bank of C against the size SDCC gave it (rom/end*.rel, the build's first pass, and rom/bank*.rel).
3. program.dat: which banks it has bytes in; nothing where a listed piece of data goes; and no run of 16 bytes or more that is also in
the cartridge or in the data left out. A run with fewer than 3 different bytes says nothing (blanks, a repeated word) and is only counted.
The exit code is 1 when the ROM, a size or a blank is wrong; the runs are listed, each with the function or table it is in.
"""
import argparse
import re
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERE / "generator"), str(HERE / "tools")]
import assemble  # noqa: E402
import make_skeleton  # noqa: E402

RUN, KINDS = 16, 3                              # a run's bytes, and how many different ones it must have to say something
BANK = assemble.BANK


def labels(objects):
    """(address in the ROM, object: name) of the functions and tables that the listings have, sorted"""
    places, found = make_skeleton.link_places(objects), []
    for stem in {stem for stem, _ in places}:
        if re.fullmatch(r"bank\d+", stem) or not (objects / f"{stem}.lst").exists():
            continue
        area = None
        for line in (objects / f"{stem}.lst").read_text(encoding="utf-8", errors="replace").splitlines():
            if match := re.match(r"\s*\.area\s+(\S+)", line[40:]):
                area = match[1]
            elif (match := re.match(r"(_\w+):", line[40:])) and (stem, area) in places:
                at = places[stem, area] + int(line[4:12], 16)
                found.append(((at >> 16) * BANK + (at & BANK - 1) if at >> 16 else at, f"{stem}: {match[1][1:]}"))
    return sorted(found)


def runs_in(windows, data):
    """(place in the program, place in data, length) of the runs of the program's windows that data has, the longest of each place"""
    found, open_runs = [], {}
    for at in range(len(data) - RUN + 1):
        places = windows.get(data[at:at + RUN])
        if places is None and not open_runs:
            continue
        now = {}
        for place in places or ():
            start = open_runs.pop(place - 1, None) or (place, at)
            now[place] = start
        found += [(place, where, last - place + RUN) for last, (place, where) in open_runs.items()]
        open_runs = now
    found += [(place, where, last - place + RUN) for last, (place, where) in open_runs.items()]
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("name", nargs="?", default="nat33")
    parser.add_argument("--program", type=Path, default=HERE / "generator" / "program.dat")
    parser.add_argument("--rom", type=Path, default=HERE.parent / "spa-decomp" / "rom" / "sonic.ngc")
    args = parser.parse_args()
    generated, objects = HERE / "build" / f"game-{args.name}" / "gen", HERE / "build" / f"game-{args.name}" / "rom"
    ours, program, wrong = (HERE / "local" / "base" / args.name / "r.gg").read_bytes(), args.program.read_bytes(), 0

    began = time.time()
    rom = assemble.assemble(generated, program)
    took = time.time() - began
    if rom == ours:
        print(f"the ROM: the same {len(rom):,} bytes as {args.name}'s, in {took:.1f} s")
    else:
        apart = [at for at in range(min(len(rom), len(ours))) if rom[at] != ours[at]]
        print(f"the ROM: {len(rom):,} bytes, {len(apart):,} are others; the first {[f'{at:X}' for at in apart[:8]]}, banks {sorted({at // BANK for at in apart})[:20]}")
        wrong += 1
    if not assemble.is_the_tested(program, rom):
        print("the ROM is not the one of program.dat's own mark")
        wrong += 1

    checked = {"end": 0, "bank": 0}
    for path in sorted(generated.glob("*_bank*.c")):
        bank, size = path.stem.rsplit("_bank", 1)[1], assemble.bank_size(path, generated)
        for kind in checked:
            rel = objects / f"{kind}{bank}.rel"
            if rel.exists():
                theirs = int(re.search(rf"^A _BANK{bank} size ([0-9A-F]+)", rel.read_text(), re.M)[1], 16)
                checked[kind] += 1
                if size != theirs:
                    print(f"bank_size: {path.name} {size}, and {rel.name} says {theirs}")
                    wrong += 1
    print(f"bank_size: {checked['end']} banks against end*.rel, {checked['bank']} against bank*.rel")

    notes, pieces = assemble.open_program(program)
    skeleton = bytearray(assemble.ROM_SIZE)
    for at, data in pieces:
        skeleton[at:at + len(data)] = data
    blanks = [(entry["at"], entry.get("size") or sum(map(int, entry["widths"])), entry["file"]) for entry in notes["tables"]]
    blanks += [(int(re.search(r"_bank(\d+)\.", name)[1]) * BANK, BANK, name) for name in notes["banks"]]
    for at, size, name in blanks:
        if any(skeleton[at:at + size]):
            print(f"program.dat has something at {at:X}, where {name}'s data go")
            wrong += 1
    for at, byte in enumerate(skeleton):
        if byte and byte != ours[at]:
            sys.exit(f"program.dat is not of {args.name}: {at:X}")
    print("program.dat, bank by bank (bytes that are not 0): " + ", ".join(
        f"{at // BANK}: {len(data) - data.count(0):,}" for at, data in pieces) + f"; {len(skeleton) - skeleton.count(0):,} of {len(skeleton):,}")

    names, windows, poor = labels(objects), {}, 0
    texts = [(at, bytes(data)) for at, data in pieces]
    for at, data in texts:
        for place in range(len(data) - RUN + 1):
            window = data[place:place + RUN]
            if len(set(window)) >= KINDS:
                windows.setdefault(window, []).append(at + place)
            else:
                poor += 1
    cartridge = args.rom.read_bytes()
    left_out = [(name, ours[at:at + size]) for at, size, name in blanks]
    print(f"runs of {RUN} bytes: {sum(map(len, windows.values())):,} places looked for ({poor:,} more have fewer than {KINDS} different bytes)")
    hits = [("the cartridge", *run) for run in runs_in(windows, cartridge)]
    for name, data in left_out:
        hits += [(name, *run) for run in runs_in(windows, data)]
    shown = {}
    for name, place, where, size in hits:
        shown.setdefault((place, size), []).append(f"{name} at {where:X}")
    for (place, size), wheres in sorted(shown.items()):
        owner = next((label for at, label in reversed(names) if at <= place), "?")
        print(f"  {place:06X}, {size} bytes ({owner}): {skeleton[place:place + min(size, 24)].hex(' ')} also in {', '.join(wheres[:3])}" + (f" and {len(wheres) - 3} more" if len(wheres) > 3 else ""))
    print(f"runs in the cartridge or in the data left out: {len(shown)}")
    whole = assemble.zlib.decompress(program[len(assemble.MAGIC):])
    text = whole[:4 + int.from_bytes(whole[:4], "little")]
    listed = {bytes(source[at:at + RUN]) for source in (text, program) for at in range(len(source) - RUN + 1)}
    other = sum(1 for data in (cartridge, *(data for _, data in left_out)) for at in range(len(data) - RUN + 1)
                if data[at:at + RUN] in listed and len(set(data[at:at + RUN])) >= KINDS)
    print(f"the same in program.dat's list and in the file as it is, compressed: {other}")
    sys.exit(1 if wrong else 0)


if __name__ == "__main__":
    main()
