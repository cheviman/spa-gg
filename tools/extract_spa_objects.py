"""Extracts the object engine's routines from spa-decomp's decompiled C into files the port can build (plan stage 5).

The routines are every function of spa-decomp's decompiled C (--all), or the names of a tools/object_routines.py
table (the ones the act's objects reach) that it decompiled (build/decompiled/*.c: a function is a line "type Name(...)" at the margin up to the "}" there).
Each is written with the comment block above it and its header line made SDCC's __banked, and program.h is copied
into the same folder with every prototype __banked too, so the port compiles spa's own code. The routines are packed,
in spa's source order, into spa_objects_NN.c files of at most --lines lines of routine text; the files of an earlier
run are deleted first.

    py tools/extract_spa_objects.py (--routines build/objects/routines.md | --all) -o build/objects/c [--lines 850]
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import object_routines                     # noqa: E402  (the decompiled functions' places)

SPA = object_routines.SPA
DECOMPILED = object_routines.DECOMPILED
PROTOTYPE = re.compile(r"^[A-Za-z_][\w \*]*?\b\w+\([^;]*\);\s*$")


def table_names(path):
    """the routine names of a tools/object_routines.py table, without repeats"""
    wanted = [line.split("|")[2].strip() for line in Path(path).read_text(encoding="utf-8").splitlines()
              if line.startswith("| ") and not line.startswith("| file")]
    return list(dict.fromkeys(wanted))


def banked(line):
    """a prototype line with SDCC's __banked before its ';', any other line unchanged"""
    if not PROTOTYPE.match(line):
        return line
    return line.rstrip()[:-2] + ") __banked;"


# program.h's struct of spa's ROM by address: ((const struct X *)data_at(address))
ROM_STRUCT = re.compile(r"\(\(const struct (\w+) \*\)data_at\(address\)\)")


# program.h's tables of spa's ROM by name, over the pointer spa's runtime sets to its copy of the assets' piece
# (ngp_game_load_data, which the port has not): a value, (*(const T *)NAME_data), or an array, ((const T *)NAME_data)
TABLE_VALUE = re.compile(r"^#define (\w+) \(\*\(const (u?int(8|16|32)_t) \*\)\1_data\)$")
TABLE_ARRAY = re.compile(r"^#define (\w+) \(\(const (u?int(8|16|32)_t) \*\)\1_data\)$")
COPY_SIZE = 34                             # layer.c's data_copy: the bytes a copy holds


def named_table(line):
    """a table's macro read by its address instead: a value by data8/16/32, an array as a copy of its first
    COPY_SIZE bytes (layer.c's data_copy; table_indexes checks that no read goes past them); any other line unchanged"""
    if match := TABLE_VALUE.match(line):
        name, kind, bits = match.groups()
        return f"#define {name} (({kind})data{bits}({name}_ADDRESS))"
    if match := TABLE_ARRAY.match(line):
        name, kind, _ = match.groups()
        return f"#define {name} ((const {kind} *)data_copy({name}_ADDRESS, {COPY_SIZE}))"
    return line


def program_header():
    """spa's build/decompiled/program.h with every function prototype __banked, every struct of spa's ROM read by
    address a copy (layer.c's data_copy, the struct's size) and every table by name read by its address
    (named_table): the ROM's bank is in slot 2 only while it is read, the work RAM there the rest of the time, so no
    pointer into the ROM may outlive the read (docs/spa_decomp_notes.md, 8 and 12)"""
    return [named_table(ROM_STRUCT.sub(r"((const struct \1 *)data_copy(address, sizeof(struct \1)))", banked(line)))
            for line in (DECOMPILED / "program.h").read_text(encoding="utf-8", errors="replace").splitlines()]


# a ROM struct's macro (#define NAME(address) ((const struct X *)data_at(address)), or program_header's data_copy
# form of it) and its fields
STRUCT_MACRO = re.compile(r"^#define (\w+)\(address\) \(\(const struct (\w+) \*\)"
                          r"(data_at\(address\)|data_copy\(address, sizeof\(struct \w+\)\))\)$")
FIELD = re.compile(r"^\s+(u?int(8|16|32)_t) (\w+)(\[(0x[0-9A-Fa-f]+|\d+)\])?;")


def struct_sizes(lines):
    """the size of each struct of program.h whose fields are all stdint values or arrays of them, and its fields'
    type and bits (None for an array, which is not read as one value): {struct: (size, {field: (type, bits)})}"""
    structs, name = {}, None
    for line in lines:
        if match := re.match(r"^struct (\w+)$", line):
            name, size, fields = match.group(1), 0, {}
        elif name and line.startswith("};"):
            structs[name] = (size, fields)
            name = None
        elif name and (match := FIELD.match(line)):
            kind, bits, field, _, count = match.groups()
            fields[field] = None if count else (kind, int(bits))
            size += int(bits) // 8 * (int(count, 0) if count else 1)
        elif name and line.strip() not in ("{", ""):
            name = None                                      # a field of another kind: not measured
    return structs


def struct_fields(lines, texts):
    """a field of a ROM struct read by itself: NAME(expr)->Field, Field one value, as data8/16/32 at expr +
    offsetof(struct X, Field), which pages the ROM's bank once, where the macro's copy (layer.c's data_copy) copied
    the whole struct for it (plan stage 5: the copies were 15% of spa's game's time). Any other use (an array field,
    the struct as a whole) keeps the copy, but for a struct larger than the copies (COPY_SIZE: SaveBlock, 3,040
    bytes, spa's save), where it stops (docs/spa_decomp_notes.md, 8). Structs with a field of another kind (a union,
    a struct) are not measured and keep their copies. The texts changed in place; gives the fields so read"""
    structs = struct_sizes(lines)
    macros = {match.group(1): match.group(2) for line in lines if (match := STRUCT_MACRO.match(line))
              and match.group(2) in structs}
    if not macros:
        return 0
    use = re.compile(r"\b(" + "|".join(macros) + r")\(")
    count = 0
    for text in texts:
        for index, line in enumerate(text):
            start = 0
            while match := use.search(line, start):
                depth, at = 1, match.end()
                while depth:                                 # the argument, to its closing parenthesis
                    depth += {"(": 1, ")": -1}.get(line[at], 0)
                    at += 1
                name = macros[match.group(1)]
                field = re.match(r"->(\w+)", line[at:])
                kind_bits = field and structs[name][1].get(field.group(1))
                # the field's address taken (&, or ngp/game.h's AS/AT parts of a variable): it stays the copy's
                if kind_bits and re.search(r"(&|\bA[ST](8|16|32)\()\s*$", line[:match.start()]):
                    kind_bits = None if structs[name][0] <= COPY_SIZE else kind_bits
                if not kind_bits:
                    if structs[name][0] > COPY_SIZE:
                        raise SystemExit(f"{match.group(1)} used other than by a field of its: {line.strip()}")
                    start = match.end()                       # (this use keeps the copy)
                    continue
                kind, bits = kind_bits
                address = line[match.end():at - 1]
                read = f"(({kind})data{bits}(({address}) + offsetof(struct {name}, {field.group(1)})))"
                line = line[:match.start()] + read + line[at + field.end():]
                start = match.start()                         # (a use inside the address is read next)
                count += 1
            text[index] = line
    return count


def table_indexes(header, texts):
    """stops when the C indexes a table read as a copy (named_table) other than by a number inside the copy"""
    sizes = {match.group(1): int(match.group(3)) // 8 for line in header if (match := TABLE_ARRAY.match(line))}
    if not sizes:
        return
    use = re.compile(r"(?<![\w(])(" + "|".join(sizes) + r")\b(\s*\[([^\]]*)\])?")
    wrong = []
    for text in texts:
        for line in text:
            for match in use.finditer(line):
                if line[:match.start()].rstrip().endswith(("TABLE8(", "TABLE16(", "TABLE32(")) \
                        or line.lstrip().startswith(("/*", "*")):
                    continue
                index = match.group(3)
                if index is None or not re.fullmatch(r"\d+u?", index.strip()) \
                        or (int(index.strip().rstrip("u")) + 1) * sizes[match.group(1)] > COPY_SIZE:
                    wrong.append(line.strip())
    if wrong:
        sys.exit("tables read as a copy past its bytes, or not by a number: " + "; ".join(wrong[:5]))


def comment_above(lines, header):
    """the /* ... */ comment block ending on the line just above a routine's header, or []"""
    if header < 1 or not lines[header - 1].rstrip().endswith("*/"):
        return []
    for start in range(header - 1, -1, -1):
        if "/*" in lines[start]:
            return lines[start:header]
    return []


def banked_header(line):
    """a routine's header line (no ';') with ' __banked' right after its last ')'"""
    line = line.rstrip()
    at = line.rfind(")")
    return line if at < 0 else line[:at + 1] + " __banked" + line[at + 1:]


def routine(lines, first, last):
    """one routine: the comment block above it, then its banked header to its closing '}'"""
    return comment_above(lines, first - 1) + [banked_header(lines[first - 1])] + lines[first:last]


def packs_of(chosen, texts, limit, cost):
    """the routines, in order, packed into lists that cost at most `limit` (cost(name, text): its lines, or its
    bytes of Z80 code)"""
    packs, used = [], 0
    for name, text in zip(chosen, texts):
        if packs and used + cost(name, text) > limit:
            packs.append(([], []))
            used = 0
        if not packs:
            packs.append(([], []))
        packs[-1][0].append(name)
        packs[-1][1].append(text)
        used += cost(name, text)
    return packs


def read_sizes(path):
    """tools/build.py's measure of spa's code: each function's bytes of Z80 code ("name bytes" lines)"""
    return {name: int(size) for name, size in
            (line.split() for line in Path(path).read_text(encoding="utf-8").splitlines() if line.strip())}


def write_pack(folder, number, names, texts):
    """one spa_objects_NN.c: what it holds, the port's header, then the routines a blank line apart"""
    lines = [f"/* tools/extract_spa_objects.py: spa's decompiled C (spa-decomp's build/decompiled), "
             f"routines {names[0]} to {names[-1]} */",
             '#include "spa_program.h"', ""]
    for index, text in enumerate(texts):
        if index:
            lines.append("")
        lines += text
    (folder / f"spa_objects_{number:02d}.c").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


CALLS_PER_PIECE = 128
PIECES_PER_FILE = 5                         # a piece's code is 0.3 to 3 KB: 5 to a bank of 16 KB


def table_source():
    """spa's table.c as it comes, but for its table of code by address (ngp_game_code), and the pieces of the switch
    that takes its place: SDCC's function pointers cannot reach a __banked function (the call has to page its bank
    in), and one switch of all 1,672 addresses is more than SDCC can build (and than bank 0 holds). So the entries,
    in address order, are cut into pieces of at most CALLS_PER_PIECE that share the address's high byte, each a
    __banked function with a switch over the low 16 bits, PIECES_PER_FILE to a file (spa_calls_NN.c, a bank each);
    ngp_game_call picks the piece by range. Returns table.c's lines and the pieces' files: [(name, lines)]"""
    lines = (DECOMPILED / "table.c").read_text(encoding="utf-8", errors="replace").splitlines()
    first = lines.index("const ngp_code_entry ngp_game_code[] =")
    last = lines.index("};", first)
    entries = sorted((int(m.group(1), 16), m.group(2)) for m in
                     (re.match(r"\s*\{ 0x([0-9A-Fa-f]+)u, (\w+) \},", line) for line in lines[first + 2:last]))
    pieces = []
    for address, name in entries:
        if not pieces or len(pieces[-1]) == CALLS_PER_PIECE or pieces[-1][0][0] >> 16 != address >> 16:
            pieces.append([])
        pieces[-1].append((address, name))
    statics = {m.group(1) for m in (re.match(r"static void (\w+)\(void\)", line) for line in lines) if m}
    files, dispatch = [], []
    for number, piece in enumerate(pieces, 1):
        function = f"ngp_game_call_{number:02d}"
        if (number - 1) % PIECES_PER_FILE == 0:
            group = pieces[number - 1:number - 1 + PIECES_PER_FILE]
            files.append((f"spa_calls_{len(files) + 1:02d}.c",
                          [f"/* tools/extract_spa_objects.py: spa's code by address {group[0][0][0]:06X} to "
                           f"{group[-1][-1][0]:06X} (table.c's ngp_game_code) */", '#include "spa_program.h"']))
        body = files[-1][1]
        body += ["", f"/* {piece[0][0]:06X} to {piece[-1][0]:06X} */",
                 f"int {function}(uint16_t low) __banked", "{", "\tswitch (low)", "\t{"]
        for address, name in piece:
            body += [f"\tcase 0x{address & 0xFFFF:04X}u:", f"\t\t{name}();", "\t\treturn 1;"]
        body += ["\t}", "\treturn 0;", "}"]
        dispatch += [f"\tif (address >= 0x{piece[0][0]:06X}u && address <= 0x{piece[-1][0]:06X}u)",
                     f"\t\treturn {function}((uint16_t)address);"]
    # table.c's static helpers in its code table (a call with fixed arguments) stay in table.c, in bank 0 where any
    # bank sees them, no longer static, and the pieces declare them
    helpers = sorted({name for piece in pieces for _, name in piece} & statics)
    lines = [f"void {m.group(1)}(void)" if (m := re.match(r"static void (\w+)\(void\)$", line)) and m.group(1) in helpers
             else line for line in lines]
    for name, body in files:
        body[2:2] = [f"void {helper}(void);" for helper in helpers]
    switch = ["/* (tools/extract_spa_objects.py) the code the runtime calls by address: the interrupts' handlers and the",
              "   objects' routines, in the pieces spa_calls_NN.c. 1, or 0 when none is there */"]
    switch += [f"int ngp_game_call_{n:02d}(uint16_t low) __banked;" for n in range(1, len(pieces) + 1)]
    switch += ["", "int ngp_game_call(uint32_t address)", "{"] + dispatch + ["\treturn 0;", "}"]
    count = next(i for i in range(last, len(lines)) if lines[i].startswith("const unsigned ngp_game_code_count"))
    return lines[:first] + switch + lines[count + 1:], files


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--routines", help="a tools/object_routines.py table: only its routines")
    parser.add_argument("--all", action="store_true", help="every function of spa's decompiled C")
    parser.add_argument("--left-out", default="", help="names, a comma apart: functions the port writes in their "
                        "place (their prototypes stay; tools/build.py's SPA_VIDEO)")
    parser.add_argument("--renamed", metavar="PREFIX", help="the --left-out functions kept under PREFIX's name "
                        "(PREFIXName, with its prototype), for the port's to call where it wants spa's")
    parser.add_argument("-o", "--out", required=True)
    parser.add_argument("--lines", type=int, default=1100, help="a file's most lines of routines (no --sizes)")
    parser.add_argument("--sizes", help="each function's bytes of code (tools/build.py's build/spa_code_sizes.txt): "
                        "the files cut by bytes, at most --budget, instead of lines")
    parser.add_argument("--budget", type=int, default=15872, help="a file's most bytes of code with --sizes (a bank "
                        "is 16,384: the rest is the margin for a size that moved since it was measured)")
    args = parser.parse_args()

    code = object_routines.functions()
    if args.all == bool(args.routines):
        parser.error("give --routines or --all")
    # table.c (the registers, the tables of code by address and its static helpers) is built whole, as it comes,
    # with program.h giving it spa_program.h's prototypes
    wanted = [n for n in code if code[n][0] != "table.c"] if args.all else table_names(args.routines)
    left_out = {name for name in args.left_out.split(",") if name}
    if left_out - set(wanted):
        parser.error(f"--left-out: not spa's functions: {sorted(left_out - set(wanted))}")
    if not args.renamed:
        wanted = [name for name in wanted if name not in left_out]
    missing = [name for name in wanted if name not in code]
    chosen = sorted((name for name in wanted if name in code), key=lambda name: code[name][:2])

    sources, texts, renamed = {}, [], []
    for name in chosen:
        file, first, last, _ = code[name]
        if file not in sources:
            sources[file] = (DECOMPILED / file).read_text(
                encoding="utf-8", errors="replace").splitlines()
        texts.append(routine(sources[file], first, last))
        if args.renamed and name in left_out:       # its definition's line: "type Name(...)"
            text = texts[-1]
            line = len(text) - (last - first) - 1         # routine(): the comment, the header, the body
            text[line] = text[line].replace(f" {name}(", f" {args.renamed}{name}(", 1)
            renamed.append(text[line].strip() + ";")

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    for old in sorted(out.glob("spa_objects_*.c")):
        old.unlink()
    header = program_header()
    fields = struct_fields(header, texts)
    table_indexes(header, texts)
    if renamed:
        header += ["", f"/* spa's functions the port writes, kept under their names with {args.renamed} "
                   "(extract_spa_objects.py --renamed) */", *renamed]
    (out / "spa_program.h").write_text("\n".join(header) + "\n", encoding="utf-8", newline="\n")
    (out / "program.h").write_text("/* tools/extract_spa_objects.py: spa's program.h, its prototypes __banked */\n"
                                   '#include "spa_program.h"\n', encoding="utf-8", newline="\n")

    for old in sorted(out.glob("spa_calls_*.c")):
        old.unlink()
    if args.all:
        table, calls = table_source()
        (out / "spa_table.c").write_text("\n".join(table) + "\n", encoding="utf-8", newline="\n")
        for name, body in calls:
            (out / name).write_text("\n".join(body) + "\n", encoding="utf-8", newline="\n")
        print(f"table.c, and its code by address in {len(calls)} files")
    if args.sizes:
        # a function not measured yet (new in the C) costs its lines at the measured functions' bytes a line
        sizes = read_sizes(args.sizes)
        measured = [(sizes[name], len(text)) for name, text in zip(chosen, texts) if name in sizes]
        per_line = sum(size for size, _ in measured) / max(1, sum(lines for _, lines in measured))
        packs = packs_of(chosen, texts, args.budget,
                         lambda name, text: sizes[name] if name in sizes else int(len(text) * per_line) + 1)
    else:
        packs = packs_of(chosen, texts, args.lines, lambda name, text: len(text))
    for number, (names, pack) in enumerate(packs, 1):
        write_pack(out, number, names, pack)
    print(f"{out}: {len(chosen)} routines in {len(packs)} files, {len(missing)} names not in the C, "
          f"{fields} fields of ROM structs read by themselves")


if __name__ == "__main__":
    main()
