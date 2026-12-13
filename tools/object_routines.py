"""The object engine's whole scope: every spa routine the act's objects reach (plan stage 5).

The roots are the States the records after LoadObjects' run in the 12 objects_ recordings (spa's dumps, one a step:
build/ref/dumps/objects_*), and the first state and generic program (InitCode, MainCode) of every type in
ObjectPtrList. From them the calls are followed through spa-decomp's decompiled C (build/decompiled/*.c: a function
is a line "type Name(...)" at the margin up to the "}" there, a call any known function's name followed by "(").

Writes a table: each routine reached, its spa file and lines, how many steps of the recordings ran it as a State
(by act), and whether it is a root or only called. The recordings are walked in threads (one each), their counts
added in the recordings' order.

    py tools/object_routines.py -o build/objects/routines.md [--threads 12]
"""
import argparse
import os
import re
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
SPA = Path("D:/vs-cheviman/spa-decomp")
DECOMPILED = Path(os.environ.get("SPA_DECOMPILED", SPA / "build/decompiled"))  # another generation of spa's C, to measure it
ROM_BASE = 0x200000
OBJECT_PTR_LIST, TYPES = 0x39F580, 0x7F         # the table's longs (type 1 first) up to LvlObjList's 39F77C
GENERIC_OBJ_PRGS = 0x39F560
ROOT, LOADER, DUMP_BASE = 0x401A, 0x39F092, 0x4000
FUNCTION = re.compile(r"^[A-Za-z_][\w \*]*?\b(\w+)\(([^;]*)\)\s*$")
CALL = re.compile(r"\b(\w+)\s*\(")


def symbols():
    names = {}
    for line in (SPA / "symbols.txt").read_text(encoding="utf-8").splitlines():
        part = line.split()
        if len(part) >= 3 and part[1] == "func":
            try:
                names[int(part[0], 16)] = part[2]
            except ValueError:
                pass
    return names


def functions():
    """each decompiled function: name -> (file, first line, last line, the names it calls)"""
    found = {}
    for path in sorted(DECOMPILED.glob("*.c")):
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        start = name = None
        for number, line in enumerate(lines, 1):
            match = FUNCTION.match(line)
            if match and start is None:
                name, start = match.group(1), number
            elif line == "}" and start is not None:
                body = "\n".join(lines[start:number])
                found[name] = (path.name, start, number, set(CALL.findall(body)))
                start = None
    return found


def walk_recording(folder):
    """the States run after LoadObjects' record in a recording's dumps: Counter(address)"""
    counts = Counter()
    for path in sorted(folder.glob("*_main_ram.bin")):
        ram = path.read_bytes()
        word = lambda a: int.from_bytes(ram[a - DUMP_BASE:a - DUMP_BASE + 2], "little")
        record, after_loader = word(ROOT + 6), False
        for _ in range(64):
            if record == ROOT or not (0x4000 <= record < 0x7000):
                break
            state = int.from_bytes(ram[record - DUMP_BASE:record - DUMP_BASE + 4], "little") & 0xFFFFFF
            if after_loader:
                counts[state] += 1
            after_loader |= state == LOADER
            record = word(record + 6)
    return counts


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("-o", "--out", required=True)
    parser.add_argument("--threads", type=int, default=12)
    args = parser.parse_args()
    began = time.time()
    names, code = symbols(), functions()
    print(f"symbols and {len(code)} decompiled functions: {time.time() - began:.1f} s", flush=True)

    folders = sorted((HERE / "build/ref/dumps").glob("objects_*"))
    with ThreadPoolExecutor(max_workers=max(1, args.threads)) as pool:
        walked = list(pool.map(walk_recording, folders))        # in the recordings' order
    print(f"{len(folders)} recordings walked: {time.time() - began:.1f} s", flush=True)

    by_act, total = {}, Counter()
    for folder, counts in zip(folders, walked):
        by_act[folder.name[len("objects_"):]] = counts
        total.update(counts)

    rom = (SPA / "rom/sonic.ngc").read_bytes()
    rom32 = lambda a: int.from_bytes(rom[a - ROM_BASE:a - ROM_BASE + 4], "little")
    roots = {names.get(a, f"{a:06X}") for a in total}
    for n in range(TYPES):
        definition = rom32(OBJECT_PTR_LIST + n * 4)
        if not ROM_BASE <= definition < ROM_BASE + len(rom):
            continue
        first = rom32(definition) & 0xFFFFFF
        if first:
            roots.add(names.get(first, f"{first:06X}"))
        program = GENERIC_OBJ_PRGS + rom[definition + 0xC - ROM_BASE] * 8
        for part in (program, program + 4):
            address = rom32(part) & 0xFFFFFF
            if address:
                roots.add(names.get(address, f"{address:06X}"))

    reached, queue = set(), sorted(roots)
    while queue:
        name = queue.pop()
        if name in reached:
            continue
        reached.add(name)
        if name in code:
            queue += [c for c in code[name][3] if c in code and c not in reached]

    address_of = {v: k for k, v in names.items()}
    acts = list(by_act)
    rows = []
    for name in sorted(reached, key=lambda n: (code.get(n, ("~",))[0], code.get(n, ("", 0))[1], n)):
        file, first, last = code[name][:3] if name in code else ("(not in the C)", 0, 0)
        address = address_of.get(name)
        runs = [by_act[a][address] if address is not None else 0 for a in acts]
        rows.append((file, name, first, last, name in roots, sum(runs), runs))

    lines = ["# The object engine's routines (tools/object_routines.py)", "",
             f"{len(rows)} routines: the States run after LoadObjects in the recordings {', '.join(acts)} and every "
             "type's first state and generic program (roots), and every function they call in spa's decompiled C. "
             "Steps: how many dumps had a record in that State, by act.", "",
             "| file | routine | lines | root | steps | " + " | ".join(acts) + " |",
             "|---|---|---|---|---|" + "---|" * len(acts)]
    for file, name, first, last, root, steps, runs in rows:
        size = f"{first}-{last} ({last - first + 1})" if first else ""
        lines.append(f"| {file} | {name} | {size} | {'yes' if root else ''} | {steps} | "
                     + " | ".join(str(r) if r else "" for r in runs) + " |")
    files = Counter()
    for file, _, first, last, *_ in rows:
        files[file] += last - first + 1 if first else 0
    lines += ["", "By file (lines of C reached):", ""]
    lines += [f"- {file}: {n}" for file, n in files.most_common()]
    Path(args.out).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{args.out}: {len(rows)} routines, {sum(files.values())} lines: {time.time() - began:.1f} s")


if __name__ == "__main__":
    main()
