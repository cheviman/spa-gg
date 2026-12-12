"""Generate the data for a Game Gear test ROM that runs spa's decompiled C (plan stage 5; tools/build.py --test-spa).

Reads a hand-over (handover_state.bin, handover_run.txt, dumps/), simulates a
control/poke script, and writes the C arrays the test ROM checks against.

Files written into the output directory:
  spa_test_data.h, spa_test_data.c, spa_test_bank<N>.c, spa_test_bank<N+1>.c,
  spa_test_bank<N+2>.c

Usage: py tools/make_spa_test.py --first-bank N --last-frame L -o DIR
       [--ref DIR] [--script FILE]
"""
import argparse
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

INPUT_BITS = {
    "up": 0x01,
    "down": 0x02,
    "left": 0x04,
    "right": 0x08,
    "a": 0x10,
    "b": 0x20,
    "option": 0x40,
    "power": 0x80,
}

CHIP_HEADING = "# the TMP95C061's devices (ngp/tmp95c061.h)"

MAIN_RAM_SIZE = 0x3000
SOUND_RAM_SIZE = 0x1000
K2GE_SIZE = 0x4000
IO_SIZE = 0x40
HANDOVER_SIZE = 0x3000 + 0x1000 + 0x40 + 0x4000 + 8

FRAME_CLOCKS = 102485                # the console's master clocks a frame, a line, and VBLANK's line
LINE_CLOCKS = 515
VBLANK_LINE = 152

STACK_START = 0x2B4C
STACK_END = 0x2BFF

# the flash's save area (the board's, src/spa_test/flash.c), by its offset in the cartridge's space: ngpref keeps
# NGP_SAVE_SIZE bytes from 3F8000 (SaveBlock1 3F8000, SaveBlock2 3FA000) and dumps the first 16 KB of them
ROM = Path("D:/vs-cheviman/spa-decomp/rom/sonic.ngc")
SAVE_FIRST = 0x1F8000
SAVE_LAST = 0x1FFFFF
SAVE_DUMPED = 0x4000
SAVE_ROUND = 0x100                   # the kept parts in whole 256-byte pieces


def die(message):
    """Print an error message and stop."""
    sys.exit(message)


def parse_args():
    """Parse the command line and return the arguments."""
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ref", type=Path, default=Path("build/spatest/ref"),
                    help="hand-over directory (default build/spatest/ref)")
    ap.add_argument("--script", type=Path,
                    default=Path("D:/vs-cheviman/spa-decomp/tests/controls/objects_1-1.txt"),
                    help="control/poke script")
    ap.add_argument("--first-bank", type=int, required=True,
                    help="first of 3 Game Gear ROM banks the data goes in")
    ap.add_argument("--last-frame", type=int, required=True,
                    help="last frame checked")
    ap.add_argument("-o", type=Path, required=True, help="output directory")
    return ap.parse_args()


def read_handover_state(path):
    """Return the hand-over's state bytes, checking the size."""
    data = path.read_bytes()
    if len(data) != HANDOVER_SIZE:
        die("handover_state.bin is %d bytes, expected %d" % (len(data), HANDOVER_SIZE))
    return data


def parse_run_head(lines):
    """Return the time/next_second/clock/old_to3/flash values from the first lines."""
    head = {}
    for line in lines:
        line = line.strip()
        if not line or line.startswith("#"):
            break
        parts = line.split()
        head[parts[0]] = [int(v) for v in parts[1:]]
    for key in ("time", "next_second", "clock", "old_to3", "flash"):
        if key not in head:
            die("handover_run.txt is missing the '%s' line" % key)
    return head


def parse_chip_members(lines):
    """Return the TMP95C061 member lines as (name, [values]) pairs."""
    members = []
    in_section = False
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("#"):
            if in_section:
                break
            if stripped == CHIP_HEADING:
                in_section = True
            continue
        if not in_section or not stripped:
            continue
        parts = stripped.split()
        values = []
        for v in parts[1:]:
            try:
                values.append(int(v))
            except ValueError:
                die("handover_run.txt: bad value '%s' in member '%s'" % (v, parts[0]))
        members.append((parts[0], values))
    if not members:
        die("handover_run.txt has no TMP95C061 members")
    return members


def parse_script(path):
    """Return the script's events as (frame, line, action, args) tuples."""
    events = []
    last_frame = None
    for lineno, raw in enumerate(path.read_text().splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        frame_token = parts[0]
        if frame_token.startswith("+"):
            if last_frame is None:
                die("script line %d: '+N' before any frame number" % lineno)
            frame = last_frame + int(frame_token[1:])
        else:
            frame = int(frame_token)
        last_frame = frame
        action = parts[1]
        args = parts[2:]
        if action in ("press", "hold", "release", "poke"):
            events.append((frame, lineno, action, args))
        elif action == "end":
            continue
        else:
            die("script line %d: unknown action '%s'" % (lineno, action))
    events.sort(key=lambda e: (e[0], e[1]))
    return events


def simulate(script_events, first_frame, last_frame):
    """Return (controls at end of first_frame-1, event list) for frames first_frame..last_frame."""
    controls = 0
    release_at = {}
    applied = 0
    out_events = []
    handover_controls = 0
    prev_controls = 0
    for frame in range(0, last_frame + 1):
        for i in sorted(release_at):
            if release_at[i] and release_at[i] <= frame:
                controls &= ~INPUT_BITS[i]
                release_at[i] = 0
        while applied < len(script_events) and script_events[applied][0] <= frame:
            _, _, action, args = script_events[applied]
            if action == "press":
                bit = INPUT_BITS[args[0]]
                frames = int(args[1]) if len(args) > 1 else 4
                controls |= bit
                release_at[args[0]] = frame + frames
            elif action == "hold":
                controls |= INPUT_BITS[args[0]]
                release_at[args[0]] = 0
            elif action == "release":
                controls &= ~INPUT_BITS[args[0]]
                release_at[args[0]] = 0
            elif action == "poke":
                address = int(args[0], 16)
                value = int(args[1], 16)
                if frame >= first_frame:
                    out_events.append((frame, 1, value, address))
            applied += 1
        if frame == first_frame - 1:
            handover_controls = prev_controls = controls
        if frame >= first_frame:
            if controls != prev_controls:
                out_events.append((frame, 0, controls, 0))
            prev_controls = controls
    return handover_controls, out_events


def checksum(data, skip_stack=False):
    """Return (s2 << 16) | s1 over the bytes, skipping the stack range when asked."""
    s1 = 0
    s2 = 0
    for offset, b in enumerate(data):
        if skip_stack and STACK_START <= offset <= STACK_END:
            continue
        s1 = (s1 + b) & 0xFFFF
        s2 = (s2 + s1) & 0xFFFF
    return (s2 << 16) | s1


def compute_frame_sums(args):
    """Read four dump files for one frame and return (frame, (sum_main, sum_sound, sum_k2ge, sum_io))."""
    ref_dir, frame = args
    main_ram = ref_dir / "dumps" / ("%d_main_ram.bin" % frame)
    if not main_ram.exists():
        die("missing dump file %s" % main_ram)
    sound_ram = ref_dir / "dumps" / ("%d_sound_ram.bin" % frame)
    if not sound_ram.exists():
        die("missing dump file %s" % sound_ram)
    k2ge = ref_dir / "dumps" / ("%d_k2ge.bin" % frame)
    if not k2ge.exists():
        die("missing dump file %s" % k2ge)
    io = ref_dir / "dumps" / ("%d_io.bin" % frame)
    if not io.exists():
        die("missing dump file %s" % io)
    main_data = main_ram.read_bytes()
    sound_data = sound_ram.read_bytes()
    k2ge_data = k2ge.read_bytes()
    io_data = io.read_bytes()
    sums = (checksum(main_data, True), checksum(sound_data),
            checksum(k2ge_data), checksum(io_data))
    return frame, sums


def read_dumps(ref_dir, first_frame, last_frame):
    """Return {frame: (sum_main, sum_sound, sum_k2ge, sum_io)} computed in threads."""
    results = {}
    frames = list(range(first_frame, last_frame + 1))
    with ThreadPoolExecutor(16) as executor:
        for frame, sums in executor.map(compute_frame_sums, [(ref_dir, f) for f in frames]):
            results[frame] = sums
    return results


def byte_lines(data):
    """Return the data as lines of 16 '0xNN' entries."""
    lines = []
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join("0x%02X" % b for b in data[i:i + 16]))
    return ",\n".join(lines)


def save_parts(ref_dir, first_frame, last_frame):
    """the parts of the save area the program writes in the frames checked: where any of the save's dumps (the
    hand-over's frame and the frames checked) differ from the ROM, in whole SAVE_ROUND pieces, as [(first, size)];
    the board keeps only those (flash.c), and the hand-over's must be the ROM's (the board starts them so)"""
    rom = ROM.read_bytes()[SAVE_FIRST:SAVE_FIRST + SAVE_DUMPED]
    if (ref_dir / "dumps" / ("%d_save.bin" % (first_frame - 1))).read_bytes() != rom:
        die("the save area at the hand-over is not the ROM's: the board would need it")
    written = set()
    for frame in range(first_frame, last_frame + 1):
        save = (ref_dir / "dumps" / ("%d_save.bin" % frame)).read_bytes()
        written.update(offset // SAVE_ROUND for offset in range(SAVE_DUMPED) if save[offset] != rom[offset])
    parts = []
    for piece in sorted(written):
        if parts and parts[-1][0] + parts[-1][1] == SAVE_FIRST + piece * SAVE_ROUND:
            parts[-1][1] += SAVE_ROUND
        else:
            parts.append([SAVE_FIRST + piece * SAVE_ROUND, SAVE_ROUND])
    return parts or [[SAVE_FIRST, SAVE_ROUND]]


def write_header(path, head, first_frame, last_frame, controls, bank, event_count, parts):
    """Write spa_test_data.h."""
    clock = head["clock"]
    text = """/* tools/make_spa_test.py: the test ROM's constants, chip state and externs */
#ifndef SPA_TEST_DATA_H
#define SPA_TEST_DATA_H

#include <stdint.h>
#include "ngp/tmp95c061.h"

#define SPA_TEST_TIME %dULL
#define SPA_TEST_NEXT_SECOND %dULL
#define SPA_TEST_FIRST_FRAME %du
#define SPA_TEST_LAST_FRAME %du
#define SPA_TEST_OLD_TO3 %du
#define SPA_TEST_CLOCK_YEAR %du
#define SPA_TEST_CLOCK_MONTH %du
#define SPA_TEST_CLOCK_DAY %du
#define SPA_TEST_CLOCK_HOUR %du
#define SPA_TEST_CLOCK_MINUTE %du
#define SPA_TEST_CLOCK_SECOND %du
#define SPA_TEST_CONTROLS 0x%02Xu
#define SPA_TEST_MEMORY_BANK %d
#define SPA_TEST_VIDEO_BANK %d
#define SPA_TEST_CHECK_BANK %d
#define SPA_TEST_EVENT_COUNT %du

/* the flash's save area (offsets of the cartridge's space) and the parts of it the board keeps (flash.c) */
#define SPA_TEST_SAVE_FIRST 0x%06Xul
#define SPA_TEST_SAVE_LAST 0x%06Xul
#define SPA_TEST_SAVE_PARTS %du
#define SPA_TEST_SAVE_BYTES 0x%04Xu
#define SPA_TEST_SAVE_KEPT { %s }

typedef struct { uint32_t main_ram, sound_ram, k2ge, io; } spa_test_sum;

typedef struct { uint16_t frame; uint8_t kind; uint8_t value; uint16_t address; } spa_test_event;

#define SPA_TEST_EVENT_CONTROLS 0
#define SPA_TEST_EVENT_POKE 1

extern const ngp_tmp95c061 spa_test_chip;
extern const uint8_t spa_test_io[64];
extern const uint8_t spa_test_memory[16384];
extern const uint8_t spa_test_video[16384];
extern const spa_test_sum spa_test_sums[];
extern const spa_test_event spa_test_events[];

#endif /* SPA_TEST_DATA_H */
""" % (head["time"][0], head["next_second"][0], first_frame, last_frame,
       head["old_to3"][0], clock[0], clock[1], clock[2], clock[3], clock[4],
       clock[5], controls, bank, bank + 1, bank + 2, event_count,
       SAVE_FIRST, SAVE_LAST, len(parts), sum(size for _, size in parts),
       ", ".join("{ 0x%06Xul, 0x%04Xu }" % (first, size) for first, size in parts))
    path.write_text(text)


def write_data_c(path, members, io_bytes):
    """Write spa_test_data.c: the chip initializer and the I/O bytes."""
    lines = ["/* tools/make_spa_test.py: the hand-over's TMP95C061 state and I/O bytes */",
             '#include "spa_test_data.h"', "",
             "const ngp_tmp95c061 spa_test_chip = {"]
    for name, values in members:
        if len(values) == 1:
            lines.append("    .%s = %d," % (name, values[0]))
        else:
            lines.append("    .%s = { %s }," % (name, ", ".join(str(v) for v in values)))
    lines.append("};")
    lines.append("")
    lines.append("const uint8_t spa_test_io[64] = {")
    lines.append(byte_lines(io_bytes))
    lines.append("};")
    path.write_text("\n".join(lines) + "\n")


def write_bank(path, symbol, data):
    """Write a bank file holding one 16384-byte array."""
    lines = ["/* tools/make_spa_test.py: %s, 16384 bytes of the hand-over */" % symbol,
             '#include "spa_test_data.h"', "",
             "const uint8_t %s[16384] = {" % symbol,
             byte_lines(data),
             "};"]
    path.write_text("\n".join(lines) + "\n")


def write_check_bank(path, first_frame, last_frame, dumps, events):
    """Write spa_test_bank<N+2>.c: the per-frame sums and the event list."""
    lines = ["/* tools/make_spa_test.py: the per-frame checksums and the control/poke events */",
             '#include "spa_test_data.h"', "",
             "const spa_test_sum spa_test_sums[] = {"]
    for frame in range(first_frame, last_frame + 1):
        sums = dumps[frame]
        lines.append("    { 0x%08Xu, 0x%08Xu, 0x%08Xu, 0x%08Xu }, /* %d */" % (sums + (frame,)))
    lines.append("};")
    lines.append("")
    lines.append("const spa_test_event spa_test_events[] = {")
    if events:
        for frame, kind, value, address in events:
            lines.append("    { %d, %d, 0x%02X, 0x%04Xu }," % (frame, kind, value, address))
    else:
        lines.append("    { 0xFFFF, 0, 0, 0 }")
    lines.append("};")
    path.write_text("\n".join(lines) + "\n")


def main():
    """Read the hand-over, simulate the script and write the C files."""
    args = parse_args()
    ref_dir = args.ref
    out_dir = args.o
    out_dir.mkdir(parents=True, exist_ok=True)

    state = read_handover_state(ref_dir / "handover_state.bin")
    run_lines = (ref_dir / "handover_run.txt").read_text().splitlines()
    head = parse_run_head(run_lines)
    members = parse_chip_members(run_lines)
    script_events = parse_script(args.script)

    time_value = head["time"][0]
    # the first frame whose end (its VBLANK, line 152) comes after the hand-over: frame N's VBLANK is at
    # (N - 1) * FRAME_CLOCKS + VBLANK_LINE * LINE_CLOCKS (ngp/console.h); one the BIOS ended is the BIOS's dump
    first_frame = (time_value - VBLANK_LINE * LINE_CLOCKS) // FRAME_CLOCKS + 2
    last_frame = args.last_frame
    if last_frame < first_frame:
        die("last frame %d is before the hand-over's frame %d" % (last_frame, first_frame))

    controls, events = simulate(script_events, first_frame, last_frame)
    dumps = read_dumps(ref_dir, first_frame, last_frame)

    io_bytes = state[0x3000 + 0x1000:0x3000 + 0x1000 + 0x40]
    memory_bytes = state[0:0x3000 + 0x1000]
    video_bytes = state[0x3000 + 0x1000 + 0x40:0x3000 + 0x1000 + 0x40 + 0x4000]

    bank = args.first_bank
    parts = save_parts(ref_dir, first_frame, last_frame)
    write_header(out_dir / "spa_test_data.h", head, first_frame, last_frame,
                 controls, bank, len(events), parts)
    write_data_c(out_dir / "spa_test_data.c", members, io_bytes)
    write_bank(out_dir / ("spa_test_bank%d.c" % bank), "spa_test_memory", memory_bytes)
    write_bank(out_dir / ("spa_test_bank%d.c" % (bank + 1)), "spa_test_video", video_bytes)
    write_check_bank(out_dir / ("spa_test_bank%d.c" % (bank + 2)),
                     first_frame, last_frame, dumps, events)

    print("frames %d..%d, %d events, the save's %s kept, 5 files written to %s"
          % (first_frame, last_frame, len(events),
             ", ".join("%06X-%06X" % (0x200000 + first, 0x200000 + first + size - 1) for first, size in parts),
             out_dir))


if __name__ == "__main__":
    main()