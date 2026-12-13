"""spa-gg: spa's merges into a part of a 32-bit variable, as stores of that part (build.py, after widen_int.py).

spa's C keeps the TLCS-900's registers in 32-bit variables, and writes a byte or a word of one as
    X = (X & ~(uint32_t)(0xFFu)) | R;
SDCC does that on the whole 4 bytes, through IX (a byte put at bits 8-15 is a loop of 8 shifts of 4 bytes: ~860
cycles where a store is 13). On the Z80, little-endian as the PC is, it is a store of that part:
    ((uint8_t *)&(X))[0] = (uint8_t)(R);
Only where it is the same: X a uint32_t variable of the file (or *p, p a uint32_t *), and R's value inside the part
(a cast to the part's type over all of R, a constant, an & with a constant at R's top, or for bits 8-15 a byte
shifted by 8); anything else is left as it is.

    narrow_stores.py HEADER FILE...   (spa_program.h; rewrites the files in place, prints how many of each)
"""
import re
import sys
from collections import Counter
from pathlib import Path

# the mask kept -> (the part: offset, C type, the largest value R may have)
PARTS = {
    "~(uint32_t)(0xFFu)": (0, "uint8_t", 0xFF),
    "0xFFFFFF00u": (0, "uint8_t", 0xFF),
    "~(uint32_t)(0xFFFFu)": (0, "uint16_t", 0xFFFF),
    "0xFFFF0000u": (0, "uint16_t", 0xFFFF),
    "~(uint32_t)(0xFF00u)": (1, "uint8_t", 0xFF),        # R's value shifted 8 (see byte_shifted)
    "0xFFFF00FFu": (1, "uint8_t", 0xFF),
    "~(uint32_t)(0xFF0000u)": (2, "uint8_t", 0xFF),
    "0xFF00FFFFu": (2, "uint8_t", 0xFF),
}
STATEMENT = re.compile(r"(?P<lead>^|[;{}):]|\belse)(?P<space>\s*)(?P<target>\*?[A-Za-z_]\w*) = \((?P=target) & "
                       r"(?P<mask>" + "|".join(re.escape(mask) for mask in PARTS) + r")\) \| ", re.M)
CONSTANT = re.compile(r"(0x[0-9A-Fa-f]+|\d+)[uU]?[lL]*$")
IDENTIFIER = re.compile(r"[A-Za-z_]\w*")


def group_end(text, start):
    """the index after the parenthesis group opening at text[start], or -1"""
    depth = 0
    for index in range(start, len(text)):
        if text[index] == "(":
            depth += 1
        elif text[index] == ")":
            depth -= 1
            if depth == 0:
                return index + 1
        elif text[index] in ";{}":
            return -1
    return -1


def atom_end(text, start):
    """the index after the primary expression at text[start] with its postfix (calls, [ ], . and ->), or -1"""
    if text[start] == "(":
        index = group_end(text, start)
    elif (match := IDENTIFIER.match(text, start)):
        index = match.end()
    elif (match := re.match(r"(0x[0-9A-Fa-f]+|\d+)[uU]?[lL]*", text[start:])):
        return start + match.end()
    else:
        return -1
    while index > 0 and index < len(text):
        if text[index] in "([":
            index = group_end(text, index) if text[index] == "(" else text.find("]", index) + 1
        elif text.startswith("->", index) or (text[index] == "." and IDENTIFIER.match(text, index + 1)):
            index += 2 if text[index] == "-" else 1
            index = IDENTIFIER.match(text, index).end()
        else:
            break
    return index


def top_level(text):
    """text with its parenthesis groups blanked (their operators are not at the top)"""
    out, depth = [], 0
    for char in text:
        if char == "(":
            depth += 1
        out.append(char if depth == 0 else " ")
        if char == ")":
            depth -= 1
    return "".join(out)


def fits(value, limit, kind):
    """the C expression `value` (R, whole) as the part's value, or None when it may not fit in `limit`"""
    value = value.strip()
    if (match := CONSTANT.match(value)):
        number = int(match.group(1), 0)
        return value if number <= limit else None
    if value.startswith("(*(") and group_end(value, 0) == len(value):      # a byte or word of memory
        if value.startswith("(*(uint8_t *)") or (kind == "uint16_t" and value.startswith("(*(uint16_t *)")):
            return value
    wider = {"uint8_t": ("(uint8_t)",), "uint16_t": ("(uint8_t)", "(uint16_t)")}[kind]
    for prefix in wider:
        if value.startswith(prefix):
            rest = value[len(prefix):].lstrip()
            if rest and atom_end(rest, 0) == len(rest):
                return value
    if value.startswith("(") and group_end(value, 0) == len(value):
        inner = value[1:-1]
        top = top_level(inner)
        if not re.search(r"\^|\||&&|\?|,|(?<![=!<>])=(?!=)", top):
            match = re.search(r"&\s*(0x[0-9A-Fa-f]+|\d+)[uU]?[lL]*\s*$", top)
            if match and "&" not in top[:match.start()].replace("&&", "") and int(match.group(1), 0) <= limit:
                return value
    return None


def byte_shifted(value):
    """bits 8-15's merge: R as a byte shifted by 8 (`((uint32_t)(uint8_t)E << 8)`, or a constant with only those
    bits): the byte, or None"""
    value = value.strip()
    if (match := CONSTANT.match(value)):
        number = int(match.group(1), 0)
        return f"0x{number >> 8:X}u" if number & ~0xFF00 == 0 else None
    if value.startswith("(") and group_end(value, 0) == len(value):
        inner = value[1:-1].strip()
        for prefix in ("(uint32_t)(uint8_t)", "(uint16_t)(uint8_t)", "(uint8_t)"):
            if inner.startswith(prefix):
                rest = inner[len(prefix):].lstrip()
                end = atom_end(rest, 0) if rest else -1
                if end > 0 and re.fullmatch(r"\s*<<\s*8\s*", rest[end:]):
                    return f"(uint8_t){rest[:end]}"
    return None


REGISTERS = {"xwa0", "xbc0", "xde0", "xhl0", "xix", "xiy", "xiz"}     # spa_program.h's uint32_t globals
TYPES = r"(?:u?int(?:8|16|32)_t|int|char|short|long|unsigned|void|struct\s+\w+)"
FUNCTION = re.compile(r"^[A-Za-z_][^\n;]*\)[^\n;]*\n\{\n.*?\n\}\n", re.M | re.S)
LIMITS = {"uint8_t": 0xFF, "uint16_t": 0xFFFF}
FIELDS = {}                                     # a struct field's name -> its type, when every struct agrees


def read_fields(header):
    """FIELDS from spa's program header: the fields of uint8_t and uint16_t, a name of one type only"""
    seen = {}
    for match in re.finditer(r"^\s+(\w+)\s+(\w+)(?:\[[^\]]*\])?;", header, re.M):
        seen.setdefault(match.group(2), set()).add(match.group(1))
    FIELDS.update({name: kinds.pop() for name, kinds in seen.items() if len(kinds) == 1})


def declarations(text):
    """{name: {type, ...}} of what `text` declares (parameters, variables; pointers as type*)"""
    kinds = {}
    for match in re.finditer(r"\b(" + TYPES + r")\s*(\*?)\s*([A-Za-z_]\w*)", text):
        kinds.setdefault(match.group(3), set()).add(match.group(1) + match.group(2))
    for match in re.finditer(r"\b(" + TYPES + r")\s+([^;(){}]*);", text):      # a, b = 0, c
        for declarator in match.group(2).split(",")[1:]:
            name = re.match(r"\s*(\*?)\s*([A-Za-z_]\w*)", declarator)
            if name:
                kinds.setdefault(name.group(2), set()).add(match.group(1) + name.group(1))
    return kinds


def type_of(name, local):
    """a name's type in a function: its own declarations', or spa's registers' (None: not one type)"""
    if name in local:
        return next(iter(local[name])) if len(local[name]) == 1 else None
    return "uint32_t" if name in REGISTERS else None


def fits_by_type(value, limit, local):
    """R's value fits in `limit` by its type: an unsigned variable or struct field of 8 or 16 bits"""
    value = value.strip()
    if IDENTIFIER.fullmatch(value):
        kind = type_of(value, local)
    elif atom_end(value, 0) == len(value) and (match := re.search(r"(?:->|\.)(\w+)$", value)):
        kind = FIELDS.get(match.group(1))
    else:
        return False
    return kind in LIMITS and LIMITS[kind] <= limit


def narrow_function(text, counts):
    """one function's merges as stores"""
    local = declarations(text)
    out, position = [], 0
    for match in STATEMENT.finditer(text):
        if match.start() < position:
            continue
        target, mask = match.group("target"), match.group("mask")
        kind_of_target = type_of(target.lstrip("*"), local)
        if kind_of_target != ("uint32_t*" if target.startswith("*") else "uint32_t"):
            counts["not uint32_t"] += 1
            continue
        end = text.find(";", match.end())
        value = text[match.end():end] if end > 0 else "{"
        if "{" in value or "}" in value or value.count("(") != value.count(")") or top_level(value).count(")"):
            continue
        offset, kind, limit = PARTS[mask]
        if offset == 1:
            part = byte_shifted(value)
        elif offset == 2:
            part = None                 # bits 16-23: R shifted by 16, rare; left as it is
        else:
            part = fits(value, limit, kind) or (value.strip() if fits_by_type(value, limit, local) else None)
        if part is None:
            counts["left"] += 1
            continue
        start = match.start("target")
        address = target[1:] if target.startswith("*") else f"&{target}"
        out.append(text[position:start])
        out.append(f"(({kind} *){address})[{offset if kind == 'uint8_t' else 0}] = ({kind})({part})")
        position = end
        counts[f"{kind}@{offset}"] += 1
    out.append(text[position:])
    return "".join(out)


def narrow(text, counts):
    """text with the merges it can prove as stores, function by function"""
    out, position = [], 0
    for match in FUNCTION.finditer(text):
        out.append(text[position:match.start()])
        out.append(narrow_function(match.group(0), counts))
        position = match.end()
    out.append(text[position:])
    return "".join(out)


def main():
    """narrow_stores.py HEADER FILE...: spa's program header (its structs' fields), the files to rewrite"""
    read_fields(Path(sys.argv[1]).read_text(encoding="utf-8"))
    total = Counter()
    for name in sys.argv[2:]:
        path = Path(name)
        text = narrow(path.read_text(encoding="utf-8"), total)
        path.write_text(text, encoding="utf-8", newline="\n")
    print("narrow_stores: " + ", ".join(f"{key} {value}" for key, value in sorted(total.items())), flush=True)


if __name__ == "__main__":
    main()
