"""spa's runtime and decompiled sound driver for the Game Gear's test ROM (plan stage 5), as they come but for the
few changes a machine with banked code and paged RAM needs; each one is listed in CHANGES and below.

From spa-decomp's tools/console/ngp/runtime (RUNTIME_FILES: the console's time, the TMP95C061, the K2GE's line events,
the BIOS's boot, the frame waits' table, the sound CPU) and build/decompiled_sound (the Z80's driver as C), into OUT:
  include/ngp/*.h, include/sound/support.h   the runtime's headers, every function the files below define __banked
  src/<file>.c                               a file each, in a code bank of its own (tools/build.py); the driver's
                                             sound_00.c cut into SOUND_PIECES files at its functions' boundaries
The layer (src/spa/layer.c, src/spa/test/host.c) takes the place of machine.c and game.c, which are not carried.

    py tools/extract_spa_runtime.py -o build/spa_rt
"""
import argparse
import re
import shutil
from pathlib import Path

SPA = Path("D:/vs-cheviman/spa-decomp")
RUNTIME = SPA / "tools/console/ngp/runtime"
SOUND = SPA / "build/decompiled_sound"
# (not bios.c: the test starts from the hand-over's state, ngpref --handover-state and --handover-run; not frames.c:
# its table of the frame waits is for the PC host's scan)
RUNTIME_FILES = ("console", "tmp95c061", "k2ge", "sound_cpu")
SOUND_PIECES = 2                            # sound_00.c is 24 KB of Z80 code: two banks
SOUND_RAM = "0xB000u"                       # spa's 007000 (the Z80's RAM) in the cartridge's RAM, bank 0 (layer.c)

# a function's declaration or definition at the start of a line: its name before the '(' of its parameters, which may
# close on a later line
HEADER = re.compile(r"^(?!static\b)(?!typedef\b)(?!extern\b)[A-Za-z_][\w \*]*?\b(\w+)\(")


def headers(lines):
    """each function header in the lines: (name, first line, last line, the column after its parameters' ')',
    'definition' or 'prototype'); the parameters may close on a later line, and a comment after them may hold
    parentheses of its own"""
    found = []
    number = 0
    while number < len(lines):
        match = HEADER.match(lines[number])
        if not match:
            number += 1
            continue
        depth, last, close = 0, number, None
        column = match.end() - 1                    # the parameters' '('
        while last < len(lines) and close is None:
            line = lines[last]
            while column < len(line):
                depth += {"(": 1, ")": -1}.get(line[column], 0)
                column += 1
                if depth == 0:
                    close = column
                    break
            else:
                last, column = last + 1, 0
        if close is None:
            break
        tail = lines[last][close:].strip()
        tail = tail[len("__banked"):].strip() if tail.startswith("__banked") else tail     # (one already marked)
        if tail.startswith(";"):
            found.append((match.group(1), number, last, close, "prototype"))
        elif tail == "" and last + 1 < len(lines) and lines[last + 1].startswith("{"):
            found.append((match.group(1), number, last, close, "definition"))
        number = last + 1
    return found


CHANGES = [
    ("console.c", "ngp_k2ge_line_start(", "gg_k2ge_line_start(",
     "the K2GE's 16 KB are the cartridge's RAM bank 1: the layer's wrapper pages it in around the call"),
    ("console.c", '#include "ngp/tmp95c061.h"\n',
     '#include "ngp/tmp95c061.h"\n\n/* spa-gg: ngp_k2ge_line_start with the K2GE\'s bank paged in (src/spa_host.c) */\n'
     "void gg_k2ge_line_start(uint8_t *k2ge, unsigned line, ngp_k2ge_window *window, ngp_k2ge_calls *calls);\n",
     "the wrapper's prototype"),
    ("sound_cpu.c", "\t\treturn ngp_board.sound_ram[address];", f"\t\treturn ((uint8_t *){SOUND_RAM})[address];",
     "the Z80's RAM is spa's 007000 in the cartridge's RAM (SOUND_RAM), not the board's: a read"),
    ("sound_cpu.c", "\t\tngp_board.sound_ram[address] = value;", f"\t\t((uint8_t *){SOUND_RAM})[address] = value;",
     "and a write"),
    ("console.c", "\tif (line >= 1 && line <= NGP_K2GE_HEIGHT)\n",
     "\tif (console.host.pens && line >= 1 && line <= NGP_K2GE_HEIGHT)\n",
     "no picture is drawn (the test compares the RAM): the host gives no pens"),
    ("console.c", "#define FRAME   ((uint64_t)NGP_FRAME_CLOCKS)\n",
     "#define FRAME   ((uint64_t)NGP_LINE_CLOCKS * NGP_LINES)\n",
     "a frame's clocks in 64 bits: machine.h's NGP_FRAME_CLOCKS, 515u * 199u, is 36949 in SDCC's 16-bit unsigned"),
]


def defined(text):
    """the names of the functions a C file defines (not static), in order"""
    return [name for name, _, _, _, kind in headers(text.splitlines()) if kind == "definition"]


def banked(text, names):
    """each definition and prototype of one of `names` with ' __banked' after its parameters"""
    lines = text.splitlines()
    for name, _, last, close, _ in headers(lines):
        if name in names and not lines[last][close:].lstrip().startswith("__banked"):
            lines[last] = lines[last][:close] + " __banked" + lines[last][close:]
    return "\n".join(lines) + "\n"


# a function whose result is wider than 4 bytes: SDCC returns it through a hidden pointer, which a __banked function
# reads 3 bytes off (SDCC 4.5 does not count the banked call's bank byte and second return address for it, as it does
# for the parameters): it stays a plain function of its bank, and NAME_to(&result), __banked, hands its result out
WIDE_RESULT = re.compile(r"^(u?int64_t) (\w+)\(void\)")


def wide_results(sources, names):
    """the functions with a result wider than 4 bytes (WIDE_RESULT) taken out of `names`, each file given a
    wrapper for each of its own: {name: its type}"""
    wide = {}
    for file, text in sources.items():
        lines = text.splitlines()
        own = []
        for name, first, _, _, kind in headers(lines):
            match = WIDE_RESULT.match(lines[first])
            if kind == "definition" and match and name in names:
                own.append((name, match.group(1)))
        for name, kind in own:
            names.discard(name)
            wide[name] = kind
            text += (f"\n/* spa-gg: {name}'s result through a pointer (tools/extract_spa_runtime.py, WIDE_RESULT) */\n"
                     f"void {name}_to({kind} *result) __banked\n{{\n\t*result = {name}();\n}}\n")
        sources[file] = text
    return wide


def wide_prototypes(text, wide):
    """each prototype of a function of `wide` in a header replaced by its wrapper's"""
    out = []
    for line in text.splitlines():
        match = WIDE_RESULT.match(line)
        if match and match.group(2) in wide and line.rstrip().split("/*")[0].rstrip().endswith(";"):
            comment = line[line.index("/*"):] if "/*" in line else ""
            line = (f"void {match.group(2)}_to({match.group(1)} *result) __banked;" + ("   " + comment if comment
                    else "   /* (WIDE_RESULT: its result through a pointer) */"))
        out.append(line)
    return "\n".join(out) + "\n"


def sound_pieces(text, count):
    """sound_00.c cut into `count` texts at function boundaries (a line '}' alone ends one), about equal in lines:
    the first keeps what comes before its first function (the includes), the others include sound.h"""
    lines = text.splitlines()
    ends = [number for number, line in enumerate(lines) if line == "}"]
    pieces, start = [], 0
    for piece in range(1, count):
        target = len(lines) * piece // count
        end = min(ends, key=lambda number: abs(number - target)) + 1
        pieces.append(lines[start:end])
        start = end
    pieces.append(lines[start:])
    head = [line for line in lines[:40] if line.startswith("#include")]
    return ["\n".join(piece) + "\n" if index == 0 else "\n".join(head + [""] + piece) + "\n"
            for index, piece in enumerate(pieces)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("-o", "--out", required=True)
    args = parser.parse_args()
    out = Path(args.out)
    shutil.rmtree(out, ignore_errors=True)
    (out / "include" / "ngp").mkdir(parents=True)
    (out / "include" / "sound").mkdir(parents=True)
    (out / "src").mkdir(parents=True)

    sources = {f"{name}.c": (RUNTIME / "src" / f"{name}.c").read_text(encoding="utf-8") for name in RUNTIME_FILES}
    for name, old, new, why in CHANGES:
        if sources[name].count(old) != 1:
            raise SystemExit(f"{name}: the text to change for '{why}' is not there once")
        sources[name] = sources[name].replace(old, new)
    driver = (SOUND / "sound_00.c").read_text(encoding="utf-8")
    for number, piece in enumerate(sound_pieces(driver, SOUND_PIECES), 1):
        sources[f"sound_{number:02d}.c"] = piece
    sources["sound_registers.c"] = (SOUND / "registers.c").read_text(encoding="utf-8")
    names = {name for text in sources.values() for name in defined(text)}
    wide = wide_results(sources, names)

    for path in sorted((RUNTIME / "include" / "ngp").glob("*.h")):
        (out / "include" / "ngp" / path.name).write_text(wide_prototypes(banked(path.read_text(encoding="utf-8"), names), wide),
                                                        encoding="utf-8", newline="\n")
    support = (RUNTIME / "include" / "sound" / "support.h").read_text(encoding="utf-8")
    support = support.replace("ngp_board.sound_ram[", f"((uint8_t *){SOUND_RAM})[")
    (out / "include" / "sound" / "support.h").write_text(banked(support, names), encoding="utf-8",
                                                         newline="\n")
    for header in ("sound.h", "registers.h"):
        (out / "include" / header).write_text(banked((SOUND / header).read_text(encoding="utf-8"), names),
                                             encoding="utf-8", newline="\n")
    for name, text in sources.items():
        text = banked(text, names)
        plain = [header for header, _, last, close, kind in headers(text.splitlines())
                 if kind == "definition" and header not in wide
                 and not text.splitlines()[last][close:].lstrip().startswith("__banked")]
        if plain:
            raise SystemExit(f"{name}: definitions left without __banked: {plain}")
        (out / "src" / name).write_text(text, encoding="utf-8", newline="\n")
    print(f"{out}: {len(sources)} files, {len(names)} functions __banked, {len(wide)} through a pointer "
          f"({', '.join(sorted(wide))}); changes: "
          + "; ".join(why for _, _, _, why in CHANGES))


if __name__ == "__main__":
    main()
