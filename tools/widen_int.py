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
An operand already 32 bits wide costs nothing cast. The text is not moved: the casts go inside the lines, so SDCC's
messages keep the lines of the preprocessed file. Not changed: a variable, a field or a parameter declared int or
unsigned (16 bits on SDCC; spa's C uses the stdint types), and the compound assignments (+= ...: their result is
the variable's width either way).

    py tools/widen_int.py --out DIR [--threads N] FILE.c ... -- SDCC_FLAGS ...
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


def casts(unit, name):
    """the operands to cast in the file `name`: [(start, end, type)], in the order of the walk"""
    found = []
    stack = [unit.cursor]
    while stack:
        cursor = stack.pop()
        children = list(cursor.get_children())
        stack.extend(reversed(children))
        if cursor.kind not in (ci.CursorKind.BINARY_OPERATOR, ci.CursorKind.UNARY_OPERATOR):
            continue
        if not cursor.location.file or cursor.location.file.name != name:
            continue
        operator = operator_of(cursor, children)
        if cursor.kind == ci.CursorKind.BINARY_OPERATOR and len(children) == 2:
            if operator in ARITHMETIC and kind_of(cursor) in NARROW:
                targets = [(child, NARROW[kind_of(cursor)]) for child in children]
            elif operator in SHIFTS and kind_of(cursor) in NARROW:
                targets = [(children[0], NARROW[kind_of(cursor)])]
            elif operator in COMPARISONS and kind_of(children[0]) in NARROW and kind_of(children[0]) == kind_of(children[1]):
                targets = [(child, NARROW[kind_of(child)]) for child in children]
            else:
                continue
        elif cursor.kind == ci.CursorKind.UNARY_OPERATOR and len(children) == 1:
            if operator in ("-", "~") and kind_of(cursor) in NARROW:
                targets = [(children[0], NARROW[kind_of(cursor)])]
            else:
                continue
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


def widen(path, flags, out):
    """one file: preprocessed, read, cast and written to out/<name>.c; (name, operations cast)"""
    text = preprocess(path, flags)
    source = out / f"{path.stem}.i"
    source.write_text(text, encoding="utf-8", newline="\n")
    unit = ci.Index.create().parse(str(source), args=CLANG_ARGS)
    errors = [str(d) for d in unit.diagnostics if d.severity >= ci.Diagnostic.Error]
    if errors:
        raise SystemExit(f"{path}: clang cannot read it:\n  " + "\n  ".join(errors[:20]))
    found = casts(unit, str(source))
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
    parser.add_argument("files", nargs="+")
    args = parser.parse_args(arguments)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    started = time.time()
    paths = [Path(file) for file in args.files]
    with concurrent.futures.ThreadPoolExecutor(args.threads) as pool:
        results = list(pool.map(lambda path: widen(path, flags, out), paths))
    for name, count in results:
        print(f"  {name}: {count} operations made 32 bits")
    print(f"widen_int: {len(results)} files, {sum(count for _, count in results):,} operations, "
          f"{time.time() - started:.1f} s", flush=True)


if __name__ == "__main__":
    main()
