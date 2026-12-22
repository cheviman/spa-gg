"""convert_sound.py - The Pocket's music and effects as streams for the Game Gear's PSG (src/sound.c plays them, a step a VBLANK).

Of each sound tools/capture_sound.mjs caught (what spa's own driver writes to the T6W28, 244.9 times a second), the registers as
they are every 1/59.92 of a second, changed to the Game Gear's chip:
  - its clock is 3.579545 MHz, the T6W28's 3.072: the periods are 1.165 times as long; a tone under the PSG's lowest (a period
    over 1023) goes an octave up;
  - the T6W28's noise has a period of its own, the Game Gear's 3 fixed ones or tone 2's: a song's noise, which plays over
    tone 2's bass, takes the nearest fixed one; an effect's takes tone 2 too (its period exact, its volume off);
  - the two volumes of a channel are one, their mean, and the stereo register's bits when one side is off.
A stream: 80-FF and 40-7F, a byte for the PSG; 30-3F, the end of a frame, that many more to wait; 00, the end; 01 ADDRESS BANK,
go on from there (a song's loop); 02, go on in the next bank; 03 BITS, the stereo register; 08 COUNT ADDRESS, that many bytes
of this bank again (none of them a command below 30h).
  py tools/convert_sound.py CAPTURES OUT --first-bank N [--sega ROM]
"""
import argparse
import json
import math
import struct
from pathlib import Path

CLOCKS = 3579545 / 3072000
FRAME = (6144000 / 128 / 98 / 2) / (3579545 / 59736)          # the driver's ticks a Game Gear frame
BANK = 0x4000
SHORTEST = 6
SONGS, EFFECTS = 0x44 - 0x20, 0xDA - 0x80                     # the numbers' ranges: the table's entries
SEGA_AT, SEGA_SIZE = 0x37842, 13024                           # SegaSound's samples in the cartridge (8 bits, 8000 a second)


def mean_volume(left, right):
    if left == right or right == 15:
        return left
    if left == 15:
        return right
    level = (10 ** (-left / 10) + 10 ** (-right / 10)) / 2
    return min(14, round(-10 * math.log10(level)))


def frames_of(sound):
    """The PSG's registers at each frame: [tone 0, 1, 2, noise's control, the 4 volumes, the stereo's bits], and the loop's frame"""
    ticks, effect = sound["ticks"], sound["id"] >= 0x80
    count, loop = len(ticks), sound["loop"]
    if loop >= 0:
        start = round(loop / FRAME)
        total = start + max(1, round((count - loop) / FRAME))
        places = [min(count - 1, int((f + 1) * loop / start)) if f < start else
                  min(count - 1, loop + int((f - start + 1) * (count - loop) / (total - start))) for f in range(total)]
    else:
        start = -1
        places = [min(count - 1, int((f + 1) * FRAME)) for f in range(math.ceil(count / FRAME))]
    own_period = effect and all(min(t[7], t[11]) == 15 for t in ticks)      # (tone 2 is free: the noise can have it)
    out, up, held, before = [], [False] * 3, [0, 0, 0], 0
    tones, control = [0, 0, 0], 0
    for place in places:
        t = ticks[place]
        hit = any(line[13] for line in ticks[before:place + 1])
        before = place + 1
        left, right = t[5:9], t[9:13]
        volumes = [mean_volume(l, r) for l, r in zip(left, right)]
        stereo = 0xFF
        for c in range(4):
            if volumes[c] < 15:
                if left[c] == 15:
                    stereo &= ~(0x10 << c)
                if right[c] == 15:
                    stereo &= ~(1 << c)
        for c in range(3):
            if volumes[c] == 15:                                # (off: its period does not matter)
                continue
            period = t[c] * CLOCKS
            if period > 1023.5:
                up[c] = True
            elif up[c] and (period < 940 or abs(period / max(1, held[c]) - 1) > 0.05):
                up[c] = False
            held[c] = period
            tones[c] = max(1, round(period / 2 if up[c] else period)) if t[c] else 1
        if volumes[3] < 15:
            white, period = t[4] & 4, max(1, t[3] * CLOCKS)
            if t[4] & 3 != 3:
                period = 16 << (t[4] & 3)
            if own_period:
                control = white | 3
                tones[2] = min(1023, round(period))
            else:
                control = white | min(2, max(0, round(math.log2(period / 16))))
        out.append((*tones, control, *volumes, stereo, hit))
    return out, start


def stream_of(sound):
    """The stream as pieces: bytes, a frame's end always a piece's last; and the loop's piece"""
    frames, loop = frames_of(sound)
    pieces, now, loop_piece = [], [None] * 9, -1
    data = bytearray()
    for f, frame in enumerate(frames):
        if f == loop:
            loop_piece, now = len(pieces), [None] * 9           # all of it again: the loop comes from another state
        for c in range(3):
            if frame[4 + c] < 15 or (c == 2 and frame[7] < 15 and frame[3] & 3 == 3):
                if now[c] is None or now[c] >> 4 != frame[c] >> 4:
                    data += bytes([0x80 | c << 5 | frame[c] & 15, 0x40 | frame[c] >> 4])
                elif now[c] != frame[c]:
                    data.append(0x80 | c << 5 | frame[c] & 15)
                now[c] = frame[c]
        if frame[7] < 15 and (now[3] != frame[3] or (sound["id"] >= 0x80 and frame[9] and f)):
            data.append(0xE0 | frame[3])
            now[3] = frame[3]
        for c in range(4):
            if now[4 + c] != frame[4 + c] and (now[4 + c] is not None or frame[4 + c] < 15 or f == loop):
                data.append(0x90 | c << 5 | frame[4 + c])
            now[4 + c] = frame[4 + c]
        if now[8] != frame[8] and not (now[8] is None and frame[8] == 0xFF and f != loop):
            data += bytes([3, frame[8]])
        now[8] = frame[8]
        if not data and pieces and f != loop and pieces[-1][-1] < 0x3F:
            pieces[-1][-1] += 1
        else:
            data.append(0x30)
            pieces.append(data)
            data = bytearray()
    return pieces, loop_piece


class Banks:
    def __init__(self, first):
        self.first, self.banks = first, [bytearray()]

    def add(self, pieces, loop):
        """A stream put after the others, what is already in its bank not written again; its bank and address"""
        if len(self.banks[-1]) > BANK - 256:
            self.banks.append(bytearray())
        begin = place = None
        loop_at = None
        known, literal = {}, bytearray()

        def put(more):
            self.banks[-1] += more

        # the pieces are joined up to the loop's, then to the end: a repeat may go over several frames
        parts = [pieces] if loop < 0 else [pieces[:loop], pieces[loop:]]
        begin = (self.first + len(self.banks) - 1, 0x8000 + len(self.banks[-1]))
        run_from = len(self.banks[-1])                          # where the bytes with no command below 30h begin
        index = {}

        def note(bank, upto):
            for i in range(note.done, upto - SHORTEST + 1):
                index.setdefault(bytes(bank[i:i + SHORTEST]), []).append(i)
            note.done = max(note.done, upto - SHORTEST + 1)
        note.done = run_from
        spans = []                                              # commands' bytes: a repeat may not hold them
        for n, part in enumerate(parts):
            if n == len(parts) - 1 and loop >= 0:
                loop_at = (self.first + len(self.banks) - 1, 0x8000 + len(self.banks[-1]))
            data, stereo = bytearray(), []
            for piece in part:
                data += piece
            i = 0
            while i < len(data):
                bank = self.banks[-1]
                if len(bank) > BANK - 16:
                    bank.append(2)
                    self.banks.append(bytearray())
                    index, spans, note.done = {}, [], 0
                    if loop_at and loop_at[1] - 0x8000 >= BANK - 16:
                        loop_at = (self.first + len(self.banks) - 1, 0x8000)
                    continue
                if data[i] == 3:
                    spans.append((len(bank), len(bank) + 2))
                    bank += data[i:i + 2]
                    i += 2
                    continue
                note(bank, len(bank))
                best, at = 0, 0
                for start in index.get(bytes(data[i:i + SHORTEST]), []):
                    size = 0
                    while (size < 255 and i + size < len(data) and start + size < len(bank)
                           and data[i + size] == bank[start + size] and data[i + size] >= 0x30):
                        size += 1
                    limit = min((a for a, b in spans if b > start), default=len(bank))
                    size = min(size, limit - start)
                    if size > best:
                        best, at = size, start
                if best >= SHORTEST:
                    spans.append((len(bank), len(bank) + 4))
                    bank += bytes([8, best, at & 255, 0x80 | at >> 8])
                    i += best
                else:
                    bank.append(data[i])
                    i += 1
        if loop_at:
            put(bytes([1, loop_at[1] & 255, loop_at[1] >> 8, loop_at[0]]))
        else:
            put(b"\0")
        return begin, loop_at


def expand(banks, begin):
    """The stream as src/sound.c plays it, up to its end or its loop: for the check"""
    bank, at = begin[0] - banks.first, begin[1] - 0x8000
    out, back, left = bytearray(), 0, 0
    while True:
        value = banks.banks[bank][at]
        at += 1
        if left:
            left -= 1
        if value >= 0x30:
            out.append(value)
        elif value == 8:
            assert not left
            left = banks.banks[bank][at]
            back = at + 3
            at = banks.banks[bank][at + 1] | (banks.banks[bank][at + 2] & 0x7F) << 8
            continue
        elif value == 3:
            assert not left
            out += bytes([3, banks.banks[bank][at]])
            at += 1
        elif value == 2:
            bank, at = bank + 1, 0
        else:
            return bytes(out)
        if back and not left:
            at, back = back, 0


def sega(rom):
    """The SEGA voice: its samples, and for each of their values the 3 tones' volumes whose sum is nearest"""
    samples = rom[SEGA_AT:SEGA_AT + SEGA_SIZE]
    level = [10 ** (-v / 10) for v in range(15)] + [0]
    sums = sorted((level[a] + level[b] + level[c], a, b, c) for a in range(16) for b in range(a, 16) for c in range(b, 16))
    low, high = min(samples), max(samples)
    table = bytearray()
    for value in range(256):
        wanted = max(0, min(1, (value - low) / (high - low))) * 2.4
        _, a, b, c = min(sums, key=lambda s: abs(s[0] - wanted))
        table += bytes([0x90 | a, 0xB0 | b, 0xD0 | c, 0])
    return bytes(table), samples


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("captures", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--rom", type=Path, help="spa's cartridge, for the SEGA voice")
    args = parser.parse_args()
    out, args.out = args.out, args.captures / f"converted_{args.first_bank}"       # (--out is emptied by each build)
    args.out.mkdir(exist_ok=True)
    kept, stamp = args.out / "sound.stamp", f"{args.first_bank} {Path(__file__).stat().st_mtime_ns} {newest(args.captures)}"
    if not kept.exists() or kept.read_text() != stamp:
        for path in args.out.glob("sound_*"):
            path.unlink()
        convert(args)
        kept.write_text(stamp)
    for path in args.out.glob("sound_*"):
        (out / path.name).write_bytes(path.read_bytes())


def newest(captures):
    return max(path.stat().st_mtime_ns for path in captures.glob("sound_*.json"))


def convert(args):
    banks, table = Banks(args.first_bank), {}
    banks.banks[0] += bytes((SONGS + EFFECTS) * 5)               # the table's place
    for path in sorted(args.captures.glob("sound_*.json")):
        sound = json.loads(path.read_text())
        number = sound["id"]
        pieces, loop = stream_of(sound)
        mask = 0
        for piece in pieces:
            for value in piece:
                if value >= 0x80:
                    mask |= 1 << (value >> 5 & 3)
        begin, loop_at = banks.add(pieces, loop)
        assert expand(banks, begin) == b"".join(pieces), f"{number:x}"
        assert loop < 0 or expand(banks, loop_at) == b"".join(pieces[loop:]), f"{number:x}'s loop"
        table[number] = (*begin, mask, sound["priority"])
    voice, samples = sega(args.rom.read_bytes())
    last = args.first_bank + len(banks.banks)                   # the SEGA voice's bank
    entries = b"".join(struct.pack("<BHBB", *table.get(n, (0, 0, 0, 0)))
                       for n in [*range(0x20, 0x20 + SONGS), *range(0x80, 0x80 + EFFECTS)])
    banks.banks[0][:len(entries)] = entries
    for number, data in [(args.first_bank + n, bytes(b)) for n, b in enumerate(banks.banks)] + [(last, voice + samples)]:
        Path(args.out, f"sound_bank{number}.c").write_text(
            f"/* tools/convert_sound.py: bank {number} */\nconst unsigned char sound_{number}[] = {{\n"
            + "".join("\t" + ",".join(map(str, data[i:i + 32])) + ",\n" for i in range(0, len(data), 32)) + "};\n", newline="\n")
    Path(args.out, "sound_data.h").write_text(
        "/* tools/convert_sound.py: the sounds' streams (their bank, their address in slot 2), channels and priority */\n"
        "typedef struct { unsigned char bank; unsigned int at; unsigned char channels, priority; } Sound;\n"
        "/* at 8000h of SOUND_BANK: the songs from 20h, then, from SOUND_EFFECTS, the effects from 80h */\n"
        f"#define SOUND_BANK {args.first_bank}\n#define SOUND_EFFECTS {SONGS}\n"
        f"#define SEGA_BANK {last}\n#define SEGA_COUNT {len(samples)}\n#define SOUND_LAST_BANK {last}\n", newline="\n")
    print(f"{len(table)} sounds, {sum(map(len, banks.banks))} bytes, banks {args.first_bank} to {last}")


if __name__ == "__main__":
    main()
