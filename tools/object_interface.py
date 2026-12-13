"""What the object engine's routines (tools/object_routines.py's table) need from the port's layer (plan stage 5):
the runtime's names they use (ngp_*, tl_lifted_*, data*, call_code, ...), spa's RAM they name (by variable, with its
range) and the console's addresses they read or write through the bus (ngp_read*/ngp_write* of a constant, or of a register by its name), each
with how many routines use it.

    py tools/object_interface.py --routines build/objects/routines.md -o build/objects/interface.md [--threads 16]
"""
import argparse
import re
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import object_routines                     # noqa: E402  (the decompiled functions' places)

SPA = object_routines.SPA
DECOMPILED = object_routines.DECOMPILED
RUNTIME = re.compile(r"\b(ngp_\w+|tl_\w+|data(?:8|16|32)|data_at|ram_at|call_code|DATA\d+S?|RAM\d+S?|TABLE\d+|"
                     r"AS\d+|AT\d+|LINKED|PAGE_ADD|IN_PAGE|memory_sp|sr_rest|f_alt_rest)\b")
BUS = re.compile(r"\bngp_(read|write)(8|16|32)\(\s*(0x[0-9A-Fa-f]+|[A-Za-z_]\w*)")
IDENT = re.compile(r"\b([A-Za-z_]\w*)\b")


def scan(job):
    """one routine's body: the runtime names, the RAM variables and the bus addresses it uses"""
    body, addresses, constants = job
    runtime = set(RUNTIME.findall(body))
    variables = {i for i in IDENT.findall(body) if i in addresses}
    bus = set()
    for kind, _, value in BUS.findall(body):
        if value.startswith("0x"):
            bus.add((kind, int(value, 16)))
        elif value in constants:                   # a register by its name (VDPPlane1_PosX)
            bus.add((kind, constants[value]))
    return runtime, variables, bus


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--routines", required=True)
    parser.add_argument("-o", "--out", required=True)
    parser.add_argument("--threads", type=int, default=16)
    args = parser.parse_args()
    began = time.time()

    names = [line.split("|")[2].strip() for line in Path(args.routines).read_text(encoding="utf-8").splitlines()
             if line.startswith("| ") and not line.startswith("| file")]
    code = object_routines.functions()
    header = (DECOMPILED / "program.h").read_text(encoding="utf-8")
    addresses = {m.group(1): int(m.group(2), 16)
                 for m in re.finditer(r"#define (\w+)_ADDRESS 0x([0-9A-Fa-f]+)u", header)}
    ram = {name: a for name, a in addresses.items() if 0x4000 <= a < 0x8000}
    constants = {m.group(1): int(m.group(2), 16)
                 for m in re.finditer(r"#define (\w+) 0x([0-9A-Fa-f]+)u\s*$", header, re.M)}
    sources = {}
    jobs = []
    for name in names:
        if name not in code:
            continue
        file, first, last, _ = code[name]
        if file not in sources:
            sources[file] = (DECOMPILED / file).read_text(encoding="utf-8", errors="replace").splitlines()
        jobs.append(("\n".join(sources[file][first - 1:last]), ram, constants))
    with ThreadPoolExecutor(max_workers=max(1, args.threads)) as pool:
        results = list(pool.map(scan, jobs))            # in the routines' order
    print(f"{len(jobs)} routines scanned: {time.time() - began:.1f} s", flush=True)

    runtime, variables, bus = Counter(), Counter(), Counter()
    for used, named, touched in results:
        runtime.update(used)
        variables.update(named)
        bus.update(touched)
    lines = ["# What the object engine needs from the port's layer (tools/object_interface.py)", "",
             f"Over {len(jobs)} routines; each count is how many routines use it.", "",
             "## The runtime's names", ""]
    lines += [f"- {name}: {n}" for name, n in sorted(runtime.items(), key=lambda x: (-x[1], x[0]))]
    lines += ["", "## spa's RAM by variable (address order)", ""]
    lines += [f"- {ram[name]:04X} {name}: {n}" for name, n in sorted(variables.items(), key=lambda x: (ram[x[0]], x[0]))]
    lines += ["", "## The bus at a constant address (address order)", ""]
    lines += [f"- {address:06X} {kind}: {n}" for (kind, address), n in sorted(bus.items(), key=lambda x: (x[0][1], x[0][0]))]
    Path(args.out).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{args.out}: {len(runtime)} runtime names, {len(variables)} RAM variables, {len(bus)} bus addresses")


if __name__ == "__main__":
    main()
