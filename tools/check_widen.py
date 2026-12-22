"""tools/widen_int.py checked: expressions of C made at random, their values worked out here as on the PC (a 32-bit int)
against the ones the Z80 gives, from SDCC's code of the copy widen_int.py writes, run in the emulator (tools/ggrun.mjs).

    py -u tools/check_widen.py [--roms N] [--seed S] [--tool FILE]      N ROMs of EXPRESSIONS expressions, INPUTS inputs each
"""
import argparse, concurrent.futures, os, random, re, subprocess, sys, time
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
SDCC = Path("D:/vs-cheviman/tools/sdcc/bin")
OUT = HERE / "build" / "check_widen"
EXPRESSIONS, INPUTS = 140, 12
VARIABLES = {"a8": (8, 0), "b8": (8, 0), "i8": (8, 1), "a16": (16, 0), "b16": (16, 0), "i16": (16, 1), "j16": (16, 1), "a32": (32, 0)}
CTYPES = {name: f"{'' if signed else 'u'}int{bits}_t" for name, (bits, signed) in VARIABLES.items()}
CRT = """	.module crt
	.globl _main
	.area _HEADER (ABS)
	.org 0
	di
	ld sp, #0xDFF0
	call _main
1$:	jr 1$
	.org 0x38
	reti
	.org 0x66
	retn
	.area _CODE
	.area _HOME
	.area _INITIALIZER
	.area _GSINIT
	.area _GSFINAL
	.area _DATA
"""


def wrap(value, unsigned):
    value &= 0xFFFFFFFF
    return value if unsigned or value < 0x80000000 else value - 0x100000000


def make(rng, depth):
    """an expression with a variable in it, or a constant alone (SDCC 4.5 stops inside itself on some sums of constants)"""
    while True:
        made = make_any(rng, depth)
        if made[0].replace("x", "0").rstrip("u").isalnum() or re.search(r"\b[abij]\d", made[0]):
            return made


def make_any(rng, depth):
    """an expression: (its C, whether its type on the PC is unsigned, a function of the inputs giving its value there)"""
    pick = rng.random()
    if depth == 0 or pick < 0.12:
        if rng.random() < 0.6:
            name = rng.choice([n for n in VARIABLES if n != "a32"] * 3 + ["a32"])
            return name, VARIABLES[name] == (32, 0), lambda v: v[name]
        value = rng.choice([0, 1, 2, 3, 4, 5, 7, 8, 0x0F, 0x10, 0x1F, 0x7F, 0x80, 0xFF, 0x100, 0x3FF, 0x7FFF, 0x8000, 0xFF00,
                            0xFFFF, 0x10000, rng.randrange(256), rng.randrange(65536)])
        unsigned = rng.random() < 0.6
        text = (hex(value) if rng.random() < 0.5 else str(value)) + ("u" if unsigned else "")
        return text, unsigned, lambda v: value
    if pick < 0.20:
        text, unsigned, value = with_variable(rng, depth - 1)
        operator = rng.choice("-~!")
        if operator == "!":
            return f"(!{text})", False, lambda v: int(value(v) == 0)
        return f"({operator}{text})" if text[0] != "-" else f"({operator}({text}))", unsigned, \
            lambda v: wrap(-value(v) if operator == "-" else ~value(v), unsigned)
    if pick < 0.30:
        text, _, value = with_variable(rng, depth - 1)
        bits, signed = rng.choice([(8, 0), (8, 1), (16, 0), (16, 1), (32, 0)])

        def cast(v):
            result = value(v) & ((1 << bits) - 1)
            return result - (1 << bits) if signed and result >> (bits - 1) else result
        return f"(({'' if signed else 'u'}int{bits}_t){text if text[0] == '(' or text.isalnum() else f'({text})'})", bits == 32, cast
    if pick < 0.36:
        (c, _, cv), (a, au, av), (b, bu, bv) = (make(rng, depth - 1) for _ in range(3))
        return f"({c} ? {a} : {b})", au or bu, lambda v: wrap(av(v) if cv(v) else bv(v), au or bu)
    if pick < 0.50:
        text, unsigned, value = with_variable(rng, depth - 1)
        count, left = rng.randrange(16), rng.random() < 0.5
        return f"({text} {'<<' if left else '>>'} {count}{rng.choice(['', 'u'])})", unsigned, \
            lambda v: wrap(value(v) << count if left else value(v) >> count, unsigned)
    a, au, av = with_variable(rng, depth - 1)
    if pick < 0.56:
        divisor, bu, operator = rng.choice([2, 3, 6, 10, 16, 60, 100, 1000]), rng.random() < 0.5, rng.choice("/%")

        def divide(v):
            x = wrap(av(v), au or bu)
            quotient = abs(x) // divisor * (-1 if x < 0 else 1)
            return quotient if operator == "/" else x - quotient * divisor
        return f"({a} {operator} {divisor}{'u' if bu else ''})", au or bu, divide
    b, bu, bv = make(rng, depth - 1)
    unsigned = au or bu
    operator = rng.choice(["+", "-", "*", "&", "&", "|", "^", "==", "!=", "<", ">", "<=", ">=", "&&", "||"])
    if operator in ("&&", "||"):
        return f"({a} {operator} {b})", False, \
            (lambda v: int(bool(av(v)) and bool(bv(v)))) if operator == "&&" else (lambda v: int(bool(av(v)) or bool(bv(v))))
    act = {"+": lambda x, y: x + y, "-": lambda x, y: x - y, "*": lambda x, y: x * y, "&": lambda x, y: x & y,
           "|": lambda x, y: x | y, "^": lambda x, y: x ^ y, "==": lambda x, y: int(x == y), "!=": lambda x, y: int(x != y),
           "<": lambda x, y: int(x < y), ">": lambda x, y: int(x > y), "<=": lambda x, y: int(x <= y),
           ">=": lambda x, y: int(x >= y)}[operator]
    compares = operator[0] in "=!<>"
    return f"({a} {operator} {b})", unsigned and not compares, \
        lambda v: wrap(act(wrap(av(v), unsigned), wrap(bv(v), unsigned)), unsigned and not compares)


def with_variable(rng, depth):
    while True:
        made = make(rng, depth)
        if re.search(r"\b[abij]\d", made[0]):
            return made


def one_rom(seed, tool):
    rng = random.Random(seed)
    folder = OUT / f"{Path(tool).stem}_{seed}"
    folder.mkdir(parents=True, exist_ok=True)
    inputs = []
    for _ in range(INPUTS):
        row = {}
        for name, (bits, signed) in VARIABLES.items():
            value = rng.choice([0, 1, (1 << bits) - 1, 1 << (bits - 1), (1 << (bits - 1)) - 1, rng.randrange(16)]
                               + [rng.randrange(1 << bits)] * 6)
            row[name] = value - (1 << bits) if signed and value >> (bits - 1) else value
        inputs.append(row)
    tests = []
    while len(tests) < EXPRESSIONS:
        text, _, value = make(rng, rng.choice([1, 2, 2, 3]))
        kind = rng.choice(["uint32_t", "uint32_t", "uint8_t", "uint16_t", "test"])
        if text.lstrip("(").rstrip(")").isalnum():
            continue
        if kind == "test":
            tests.append((f"if ({text}) r = 1ul; else r = 2ul;", lambda v, f=value: 1 if f(v) else 2, text))
        else:
            mask = (1 << int(kind[4:-2])) - 1
            tests.append((f"{{ {kind} t = {text}; r = t; }}", lambda v, f=value, m=mask: f(v) & m, f"({kind}) {text}"))
    def write(tests):
        lines = ["#include <stdint.h>"] + [f"static volatile {kind} {name};" for name, kind in CTYPES.items()]
        lines += ["static uint32_t r;", "volatile uint8_t done;", f"uint32_t results[{EXPRESSIONS * INPUTS}];"]
        lines += [f"static const {kind} in_{name}[] = {{ {', '.join(str(row[name]) + ('ul' if name == 'a32' else '') for row in inputs)} }};"
                  for name, kind in CTYPES.items()]
        lines += [f"static void t{number}(void) {{ {body} }}" if body else f"static void t{number}(void) {{ }}" for number, (body, _, _) in enumerate(tests)]
        lines += ["int main(void) {", "uint8_t n; uint32_t *to = results; done = 0;", f"for (n = 0; n != {INPUTS}; n++) {{"]
        lines += [f"{name} = in_{name}[n];" for name in VARIABLES]
        lines += [f"t{number}(); *to++ = r;" for number in range(EXPRESSIONS)] + ["}", "done = 1;", "return 0;", "}"]
        (folder / "t.c").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    (folder / "crt.s").write_text(CRT, encoding="utf-8", newline="\n")
    environment = dict(os.environ, PATH=str(SDCC) + os.pathsep + os.environ["PATH"])

    def run(*command):
        result = subprocess.run([str(part) for part in command], env=environment, capture_output=True, text=True, cwd=folder)
        if result.returncode:
            raise SystemExit(f"{seed}: {command[0]}\n{(result.stdout + result.stderr)[-1500:]}")
        return result.stdout

    def compiles(some):
        write([test if number in some else (None, None, "") for number, test in enumerate(tests)])
        run(sys.executable, tool, "--out", folder / "w", "--threads", 1, "--low", folder / "t.c", "--")
        return not subprocess.run([str(SDCC / "sdcc"), "-c", "-mz80", "--std-sdcc11", "-o", "try.rel", "w/t.c"], env=environment,
                                  capture_output=True, cwd=folder).returncode

    def taken(some):                            # (those SDCC stops on left out, by halves)
        if compiles(some):
            return some
        return set() if len(some) == 1 else taken(set(sorted(some)[::2])) | taken(set(sorted(some)[1::2]))
    good = taken(set(range(EXPRESSIONS)))
    if len(good) != EXPRESSIONS and not compiles(good):
        raise SystemExit(f"{seed}: SDCC stops on the expressions together")
    run(SDCC / "sdasz80", "-o", "crt.rel", "crt.s")
    # (SDCC's product of two signed 16 bits is wrong in its library: the port's in its place)
    run(SDCC / "sdcc", "-c", "-mz80", "--std-sdcc11", "-o", "fix.rel", HERE / "src" / "sdcc_fix.c")
    run(SDCC / "sdcc", "-mz80", "--no-std-crt0", "--code-loc", "0x100", "--data-loc", "0xC000", "-o", "t.ihx", "crt.rel", "try.rel",
        "fix.rel")
    data = bytearray(0x10000)
    for line in (folder / "t.ihx").read_text().splitlines():
        size, at, kind = int(line[1:3], 16), int(line[3:7], 16), int(line[7:9], 16)
        if kind == 0:
            data[at:at + size] = bytes.fromhex(line[9:9 + 2 * size])
    if any(data[0xC000:]):
        raise SystemExit(f"{seed}: over 48 KB")
    (folder / "t.gg").write_bytes(data)
    symbols = dict((m[2], int(m[1], 16)) for m in re.finditer(r"^\s+([0-9A-F]{8})\s+_(\w+)", (folder / "t.map").read_text(), re.M))
    run("node", HERE / "tools" / "ggrun.mjs", folder / "t.gg", "--frames", 600, "--stop-when", f"{symbols['done']:X}", "--ram",
        folder / "ram.bin")
    ram = (folder / "ram.bin").read_bytes()
    if ram[symbols["done"] - 0xC000] != 1:
        raise SystemExit(f"{seed}: the ROM did not finish")
    base, wrong = symbols["results"] - 0xC000, []
    widened = (folder / "w" / "t.c").read_text().splitlines()
    for number, (_, value, text) in enumerate(tests):
        if number not in good:
            continue
        for index, row in enumerate(inputs):
            at = base + 4 * (index * EXPRESSIONS + number)
            got, wanted = int.from_bytes(ram[at:at + 4], "little"), value(row) & 0xFFFFFFFF
            if got != wanted:
                copy = next(line for line in widened if line.startswith(f"static void t{number}("))
                wrong.append((seed, number, text, copy, {k: v for k, v in row.items() if k in text}, wanted, got))
                break
    return wrong, len(good)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--roms", type=int, default=16)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--tool", default=str(HERE / "tools" / "widen_int.py"))
    args = parser.parse_args()
    started = time.time()
    with concurrent.futures.ThreadPoolExecutor(16) as pool:
        roms = list(pool.map(lambda seed: one_rom(seed, args.tool), range(args.seed, args.seed + args.roms)))
    found = [wrong for rom, _ in roms for wrong in rom]
    for seed, number, text, copy, row, wanted, got in found[:12]:
        print(f"seed {seed} t{number}: {text}\n    {copy}\n    {row}: the PC {wanted:X}, the Z80 {got:X}")
    print(f"{sum(count for _, count in roms):,} expressions, {INPUTS} inputs each: {len(found)} differ; {time.time() - started:.1f} s")
    return bool(found)


if __name__ == "__main__":
    sys.exit(main())
