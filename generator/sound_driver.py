"""sound_driver.py - The Pocket's sounds caught from the player's own cartridge: what tools/capture_sound.mjs does, with no Node.

The cartridge brings a sound driver, a program for the Pocket's Z80. make(rom, out) runs it on each sound of the game and
writes out/sound_ID.json: {id, group, loop, priority, ticks: [[tone 0, 1, 2 periods, the noise's period, the noise's control,
the 4 volumes left, the 4 right, the noise's control written], ...]}, a line a tick of the driver (244.9 a second), which is
what tools/convert_sound.py reads.

Nothing of the driver is in this file. Its code is read out of the player's cartridge and translated to Python the first time
each piece runs (Translator): a piece starts at an address and follows the jumps, the calls and both sides of the branches
as far as its budget lets it, so that most of the registers and flags are never written. The cycles are counted as the Z80's
are, and near a tick's end the pieces are an instruction long: a tick ends at the same instruction as in the emulator, also
when the driver's work is longer than a tick.
"""
import os
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

ROM_SIZE, ROM_AT = 0x200000, 0x200000
# spa-decomp's names for the cartridge's places
DRIVER, DRIVER_SIZE, INSTRUMENTS, COMMANDS, GROUP_LIST, GROUPS = 0x3E85AE, 2549, 0x3E8FA3, 0x3E9323, 0x3E932B, 36
MAIN_LOOP = 0x026B                                              # where the driver waits for a command or a tick
RAM_SIZE = 0x1000                                               # what the Z80 sees of the RAM
TICK = 128 * 98 // 2 // 2 * 4                                   # the Z80's cycles between ticks: timer 3 as RefreshZ80Timer sets it
LONGEST = 60000                                                 # ticks, for a sound that neither ends nor loops

BUDGET = 200                                                    # instructions of a piece: each side of a branch gets half of what is left
PIECE_CYCLES = 700                                              # and its cycles at most
MARGIN = PIECE_CYCLES + 100                                     # nearer than this to a tick's end, an instruction at a time
IDLE = 300                                                      # with fewer cycles left the waiting is not skipped (once around it is 95)

REGISTERS = "BCDEHL"
PAIRS = ("BC", "DE", "HL")


class Again(Exception):
    """The piece being translated writes one of its own instructions' operands: it has to be done again, that byte read each time"""


class Value:
    """What a register holds, as an expression of others; the same expression is always the same object"""
    __slots__ = ("form", "args", "most")

    def __init__(self, form, args, most):
        self.form, self.args, self.most = form, args, most


class Line:
    """A line of a piece: `target = form(args)`, or something done (target None)"""
    __slots__ = ("target", "form", "args", "kind", "uses", "inline")

    def __init__(self, target, form, args, kind):
        self.target, self.form, self.args, self.kind, self.uses, self.inline = target, form, args, kind, 0, False


class State:
    """The machine along one path of a piece"""
    def __init__(self):
        self.regs, self.stack, self.popped, self.base = {}, [], 0, None
        self.enabled, self.own_disable, self.cycles = None, False, 0
        self.names, self.seen, self.forks = {}, {}, 0

    def copy(self):
        other = State.__new__(State)
        other.regs, other.stack, other.popped, other.base = dict(self.regs), list(self.stack), self.popped, self.base
        other.enabled, other.own_disable, other.cycles = self.enabled, self.own_disable, self.cycles
        other.names, other.seen, other.forks = dict(self.names), dict(self.seen), self.forks
        return other


def most_of(value):
    return value if isinstance(value, int) else value.most


class Translator:
    """The driver's code to Python functions. Each does its piece on the names of `space` and returns the next address"""
    def __init__(self, code, space):
        self.code, self.space = code, space
        self.written = set()                                    # the code's bytes the driver itself writes (operands): read each time
        self.pieces = [None] * RAM_SIZE, [None] * RAM_SIZE      # long ones, and of one instruction
        self.covers = {}
        self.known, self.entry = {}, {}
        for name in ("A", "BC", "DE", "HL", "IX", "IY", "SP", "FC", "FZ", "FS"):
            most = 255 if name in ("A", "FC", "FZ", "FS") else 65535
            self.entry[name] = Value(name, (), most)
            self.entry[name + "_"] = Value(name + "_", (), most)
        self.live = {}

    # ---- values

    def value(self, form, *args, most=65535):
        if all(isinstance(arg, int) for arg in args):
            return int(eval(form.format(*args)))
        key = (form, args)
        found = self.known.get(key)
        if found is None:
            found = self.known[key] = Value(form, args, most)
        return found

    def low(self, v):
        if most_of(v) <= 255:
            return v
        if not isinstance(v, int) and v.form == "{0}<<8|{1}":
            return v.args[1]
        return self.value("{0}&255", v, most=255)

    def high(self, v):
        if most_of(v) <= 255:
            return 0
        if not isinstance(v, int) and v.form == "{0}<<8|{1}":
            return v.args[0]
        return self.value("{0}>>8", v, most=most_of(v) >> 8)

    def pair(self, h, l):
        if isinstance(h, int) and h == 0:
            return l
        if isinstance(h, Value) and h.form == "{0}>>8":
            if isinstance(l, Value) and l.form == "{0}&255" and l.args[0] is h.args[0]:
                return h.args[0]
        return self.value("{0}<<8|{1}", h, l, most=most_of(h) << 8 | 255)

    def plus(self, v, count):
        """A 16-bit value and a constant"""
        if isinstance(v, Value) and v.form == "{0}+{1}&65535" and isinstance(v.args[1], int):
            v, count = v.args[0], v.args[1] + count
        count &= 0xFFFF
        return v if not count else self.value("{0}+{1}&65535", v, count)

    # ---- a piece

    def piece(self, pc, single):
        while True:
            try:
                return self.translate(pc, single)
            except Again:
                pass

    def translate(self, pc, single):
        self.single, self.start, self.covered, self.counter, self.loops = single, pc, set(), 0, False
        state = State()
        for name, entry in self.entry.items():
            if name.rstrip("_") in PAIRS:
                more = "_" if name.endswith("_") else ""
                state.regs[name[0] + more], state.regs[name[1] + more] = self.high(entry), self.low(entry)
            else:
                state.regs[name] = entry
        state.base = state.regs.pop("SP")
        del state.regs["SP_"], state.regs["IX_"], state.regs["IY_"]
        tree = self.follow(pc, state, 1 if single else BUDGET)
        self.count(tree)
        name = f"piece_{pc:04x}{'_single' * single}"
        names = "A,BC,DE,HL,IX,IY,SP,FC,FZ,FS,A_,BC_,DE_,HL_,FC_,FZ_,FS_,IFF,CYCLES,INT"
        text = [f"def {name}():", f" global {names}"]
        if self.loops:
            text.append(" while True:")
        self.render(tree, text, 1 + self.loops)
        exec(compile("\n".join(text) + "\n", name, "exec"), self.space)
        done = self.pieces[single][pc] = self.space[name]
        self.covers[pc, single] = self.covered
        return done

    def follow(self, pc, state, budget):
        """The code from pc on, as (lines, the branch's condition, one side, the other) or (lines, None)"""
        lines = []
        self.lines, self.state = lines, state
        while True:
            depth = tuple(entry if isinstance(entry, int) else -1 for entry in state.stack)
            before = state.seen.get((pc, depth))
            if before is not None and before != state.forks:    # a loop: from its top it is a piece of its own
                return self.leave(pc)
            state.seen[pc, depth] = state.forks
            if budget <= 0 or state.cycles > PIECE_CYCLES - 60:
                return self.leave(pc)
            budget -= 1
            after = self.instruction(pc)
            if after is None:
                return lines, None
            if isinstance(after, tuple):
                condition, yes, no = after
                if isinstance(condition, int):
                    after = yes if condition else no
                else:
                    atom = self.atom(condition)
                    state.forks += 1
                    sides = []
                    for (target, cycles, change) in (yes, no):
                        side = state.copy()
                        side.cycles += cycles
                        if change:
                            change(side)
                        sides.append(self.follow(target, side, budget // 2) if target is not None else self.returned(side, budget // 2))
                    return lines, atom, *sides
                target, cycles, change = after
                state.cycles += cycles
                if change:
                    change(state)
                if target is None:
                    after = self.pop_address()
                    if after is None:
                        return lines, None
                else:
                    after = target
            if state.enabled == "stop":                         # an interrupt may be waiting for this EI
                state.enabled = 1
                return self.leave(after)
            pc = after

    def returned(self, state, budget):
        """The side of a RET cc that returns"""
        self.lines, self.state = lines, state = [], state
        pc = self.pop_address()
        if pc is None:
            return lines, None
        tail = self.follow(pc, state, budget)
        return (lines + tail[0], *tail[1:])

    # ---- lines

    def atom(self, v):
        """The name (or the number) of a value, worked out here if it was not yet"""
        if isinstance(v, int):
            return v
        name = self.state.names.get(v)
        if name is None:
            args = [self.atom(arg) for arg in v.args]
            name = self.add(v.form, args, "entry" if not args else "pure")
            self.state.names[v] = name
        return name

    def add(self, form, args, kind):
        self.counter += 1
        name = f"t{self.counter}"
        self.lines.append(Line(name, form, args, kind))
        return name

    def do(self, form, *args):
        self.lines.append(Line(None, form, [self.atom(arg) for arg in args], "do"))

    def load(self, at):
        if isinstance(at, int) and RAM_SIZE <= at != 0x8000:
            return 0
        args = [self.atom(at)]
        value = Value("load", (), 255)
        self.state.names[value] = self.add("RAM[{0}]", args, "load")
        return value

    def load_word(self, at):
        low = self.load(at)
        return self.pair(self.load(self.plus(at, 1)), low)

    def store(self, at, v):
        if isinstance(at, int):
            if at < RAM_SIZE:
                self.writes(at)
            elif at in (0x4000, 0x4001):
                self.do("PSG({0},{1})", at & 1, v)
                return
            elif at != 0x8000:
                return
            self.do("RAM[{0}]={1}", at, v)
        elif at.most < RAM_SIZE:
            self.do("RAM[{0}]={1}", at, v)
        else:
            self.lines.append(Line(None, "store", [self.atom(at), self.atom(v)], "do"))

    def store_word(self, at, v):
        self.store(at, self.low(v))
        self.store(self.plus(at, 1), self.high(v))

    def writes(self, at):
        """A byte the driver writes at an address known here: the pieces that took it as a constant are not good"""
        if at >= len(self.code) or at in self.written:
            return
        self.written.add(at)
        for (pc, single), covered in list(self.covers.items()):
            if at in covered:
                self.pieces[single][pc] = None
                del self.covers[pc, single]
        self.live.clear()
        if at in self.covered:
            raise Again

    # ---- the stack: what a piece pushes stays in it as long as it can

    def push(self, v):
        self.state.stack.append(v)

    def pop(self):
        state = self.state
        if state.stack:
            return state.stack.pop()
        v = self.load_word(self.plus(state.base, state.popped))
        state.popped += 2
        return v

    def pop_address(self):
        """Where a RET goes, or None once the piece is left (it is not known here)"""
        v = self.pop()
        if isinstance(v, int):
            return v
        self.leave(self.flags_word(v))
        return None

    def flags_word(self, v):
        """AF in the stack is (A, C, Z, S) while it is known"""
        if not isinstance(v, tuple):
            return v
        a, carry, zero, sign = v
        return self.pair(a, self.value("(1 if {0} else 0)|(0 if {1} else 64)|{2}&128", carry, zero, sign, most=255))

    # ---- the piece's end

    def leave(self, pc):
        state, regs, entry = self.state, self.state.regs, self.entry
        if isinstance(pc, Value):
            self.atom(pc)
        at = state.popped
        for v in state.stack:
            v = self.flags_word(v)
            at -= 2
            self.store_word(self.plus(state.base, at), v)
        state.stack = []
        sp = self.plus(state.base, at)
        changes = []
        if sp is not entry["SP"]:
            changes.append(("SP", sp))
        for more in ("", "_"):
            for name in PAIRS:
                v = self.pair(regs[name[0] + more], regs[name[1] + more])
                if v is not entry[name + more]:
                    changes.append((name + more, v))
            needed = self.flags_needed(pc) if not more and isinstance(pc, int) else {"FC", "FZ", "FS"}
            for name in ("A", "FC", "FZ", "FS") + (("IX", "IY") if not more else ()):
                if regs[name + more] is not entry[name + more] and (name[0] != "F" or name in needed):
                    changes.append((name + more, regs[name + more]))
        atoms = [(name, self.atom(v)) for name, v in changes]
        for name, atom in atoms:
            self.lines.append(Line(None, name + "={0}", [atom], "do"))
        if state.enabled is not None:
            self.lines.append(Line(None, "IFF={0}", [state.enabled], "do"))
        self.lines.append(Line(None, "CYCLES+={0}", [state.cycles], "do"))
        if pc is self.start or pc == self.start:
            if not self.single:
                self.loops = True
                self.lines.append(Line(None, "if CYCLES<LIMIT:continue", [], "do"))
        self.lines.append(Line(None, "return {0}", [self.atom(pc)], "do"))
        return self.lines, None

    def flags_needed(self, pc, depth=0):
        """The flags the code from pc on may read before it writes them"""
        found = self.live.get(pc)
        if found is not None:
            return found
        start, needed, open_ = pc, set(), {"FC", "FZ", "FS"}
        for _ in range(12):
            if not open_ or pc + 3 >= len(self.code):
                break
            op, second = self.code[pc], self.code[pc + 1]
            if op in (0x18, 0xC3):
                if op == 0xC3 and (pc + 1 in self.written or pc + 2 in self.written):
                    break
                pc = pc + 2 + (second ^ 0x80) - 0x80 if op == 0x18 else second | self.code[pc + 2] << 8
                continue
            if 0x80 <= op < 0xC0 or op & 0xC7 == 0xC6:          # the ALU: ADC and SBC read the carry
                if op & 0x30 == 0 and op & 8 or op & 0x38 == 0x18:
                    needed |= open_ & {"FC"}
                open_ = set()
                break
            if op & 0xC6 == 0x04:                               # INC, DEC
                open_ = open_ - {"FZ", "FS"}
                pc += 1
            elif 0x40 <= op < 0x80 and op != 0x76 or op in (0xE5, 0xD5, 0xC5, 0xE1, 0xD1, 0xC1, 0xD9, 0xEB) or op & 0xC7 == 3 or not op:
                pc += 1
            elif op & 0xC7 == 0x06:
                pc += 2
            elif op in (0x01, 0x11, 0x21, 0x31, 0x22, 0x2A, 0x32, 0x3A):
                pc += 3
            elif op in (0x0A, 0x1A, 0x02, 0x12):
                pc += 1
            elif op & 0xCF == 0x09:
                open_ = open_ - {"FC"}
                pc += 1
            else:
                needed |= open_
                break
        else:
            needed |= open_
        if pc + 3 >= len(self.code):
            needed |= open_
        self.live[start] = needed
        return needed

    # ---- the text

    def count(self, tree):
        """What nobody uses is dropped, and what is used once, further down the same lines, goes where it is used"""
        places, order = {}, []

        def walk(node):
            for line in node[0]:
                if line.target:
                    places[line.target] = line
                order.append(line)
            if node[1] is not None:
                order.append(Line(None, "", [node[1]], "do"))
                walk(node[2])
                walk(node[3])
        walk(tree)
        for line in reversed(order):                            # (a value's uses are all after it)
            if line.uses or not line.target:
                for arg in line.args:
                    if isinstance(arg, str):
                        places[arg].uses += 1

        def inline(node):
            here, stores = {}, 0
            for line in node[0]:
                if line.target and not line.uses:
                    continue
                for arg in line.args if line.form != "store" else ():
                    place = here.get(arg)
                    if place and place[0].uses == 1 and (place[0].kind == "pure" and not place[2] or place[1] == stores):
                        place[0].inline = True
                if line.target and line.kind != "entry":        # (a load only goes past what writes nothing)
                    loads = line.kind == "load" or any(places[arg].inline and here[arg][2] for arg in line.args if isinstance(arg, str))
                    here[line.target] = line, stores, loads
                if not line.target:
                    stores += 1
            if node[1] is not None:
                place = here.get(node[1])
                if place and place[0].uses == 1 and (not place[2] or place[1] == stores):
                    place[0].inline = True
                inline(node[2])
                inline(node[3])
        inline(tree)
        self.places = places

    def text(self, arg):
        if isinstance(arg, str) and self.places[arg].inline:
            line = self.places[arg]
            return "(" + line.form.format(*map(self.text, line.args)) + ")"
        return str(arg)

    def render(self, node, text, indent):
        space = " " * indent
        for line in node[0]:
            if line.target and (not line.uses or line.inline):
                continue
            args = [self.text(arg) for arg in line.args]
            if line.form == "store":
                text.append(f"{space}if {args[0]}<{RAM_SIZE}:RAM[{args[0]}]={args[1]}")
                text.append(f"{space}else:IO({args[0]},{args[1]})")
            else:
                text.append(space + (line.target + "=" if line.target else "") + line.form.format(*args))
        if node[1] is not None:
            text.append(f"{space}if {self.text(node[1])}:")
            self.render(node[2], text, indent + 1)
            self.render(node[3], text, indent)                  # (both sides end in a return or the loop's top)

    # ---- the Z80's instructions

    def fetch(self, at):
        if at in self.written:
            return self.load(at)
        self.covered.add(at)
        return self.code[at]

    def fetch_word(self, at):
        low = self.fetch(at)
        return self.pair(self.fetch(at + 1), low)

    def get(self, name):
        regs = self.state.regs
        return regs[name] if len(name) == 1 or name[0] == "I" else self.pair(regs[name[0]], regs[name[1]])

    def set(self, name, v):
        regs = self.state.regs
        if len(name) == 1 or name[0] == "I":
            regs[name] = v
        else:
            regs[name[0]], regs[name[1]] = self.high(v), self.low(v)

    def flags(self, carry=None, result=None):
        regs = self.state.regs
        if carry is not None:
            regs["FC"] = carry
        if result is not None:
            regs["FZ"] = regs["FS"] = result

    def alu(self, op, v):
        regs, value = self.state.regs, self.value
        a = regs["A"]
        if op < 2:
            args = (a, v) if op == 0 or regs["FC"] == 0 and isinstance(regs["FC"], int) else (a, v, regs["FC"])
            most = sum(255 if n < 2 and isinstance(arg, Value) and arg.most > 255 else 1 if n == 2 else most_of(arg) for n, arg in enumerate(args))
            total = value("+".join("{%d}" % n for n in range(len(args))), *args, most=most)
            regs["A"] = self.low(total)
            self.flags(self.high(total), regs["A"])
        elif op in (2, 3):
            if op == 2 and a is v:
                regs["A"] = 0
                self.flags(0, 0)
                return
            if op == 2:
                regs["A"] = value("{0}-{1}&255", a, v, most=255)
                self.flags(value("{0}<{1}", a, v, most=1), regs["A"])
            else:
                carry = regs["FC"]
                regs["A"] = value("{0}-{1}-{2}&255", a, v, carry, most=255)
                self.flags(value("{0}<{1}+{2}", a, v, carry, most=1), regs["A"])
        elif op == 7:
            regs["FC"] = value("{0}<{1}", a, v, most=1)
            regs["FZ"] = value("{0}!={1}", a, v, most=1)
            regs["FS"] = value("{0}-{1}&255", a, v, most=255)
        else:
            if op == 4:
                result = a if a is v else value("{0}&{1}", a, v, most=min(most_of(a), most_of(v)))
            elif op == 5:
                result = 0 if a is v else value("{0}^{1}", a, v, most=255)
            else:
                result = a if a is v else value("{0}|{1}", a, v, most=255)
            regs["A"] = result
            self.flags(0, result)

    def step(self, v, count):
        """INC and DEC"""
        result = self.value("{0}+{1}&255", v, count & 255, most=255)
        self.flags(None, result)
        return result

    def rotate(self, op, v):
        value, carry = self.value, self.state.regs["FC"]
        top, bottom = value("{0}>>7", v, most=1), value("{0}&1", v, most=1)
        if op == 0:
            return value("({0}<<1|{1})&255", v, top, most=255), top
        if op == 1:
            return value("{0}>>1|{1}<<7", v, bottom, most=255), bottom
        if op == 2:
            return value("({0}<<1|{1})&255", v, carry, most=255), top
        if op == 3:
            return value("{0}>>1|{1}<<7", v, carry, most=255), bottom
        if op == 4:
            return value("{0}<<1&255", v, most=255), top
        if op == 5:
            return value("{0}>>1|{0}&128", v, most=255), bottom
        if op == 6:
            return value("({0}<<1|1)&255", v, most=255), top
        return value("{0}>>1", v, most=most_of(v) >> 1), bottom

    def add_words(self, a, b):
        total = self.value("{0}+{1}", a, b, most=most_of(a) + most_of(b))
        if most_of(total) <= 65535:
            self.flags(0)
            return total
        self.flags(self.value("{0}>>16", total, most=1))
        return self.value("{0}&65535", total)

    def condition(self, code):
        """Of a jump, a call or a return: the value that is not 0 when the flag says so, and whether that is the condition"""
        regs = self.state.regs
        if code >> 1 == 0:
            return regs["FZ"], code == 0
        if code >> 1 == 1:
            return regs["FC"], code == 3
        if code >> 1 == 3:
            return self.value("{0}&128", regs["FS"], most=128), code == 7
        raise NotImplementedError("the parity flag")

    def branch(self, code, taken, other):
        flag, sense = self.condition(code)
        return (flag, taken, other) if sense else (flag, other, taken)

    def eight(self, i, at=None):
        return self.load(self.get("HL") if at is None else at) if i == 6 else self.state.regs["BCDEHL A"[i]]

    def set_eight(self, i, v, at=None):
        if i == 6:
            self.store(self.get("HL") if at is None else at, v)
        else:
            self.state.regs["BCDEHL A"[i]] = v

    def bits(self, op, i, at=None):
        """The CB instructions"""
        x, y = op >> 6, op >> 3 & 7
        v = self.eight(i, at)
        if x == 0:
            v, carry = self.rotate(y, v)
            self.flags(carry, v)
            self.set_eight(i, v, at)
        elif x == 1:
            v = self.value("{0}&{1}", v, 1 << y, most=1 << y)
            self.state.regs["FZ"], self.state.regs["FS"] = v, v if y == 7 else 0
        else:
            self.set_eight(i, self.value("{0}&{1}", v, 255 ^ 1 << y, most=255) if x == 2 else self.value("{0}|{1}", v, 1 << y, most=255), at)
        return x

    def instruction(self, pc):
        """The instruction at pc on the state; the next one's address, or a branch: (value, (address, cycles, what it does), the same for 0),
        an address None being a return's; or None when the piece ends in it"""
        state = self.state
        regs, op = state.regs, self.fetch(pc)
        if not isinstance(op, int):
            raise NotImplementedError(f"the driver writes the instruction at {pc:04x}")
        x, y, z = op >> 6, op >> 3 & 7, op & 7
        name = ("BC", "DE", "HL", "SP")[y >> 1]
        cycles = 4
        after = pc + 1
        if x == 1 and op != 0x76:
            self.set_eight(y, self.eight(z))
            cycles = 7 if 6 in (y, z) else 4
        elif x == 2:
            self.alu(y, self.eight(z))
            cycles = 7 if z == 6 else 4
        elif x == 0:
            if z == 0:
                if op == 0x08:
                    for flag in ("A", "FC", "FZ", "FS"):
                        regs[flag], regs[flag + "_"] = regs[flag + "_"], regs[flag]
                elif op:
                    offset = self.fetch(pc + 1)
                    after = pc + 2
                    target = after + (offset ^ 0x80) - 0x80 & 0xFFFF
                    if op == 0x18:
                        after, cycles = target, 12
                    elif op == 0x10:
                        regs["B"] = self.value("{0}+{1}&255", regs["B"], 255, most=255)
                        return regs["B"], (target, 13, None), (after, 8, None)
                    else:
                        return self.branch(y - 4, (target, 12, None), (after, 7, None))
            elif z == 1:
                if y & 1:
                    self.set("HL", self.add_words(self.get("HL"), self.sp() if name == "SP" else self.get(name)))
                    cycles = 11
                else:
                    v = self.fetch_word(pc + 1)
                    after, cycles = pc + 3, 10
                    if name == "SP":
                        state.stack, state.popped, state.base = [], 0, v
                    else:
                        self.set(name, v)
            elif z == 2:
                if op < 0x20:
                    at = self.get(name)
                    cycles = 7
                else:
                    at = self.fetch_word(pc + 1)
                    after, cycles = pc + 3, 16 if op < 0x30 else 13
                if op == 0x22:
                    self.store_word(at, self.get("HL"))
                elif op == 0x2A:
                    self.set("HL", self.load_word(at))
                elif y & 1:
                    regs["A"] = self.load(at)
                else:
                    self.store(at, regs["A"])
            elif z == 3:
                if name == "SP":
                    raise NotImplementedError("INC SP")
                self.set(name, self.plus(self.get(name), -1 if y & 1 else 1))
                cycles = 6
            elif z in (4, 5):
                at = self.get("HL")
                self.set_eight(y, self.step(self.eight(y, at), 1 if z == 4 else -1), at)
                cycles = 11 if y == 6 else 4
            elif z == 6:
                self.set_eight(y, self.fetch(pc + 1))
                after, cycles = pc + 2, 10 if y == 6 else 7
            elif y < 4:
                regs["A"], regs["FC"] = self.rotate(y, regs["A"])
            elif y == 5:
                regs["A"] = self.value("{0}^255", regs["A"], most=255)
            elif y == 6:
                regs["FC"] = 1
            elif y == 7:
                regs["FC"] = self.value("0 if {0} else 1", regs["FC"], most=1)
            else:
                raise NotImplementedError("DAA")
        elif op == 0x76:
            raise NotImplementedError("HALT")
        elif z == 0:
            return self.branch(y, (None, 11, None), (after, 5, None))
        elif op == 0xC9:
            state.cycles += 10
            return self.pop_address()
        elif z == 1:
            if op == 0xE9:
                state.cycles += 4
                target = self.get("HL")
                return target if isinstance(target, int) else self.leave(target) and None
            if op == 0xD9:
                for flag in REGISTERS:
                    regs[flag], regs[flag + "_"] = regs[flag + "_"], regs[flag]
            elif op == 0xF9:
                raise NotImplementedError("LD SP,HL")
            else:
                v, cycles = self.pop(), 10
                if name == "SP":
                    if not isinstance(v, tuple):
                        low = self.low(v)
                        v = (self.high(v), self.value("{0}&1", low, most=1), self.value("0 if {0}&64 else 1", low, most=1), low)
                    regs["A"], regs["FC"], regs["FZ"], regs["FS"] = v
                else:
                    self.set(name, self.flags_word(v))
        elif z == 2 or op == 0xC3:
            target = self.fetch_word(pc + 1)
            if z == 2:
                return self.branch(y, (target, 10, None), (pc + 3, 10, None))
            after, cycles = target, 10
        elif op in (0xF3, 0xFB):
            if op == 0xF3:
                state.enabled, state.own_disable = 0, True
            else:
                state.enabled = 1 if state.own_disable else "stop"
        elif op == 0xEB:
            regs["D"], regs["E"], regs["H"], regs["L"] = regs["H"], regs["L"], regs["D"], regs["E"]
        elif op == 0xD3:
            self.do("INT=False")
            after, cycles = pc + 2, 11
        elif op == 0xCB:
            op = self.fetch(pc + 1)
            kind = self.bits(op, op & 7)
            after, cycles = pc + 2, 8 if op & 7 != 6 else 12 if kind == 1 else 15
        elif z == 4 or op == 0xCD:
            target = self.fetch_word(pc + 1)

            def call(side, back=pc + 3):
                side.stack.append(back)
            if z == 4:
                return self.branch(y, (target, 17, call), (pc + 3, 10, None))
            self.push(pc + 3)
            after, cycles = target, 17
        elif z == 5 and not y & 1:
            self.push((regs["A"], regs["FC"], regs["FZ"], regs["FS"]) if name == "SP" else self.get(name))
            cycles = 11
        elif z == 6:
            self.alu(y, self.fetch(pc + 1))
            after, cycles = pc + 2, 7
        elif z == 7:
            self.push(after)
            after, cycles = op & 0x38, 11
        elif op == 0xED:
            return self.extended(pc)
        elif op in (0xDD, 0xFD):
            after, cycles = self.indexed(pc, "IX" if op == 0xDD else "IY")
        else:
            raise NotImplementedError(f"{op:02x}")
        state.cycles += cycles
        if not isinstance(after, int):
            self.leave(after)
            return None
        return after

    def sp(self):
        state = self.state
        return self.plus(state.base, state.popped - 2 * len(state.stack))

    def extended(self, pc):
        """The ED instructions"""
        state = self.state
        regs, op = state.regs, self.fetch(pc + 1)
        name = ("BC", "DE", "HL", "SP")[op >> 4 & 3]
        after, cycles = pc + 2, 8
        if op & 0xC7 == 0x42:
            a, b, carry = self.get("HL"), self.sp() if name == "SP" else self.get(name), regs["FC"]
            if op & 8:
                total = self.value("{0}+{1}+{2}", a, b, carry, most=131071)
                carry, result = self.value("{0}>>16", total, most=1), self.value("{0}&65535", total)
            else:
                carry, result = self.value("{0}<{1}+{2}", a, b, carry, most=1), self.value("{0}-{1}-{2}&65535", a, b, carry)
            self.set("HL", result)
            regs["FC"], regs["FZ"], regs["FS"] = carry, result, self.high(result)
            cycles = 15
        elif op & 0xC7 == 0x43 and name != "SP":
            at = self.fetch_word(pc + 2)
            if op & 8:
                self.set(name, self.load_word(at))
            else:
                self.store_word(at, self.get(name))
            after, cycles = pc + 4, 20
        elif op & 0xC7 == 0x44:
            v = regs["A"]
            regs["A"] = self.value("-{0}&255", v, most=255)
            self.flags(self.value("{0}!=0", v, most=1), regs["A"])
        elif op == 0x45 or op == 0x4D:                          # RETN gives the interrupts back as they were before the NMI
            state.cycles += 14
            if op == 0x45:
                v = self.pop()
                self.do("IFF=IFF2")
                state.enabled = None
                self.leave(self.flags_word(v))
                return None
            return self.pop_address()
        elif op in (0x46, 0x56, 0x5E):
            pass
        elif op in (0xA0, 0xB0, 0xA8, 0xB8):
            way = -1 if op & 8 else 1
            count, source, to = self.get("BC"), self.get("HL"), self.get("DE")
            if op == 0xB0 and isinstance(count, int) and 1 <= count <= 32 and not self.single:
                self.do("MOVE({0},{1},{2})", source, to, count)
                self.set("HL", self.plus(source, count))
                self.set("DE", self.plus(to, count))
                self.set("BC", 0)
                state.cycles += 21 * count - 5
                return after
            self.store(to, self.load(source))
            self.set("HL", self.plus(source, way))
            self.set("DE", self.plus(to, way))
            count = self.plus(count, -1)
            self.set("BC", count)
            if op & 0x10:
                return count, (pc, 21, None), (after, 16, None)
            cycles = 16
        else:
            raise NotImplementedError(f"ed {op:02x}")
        state.cycles += cycles
        return after

    def indexed(self, pc, index):
        """The DD and FD instructions: the next one's address and the cycles"""
        regs, op = self.state.regs, self.fetch(pc + 1)
        v = regs[index]
        y, z = op >> 3 & 7, op & 7
        if op == 0x21:
            regs[index] = self.fetch_word(pc + 2)
            return pc + 4, 14
        if op == 0x22:
            self.store_word(self.fetch_word(pc + 2), v)
            return pc + 4, 20
        if op == 0x2A:
            regs[index] = self.load_word(self.fetch_word(pc + 2))
            return pc + 4, 20
        if op in (0x23, 0x2B):
            regs[index] = self.plus(v, 1 if op == 0x23 else -1)
            return pc + 2, 10
        if op & 0xCF == 0x09:
            name = ("BC", "DE", index, "SP")[y >> 1]
            other = self.sp() if name == "SP" else self.get(name)
            if isinstance(other, int):                          # (a constant's place in a channel stays a constant)
                self.flags(self.value("{0}+{1}>>16", v, other, most=1))
                regs[index] = self.plus(v, other)
            else:
                regs[index] = self.add_words(v, other)
            return pc + 2, 15
        if op == 0xE5:
            self.push(v)
            return pc + 2, 15
        if op == 0xE1:
            regs[index] = self.flags_word(self.pop())
            return pc + 2, 14
        if op == 0xE9:
            return v, 8
        offset = self.fetch(pc + 2)
        at = self.plus(v, (offset ^ 0x80) - 0x80)
        if op == 0xCB:
            return pc + 4, 20 if self.bits(self.fetch(pc + 3), 6, at) == 1 else 23
        if op == 0x36:
            self.store(at, self.fetch(pc + 3))
            return pc + 4, 19
        if op in (0x34, 0x35):
            self.store(at, self.step(self.load(at), 1 if op == 0x34 else -1))
            return pc + 3, 23
        if op >> 6 == 1 and (y == 6) != (z == 6):
            self.set_eight(y, self.eight(z, at), at)
            return pc + 3, 19
        if op >> 6 == 2 and z == 6:
            self.alu(y, self.load(at))
            return pc + 3, 19
        raise NotImplementedError(f"{index} {op:02x}")


class Driver:
    """The Z80 with the driver in it, and the T6W28 it writes to"""
    def __init__(self, rom):
        self.rom = rom
        at = DRIVER - ROM_AT
        self.code = rom[at:at + DRIVER_SIZE]
        self.ram = bytearray(0x10000)                           # over the 4 KB: 0, but the byte the two CPUs share, at 8000h
        self.chip, self.latch = [], [0, 0]
        space = self.space = {"RAM": self.ram, "PSG": self.psg, "IO": self.io, "MOVE": self.move, "LIMIT": 0}
        self.translator = Translator(self.code, space)
        self.power()

    def byte(self, at):
        return self.rom[at - ROM_AT]

    def word(self, at):
        return self.byte(at) | self.byte(at + 1) << 8

    def long(self, at):
        return self.word(at) | self.word(at + 2) << 16

    # ---- what the driver's pieces call

    def psg(self, side, v):
        """The T6W28: 4001 the left volumes and the tones, 4000 the right volumes and the noise (its own period: tone 2's register)"""
        chip = self.chip
        if v & 0x80:
            register = self.latch[side] = v >> 4 & 7
        else:
            register = self.latch[side]
        channel = register >> 1
        if register & 1:
            chip[(5 if side else 9) + channel] = v & 15
        elif channel == 3:
            if not side:
                chip[4], chip[13] = v & 7, 1
        elif side or channel == 2:
            place = channel if side else 3
            chip[place] = chip[place] & 0x3F0 | v & 15 if v & 0x80 else chip[place] & 15 | (v & 0x3F) << 4

    def io(self, at, v):
        if at in (0x4000, 0x4001):
            self.psg(at & 1, v)
        elif at == 0x8000:
            self.ram[at] = v

    def move(self, source, to, count):
        """LDIR"""
        ram = self.ram
        if source < to < source + count or to + count > RAM_SIZE:
            for i in range(count):
                if to + i < RAM_SIZE:
                    ram[to + i] = ram[source + i]
        else:
            ram[to:to + count] = ram[source:source + count]

    # ---- the machine

    def copy(self, source, to, count):
        fits = max(0, min(count, RAM_SIZE - to))
        self.ram[to:to + fits] = self.rom[source - ROM_AT:source - ROM_AT + fits]
        return to + count

    def power(self):
        """As spa's LoadSoundDriver leaves it, and its first ticks"""
        self.ram[:] = bytes(len(self.ram))
        self.chip[:] = [0] * 5 + [15] * 8 + [0]
        self.latch[:] = 0, 0
        self.copy(DRIVER, 0, DRIVER_SIZE)
        self.copy(COMMANDS + 2, DRIVER_SIZE + 6, self.word(COMMANDS))
        self.space.update(A=0xFF, FC=1, FZ=0, FS=0x80, BC=0, DE=0, HL=0, IX=0, IY=0, SP=0xDFF0, A_=0, FC_=0, FZ_=1, FS_=0, BC_=0, DE_=0, HL_=0,
                          IFF=0, IFF2=0, INT=False, CYCLES=0)
        self.pc, self.next, self.nmi = 0, TICK, False
        for _ in range(3):
            self.tick()

    def interrupt(self, at, cycles):
        space, ram = self.space, self.ram
        sp = space["SP"] = space["SP"] - 2 & 0xFFFF
        if sp < RAM_SIZE - 1:
            ram[sp], ram[sp + 1] = self.pc & 255, self.pc >> 8
        space["IFF"] = 0
        space["CYCLES"] += cycles
        self.pc = at

    def tick(self):
        """Up to the next tick of the timer, which interrupts"""
        space, ram, end, pc = self.space, self.ram, self.next, self.pc
        long, single = self.translator.pieces
        space["INT"], space["LIMIT"] = True, end - MARGIN
        near = end - MARGIN
        while (cycles := space["CYCLES"]) < end:
            if self.nmi:
                self.nmi, self.pc, space["IFF2"] = False, pc, space["IFF"]
                self.interrupt(0x66, 11)
                pc = self.pc
            elif space["INT"] and space["IFF"]:
                self.pc, space["INT"], space["IFF2"] = pc, False, 0
                self.interrupt(0x38, 13)
                pc = self.pc
            elif pc == MAIN_LOOP and ram[0xC8] == ram[0xC9] and ram[0xC3] == space["A_"] and not space["INT"] and end - cycles > IDLE:
                space["LIMIT"] = 0                              # nothing to do: once around, and as many times as there are
                while True:
                    pc = (long[pc] or self.translator.piece(pc, False))()
                    if pc == MAIN_LOOP:
                        break
                around = space["CYCLES"] - cycles
                space["CYCLES"] += (end - 1 - space["CYCLES"]) // around * around
                space["LIMIT"] = near
            elif cycles < near:
                pc = (long[pc] or self.translator.piece(pc, False))()
            else:
                pc = (single[pc] or self.translator.piece(pc, True))()
        self.pc, self.next = pc, end + TICK

    def load(self, group):
        """spa's LoadSoundGroup: the sounds' numbers, in the order of the driver's commands"""
        listed = self.long(GROUP_LIST + group * 4)
        if not listed:
            return []
        self.copy(listed, DRIVER_SIZE, 6)
        at, to = listed + 7, self.word(listed)
        for _ in range(self.byte(listed + 6)):
            to = self.copy(INSTRUMENTS + ((self.word(at) ^ 0x8000) - 0x8000) * 4, to, 4)
            at += 2
        to, sounds = self.word(listed + 2), []
        while sound := self.long(at):
            tail = self.byte(at + 4)
            at += 5
            sounds.append(self.word(sound))
            head = self.byte(sound + 2)
            body = (self.word(sound + 3) & 0x3FFF) - head - tail
            to = self.copy(sound + 3, to, head)
            to = self.copy(at, to, tail)
            at += tail
            to = self.copy(sound + 3 + head + tail, to, body)
        return sounds

    def play(self, number, group, place):
        """A sound from its command to its end or its loop: sound_ID.json's text"""
        self.power()
        self.load(group)
        for _ in range(4):
            self.tick()
        ram, chip, space = self.ram, self.chip, self.space
        ram[0x8000], self.nmi = place * 2, True
        song = number < 0x80
        playing, channels = (0xDA, 0xDE) if song else (0xDB, 0xDE + 4 * 30)
        lines, seen, loop, last, kept, text = [], {}, -1, None, None, ""
        for t in range(LONGEST):
            self.tick()
            if chip != kept:
                kept = chip[:]
                text = "[" + ",".join(map(str, chip)) + "]"
            lines.append(text)
            chip[13] = 0
            if t > 8 and not ram[playing]:
                break
            # the same place in the streams and the same state of the channels: it loops from there (an effect with its tempo's
            # count too; a song's, which goes on through the loop, is less than a tick)
            key = bytes(ram[channels:channels + 120] + ram[0x1CF:0x243] + (b"" if song else ram[0xC0:0xC3]))
            if key == last:
                continue
            last = key
            if t > 8 and key in seen:
                loop = seen[key] + 1
                break
            seen[key] = t
        for covered in self.translator.covers.values():         # (what was translated is still what is there)
            if any(ram[at] != self.code[at] for at in covered):
                raise RuntimeError(f"sound {number:x}: the driver wrote over its code")
        priority = 0 if song else ram[0x6D0]
        return f'{{"id":{number},"group":{group},"loop":{loop},"priority":{priority},"ticks":[{",".join(lines)}]}}'


def sounds_of(rom):
    """Each sound once, with its group and its place there: the songs first, which take longer. The acts' groups go first (songs
    32h to 3Dh): an effect's priority is its group's, and the jump's is 31 in the acts, 1 with the extra life's song"""
    driver, found = Driver(rom), {}
    for group in sorted(range(GROUPS), key=lambda group: not 16 <= group < 28):
        for place, number in enumerate(driver.load(group)):
            found.setdefault(number, (number, group, place))
    return sorted(found.values(), key=lambda sound: sound[0] >= 0x80)


_driver = None                                                  # each process has its own


def _start(rom):
    global _driver
    _driver = Driver(rom)


def _play(sound, out):
    Path(out, f"sound_{sound[0]:03x}.json").write_text(_driver.play(*sound), encoding="ascii", newline="")


def make(rom, out, workers=None, only=None):
    """Writes the sounds of the cartridge's dump into the folder `out`; `workers` processes (1: none but this one), `only` some of
    the sounds' numbers. How many there are. (In a frozen program its main has to call multiprocessing.freeze_support() first.)"""
    if len(rom) != ROM_SIZE:
        raise ValueError(f"the cartridge's dump has {len(rom)} bytes, not {ROM_SIZE}")
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    sounds = [sound for sound in sounds_of(rom) if only is None or sound[0] in only]
    workers = min(workers or os.cpu_count() or 1, 16, len(sounds))
    if workers <= 1:
        _start(rom)
        for sound in sounds:
            _play(sound, out)
    else:
        with ProcessPoolExecutor(workers, initializer=_start, initargs=(rom,)) as pool:
            for job in [pool.submit(_play, sound, out) for sound in sounds]:
                job.result()
    return len(sounds)


if __name__ == "__main__":                      # DUMP OUT K N: the sounds K, K + N... (make_rom.py runs some of these at once)
    import sys
    dump, part, parts = Path(sys.argv[1]).read_bytes(), int(sys.argv[3]), int(sys.argv[4])
    make(dump, Path(sys.argv[2]), 1, {sound[0] for sound in sounds_of(dump)[part::parts]})
