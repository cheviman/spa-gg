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
PROTOTYPE = re.compile(r"^[A-Za-z_][\w \*]*?\b\w+\([^;]*\);\s*(/\*.*\*/\s*)?$")


def table_names(path):
    """the routine names of a tools/object_routines.py table, without repeats"""
    wanted = [line.split("|")[2].strip() for line in Path(path).read_text(encoding="utf-8").splitlines()
              if line.startswith("| ") and not line.startswith("| file")]
    return list(dict.fromkeys(wanted))


def banked(line):
    """a prototype line with SDCC's __banked before its ';', any other line unchanged"""
    if not PROTOTYPE.match(line) or line.startswith(("typedef", "return")):
        return line
    at = line.index(");", line.index("("))           # (a comment may follow it)
    return line[:at] + ") __banked;" + line[at + 2:]


# program.h's struct of spa's ROM by address: ((const struct X *)ref_at(address)) (ref.h's ref_at is data_at here: the
# port builds spa's C without NGP_REF_PORT, its references the Pocket's addresses)
ROM_STRUCT = re.compile(r"\(\(const struct (\w+) \*\)(?:data_at|ref_at)\(address\)\)")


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
                          r"(data_at\(address\)|ref_at\(address\)|data_copy\(address, sizeof\(struct \w+\)\))\)$")
FIELD = re.compile(r"^\s+(u?int(8|16|32)_t) (\w+)(\[(0x[0-9A-Fa-f]+|\d+)\])?;")


# a field's C type and its bytes, as program.h's structs have them (RomRef and RoutineRef 32 bits, ObjRef 16)
FIELD_TYPES = {"uint8_t": 1, "int8_t": 1, "uint16_t": 2, "int16_t": 2, "uint32_t": 4, "int32_t": 4, "RomRef": 4,
               "RoutineRef": 4, "ObjRef": 2}
FIELD = re.compile(r"^\s+(\w+) (\w+)(\[(0x[0-9A-Fa-f]+|\d+)\])?;")


def struct_body(lines, at, base, union):
    """the members from lines[at] (after a '{') to its '};': ({field: (type, bits, offset) or None for an array},
    size, the line after), or None where a member is of another kind"""
    fields, size = {}, 0
    while True:
        line = lines[at].strip()
        if line in ("};", "}"):
            return fields, size, at + 1
        offset = base if union else base + size
        if line in ("union", "struct"):
            inner = struct_body(lines, at + 2, offset, line == "union")
            if inner is None:
                return None
            members, bytes_, at = inner
            fields.update(members)
        elif (match := FIELD.match(lines[at])) and match.group(1) in FIELD_TYPES:
            kind, field, _, count = match.groups()
            bytes_ = FIELD_TYPES[kind] * (int(count, 0) if count else 1)
            fields[field] = None if count else (kind, FIELD_TYPES[kind] * 8, offset)
            at += 1
        elif line in ("{", ""):
            at += 1
            continue
        else:
            return None
        size = max(size, bytes_) if union else size + bytes_
        # (a union's members start at its own place: 'offset' is the same for each)


def struct_sizes(lines):
    """the size of each struct of program.h whose members are stdint values (or RomRef, ObjRef), arrays of them and
    unions and structs of them, and its fields' type, bits and offset (None for an array, which is not read as one
    value): {struct: (size, {field: (type, bits, offset)})}"""
    structs = {}
    for at, line in enumerate(lines):
        if (match := re.match(r"^struct (\w+)$", line)) and at + 1 < len(lines) and lines[at + 1] == "{":
            body = struct_body(lines, at + 2, 0, False)
            if body is not None:
                structs[match.group(1)] = (body[1], body[0])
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
                kind, bits, offset = kind_bits
                address = line[match.end():at - 1]
                read = f"(({kind})data{bits}(({address}) + 0x{offset:X}u))"
                line = line[:match.start()] + read + line[at + field.end():]
                start = match.start()                         # (a use inside the address is read next)
                count += 1
            text[index] = line
    return count


def struct_returns(texts):
    """in a function that hands back a struct, return CALL(...); as a block that keeps the call's struct in a local
    and returns that: SDCC 4.5 fails inside (z80/gen.c line 5106, a SIGSEGV) on a struct-returning function's return
    of a call's struct. The texts changed in place; gives the count"""
    count = 0
    for text in texts:
        header = next((line for line in text if re.match(r"^struct \w+ \w+\(", line)), None)
        if header is None:
            continue
        kind = re.match(r"^struct (\w+) ", header).group(1)
        for index, line in enumerate(text):
            match = re.match(r"^(\s*)return (\w+\(.*\));$", line)
            if match:
                text[index] = f"{match.group(1)}{{ struct {kind} returned = {match.group(2)}; return returned; }}"
                count += 1
    return count


def out_pointers(header, texts, names=None):
    """a struct a function hands back, as a pointer it is given instead: SDCC 4.5 reads a __banked function's hidden
    pointer to its result 3 bytes off (at IX+4, where ___sdcc_bcall_ehl left the bank and its own return; the
    arguments it reads at IX+7 on), so the result goes to a stray address and the caller's struct keeps what was
    there (CheckPauseBtn's "paused" every frame). struct K f(PARAMS) becomes void f(struct K *result_out, PARAMS);
    its return X; *result_out = X; return;, x = f(ARGS); f(&x, ARGS);, and struct_returns' block
    { struct K returned = f(ARGS); return returned; } f(result_out, ARGS); return;. The header and the texts
    changed in place (the header when names, the functions so changed, is not given); gives the count of calls and
    those names"""
    if names is not None:
        header = []
    names = {} if names is None else names
    for index, line in enumerate(header):
        match = re.match(r"^struct (\w+) (\w+)\((.*)\) __banked;$", line)
        if match:
            kind, name, params = match.groups()
            names[name] = kind
            header[index] = f"void {name}(struct {kind} *result_out{'' if params == 'void' else ', ' + params}) __banked;"
    alternatives = "|".join(sorted(names, key=len, reverse=True))
    assign = re.compile(rf"^(\s*)([\w.\->\[\]]+) = ({alternatives})\((.*)\);$")
    returned = re.compile(rf"^(\s*)\{{ struct \w+ returned = ({alternatives})\((.*)\); return returned; \}}$")
    count = 0
    for text in texts:
        definition = next((i for i, line in enumerate(text) if re.match(r"^struct \w+ \w+\(.*\)( __banked)?$", line)),
                          None)
        if definition is not None:
            match = re.match(r"^struct (\w+) (\w+)\((.*)\)( __banked)?$", text[definition])
            kind, name, params, banked_ = match.groups()
            if name in names:
                text[definition] = (f"void {name}(struct {kind} *result_out{'' if params == 'void' else ', ' + params})"
                                    f"{banked_ or ''}")
            else:
                definition = None
        for index, line in enumerate(text):
            if (match := returned.match(line)):
                arguments = match.group(3)
                text[index] = (f"{match.group(1)}{{ {match.group(2)}(result_out{', ' + arguments if arguments else ''});"
                               " return; }")
                count += 1
                continue
            if (match := assign.match(line)):
                arguments = match.group(4)
                line = (f"{match.group(1)}{match.group(3)}(&{match.group(2)}"
                        f"{', ' + arguments if arguments else ''});")
                text[index] = line
                count += 1
            if definition is not None and index > definition:
                text[index] = re.sub(r"\breturn ([^;]+);", r"{ *result_out = \1; return; }", text[index])
    return count, names


def held_struct_pointers(lines, texts):
    """a pointer to a ROM struct a routine keeps in a variable (const struct X *v = 0; v = MACRO(expr); v->Field):
    the copy MACRO makes (layer.c's data_copy) is one of a few buffers in turn, and a later copy would take its place
    while the variable still points there. Where every assignment of v is such a MACRO and every other use one value
    of a field, v becomes the struct's address and each field a read of its own (data8/16/32 at v + offsetof, as
    struct_fields). The texts changed in place; gives the variables so kept, and those left as copies"""
    structs = struct_sizes(lines)
    macros = {match.group(2): match.group(1) for line in lines if (match := STRUCT_MACRO.match(line))
              and match.group(2) in structs}
    kept, left = 0, []
    for text in texts:
        body = "\n".join(text)
        for declared in re.findall(r"^\tconst struct (\w+) \*(\w+) = 0;$", body, re.M):
            name, variable = declared
            match = re.search(rf"^\tconst struct {name} \*{variable} = 0;$", body, re.M)   # (in the body as it is now)
            if name not in macros:
                continue
            macro, fields = macros[name], structs[name][1]
            uses = list(re.finditer(rf"(?<![\w.>]){variable}\b", body))
            good = True
            for use in uses[1:]:                             # (the first is the declaration)
                after = body[use.end():]
                if re.match(rf"\s*=\s*{macro}\(", after):
                    at = closing(body, use.end() + after.index("(") + 1, "(", ")")
                    good = good and body[at + 1:at + 2] == ";"
                elif (field := re.match(r"->(\w+)", after)) and fields.get(field.group(1)):
                    good = good and not re.search(r"(&|\bA[ST](8|16|32)\()\s*$", body[:use.start()])
                else:
                    good = False
            if not good:
                left.append(f"{variable} ({name})")
                continue

            def rewrite(use):
                after = body[use.end():]
                if (assign := re.match(rf"\s*=\s*{macro}\(", after)):
                    at = closing(body, use.end() + assign.end(), "(", ")")
                    return f"{variable} = ({body[use.end() + assign.end():at]})", at + 1
                field = re.match(r"->(\w+)", after).group(1)
                kind, bits, offset = fields[field]
                return f"(({kind})data{bits}({variable} + 0x{offset:X}u))", \
                    use.end() + 2 + len(field)
            pieces, at = [body[:match.start()], f"\tuint32_t {variable} = 0;"], match.end()
            for use in uses[1:]:
                text_of, end = rewrite(use)
                pieces += [body[at:use.start()], text_of]
                at = end
            body = "".join(pieces) + body[at:]
            kept += 1
        text[:] = body.split("\n")
    return kept, left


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


# ---- spa-decomp's typed C (its rounds 3-5, 15-12-2026): the RAM as C variables, the ROM as C arrays ----

# a value's bytes by its C type (rom_data.h's arrays)
TYPE_BYTES = {"uint8_t": 1, "int8_t": 1, "uint16_t": 2, "int16_t": 2, "uint32_t": 4, "int32_t": 4, "RomRef": 4}


def rom_array_types():
    """{name: C type} of rom_data.h's arrays and of the names over them (#define NAME (&Array[0x..]))"""
    text = (DECOMPILED / "rom_data.h").read_text(encoding="utf-8", errors="replace")
    types = {m.group(2): m.group(1) for m in re.finditer(r"^extern const (\w+) (\w+)\[", text, re.M)}
    for m in re.finditer(r"^#define (\w+) \(&(\w+)\[0x[0-9A-Fa-f]+\]\)$", text, re.M):
        types[m.group(1)] = types[m.group(2)]
    return types


def closing(line, at, opener, closer):
    """the place of the bracket that closes the one before 'at'"""
    depth = 1
    while depth:
        if at >= len(line):
            raise SystemExit(f"no closing {closer}: {line.strip()}")
        depth += {opener: 1, closer: -1}.get(line[at], 0)
        at += 1
    return at - 1


def rom_reads(texts, types):
    """spa's C reads its ROM's arrays as C arrays (NAME[i], rom_data.h's ROM_AT8/16/32(NAME, i)): the port has no such
    array, its ROM being spa's cartridge in the Game Gear's banks at spa's addresses (tools/pack_spa_rom.py), which a
    read pages in slot 2 for the time it takes (layer.c's data8/16/32). Each such read becomes one of those by the
    element's address, NAME_ADDRESS (rom_refs.h: the Pocket's address without NGP_REF_PORT) and the index times the
    element's bytes. The texts changed in place; gives the count"""
    names = sorted(types, key=len, reverse=True)
    use = re.compile(r"\bROM_AT(?:8|16|32)\(\s*(\w+)\s*,|(?<![\w.>])(" + "|".join(names) + r")\s*\[")
    count = 0
    for text in texts:
        for index, line in enumerate(text):
            if line.lstrip().startswith(("/*", "*")):
                continue
            start = 0
            while match := use.search(line, start):
                name = match.group(1) or match.group(2)
                if name not in types or types[name] not in TYPE_BYTES:
                    raise SystemExit(f"{name}: not an array of rom_data.h of stdint values: {line.strip()}")
                end = closing(line, match.end(), "(", ")") if match.group(1) else closing(line, match.end(), "[", "]")
                element = line[match.end():end].strip()
                size = TYPE_BYTES[types[name]]
                scaled = f"(uint32_t)({element})" + (f" * {size}u" if size > 1 else "")
                read = f"(({types[name]})data{size * 8}({name}_ADDRESS + {scaled}))"
                line = line[:match.start()] + read + line[end + 1:]
                start = match.start() + len(f"(({types[name]})data")     # (a read inside the index is next)
                count += 1
            text[index] = line
    return count


def rom_data_header():
    """rom_data.h for the port: what spa's C uses of it but the arrays (rom_reads reads them by address): the counts,
    ROM_REF; a use left of an array's name fails to build"""
    lines = (DECOMPILED / "rom_data.h").read_text(encoding="utf-8", errors="replace").splitlines()
    kept = [line for line in lines if re.match(r"#define \w+_COUNT ", line)]
    # object_def: ObjectPtrList's 4 bytes at the type's index, read where the cartridge has them as spa's program
    # does (past the table's end the cartridge's bytes after it; type 0 FFF8FFE8h, OBJECT_DEF_NONE, which reads 0s
    # through the board, as spa-decomp's ObjectDef_None)
    object_def = ["#define OBJECT_DEF_NONE ROM_REF(ObjectDef_None)",
                  "static inline RomRef object_def(uint8_t type)", "{",
                  "\treturn data32(ObjectPtrList_ADDRESS + (uint16_t)((type - 1u) * 4u));", "}"]
    return ["/* tools/extract_spa_objects.py: spa's rom_data.h for the port: its arrays are read by address (rom_reads) */",
            "#ifndef ROM_DATA_H", "#define ROM_DATA_H", "", "#define ROM_REF(name) name##_ADDRESS", "", *kept, "",
            *object_def, "", "#endif"]


# ram.c's variable definitions at the margin: "type name;" or "type name[N];"
RAM_VARIABLE = re.compile(r"^((?:struct )?\w+) (\w+)(\[\w+\])?;$")
RAM_REGION = re.compile(r"\{0x([0-9A-Fa-f]+)u, 0x[0-9A-Fa-f]+u, \(uint8_t \*\)&?(\w+), \d+u\}")


def ram_source():
    """spa's ram.c for the port: each of its variables at its own Pocket address in spa's work RAM, which is the
    cartridge's RAM at 8000 (layer.c, ngp/game.h's ram_at: 8000 + address - 4000), so that the RAM is spa's byte for
    byte as before the typed C (the records by address, spa_rec's regions, the port's reads of spa's RAM by address,
    the dumps the ROM starts from); its functions __banked. The address is ram_variables.txt's (a variable the
    typed C moved out of the RAM) or the first of the region spa_regions gives it"""
    places = {}
    for line in (DECOMPILED / "ram_variables.txt").read_text(encoding="utf-8").splitlines():
        words = line.split()
        if len(words) >= 4 and words[3] == "moved":
            places[words[1]] = int(words[0], 16)
    lines = (DECOMPILED / "ram.c").read_text(encoding="utf-8", errors="replace").splitlines()
    for match in RAM_REGION.finditer("\n".join(lines)):
        places.setdefault(match.group(2), int(match.group(1), 16))
    out, missing, placed = [], [], {}
    for number, line in enumerate(lines):
        if (match := RAM_VARIABLE.match(line)) and match.group(1) != "return":
            if match.group(2) not in places:
                missing.append(match.group(2))
                out.append(line)
                continue
            place = places[match.group(2)]
            if not 0x4000 <= place < 0x7000:
                raise SystemExit(f"ram.c's {match.group(2)} at {place:04X}: not the work RAM's")
            out.append(f"/* {line} spa_program.h's, at {0x8000 + place - 0x4000:04X} (ram_placed) */")
            placed[match.group(2)] = place
        elif re.match(r"^[A-Za-z_][\w \*]*\b\w+\([^;]*\)\s*$", line) and not line.startswith("static") \
                and number + 1 < len(lines) and lines[number + 1] == "{":
            out.append(banked_header(line))
        else:
            out.append(line)
    if missing:
        raise SystemExit(f"ram.c's variables with no address: {missing}")
    return out, placed


def ram_placed(header, placed):
    """program.h's declarations of ram.c's variables (extern T name; extern T name[N];) as SDCC's absolute ones at
    their place in the cartridge's RAM (static __at, as ngp/game.h's spa_ram: no storage, the address a constant), for
    every file; ram.c's definitions go (ram_source). The header changed in place; gives the count"""
    count = 0
    for index, line in enumerate(header):
        if (match := re.match(r"^extern ((?:struct )?\w+) (\w+)(\[\w+\])?;$", line)) and match.group(2) in placed:
            kind, name, size = match.groups()
            header[index] = f"static __at(0x{0x8000 + placed[name] - 0x4000:04X}) {kind} {name}{size or ''};"
            count += 1
    return count


def struct_members(header):
    """{struct: [member names in order]} of program.h's structs that a function hands back (NAME_Result)"""
    members, name = {}, None
    for line in header:
        if (match := re.match(r"^struct (\w+_Result)$", line)):
            name, members[match.group(1)] = match.group(1), []
        elif name and line.startswith("};"):
            name = None
        elif name and (match := re.match(r"^\t[\w ]+?\b(\w+);$", line)):
            members[name].append(match.group(1))
    return members


def top_level_split(text):
    """the pieces of 'text' between its commas outside brackets"""
    pieces, depth, start = [], 0, 0
    for at, char in enumerate(text):
        depth += {"(": 1, "[": 1, "{": 1, ")": -1, "]": -1, "}": -1}.get(char, 0)
        if char == "," and not depth:
            pieces.append(text[start:at].strip())
            start = at + 1
    return pieces + [text[start:].strip()]


def compound_literals(header, texts):
    """return (struct NAME_Result){a, b, ...}; (a compound literal, which SDCC does not have) as a block that sets
    a local of the struct member by member and returns it. The texts changed in place; gives the count"""
    members = struct_members(header)
    count = 0
    for text in texts:
        for index, line in enumerate(text):
            if not (match := re.match(r"^(\s*)return \(struct (\w+)\)\{", line)):
                continue
            end = closing(line, match.end(), "{", "}")
            if line[end + 1:].strip() != ";":
                raise SystemExit(f"a compound literal not alone in its return: {line.strip()}")
            values = top_level_split(line[match.end():end])
            names = members[match.group(2)]
            if len(values) != len(names):
                raise SystemExit(f"{match.group(2)}: {len(values)} values for {len(names)} members: {line.strip()}")
            sets = " ".join(f"literal.{name} = {value};" for name, value in zip(names, values))
            text[index] = f"{match.group(1)}{{ struct {match.group(2)} literal; {sets} return literal; }}"
            count += 1
    return count


def object_refs_port(header):
    """program.h's obj_from_ref and obj_ref ("a port gives its own of the three functions"): spa's work RAM is at 8000
    (ram_at), so an ObjRef of it is its place there less 4000; a value that is no address of the work RAM has a place
    apart, as in spa's (obj_none, there 64 KB): here one record for 0 and one for any other (the free list's FFFFh),
    which keeps that value for obj_ref"""
    first = header.index("extern uint8_t obj_none[0x10000 + 0x4C];")
    last = next(i for i in range(first, len(header)) if header[i].startswith("static inline uint32_t obj_addr("))
    port = ["/* (tools/extract_spa_objects.py: the port's, object_refs_port) */",
            "extern uint8_t obj_none[2][0x4C];",
            "extern ObjRef obj_none_ref;",
            "static inline struct Object *obj_from_ref(ObjRef ref)",
            "{",
            "\tif ((uint16_t)(ref - 0x4000u) < 0x4000u)",
            "\t\treturn (struct Object *)(uint16_t)(ref + 0x4000u);",
            "\tif (!ref)",
            "\t\treturn (struct Object *)obj_none[0];",
            "\tobj_none_ref = ref;",
            "\treturn (struct Object *)obj_none[1];",
            "}",
            "static inline ObjRef obj_ref(const struct Object *object)",
            "{",
            "\tif ((const uint8_t *)object == obj_none[1])",
            "\t\treturn obj_none_ref;",
            "\tif ((const uint8_t *)object == obj_none[0])",
            "\t\treturn 0u;",
            "\treturn object ? (ObjRef)((uint16_t)object - 0x4000u) : 0u;",
            "}",
            "/* the Pocket's address of an object, where the program takes it as a number */"]
    end = last - 1 if header[last - 1].startswith("/*") else last
    return header[:first] + port + header[end:]


# program.h's routines by number: "\tName_ROUTINE,   /* 2000A0 */" in the enum's order (NO_ROUTINE first, 0)
ROUTINE_ROW = re.compile(r"^\t(\w+)_ROUTINE,\s+/\* ([0-9A-Fa-f]{6}) \*/")


def routine_addresses(header):
    """[(name, address)] of the routines by their numbers, from 1"""
    return [(m.group(1), int(m.group(2), 16)) for line in header if (m := ROUTINE_ROW.match(line))]


def routines_source(routines):
    """spa_routines.c: what table.c's ngp_game_code gave routine_stored and routine_of (table.c's code table is the
    pieces of ngp_game_call here, table_source): the routines' addresses by number, in one bank with the two"""
    lines = ["/* tools/extract_spa_objects.py: the routines' Pocket addresses by number (program.h's enum), "
             "routine_stored and routine_of */", '#include "spa_program.h"', "",
             "static const uint32_t routine_address[ROUTINE_COUNT] =", "{", "\t0x000000u,"]
    lines += [f"\t0x{address:06X}u,    /* {name} */" for name, address in routines]
    # routine_of's search by halves was ~9,400 cycles on the Z80 (11 steps of 32-bit compares across the bank), 5% of
    # the act: the cartridge's routines (200000-3FFFFF) are searched only among those of their 4 KB (the row each
    # starts from), by halves on their low 16 bits (a table of their own, as the Z80 compares 16 bits at a time);
    # the BIOS's (FFxxxx, the rows past the cartridge's: SYSTEM_CALL's) the same way among themselves, the copied
    # code's (below the cartridge: a few rows) one by one
    addresses = [0] + [address for _, address in routines]
    assert addresses == sorted(addresses), "routine_of: the rows are not by address"
    assert all(address >> 16 == 0xFF for address in addresses if address >= 0x400000), "routine_of: rows past the BIOS's page"
    buckets = [next((row for row in range(1, len(addresses)) if addresses[row] >= 0x200000 + bucket * 0x1000),
                    len(addresses)) for bucket in range(0x201)]
    lines += ["};", "", "/* each row's low 16 bits */", "static const uint16_t routine_low[ROUTINE_COUNT] =", "{"]
    lines += ["\t" + " ".join(f"0x{address & 0xFFFF:04X}u," for address in addresses[at:at + 8])
              for at in range(0, len(addresses), 8)]
    lines += ["};", "", "/* the first row of each 4 KB of the cartridge (200000 on), and past the last */",
              "static const uint16_t routine_bucket[0x201] =", "{"]
    lines += ["\t" + " ".join(f"{row}," for row in buckets[at:at + 16]) for at in range(0, len(buckets), 16)]
    lines += ["};", "", "uint32_t routine_stored(unsigned number) __banked", "{",
              "\treturn routine_address[number];", "}", "",
              "/* the rows found last, by a byte of the address: a row is used only if its address is the one asked",
              "   for, so what is there before the first is no matter. On the Game Gear in the cartridge's RAM, at the",
              "   Pocket's 7E00-7FFF (the Z80's RAM past its sound driver, which nothing reaches here: src/spa/flash.c's table)",
              "   (most of the calls are an object's state, the same few each frame) */",
              "#ifdef __SDCC", "static __at(0xBE00u) uint16_t routine_found[0x100];", "#else",
              "static uint16_t routine_found[0x100];", "#endif", "",
              "static unsigned routine_search(uint32_t stored, uint8_t page);", "",
              "/* (the rows are by address, and the top byte of what is kept is not part of it) */",
              "unsigned routine_of(uint32_t stored) __banked", "{",
              "\tconst uint8_t page = (uint8_t)(stored >> 16);",
              "\tconst uint8_t at = (uint8_t)stored ^ (uint8_t)((uint16_t)stored >> 8) ^ page;",
              "\tunsigned row = routine_found[at];", "",
              "\tstored &= 0xFFFFFFu;",
              "\tif (row < ROUTINE_COUNT && routine_address[row] == stored)", "\t\treturn row;",
              "\trow = routine_search(stored, page);",
              "\tif (row != NO_ROUTINE)", "\t\troutine_found[at] = row;", "\treturn row;", "}", "",
              "static unsigned routine_search(uint32_t stored, uint8_t page)", "{",
              "\tuint16_t first, past, middle, key = (uint16_t)stored;", "",
              "\tif ((uint8_t)(page - 0x20u) < 0x20u)", "\t{",
              "\t\tmiddle = (uint16_t)((uint16_t)(uint8_t)(page - 0x20u) << 4) | (uint16_t)(key >> 12);",
              "\t\tfirst = routine_bucket[middle];", "\t\tpast = routine_bucket[(uint16_t)(middle + 1u)];", "\t}",
              "\telse if (page == 0xFFu)          /* the BIOS's, the rows past the cartridge's */", "\t{",
              "\t\tfirst = routine_bucket[0x200];", "\t\tpast = ROUTINE_COUNT;", "\t}",
              "\telse                             /* the copied code's, the rows before (or none) */", "\t{",
              "\t\tfor (first = 1; first < routine_bucket[0]; first++)",
              "\t\t\tif (routine_address[first] == stored)", "\t\t\t\treturn first;",
              "\t\treturn NO_ROUTINE;", "\t}",
              "\tmiddle = past;", "\twhile (first < middle)", "\t{",
              "\t\tconst uint16_t at = (uint16_t)((uint16_t)(first + middle) >> 1);",
              "\t\tif (routine_low[at] < key)", "\t\t\tfirst = (uint16_t)(at + 1u);", "\t\telse",
              "\t\t\tmiddle = at;", "\t}",
              "\treturn first < past && routine_low[first] == key ? first : NO_ROUTINE;", "}"]
    return lines


def routine_constants(routines):
    """ROUTINE(name) as its address, a constant (spa's is routine_stored(number), a call): the lines that put it so,
    for the end of spa_program.h"""
    return ["/* (tools/extract_spa_objects.py) ROUTINE(name): the routine's Pocket address, a constant */",
            "#undef ROUTINE", "#define ROUTINE(name) ((uint32_t)name##_RADDR)",
            *[f"#define {name}_RADDR 0x{address:06X}u" for name, address in routines]]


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
    # (a row of NULL: a number whose routine the runtime does not call by address, the BIOS's vectors' jumps)
    entries = sorted((int(m.group(1), 16), m.group(2)) for m in
                     (re.match(r"\s*\{ 0x([0-9A-Fa-f]+)u, (\w+) \},", line) for line in lines[first + 2:last])
                     if m and m.group(2) != "NULL")
    pieces = []
    for address, name in entries:
        if not pieces or len(pieces[-1]) == CALLS_PER_PIECE or pieces[-1][0][0] >> 16 != address >> 16:
            pieces.append([])
        pieces[-1].append((address, name))
    statics = {m.group(1) for m in (re.match(r"static void (\w+)\(void\)", line) for line in lines) if m}
    files, dispatch, file_of = [], [], {}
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
            if name in statics:
                file_of[name] = len(files) - 1
        body += ["\t}", "\treturn 0;", "}"]
        dispatch += [f"\tif (address >= 0x{piece[0][0]:06X}u && address <= 0x{piece[-1][0]:06X}u)",
                     f"\t\treturn {function}((uint16_t)address);"]
    # table.c's static helpers in its code table (a call with fixed arguments: 185 of them, ~4.6 KB, more than bank
    # 0 has room for) go, still static, with their comments, to the file of the piece that calls them
    helpers = {}
    for name in sorted(file_of):
        at = lines.index(f"static void {name}(void)")
        start = at
        if lines[at - 1].endswith("*/"):
            start = next(i for i in range(at - 1, -1, -1) if lines[i].startswith("/*"))
        end = lines.index("}", at)
        helpers[name] = [""] + lines[start:end + 1]
        lines[start:end + 1] = []
    for number, (name, body) in enumerate(files):
        body[2:2] = [line for helper in sorted(helpers) if file_of[helper] == number for line in helpers[helper]]
    first = lines.index("const ngp_code_entry ngp_game_code[] =")
    last = lines.index("};", first)
    switch = ["/* (tools/extract_spa_objects.py) the code the runtime calls by address: the interrupts' handlers and the",
              "   objects' routines, in the pieces spa_calls_NN.c. 1, or 0 when none is there */"]
    switch += [f"int ngp_game_call_{n:02d}(uint16_t low) __banked;" for n in range(1, len(pieces) + 1)]
    switch += ["", "int ngp_game_call(uint32_t address)", "{"] + dispatch + ["\treturn 0;", "}"]
    count = next(i for i in range(last, len(lines)) if lines[i].startswith("const unsigned ngp_game_code_count"))
    table = lines[:first] + switch + lines[count + 1:]
    # what reads ngp_game_code goes with it: its check against ROUTINE_COUNT, and routine_stored and routine_of
    # (spa_routines.c's); obj_none is the port's (object_refs_port: two records, not 64 KB)
    table = [line for line in table if not line.startswith("_Static_assert(sizeof ngp_game_code")]
    start = table.index("#ifndef NGP_ROUTINE_NUMBERS")
    end = table.index("#endif", start)
    table[start:end + 1] = []
    # the tables the runtime would load from spa's assets by name (game_tables and their *_data pointers): the port
    # reads spa's ROM by address (layer.c's data8/16/32), and bank 0 has no room for their ~900 bytes
    start = table.index("const game_table game_tables[] =")
    if table[start - 1].startswith("/*"):
        start -= 1
    end = next(i for i in range(start, len(table)) if table[i].startswith("const size_t game_table_count"))
    table[start:end + 1] = []
    table = [line for line in table if not re.fullmatch(r"const void \*\w+_data;", line)]
    at = table.index("uint8_t obj_none[0x10000 + 0x4C];")
    table[at:at + 1] = ["uint8_t obj_none[2][0x4C];", "ObjRef obj_none_ref;"]
    return table, files


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--routines", help="a tools/object_routines.py table: only its routines")
    parser.add_argument("--all", action="store_true", help="every function of spa's decompiled C")
    parser.add_argument("--left-out", default="", help="names, a comma apart: functions the port writes in their "
                        "place (their prototypes stay; tools/build.py's SPA_VIDEO)")
    parser.add_argument("--renamed", metavar="PREFIX", help="the --left-out functions of --kept are kept under "
                        "PREFIX's name (PREFIXName, with its prototype), for the port's to call where it wants spa's")
    parser.add_argument("--kept", default="", help="those, a comma apart (the others are not in the C at all)")
    parser.add_argument("-o", "--out", required=True)
    parser.add_argument("--lines", type=int, default=1100, help="a file's most lines of routines (no --sizes)")
    parser.add_argument("--alone", default="", help="functions each in a file of its own, the first ones")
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
    # (ram.c is built whole too, spa_ram.c; ram_image.c is spa-decomp's check's, not the game's)
    whole = ("table.c", "ram.c", "ram_image.c")
    wanted = [n for n in code if code[n][0] not in whole] if args.all else table_names(args.routines)
    left_out = {name for name in args.left_out.split(",") if name}
    if left_out - set(wanted):
        parser.error(f"--left-out: not spa's functions: {sorted(left_out - set(wanted))}")
    kept = {name for name in args.kept.split(",") if name} if args.renamed else set()
    wanted = [name for name in wanted if name not in left_out or name in kept]
    missing = [name for name in wanted if name not in code]
    chosen = sorted((name for name in wanted if name in code), key=lambda name: code[name][:2])

    sources, texts, renamed = {}, [], []
    for name in chosen:
        file, first, last, _ = code[name]
        if file not in sources:
            sources[file] = (DECOMPILED / file).read_text(
                encoding="utf-8", errors="replace").splitlines()
        texts.append(routine(sources[file], first, last))
        if name in left_out:                        # (one of --kept) its definition's line: "type Name(...)"
            text = texts[-1]
            line = len(text) - (last - first) - 1         # routine(): the comment, the header, the body
            text[line] = text[line].replace(f" {name}(", f" {args.renamed}{name}(", 1)
            renamed.append(text[line].strip() + ";")

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    for old in sorted(out.glob("spa_objects_*.c")):
        old.unlink()
    header = object_refs_port(program_header())
    routines = routine_addresses(header)
    # the records of ram.c are declared before their structs are (an array of an incomplete type, which MSVC takes
    # and clang and SDCC do not): they go to the end, with ROUTINE's constants
    ram, placed = ram_source()
    # ram.c's spa_rec looks an address up in its regions of C storage (~1,200 cycles, a quarter of the act's): here
    # every region is at its Pocket address (ram_placed), so the record is the RAM's byte, ram_at
    start = ram.index("void *spa_rec(uint32_t address) __banked")
    ram[start:ram.index("}", start) + 1] = ["/* (spa_rec: spa_program.h's macro, ram_at) */"]
    at = header.index("void *spa_rec(uint32_t address) __banked;")
    header[at] = "#define spa_rec(address) ((void *)ram_at(address))   /* the port's: its regions are at their addresses */"
    # and spa_rec_addr, the other way (a banked call of ~740 cycles, 5,000 a second of the act): every region is in
    # the work RAM (4000-6FFF), so a record's address is its GG address less 4000h, a null pointer 0 (no argument of
    # rec_addr has a side effect, so the macro may name it twice)
    start = ram.index("uint32_t spa_rec_addr(const void *record) __banked")
    ram[start:ram.index("}", start) + 1] = ["/* (spa_rec_addr: spa_program.h's macro) */"]
    at = header.index("uint32_t spa_rec_addr(const void *record) __banked;")
    header[at] = ("#define spa_rec_addr(record) ((record) ? (uint32_t)(uint16_t)((uint16_t)(const void *)(record) - 0x4000u)"
                  " : 0u)   /* the port's */")
    records =[line for line in header if re.match(r"^extern struct \w+ \w+\[\w+\];$", line)]
    header = [line for line in header if line not in records]
    guard_end = len(header) - 1 - header[::-1].index("#endif")
    header[guard_end:guard_end] = records + [""] + routine_constants(routines) + [""]
    variables = ram_placed(header, placed)
    literals = compound_literals(header, texts) + struct_returns(texts)
    outs, out_names = out_pointers(header, texts)
    held, copies = held_struct_pointers(header, texts)
    fields = struct_fields(header, texts)
    table_indexes(header, texts)
    if copies:
        print(f"ROM structs kept by pointer as copies (layer.c's data_copy): {', '.join(copies)}")
    types = rom_array_types()
    reads = rom_reads(texts, types)
    if renamed:
        header += ["", f"/* spa's functions the port writes, kept under their names with {args.renamed} "
                   "(extract_spa_objects.py --renamed) */", *renamed]
    (out / "spa_program.h").write_text("\n".join(header) + "\n", encoding="utf-8", newline="\n")
    if (DECOMPILED / "enums.h").exists():       # (spa-decomp's names of numbers, since 12-2026)
        (out / "enums.h").write_bytes((DECOMPILED / "enums.h").read_bytes())
    (out / "program.h").write_text("/* tools/extract_spa_objects.py: spa's program.h, its prototypes __banked */\n"
                                   '#include "spa_program.h"\n', encoding="utf-8", newline="\n")
    # program.h's headers: ref.h's prototypes __banked (ram.c's functions), rom_refs.h as it comes, rom_data.h the
    # port's; ram.c and the routines by number
    write = lambda name, lines: (out / name).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    # (a reference read by data8/16/32: the cartridge in the fixed code's assembly, not a bank call to ram.c)
    write("ref.h", [re.sub(r"^(#define ref_read(8|16|32)\(ref\)) spa_read\2\(ref\)$", r"\1 data\2(ref)", banked(line))
                    for line in (DECOMPILED / "ref.h").read_text(encoding="utf-8").splitlines()])
    write("rom_refs.h", (DECOMPILED / "rom_refs.h").read_text(encoding="utf-8").splitlines())
    write("rom_data.h", rom_data_header())
    reads += rom_reads([ram], types)
    literals += compound_literals(header, [ram])
    outs += out_pointers(header, [ram], out_names)[0]
    write("spa_ram.c", ram)
    write("spa_routines.c", routines_source(routines))

    for old in sorted(out.glob("spa_calls_*.c")):
        old.unlink()
    if args.all:
        table, calls = table_source()
        reads += rom_reads([table], types)
        literals += compound_literals(header, [table])
        outs += out_pointers(header, [table], out_names)[0]
        for _, body in calls:
            outs += out_pointers(header, [body], out_names)[0]
        (out / "spa_table.c").write_text("\n".join(table) + "\n", encoding="utf-8", newline="\n")
        for name, body in calls:
            (out / name).write_text("\n".join(body) + "\n", encoding="utf-8", newline="\n")
        print(f"table.c, and its code by address in {len(calls)} files")
    alone = [name for name in args.alone.split(",") if name in chosen]
    first = [([name], [texts[chosen.index(name)]]) for name in alone]
    texts = [text for name, text in zip(chosen, texts) if name not in alone]
    chosen = [name for name in chosen if name not in alone]
    if args.sizes:
        # a function not measured yet (new in the C) costs its lines at the measured functions' bytes a line
        sizes = read_sizes(args.sizes)
        measured = [(sizes[name], len(text)) for name, text in zip(chosen, texts) if name in sizes]
        per_line = sum(size for size, _ in measured) / max(1, sum(lines for _, lines in measured))
        packs = packs_of(chosen, texts, args.budget,
                         lambda name, text: sizes[name] if name in sizes else int(len(text) * per_line) + 1)
    else:
        packs = packs_of(chosen, texts, args.lines, lambda name, text: len(text))
    packs = first + list(packs)
    for number, (names, pack) in enumerate(packs, 1):
        write_pack(out, number, names, pack)
    print(f"{out}: {len(chosen) + len(alone)} routines in {len(packs)} files, {len(missing)} names not in the C, "
          f"{fields} fields of ROM structs read by themselves ({held} pointers kept as addresses), {reads} reads of "
          f"ROM arrays by address, {variables} RAM variables at their places, {literals} compound literals as blocks, "
          f"{outs} calls of {len(out_names)} struct-returning functions with a pointer to the result")


if __name__ == "__main__":
    main()
