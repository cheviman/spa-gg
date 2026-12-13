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


def casts(unit, name, low_rule):
    """the operands to cast in the file `name`: [(start, end, type)], in the order of the walk.

    Where only the low 16 bits of an operation's result are kept (it is cast to 8 or 16 bits, or is the operand
    of such an operation), + - * & | ^, unary - and ~, and << by a constant below 16 need only their operands'
    low 16 bits: those operands are cast to uint16_t instead of 32 bits (SDCC's 16-bit work, not 32)"""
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
        if not (binary or unary):
            continue
        if not cursor.location.file or cursor.location.file.name != name:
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
