"""That a round of comments changed only comments: each C file, without them, against another version of it in git; and what has none.

Usage: py tools/check_comments.py [--ref HEAD] [FILE ...]        (src/*.c and src/*.h when there is no FILE)

A file with other code is told, with the first line that differs, and the exit code is 1. Then the functions with no comment before them,
and in each assembly function the longest run of instructions with none (told from --run on).
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
ASM = re.compile(r"(__asm\b)(.*?)(\b__endasm)", re.S)
TOKEN = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)
FUNCTION = re.compile(r"^(?!typedef|struct|union|enum|extern|#|\s)([^\n;={}]*?\b(\w+)\([^;{}]*?\)[^;{}=\n]*)\n\{(.*?)^\}", re.S | re.M)


def bare(text):
    """the code's lines with no comments, each with single spaces"""
    text = ASM.sub(lambda m: m[1] + re.sub(r";[^\n]*", "", m[2]) + m[3], text)
    parts, at = [], 0
    for block in ASM.finditer(text):            # (an assembly block's quotes are no strings)
        parts += [strip(text[at:block.start()]), re.sub(r"/\*.*?\*/", " ", block[0], flags=re.S)]
        at = block.end()
    return [" ".join(line.split()) for line in "".join([*parts, strip(text[at:])]).splitlines() if line.strip()]


def strip(text):
    return TOKEN.sub(lambda m: " " if m[0].startswith("/") else m[0], text)


def lacks(text, run):
    """(the functions with no comment before them, the assembly ones with a run of instructions with none)"""
    alone, dark = [], []
    for found in FUNCTION.finditer(text):
        before = text[:found.start()].rstrip()
        if not before.endswith("*/") and not re.search(r"\*/|//", found[1]):
            alone.append(found[2])
        most = now = 0
        for block in ASM.finditer(found[3]):
            for line in block[2].splitlines():
                if not line.strip():
                    continue
                now = 0 if ";" in line or "/*" in line else now + 1
                most = max(most, now)
        if most >= run:
            dark.append(f"{found[2]} ({most})")
    return alone, dark


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("files", nargs="*", type=Path)
    parser.add_argument("--ref", default="HEAD")
    parser.add_argument("--run", type=int, default=12)
    args = parser.parse_args()
    files = [path.resolve() for path in args.files] or sorted([*(HERE / "src").glob("*.c"), *(HERE / "src").glob("*.h")])
    changed = 0
    for path in files:
        name, text = path.relative_to(HERE).as_posix(), path.read_text(encoding="utf-8")
        old = subprocess.run(["git", "show", f"{args.ref}:{name}"], cwd=HERE, capture_output=True)
        if old.returncode:
            print(f"{name}: not in {args.ref}")
        else:
            was, now = bare(old.stdout.decode("utf-8")), bare(text)
            if was != now:
                changed += 1
                at = next((n for n, (a, b) in enumerate(zip(was, now)) if a != b), min(len(was), len(now)))
                print(f"{name}: OTHER CODE: {was[at:at + 1]} is now {now[at:at + 1]}")
        alone, dark = lacks(text, args.run)
        if alone or dark:
            print(f"{name}: {len(alone)} with no comment: {' '.join(alone)}" + (f"; assembly in the dark: {', '.join(dark)}" if dark else ""))
    print(f"{len(files)} files, {changed} with other code")
    sys.exit(changed > 0)


if __name__ == "__main__":
    main()
