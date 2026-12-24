"""Puts the Game Gear ROM together at the player's: our program (program.dat, which holds none of the game's data) and what the
converters made of the player's own cartridge (the gen folder), with no compiler. Python 3.10 and its standard library, nothing else.

assemble(gen, program) gives the ROM (4 MB); bank_size(path, gen) the bytes of one generated bank of C, as the compiler would lay it.
tools/make_skeleton.py writes program.dat out of a build, and says there where each thing goes: nothing here is of one build.

The generated C is a small part of the language, and what this reads: const arrays and variables of numbers, of pointers and of the
structs that the headers name, with their braces, sums, casts, sizeof and the headers' #defines. What it does not know stops it.
"""
import hashlib
import json
import re
import struct
import zlib
from pathlib import Path

BANK = 0x4000                                   # a bank's bytes
SLOT = 0x8000                                   # where a bank of data is seen: slot 2
ROM_SIZE = 256 * BANK
HEADER = 0x7FF0                                 # TMR SEGA; its checksum 10 bytes after, of all that is before it
MAGIC = b"SPAGG1\n"
SIZES = {"char": 1, "_Bool": 1, "bool": 1, "uint8_t": 1, "int8_t": 1, "short": 2, "int": 2, "unsigned": 2, "signed": 2, "uint16_t": 2,
         "int16_t": 2, "size_t": 2, "long": 4, "uint32_t": 4, "int32_t": 4}
QUALIFIERS = {"const", "static", "extern", "volatile"}
TOKEN = re.compile(r"\s+|(0[xX][0-9a-fA-F]+[uUlL]*|\d+[uUlL]*|[A-Za-z_]\w*|'(?:\\.|[^'\\])'|\"(?:\\.|[^\"\\])*\"|<<|>>|[-+*/%&|^~(){}\[\],.;=?:<>!])")
NUMBERS = re.compile(r"[\s0-9a-fA-FxX,-]*")
LEVELS = (("|",), ("^",), ("&",), ("<<", ">>"), ("+", "-"), ("*", "/", "%"))       # the weakest first
ESCAPES = {"n": 10, "t": 9, "r": 13, "0": 0, "\\": 92, "'": 39, '"': 34}


class BadData(ValueError):
    """the generated files are not the ones that the program was made for, or have something that this does not read"""


def tokens_of(text):
    found, at = [], 0
    while at < len(text):
        match = TOKEN.match(text, at)
        if not match:
            raise BadData(f"cannot read {text[at:at + 30]!r}")
        if match[1]:
            found.append(match[1])
        at = match.end()
    return found


def number(word):
    word = word.rstrip("uUlL")
    return int(word, 16) if word[:2] in ("0x", "0X") else int(word, 8) if word[0] == "0" else int(word)


class Source:
    """a generated .c or .h and the generated headers that it includes: macros, structs and the variables it defines"""

    def __init__(self, path, gen):
        self.path, self.gen = Path(path), Path(gen)
        self.macros, self.types, self.variables, self.seen = {}, {}, {}, set()       # variables: name -> type, initialiser
        self.sizes = {}                         # what sizeof knows
        self.read(self.path)

    def read(self, path):
        self.seen.add(path.name)
        text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", path.read_text(encoding="utf-8"), flags=re.S).replace("\\\n", " ")
        rest = []
        for line in text.split("\n") if "#" in text else [text]:
            if not line.lstrip().startswith("#"):
                rest.append(line)
                continue
            word, _, tail = line.strip()[1:].strip().partition(" ")
            if word == "include":
                name = tail.strip().strip('"<>')
                if name not in self.seen and (self.gen / name).exists():       # (the others are the program's own)
                    self.read(self.gen / name)
            elif word == "define":
                match = re.match(r"(\w+)(\(?)(.*)", tail.strip())
                if not match[2]:                # (one with arguments is left out: not known if something names it)
                    self.macros[match[1]] = match[3].strip()
            elif word not in ("ifndef", "endif"):         # (the headers' guards)
                raise BadData(f"{path.name}: {line}")
        text = re.sub(r"typedef\s+struct\s*\w*\s*\{([^}]*)\}\s*(\w+)\s*;", self.typedef, "\n".join(rest))
        for statement in text.split(";"):
            head, equals, value = statement.partition("=")
            if head.strip():
                name, kind = self.declare(tokens_of(head))
                if equals:
                    if kind[0] == "array" and kind[2] is None:
                        kind = ("array", kind[1], self.count(kind[1], value))
                    self.variables[name] = kind, value
                self.sizes[name] = kind

    def typedef(self, match):
        fields = []
        for line in filter(str.strip, match[1].split(";")):
            words = tokens_of(line)
            cut = next(index for index, word in enumerate(words) if word not in QUALIFIERS and word not in SIZES and word not in self.types)
            for part in " ".join(words[cut:]).split(","):
                fields.append(self.declare(words[:cut] + part.split())[1])
        self.types[match[2]] = ("struct", fields)
        return ""

    def declare(self, words):
        """the name and the type that a declaration without its initialiser gives"""
        words = [word for word in words if word not in QUALIFIERS]
        base = []
        while words and (words[0] in SIZES or words[0] in self.types):
            base.append(words.pop(0))
        if not base:
            raise BadData(f"{self.path.name}: unknown type in {' '.join(words)[:80]}")
        kind = self.types.get(base[0]) or ("number", min((SIZES[word] for word in base if word not in ("unsigned", "signed")), default=2)
                                           if "long" not in base else 4)
        while words and words[0] == "*":
            kind = ("pointer", kind)
            words.pop(0)
        name = words.pop(0) if words else ""
        lengths = []
        while words and words[0] == "[":
            end = words.index("]")
            lengths.append(self.value(words[1:end], {})[0] if end > 1 else None)
            words = words[end + 1:]
        if words:
            raise BadData(f"{self.path.name}: cannot read the declaration of {name}")
        for length in reversed(lengths):
            kind = ("array", kind, length)
        return name, kind

    def size(self, kind):
        return kind[1] if kind[0] == "number" else 2 if kind[0] == "pointer" else self.size(kind[1]) * kind[2] if kind[0] == "array" else sum(map(self.size, kind[1]))

    def count(self, kind, value):
        """how many of kind an array without a length has"""
        if kind[0] in ("number", "pointer") and "{" not in value[value.index("{") + 1:] and '"' not in value:
            if not re.search(r"[A-Za-z_(]", re.sub(r"0[xX][0-9a-fA-F]+", "", value)):     # numbers: the commas say it
                parts = value[value.index("{") + 1:value.rindex("}")].split(",")
                return len(parts) - (not parts[-1].strip())
        return len(self.lay(("array", kind, None), value, None)) // self.size(kind)

    def lay(self, kind, value, symbols):
        """a variable's bytes; symbols: name -> its address and type (None: any, only the size matters)"""
        inner = value.strip()
        if kind[0] == "array" and kind[1] == ("number", 1) and inner[:1] == "{" and inner[-1:] == "}" and NUMBERS.fullmatch(inner, 1, len(inner) - 1):
            words = inner[1:-1].replace(",", " ").split()
            try:
                data = bytes([value & 255 if -128 <= value < 0 else value for value in [int(word, 0) for word in words]])
            except ValueError:                  # (octal, a sign with a space, too big)
                data = None
            if data is not None:
                if kind[2] is not None and len(data) > kind[2]:
                    raise BadData(f"{self.path.name}: {len(data)} values for {kind[2]}")
                return data + bytes((kind[2] or 0) - len(data))
        items = nested(self.expand(tokens_of(value)))
        data = bytearray()
        self.fill(kind, items, data, symbols)
        if items:
            raise BadData(f"{self.path.name}: too many values")
        return bytes(data)

    def fill(self, kind, items, data, symbols):
        """take from items (a list of ["expression", words] and of lists, the braces) what one thing of this kind needs"""
        if kind[0] in ("number", "pointer"):
            size = self.size(kind)
            if not items:
                data += bytes(size)
                return
            item = items.pop(0)
            if item[:1] != ["expression"]:      # a number in braces of its own
                if len(item) != 1:
                    raise BadData(f"{self.path.name}: braces round a number")
                item = item[0]
            value = self.value(item[1], symbols)[0]
            if not -(1 << size * 8 - 1) <= value < 1 << size * 8:
                raise BadData(f"{self.path.name}: {value} does not fit in {size} bytes")
            data += (value & (1 << size * 8) - 1).to_bytes(size, "little")
            return
        own = items[:1] and items[0][:1] != ["expression"]
        inside = items.pop(0) if own else items
        parts = kind[1] if kind[0] == "struct" else [kind[1]] * kind[2] if kind[2] is not None else None
        if parts is None:
            while inside:
                self.fill(kind[1], inside, data, symbols)
        else:
            for part in parts:
                self.fill(part, inside, data, symbols)
        if own and inside:
            raise BadData(f"{self.path.name}: too many values in braces")

    def expand(self, words, within=()):
        """the words with the headers' macros replaced"""
        out = []
        for word in words:
            if word in self.macros and word not in within:
                out += self.expand(tokens_of(self.macros[word]), (*within, word))
            else:
                out.append(word)
        return out

    def value(self, words, symbols):
        """an expression's value, and the size of what it points at (None: a number)"""
        words = self.expand(words)
        value, left = self.level(words, 0, symbols)
        if left:
            raise BadData(f"{self.path.name}: cannot read {' '.join(words)[:80]}")
        return value

    def level(self, words, level, symbols):
        if level == len(LEVELS):
            return self.unary(words, symbols)
        (value, step), words = self.level(words, level + 1, symbols)
        while words and words[0] in LEVELS[level]:
            sign = words[0]
            (other, other_step), words = self.level(words[1:], level + 1, symbols)
            if step is not None or other_step is not None:
                if sign not in "+-" or (step is not None and other_step is not None):
                    raise BadData(f"{self.path.name}: a pointer {sign} something")
                if step is None:
                    value, other, step = other, value, other_step
                other *= step
            if sign in "/%" and (other <= 0 or value < 0):
                raise BadData(f"{self.path.name}: {value} {sign} {other}")
            value = (value | other if sign == "|" else value ^ other if sign == "^" else value & other if sign == "&" else value << other if sign == "<<"
                     else value >> other if sign == ">>" else value + other if sign == "+" else value - other if sign == "-" else value * other if sign == "*"
                     else value // other if sign == "/" else value % other)
        return (value, step), words

    def unary(self, words, symbols):
        if not words:
            raise BadData(f"{self.path.name}: an expression ends too soon")
        word, rest = words[0], words[1:]
        if word in "+-~":
            (value, step), rest = self.unary(rest, symbols)
            if step is not None:
                raise BadData(f"{self.path.name}: {word} before a pointer")
            return (value if word == "+" else -value if word == "-" else ~value, None), rest
        if word == "&":
            return self.unary(rest, symbols)
        if word == "(":
            if rest[0] in SIZES or rest[0] in self.types or rest[0] in QUALIFIERS:
                end = rest.index(")")
                kind = self.declare(rest[:end])[1]
                (value, _), rest = self.unary(rest[end + 1:], symbols)
                return (value, self.size(kind[1])) if kind[0] == "pointer" else (value & (1 << self.size(kind) * 8) - 1, None), rest
            value, rest = self.level(rest, 0, symbols)
            if rest[:1] != [")"]:
                raise BadData(f"{self.path.name}: a bracket does not close")
            return value, rest[1:]
        if word == "sizeof":
            end = rest.index(")") if rest[0] == "(" else 1
            name = rest[1:end] if rest[0] == "(" else rest[:1]
            kind = self.sizes[name[0]] if name[0] in self.sizes else self.declare(name)[1]
            return (self.size(kind), None), rest[end + (rest[0] == "("):]
        if word[0].isdigit():
            return (number(word), None), rest
        if word[0] == "'":
            return (ESCAPES[word[2]] if word[1] == "\\" else ord(word[1]), None), rest
        if symbols is None:
            return (0, 1), rest
        if word not in symbols:
            raise BadData(f"{self.path.name}: {word} is not known")
        at, kind = symbols[word]
        return (at, self.size(kind[1] if kind[0] == "array" else kind)), rest


def nested(words):
    """words of an initialiser as lists: ["expression", its words], and a list for each pair of braces"""
    stack, depth, current = [[]], 0, []

    def close():
        if current:
            stack[-1].append(["expression", current[:]])
            current.clear()
    for word in words:
        if word == "{" and not depth:
            stack.append([])
        elif word == "}" and not depth:
            close()
            done = stack.pop()
            stack[-1].append(done)
        elif word == "," and not depth:
            close()
        else:
            depth += (word == "(") - (word == ")")
            current.append(word)
    close()
    return stack[0]


def flat(items):
    """nested()'s expressions, with no braces"""
    return [expression for item in items for expression in ([item[1]] if item[:1] == ["expression"] else flat(item))]


def bank_size(path: Path, gen: Path) -> int:
    """the bytes of the constant data of a generated bank of C (NAME_bankN.c): the size of its _BANKn for the linker. It needs only that
    file and the headers of the folder gen that it includes"""
    source = Source(path, gen)
    return sum(source.size(kind) for kind, _ in source.variables.values())


def header_mark(path):
    """a header's fingerprint: what it defines, whatever its comments and line ends"""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", Path(path).read_text(encoding="utf-8"), flags=re.S)
    return hashlib.sha256("\n".join(" ".join(line.split()) for line in text.split("\n") if line.strip()).encode()).hexdigest()[:16]


def open_program(program: bytes):
    """program.dat: what it says of itself, and the pieces of the program (where in the ROM, bytes)"""
    if not program.startswith(MAGIC):
        raise BadData("program.dat: not one of ours, or of another version")
    raw = zlib.decompress(program[len(MAGIC):])
    length = int.from_bytes(raw[:4], "little")
    notes, at, pieces = json.loads(raw[4:4 + length]), 4 + length, []
    for where, size in notes["pieces"]:
        pieces.append((where, raw[at:at + size]))
        at += size
    if at != len(raw):
        raise BadData("program.dat: cut short")
    return notes, pieces


def is_the_tested(program: bytes, rom: bytes) -> bool:
    """whether the ROM is, byte for byte, the one that program.dat was made from"""
    return hashlib.sha256(rom).hexdigest() == open_program(program)[0]["rom"]


def assemble(gen: Path, program: bytes) -> bytes:
    """the ROM: the program, the banks of the gen folder and the frames at their ends (fills.json), and the header's checksum"""
    gen = Path(gen)
    notes, pieces = open_program(program)
    for name, mark in notes["headers"].items():     # the program was compiled with these numbers
        if not (gen / name).exists():
            raise BadData(f"{name} is missing")
        if header_mark(gen / name) != mark:
            raise BadData(f"{name}: its numbers are not the ones that the program was made with")
    rom, used = bytearray(ROM_SIZE), {}
    for where, data in pieces:
        rom[where:where + len(data)] = data
        used[where // BANK] = "the program"

    banks = {}
    for path in sorted(gen.glob("*_bank*")):
        if match := re.fullmatch(r"\w+_bank(\d+)\.(c|bin)", path.name):
            bank = int(match[1])
            if bank in used or bank >= ROM_SIZE // BANK:
                raise BadData(f"{path.name}: the bank is taken by {used.get(bank, 'nothing: there is no such bank')}")
            used[bank], banks[bank] = path.name, path
    if missing := [name for name in notes["banks"] if name not in used.values()]:
        raise BadData(f"{', '.join(missing[:5])}: missing")
    if extra := [path.name for path in banks.values() if path.name not in notes["banks"]]:
        raise BadData(f"{', '.join(extra[:5])}: the program does not know them")

    sources = {bank: Source(path, gen) for bank, path in banks.items() if path.suffix == ".c"}
    symbols, laid = {}, {}
    for bank, source in sources.items():
        at = 0
        for name, (kind, value) in source.variables.items():
            symbols[name] = SLOT + at, kind
            laid.setdefault(bank, []).append((at, name, kind, value))
            at += source.size(kind)
    ends = {}
    for bank, path in banks.items():
        if bank in sources:
            data = b"".join(sources[bank].lay(kind, value, symbols) for _, _, kind, value in laid[bank])
        else:
            data = path.read_bytes()
        if len(data) > BANK:
            raise BadData(f"{path.name}: {len(data)} bytes, more than a bank")
        ends[bank] = data
    for bank, (at, frames) in json.loads((gen / "fills.json").read_text(encoding="utf-8")).items():
        bank, frames = int(bank), bytes.fromhex(frames)
        if bank not in banks:                   # one of the program's
            if at + len(frames) > BANK or any(rom[bank * BANK + at:bank * BANK + BANK]):
                raise BadData(f"bank {bank}: no room for the frames at the program's end")
            rom[bank * BANK + at:bank * BANK + at + len(frames)] = frames
            continue
        held = ends[bank]
        if bank not in sources and len(held) == at + len(frames) and held[at:] == frames:
            continue                            # (tools/build.py has put them in the .bin already)
        if len(held) > at or at + len(frames) > BANK:
            raise BadData(f"bank {bank}: no room for the frames at its end")
        ends[bank] = held + bytes(at - len(held)) + frames
    for bank, data in ends.items():
        if len(data) != notes["banks"][banks[bank].name]:
            raise BadData(f"{banks[bank].name}: {len(data)} bytes, and the program was made with {notes['banks'][banks[bank].name]}")
        rom[bank * BANK:bank * BANK + len(data)] = data

    read = {name: Source(gen / name, gen) for name in {entry["file"] for entry in notes["tables"]}}
    for entry in notes["tables"]:               # the generated values that are among the program's own
        source = read[entry["file"]]
        if "value" in entry:                    # in one of the program's tables: a #define's
            values = [source.value(words, symbols)[0] for words in flat(nested(source.expand(tokens_of(entry["value"]))))]
            widths = [int(width) for width in entry["widths"]]
            if len(values) != len(widths):
                raise BadData(f"{entry['file']}: {entry['value']} has {len(values)} values, and the program was made with {len(widths)}")
            data = b"".join((value & (1 << width * 8) - 1).to_bytes(width, "little") for value, width in zip(values, widths))
        else:                                   # a variable of a generated .c
            data = source.lay(*source.variables[entry["symbol"]], symbols)
            if len(data) != entry["size"]:
                raise BadData(f"{entry['file']}: {entry['symbol']} has {len(data)} bytes, and the program was made with {entry['size']}")
        if any(rom[entry["at"]:entry["at"] + len(data)]):
            raise BadData(f"{entry['file']}: something is where its data go")
        rom[entry["at"]:entry["at"] + len(data)] = data
    if rom[HEADER:HEADER + 8] != b"TMR SEGA":
        raise BadData("program.dat: no header")
    struct.pack_into("<H", rom, HEADER + 10, sum(rom[:HEADER]) & 0xFFFF)
    return bytes(rom)
