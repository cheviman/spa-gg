"""spa's C made to mean on SDCC what it means on the PC: every operation done in int on the PC done in 32 bits.

spa's decompiled C and its runtime were written for a 32-bit int (docs/spa_decomp_notes.md 13-15): SDCC's int is
16 bits, so `~0xFF00u` is 0x00FF and not 0xFFFF00FF, and `(uint16_t)period * 0x3E8u` (RefreshZ80Timer) loses its
high word. Each file is preprocessed by SDCC (sdcc -E: its macros and headers in place), then read by libclang as
the PC reads it: SDCC's stdint is short / long / long long for 16 / 32 / 64 bits, the same widths as on a 32-bit
Windows (int 32 bits, long 32), so an operation clang types int or unsigned int is exactly one that is 32 bits on the
PC and 16 on SDCC. Its operands are cast to int32_t or uint32_t (SDCC's long), which does on SDCC what the PC does:
  - + - * / % & | ^ of type int or unsigned int: both operands;
  - << >> of that type: the left operand (the result has its type);
  - < > <= >= == != whose operands are int or unsigned int: both;
  - unary - and ~ of that type: the operand.
Where only the low 16 bits of a result are kept (cast to 8 or 16 bits, written or by an assignment, an argument or
a return), + - * & | ^, unary - and ~ and << by a constant below 16 depend only on their operands' low 16 bits:
there the operands (of 16 or 32 bits) are cast to uint16_t instead, and SDCC works in 16 bits, not 32 (--low:
spa's C; the runtime's code grew with it).
And an operation whose values fit in 16 bits is left to SDCC's int (--low): each expression's range on the PC comes from
its operands' types and the constants (`held`), and where SDCC's int, or its unsigned int, holds the operands and the
result, the 16 bits give what the 32 would (a comparison of a 16-bit variable with 5u, x & 0x80u, x >> 4). It is checked by
tools/check_widen.py, on the Z80.
An operand already 32 bits wide costs nothing cast. The text is not moved: the casts go inside the lines, so SDCC's
messages keep the lines of the preprocessed file. Not changed: a variable, a field or a parameter declared int or
unsigned (16 bits on SDCC; spa's C uses the stdint types), and the compound assignments (+= ...: their result is
the variable's width either way).

    py tools/widen_int.py --out DIR [--threads N] [--low] FILE.c ... -- SDCC_FLAGS ...
writes DIR/<name>.c for each FILE, and a line for each with the operations cast.
"""
import argparse
import concurrent.futures
import os
import subprocess
import sys
import time
from pathlib import Path

import clang.cindex as ci

SDCC = Path("D:/vs-cheviman/tools/sdcc/bin")
CLANG_ARGS = ["-x", "c", "-std=c11", "--target=i686-pc-windows-msvc", "-D__banked=", "-D__naked=",
              "-D__critical=", "-D__z88dk_fastcall=", "-D__preserves_regs(...)=", "-D__at(x)=", "-ferror-limit=0", "-Wno-everything"]
NARROW = {ci.TypeKind.INT: "int32_t", ci.TypeKind.UINT: "uint32_t"}
LONGS = {ci.TypeKind.LONG: "int32_t", ci.TypeKind.ULONG: "uint32_t"}
ARITHMETIC = {"+", "-", "*", "/", "%", "&", "|", "^"}
SHIFTS = {"<<", ">>"}
COMPARISONS = {"<", ">", "<=", ">=", "==", "!="}


def preprocess(path, flags):
    """the file as SDCC compiles it: sdcc -E with the build's flags"""
    environment = dict(os.environ, PATH=str(SDCC) + os.pathsep + os.environ["PATH"])
    result = subprocess.run([str(SDCC / "sdcc"), "-E", "-mz80", "--std-sdcc11", *flags, str(path)],
                            env=environment, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f"{path}: sdcc -E failed\n{result.stderr}")
    return result.stdout


def kind_of(cursor):
    return cursor.type.get_canonical().kind


def operator_of(cursor, children):
    """a binary operator's token: the first after its left operand; a unary one's: its first token if it is
    before the operand (a prefix), else None"""
    tokens = list(cursor.get_tokens())
    if cursor.kind == ci.CursorKind.BINARY_OPERATOR:
        end = children[0].extent.end.offset
        for token in tokens:
            if token.extent.start.offset >= end:
                return token.spelling
        return None
    if tokens and children and tokens[0].extent.start.offset < children[0].extent.start.offset:
        return tokens[0].spelling
    return None


LOW_OPERATORS = {"+", "-", "*", "&", "|", "^"}  # their result's low 16 bits are their operands' low 16 bits'
WIDE = {ci.TypeKind.INT, ci.TypeKind.UINT, ci.TypeKind.LONG, ci.TypeKind.ULONG}
CASTS = (ci.CursorKind.CSTYLE_CAST_EXPR, ci.CursorKind.UNEXPOSED_EXPR)


def cuts_to_16(cursor):
    """a cast (written, or one clang puts in: an assignment's, an argument's, a return's) to 8 or 16 bits: only
    the low 16 bits of what it casts matter (not to bool, which is != 0)"""
    if cursor.kind not in CASTS or kind_of(cursor) == ci.TypeKind.BOOL:
        return False
    canonical = cursor.type.get_canonical()
    return canonical.kind in (ci.TypeKind.CHAR_S, ci.TypeKind.SCHAR, ci.TypeKind.UCHAR, ci.TypeKind.SHORT,
                              ci.TypeKind.USHORT) and canonical.get_size() <= 2


def small_constant(cursor):
    """an integer literal below 16 (a shift's count), through parentheses"""
    while cursor.kind == ci.CursorKind.PAREN_EXPR:
        cursor = next(cursor.get_children())
    if cursor.kind != ci.CursorKind.INTEGER_LITERAL:
        return False
    spelling = "".join(token.spelling for token in cursor.get_tokens()).rstrip("uUlL")
    try:
        return int(spelling, 0) < 16
    except ValueError:
        return False


RANGES = {ci.TypeKind.SCHAR: ("int", -128, 127), ci.TypeKind.UCHAR: ("int", 0, 255),
          ci.TypeKind.SHORT: ("int", -0x8000, 0x7FFF), ci.TypeKind.USHORT: ("unsigned", 0, 0xFFFF)}
INT_RANGE = {"int": (-0x8000, 0x7FFF), "unsigned": (0, 0xFFFF)}


def fits(low, high, name):
    return INT_RANGE[name][0] <= low and high <= INT_RANGE[name][1]


def literal(cursor):
    """an integer literal: (SDCC's int type for it, its value twice), None when SDCC makes it a long"""
    spelling = "".join(token.spelling for token in cursor.get_tokens()).lower()
    digits = spelling.rstrip("ul")
    if "l" in spelling[len(digits):] or (len(digits) > 1 and digits[0] == "0" and digits[1] != "x"):
        return None
    try:
        value = int(digits, 0)
    except ValueError:
        return None
    if spelling.endswith("u"):
        return ("unsigned", value, value) if value <= 0xFFFF else None
    if value <= 0x7FFF:
        return "int", value, value
    return ("unsigned", value, value) if digits.startswith("0x") and value <= 0xFFFF else None


def result_range(operator, a, b):
    """the least and the most of an operation over two ranges, as integers with no width; None when not worked out"""
    (al, ah), (bl, bh) = a, b
    if operator == "+":
        return al + bl, ah + bh
    if operator == "-":
        return al - bh, ah - bl
    if operator == "*":
        products = (al * bl, al * bh, ah * bl, ah * bh)
        return min(products), max(products)
    if operator in ("<<", ">>"):
        if bl != bh or not 0 <= bl < 16 or (operator == "<<" and al < 0):
            return None
        return (al << bl, ah << bl) if operator == "<<" else (al >> bl, ah >> bl)
    if operator == "&" and (al >= 0 or bl >= 0):
        return 0, min(high for low, high in (a, b) if low >= 0)
    if operator in ("&", "|", "^"):
        bits = max(value.bit_length() if value >= 0 else (~value).bit_length() for value in (al, ah, bl, bh))
        return 0 if al >= 0 and bl >= 0 else -(1 << bits), (1 << bits) - 1
    if al < 0:
        return None
    if operator == "/" and bl > 0:
        return al // bh, ah // bl
    if operator == "%" and bl > 0:
        return 0, min(ah, bh - 1)
    return None


C_NAMES = {"int": "int16_t", "unsigned": "uint16_t"}


def in_16(ranges, plain):
    """how an operation whose operands and result have these ranges is done in SDCC's 16 bits: (its type there, the type
    its operands are cast to, None: as they are), None: it is not. plain: its type with the operands as they are, None
    when they have to be cast"""
    if plain and all(fits(*value, plain) for value in ranges):
        return plain, None
    for name in ("int", "unsigned"):
        if all(fits(*value, name) for value in ranges):
            return name, C_NAMES[name]
    return None


def held(cursor):
    """what an expression comes to on SDCC: (its type there: "int" or "unsigned", of 16 bits, "truth" for a comparison's 0
    or 1, "long" for one done in 32; its least and most on the PC; the type its operands are cast to, None: as they
    are). None: its range is not known, or it goes round the PC's 32 bits.
    SDCC 4.5 gets some things wrong as they are written (tools/check_widen.py found them), so those have their operands
    cast: a truth in arithmetic or compared, a signed byte's & | ^ - ~, the product of two bytes, a byte << a constant,
    & | ^ of an int and an unsigned int. And in 32 bits its
    division of a 16-bit value from 8000h on, cast to a long, takes it as a signed one: with the ranges known the
    division is in 16 bits"""
    kind = kind_of(cursor)
    wrapped = cursor.kind in (ci.CursorKind.PAREN_EXPR, ci.CursorKind.UNEXPOSED_EXPR)
    if not wrapped and kind in RANGES:
        return (*RANGES[kind], None)
    children = list(cursor.get_children())
    signed = kind in (ci.TypeKind.INT, ci.TypeKind.LONG)
    if cursor.kind == ci.CursorKind.CSTYLE_CAST_EXPR and kind in LONGS and children:
        inside = held(children[-1])
        return ("long", inside[1], inside[2], None) if inside and (signed or inside[1] >= 0) else None
    if wrapped:
        if len(children) != 1:
            return (*RANGES[kind], None) if kind in RANGES else None
        inside = held(children[0]) if kind in NARROW or kind in RANGES or kind in LONGS else None
        if kind in RANGES:                      # (clang's cast to a narrower type, or a variable read)
            name, low, high = RANGES[kind]
            return (name, inside[1], inside[2], None) if inside and low <= inside[1] and inside[2] <= high \
                and low >= 0 else (name, low, high, None)
        # clang's own promotion: the value as it is, unless a negative one becomes unsigned
        return None if inside is None or (not signed and inside[1] < 0) else inside
    if kind not in NARROW and kind not in LONGS:
        return None
    least, most = (-0x80000000, 0x7FFFFFFF) if signed else (0, 0xFFFFFFFF)
    if cursor.kind == ci.CursorKind.INTEGER_LITERAL:
        found = literal(cursor)
        return (*found, None) if found else None
    if cursor.kind == ci.CursorKind.UNARY_OPERATOR and len(children) == 1:
        operator, inside = operator_of(cursor, children), held(children[0])
        if operator == "!":
            return "truth", 0, 1, None
        if inside is None or operator not in ("-", "~"):
            return None
        low, high = (-inside[2], -inside[1]) if operator == "-" else (-1 - inside[2], -1 - inside[1])
        if low < least:
            return None
        constant = children[0].kind == ci.CursorKind.INTEGER_LITERAL
        done = in_16([inside[1:3], (low, high)], inside[0] if constant else None)
        return (done[0], low, high, done[1]) if done else ("long", low, high, None)
    if cursor.kind == ci.CursorKind.BINARY_OPERATOR and len(children) == 2:
        operator = operator_of(cursor, children)
        if operator in ("&&", "||"):
            return "truth", 0, 1, None
        compares, shift = operator in COMPARISONS, operator in SHIFTS
        if not (compares or shift or operator in ARITHMETIC):
            return None
        a, b = held(children[0]), held(children[1])
        if a is None or b is None:
            return ("long", 0, 1, None) if compares else None
        types = [a[0]] if shift else [a[0], b[0]]
        ranges = [a[1:3]] if shift else [a[1:3], b[1:3]]
        if not compares:
            found = result_range(operator, a[1:3], b[1:3])
            if found is None or not least <= found[0] <= found[1] <= most:
                return None
            ranges.append(found)
        plain = None if "truth" in types or "long" in types or operator == "*" else \
            "unsigned" if "unsigned" in types else "int"
        if operator in ("&", "|", "^") and (types[0] != types[1]
                                            or any(-128 <= low < 0 and high <= 127 for low, high in ranges[:2])):
            plain = None
        if operator == "<<" and plain == "int":
            plain = None
        done = in_16(ranges, plain)
        if compares:
            return ("truth", 0, 1, done[1]) if done else ("long", 0, 1, None)
        return (done[0], *found, done[1]) if done else ("long", *found, None)
    if cursor.kind == ci.CursorKind.CONDITIONAL_OPERATOR and len(children) == 3:
        a, b = held(children[1]), held(children[2])
        if a is None or b is None:
            return None
        types, low, high = (a[0], b[0]), min(a[1], b[1]), max(a[2], b[2])
        plain = None if "truth" in types or "long" in types else "unsigned" if "unsigned" in types else "int"
        done = in_16([(low, high)], plain)
        return (done[0], low, high, done[1]) if done else ("long", low, high, None)
    return None


def casts(unit, name, low_rule):
    """the operands to cast in the file `name`: [(start, end, type)], in the order of the walk.

    Where only the low 16 bits of an operation's result are kept (it is cast to 8 or 16 bits, or is the operand
    of such an operation), + - * & | ^, unary - and ~, and << by a constant below 16 need only their operands'
    low 16 bits: those operands are cast to uint16_t instead of 32 bits (SDCC's 16-bit work, not 32). And where 16
    bits hold every value (`held`), none is"""
    found = []
    stack = [(unit.cursor, False)]
    cuts = cuts_to_16 if low_rule else (lambda cursor: False)
    while stack:
        cursor, low = stack.pop()
        children = list(cursor.get_children())
        operator = (operator_of(cursor, children)
                    if cursor.kind in (ci.CursorKind.BINARY_OPERATOR, ci.CursorKind.UNARY_OPERATOR) else None)
        binary = cursor.kind == ci.CursorKind.BINARY_OPERATOR and len(children) == 2
        unary = cursor.kind == ci.CursorKind.UNARY_OPERATOR and len(children) == 1
        low_here = low and ((binary and (operator in LOW_OPERATORS
                                         or (operator == "<<" and small_constant(children[1]))))
                            or (unary and operator in ("-", "~")))
        if cuts(cursor):
            below = [True] * len(children)
        elif cursor.kind == ci.CursorKind.PAREN_EXPR:
            below = [low] * len(children)
        elif low_here:
            below = [True, False] if operator == "<<" else [True] * len(children)
        else:
            below = [False] * len(children)
        stack.extend(reversed(list(zip(children, below))))
        choice = low_rule and cursor.kind == ci.CursorKind.CONDITIONAL_OPERATOR and len(children) == 3
        if not (binary or unary or choice):
            continue
        if not cursor.location.file or cursor.location.file.name != name:
            continue
        if low_rule and not low_here:
            fit = held(cursor)
            operands = children[1:] if choice else children[:1] if operator in SHIFTS else children
            if fit and fit[0] != "long":
                if fit[3] and (choice or unary or operator in SHIFTS | ARITHMETIC | COMPARISONS):
                    found.extend((child.extent.start.offset, child.extent.end.offset, fit[3]) for child in operands)
                continue
            wide = NARROW.get(kind_of(cursor)) or LONGS.get(kind_of(cursor))
            if kind_of(cursor) in LONGS:        # (an operand left in 16 bits, to the 32 of this one)
                found.extend((child.extent.start.offset, child.extent.end.offset, wide) for child in operands
                             if (inside := held(child)) and inside[0] != "long")
                continue
            if choice:                          # (a value below 0 and an unsigned one of 16 bits: SDCC's unsigned int)
                if kind_of(cursor) in NARROW:
                    found.extend((child.extent.start.offset, child.extent.end.offset, NARROW[kind_of(cursor)])
                                 for child in operands)
                continue
        elif choice:
            continue
        if low_here:
            operands = children[:1] if operator == "<<" else children
            targets = [(child, "uint16_t") for child in operands if kind_of(child) in WIDE]
        elif binary:
            if operator in ARITHMETIC and kind_of(cursor) in NARROW:
                targets = [(child, NARROW[kind_of(cursor)]) for child in children]
            elif operator in SHIFTS and kind_of(cursor) in NARROW:
                targets = [(children[0], NARROW[kind_of(cursor)])]
            elif operator in COMPARISONS and kind_of(children[0]) in NARROW and kind_of(children[0]) == kind_of(children[1]):
                targets = [(child, NARROW[kind_of(child)]) for child in children]
            else:
                continue
        else:
            if operator in ("-", "~") and kind_of(cursor) in NARROW:
                targets = [(children[0], NARROW[kind_of(cursor)])]
            else:
                continue
        for child, target in targets:
            found.append((child.extent.start.offset, child.extent.end.offset, target))
    return found


def widen_text(text, found):
    """the casts written in: `(T)(` before each operand and `)` after it. At one place the closings come first,
    then the openings, an outer operand's (the longer) before an inner one's"""
    edits = []
    for start, end, target in set(found):
        edits.append((start, 1, -(end - start), f"({target})("))
        edits.append((end, 0, end - start, ")"))
    data = text.encode("utf-8")
    out, at = [], 0
    for offset, _, _, insert in sorted(edits):
        out.append(data[at:offset])
        out.append(insert.encode("utf-8"))
        at = offset
    out.append(data[at:])
    return b"".join(out).decode("utf-8")


def widen(path, flags, out, low_rule):
    """one file: preprocessed, read, cast and written to out/<name>.c; (name, operations cast)"""
    text = preprocess(path, flags)
    source = out / f"{path.stem}.i"
    source.write_text(text, encoding="utf-8", newline="\n")
    unit = ci.Index.create().parse(str(source), args=CLANG_ARGS)
    errors = [str(d) for d in unit.diagnostics if d.severity >= ci.Diagnostic.Error]
    if errors:
        raise SystemExit(f"{path}: clang cannot read it:\n  " + "\n  ".join(errors[:20]))
    found = casts(unit, str(source), low_rule)
    (out / f"{path.stem}.c").write_text(widen_text(text, found), encoding="utf-8", newline="\n")
    source.unlink()
    return path.name, len(set(found))


def main():
    arguments = sys.argv[1:]
    flags = arguments[arguments.index("--") + 1:] if "--" in arguments else []
    arguments = arguments[:arguments.index("--")] if "--" in arguments else arguments
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", required=True)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--low", action="store_true", help="the low 16 bits' rule (spa's C; not the runtime)")
    parser.add_argument("files", nargs="+")
    args = parser.parse_args(arguments)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    started = time.time()
    paths = [Path(file) for file in args.files]
    with concurrent.futures.ThreadPoolExecutor(args.threads) as pool:
        results = list(pool.map(lambda path: widen(path, flags, out, args.low), paths))
    for name, count in results:
        print(f"  {name}: {count} operations made 32 bits")
    print(f"widen_int: {len(results)} files, {sum(count for _, count in results):,} operations, "
          f"{time.time() - started:.1f} s", flush=True)


if __name__ == "__main__":
    main()
