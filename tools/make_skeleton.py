"""Writes generator/program.dat: our program as a build left it, without any of the game's data, for the generator that each player runs
with their own cartridge (generator/assemble.py puts the data back, from the converters' output).

Usage: py tools/make_skeleton.py NAME [--out generator/program.dat] [--data]      (NAME: a build of local/bt.sh, nat33)
What it reads of the build: build/game-NAME/gen and rom (the objects' listings and the link's), local/base/NAME/r.gg and bl.log.

What comes out of the ROM, and is listed in program.dat with its place, its generated file and its name there:
  - the banks of data that the converters write (NAME_bankN.c and .bin), whole, and the frames of fills.json;
  - the variables of the other generated .c (acts_data.c, pictures_data.c), in the fixed code;
  - in the constant tables of src/, each value that a generated header gives (CARD_PLACES, a colour, a frame's number): the sources are
    preprocessed with headers whose #defines have only a mark for a body, and the tables' initialisers say which value has a mark.
The numbers that the code itself has from those headers (an address, a count, a bank) stay: the headers' marks in program.dat stop the
generator if the player's are others. With --data it lists all the constant tables of src/, and which are the cartridge's as they are.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "generator"))
import assemble  # noqa: E402

BANK = assemble.BANK
MARK = re.compile(r"MARK__(\d+)__(\w+)")
WORD = re.compile(r"\s+|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])'|[A-Za-z_]\w*|\d[\w.]*|<<|>>|.", re.S)


class Item:
    """a value of a constant table in the ROM"""

    def __init__(self, at, width, text):
        self.at, self.width, self.text = at, width, text


def areas(path):
    """an object's areas and their sizes (not the ones at an address of their own, nor the RAM's)"""
    return {match[1]: int(match[2], 16) for match in re.finditer(r"^A (\S+) size ([0-9A-F]+) flags ([0-9A-F]+)", path.read_text(), re.M)
            if not int(match[3], 16) & 8 and match[1] not in ("_DATA", "_INITIALIZED")}


def link_places(rom_folder):
    """(object, area) -> its address for the linker: the areas start where the map says, each object after the last one of the link"""
    starts = {match[1]: int(match[2], 16) for match in re.finditer(r"^(_\w+) +([0-9A-F]{8}) +[0-9A-F]{8} =.*\(REL", (rom_folder / "spa-gg.map").read_text(errors="replace"), re.M)}
    places, ends = {}, dict(starts)
    for line in (rom_folder / "spa-gg.lk").read_text().splitlines():
        if line.endswith(".rel") and not line.startswith("-"):
            for area, size in areas(Path(line)).items():
                if size:
                    places[Path(line).stem, area] = ends[area]
                    ends[area] += size
    return places


def tables_of(listing, places):
    """the constant variables of an object, out of its listing: name -> its Items, with their places in the ROM"""
    found, area, name, module = {}, None, None, listing.stem
    lines = listing.read_text(encoding="utf-8", errors="replace").splitlines()
    for line in lines:
        text = line[40:].split("\t;")[0].rstrip()
        if match := re.match(r"\s*\.area\s+(\S+)", text):
            area, name = match[1], None
        elif re.match(r"\s*\.org", text):
            area = None
        elif match := re.match(r"(\w+):", text):
            name = match[1]
        elif match := re.match(r"\s*\.(\w+)\s*(.*)", text):
            word, rest = match.groups()
            if name and (module, area) in places and word in ("db", "dw", "ascii", "ds"):
                at = places[module, area] + int(line[4:12], 16)
                at = (at >> 16) * BANK + (at & BANK - 1) if at >> 16 else at
                width = {"db": 1, "dw": 2}.get(word) or (int(rest.lstrip("#")) if word == "ds" else len(re.sub(r"\\.[0-9]*", "x", rest)) - 2)
                parts = rest.split(",") if word in ("db", "dw") else [rest]
                found.setdefault(name, []).extend(Item(at + index * width, width, part) for index, part in enumerate(parts))
        elif re.match(r"\s+\w", text) and not line.strip().startswith(";"):
            found.pop(name, None)               # code: a function's own bytes are not a table
            name = None
    return found


def marked_headers(generated, folder, kept):
    """copies of the generated headers, the body of each #define a mark that says which it is (kept: the ones that an #if reads)"""
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    names = sorted(path.name for path in generated.glob("*.h"))
    for number, name in enumerate(names):
        text = re.sub(r"/\*.*?\*/", " ", (generated / name).read_text(encoding="utf-8"), flags=re.S)
        (folder / name).write_text("\n".join(
            f"#define {match[1]} MARK__{number}__{match[1]}" if (match := re.match(r"\s*#\s*define\s+(\w+)\s+\S", line)) and match[1] not in kept else line
            for line in text.split("\n")) + "\n", encoding="utf-8", newline="\n")
    return names


def initialisers(text):
    """name, or function and name -> the initialisers (words) of the constants of a preprocessed source, in their order"""
    text = re.sub(r"__asm\b(?!__).*?__endasm", " ", re.sub(r"^#[^\n]*", "", text, flags=re.M), flags=re.S)
    words = [word for word in WORD.findall(text) if not word.isspace()]
    found, function, depth, at = {}, "", 0, 0
    while at < len(words):
        start, equals, brackets, braces = at, None, 0, 0
        while at < len(words):                  # a statement, a declaration, or a function's head
            word = words[at]
            if word == "=" and not brackets and not braces and equals is None:
                equals = at
            brackets += (word in "([") - (word in ")]")
            if word == "{" and equals is None and not brackets and not braces and not {"struct", "union", "enum"} & set(words[start:at]) - {None}:
                break
            if word == "{" and equals is None and not braces and ")" in words[start:at]:
                break
            if word == "}" and not braces:
                break
            braces += (word == "{") - (word == "}")
            if word == ";" and not braces and not brackets:
                break
            at += 1
        if at == len(words):
            break
        head = words[start:at]
        if words[at] == "{":
            if not depth and "(" in head:
                function = head[head.index("(") - 1]
            depth += 1
        elif words[at] == "}":
            depth -= 1
        elif equals is not None and "static" in head or not depth and equals is not None:
            for part in split(head):
                if "=" in part:
                    cut = part.index("=")
                    left = part[:cut]
                    if left[-1] == ")":         # a pointer to a function, or a table of them: (*const name[7])(void)
                        left = left[left.index("(") + 1:]
                        left = left[:left.index(")")]
                    while left[-1] == "]":
                        left = left[:len(left) - left[::-1].index("[") - 1]
                    found.setdefault((function if depth else "", left[-1]), []).append(part[cut + 1:])
        at += 1
    return found


def split(words):
    """words cut at the commas that are in no brackets or braces"""
    parts, depth = [[]], 0
    for word in words:
        depth += (word in ("(", "[", "{")) - (word in (")", "]", "}"))
        if word == "," and not depth:
            parts.append([])
        else:
            parts[-1].append(word)
    return parts


def values_of(words):
    """an initialiser's values, with no braces"""
    if words[:1] == ["{"] and words[-1:] == ["}"]:
        return [value for part in split(words[1:-1]) if part for value in values_of(part)]
    return [words] if words else []


def generated_values(module, tables, found, sources):
    """the values of a source's tables that the generated headers give: [first Item, widths, header, the #define's text, table]"""
    entries, left = [], {key: list(value) for key, value in found.items()}
    for name, items in tables.items():
        local = re.fullmatch(r"_(\w+?)_\d+_\d+", name)
        key = next((key for key in left if key[0] and local and local[1] == f"{key[0]}_{key[1]}"), None) if local else ("", name[1:])
        if not left.get(key):
            if name.startswith(("__str_", "___str_")) or name.startswith("__xinit_") and not any(mark_in(words) for words in left.get(("", name[9:]), [])):
                continue
            sys.exit(f"{module}: no initialiser in the source for {name}")
        words = left[key].pop(0)
        if not mark_in(words):
            continue
        values = []                             # each: how many Items it takes, its words
        for value in values_of(words):
            match = MARK.fullmatch(value[0]) if len(value) == 1 else None
            count = 1
            if match:
                source = sources[int(match[1])]
                count = len(assemble.flat(assemble.nested(source.expand([match[2]]))))
            values.append((count, value))
        if sum(count for count, _ in values) != len(items):
            sys.exit(f"{module}: {name} has {len(items)} values, and its initialiser {sum(count for count, _ in values)}")
        at = 0
        for count, value in values:
            if marks := mark_in(value):
                headers = {number for number, _ in marks}
                if len(headers) > 1:
                    sys.exit(f"{module}: {name} has a value of two generated headers")
                entries.append((items[at:at + count], int(headers.pop()), " ".join(MARK.sub(r"\2", word) for word in value), name[1:]))
            at += count
    if unread := [key for key, value in left.items() for words in value if mark_in(words)]:
        sys.exit(f"{module}: these have values of the generated headers and are not in the listing: {unread}")
    return entries


def mark_in(words):
    return [match.groups() for word in words if (match := MARK.fullmatch(word))]


def preprocess(command, marked, generated):
    """a source, preprocessed as the build compiled it but with the marked headers"""
    command = command.split(" ")
    out = command.index("-o")
    command = [str(marked) if Path(word).as_posix().endswith(generated) else word for word in command[:out] + command[out + 2:]]
    for option in ("--codeseg", "--constseg"):
        if option in command:
            del command[command.index(option):command.index(option) + 2]
    command[command.index("-c")] = "-E"
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace",
                            env={**os.environ, "PATH": str(Path(command[0]).parent) + os.pathsep + os.environ["PATH"]})
    if result.returncode:
        sys.exit(f"{command[-1]}: {result.stderr[:500]}")
    return result.stdout


def in_cartridge(items, cartridge):
    """where a table of 8 bytes or more is in the cartridge: as it is, or with its bytes as words or its words as bytes"""
    if any(not re.fullmatch(r"\s*#?(0x[0-9a-fA-F]+|\d+|\d+x[0-9a-fA-F]+)\s*", item.text) for item in items):
        return None
    numbers = [(int(item.text.strip().lstrip("#"), 0), item.width) for item in items]
    if len(numbers) < 8 or len({value for value, _ in numbers}) < (4 if len(numbers) < 12 else 3):
        return None
    forms = {"as it is": b"".join(value.to_bytes(width, "little") for value, width in numbers)}
    signed = [value - (1 << width * 8) if value >> width * 8 - 1 else value for value, width in numbers]
    forms["as words"] = b"".join((value & 0xFFFF).to_bytes(2, "little") for value in signed)
    forms["as words, no sign"] = b"".join(value.to_bytes(2, "little") for value, _ in numbers)
    if all(-128 <= value < 128 for value in signed) or all(value < 256 for value, _ in numbers):
        forms["as bytes"] = bytes(value & 255 for value, _ in numbers)
    for form, data in forms.items():
        if (at := cartridge.find(data)) >= 0:
            return f"{form}, at {at:06X}"
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("name")
    parser.add_argument("--out", type=Path, default=HERE / "generator" / "program.dat")
    parser.add_argument("--data", action="store_true", help="list the constant tables of src/")
    parser.add_argument("--rom", type=Path, default=HERE.parent / "spa-decomp" / "rom" / "sonic.ngc")
    args = parser.parse_args()
    generated, objects = HERE / "build" / f"game-{args.name}" / "gen", HERE / "build" / f"game-{args.name}" / "rom"
    image = (HERE / "local" / "base" / args.name / "r.gg").read_bytes()
    log = (HERE / "local" / "base" / args.name / "bl.log").read_text(encoding="utf-8", errors="replace")
    commands = {}                               # the last compiling of each object: two are compiled twice
    for line in log.splitlines():
        if re.match(r"\S*sdcc(\.exe)? -c ", line):
            commands[Path(line.split(" -o ")[1].split(" ")[0]).stem] = line

    places = link_places(objects)
    linked = {stem for stem, _ in places}
    modules = sorted(stem for stem in linked if stem in commands and not re.fullmatch(r"bank(\d+)", stem))
    ours = [stem for stem in modules if not (generated / f"{stem}.c").exists()]
    kept = set()
    for stem in ours:
        for path in {Path(commands[stem].split(" ")[-1]), *Path(commands[stem].split(" ")[-1]).parent.glob("*.h")}:
            for line in re.findall(r"^\s*#\s*(?:if|elif)\b.*", path.read_text(encoding="utf-8"), re.M):
                kept |= set(re.findall(r"\w+", line))
    marked = HERE / "local" / "gen" / "assemble" / f"marked-{args.name}"
    names = marked_headers(generated, marked, kept)
    sources = [assemble.Source(generated / name, generated) for name in names]
    with concurrent.futures.ThreadPoolExecutor(16) as pool:
        texts = dict(zip(ours, pool.map(lambda stem: preprocess(commands[stem], marked, f"build/game-{args.name}/gen"), ours)))
        listings = dict(zip(modules, pool.map(lambda stem: tables_of(objects / f"{stem}.lst", places), modules)))

    rom, tables, typed = bytearray(image), [], []
    for stem in modules:
        for name, items in listings[stem].items():      # the places are right: the numbers are there
            for item in items:
                if re.fullmatch(r"#0x[0-9a-fA-F]+", item.text) and int.from_bytes(image[item.at:item.at + item.width], "little") != int(item.text[1:], 16):
                    sys.exit(f"{stem}: {name} is not at {item.at:X}")
        if stem not in ours:                    # a generated source's variables
            for name, items in listings[stem].items():
                size = items[-1].at + items[-1].width - items[0].at
                tables.append({"at": items[0].at, "file": f"{stem}.c", "symbol": name[1:], "size": size})
                rom[items[0].at:items[0].at + size] = bytes(size)
            continue
        blanked = set()
        for items, header, text, name in generated_values(stem, listings[stem], initialisers(texts[stem]), sources):
            tables.append({"at": items[0].at, "file": names[header], "value": text, "widths": "".join(str(item.width) for item in items), "in": f"{stem}.c: {name}"})
            for item in items:
                rom[item.at:item.at + item.width] = bytes(item.width)
                blanked.add(item.at)
        typed += [(stem, name, items, len([item for item in items if item.at in blanked])) for name, items in listings[stem].items()]

    banks, taken = {}, set()
    fills = json.loads((generated / "fills.json").read_text())
    for path in sorted(generated.glob("*_bank*")):
        if match := re.fullmatch(r"\w+_bank(\d+)\.(c|bin)", path.name):
            bank = int(match[1])
            size = path.stat().st_size if match[2] == "bin" else assemble.bank_size(path, generated)
            if str(bank) in fills and match[2] == "c":
                size = fills[str(bank)][0] + len(fills[str(bank)][1]) // 2
            banks[path.name] = size
            taken.add(bank)
            rom[bank * BANK:bank * BANK + BANK] = bytes(BANK)
    for bank, (at, frames) in fills.items():        # the frames at the end of the program's own banks
        if int(bank) not in taken:
            at += int(bank) * BANK
            rom[at:at + len(frames) // 2] = bytes(len(frames) // 2)
    rom[assemble.HEADER + 10:assemble.HEADER + 12] = bytes(2)
    pieces = []
    for bank in range(assemble.ROM_SIZE // BANK):
        data = bytes(rom[bank * BANK:bank * BANK + BANK])
        if any(data):
            first = len(data) - len(data.lstrip(b"\0"))
            pieces.append((bank * BANK + first, data.strip(b"\0")))
    notes = {"rom": hashlib.sha256(image).hexdigest(), "headers": {name: assemble.header_mark(generated / name) for name in names},
             "banks": banks, "tables": tables, "pieces": [(at, len(data)) for at, data in pieces]}
    text = json.dumps(notes, separators=(",", ":")).encode()
    raw = len(text).to_bytes(4, "little") + text + b"".join(data for _, data in pieces)
    args.out.parent.mkdir(exist_ok=True)
    args.out.write_bytes(assemble.MAGIC + zlib.compress(raw, 9))
    print(f"{args.out}: {args.out.stat().st_size:,} bytes; the program's {sum(len(data) for _, data in pieces):,} in {len(pieces)} banks, without the data of "
          f"{len(banks)} banks ({sum(banks.values()):,} bytes) and {len(tables)} pieces of tables "
          f"({sum(entry.get('size', 0) or sum(map(int, entry['widths'])) for entry in tables):,} bytes)")

    cartridge = args.rom.read_bytes()
    sizes = [(stem, name, items, sum(item.width for item in items), given) for stem, name, items, given in typed]
    print(f"src/'s constant tables: {len(sizes)}, {sum(size for *_, size, _ in sizes):,} bytes")
    for stem, name, items, size, given in sorted(sizes, key=lambda table: (table[0], -table[3])):
        where = in_cartridge(items, cartridge)
        if where or args.data:
            print(f"  {stem}.c {name[1:]}: {size} bytes, {len(items)} values" + (f", {given} of the headers" if given else "") + (f"; in the cartridge {where}" if where else ""))


if __name__ == "__main__":
    main()
