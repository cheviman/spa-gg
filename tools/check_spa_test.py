"""Runs the test ROM (build/spa-test.gg, tools/build.py --test-spa) on HTMLGEAR and says how spa's C did (plan
stage 5): every frame the same as spa's, or the first one that is not and the bytes that differ, or where spa's C
stopped.

The ROM checks each frame's end itself (src/spa/test/board.c) and stops at the first frame not the same as spa's dumps
or after the last one. tools/ggrun.mjs runs it until it stops (--stop-when on the layer's spa_stopped), then writes
the cartridge's RAM (spa's 004000-00BFFF) and the system's RAM; the symbols' places come from the link's map. On a
frame not the same, the cartridge's RAM is compared with that frame's dumps (build/spatest/ref/dumps): spa's work RAM
(but its stack, 006B4C-006BFF), the Z80's RAM and the K2GE, byte by byte; the I/O is the board's (only its sum).

    py tools/check_spa_test.py [--frames 400000] [--show 40]
"""
import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
ROM = HERE / "build" / "spa-test.gg"
MAP = HERE / "build" / "spa_test" / "rel" / "spa-test.map"
DUMPS = HERE / "build" / "spatest" / "ref" / "dumps"
OUT = HERE / "build" / "spatest" / "run"

# src/spa/board.h's reasons
REASONS = {0: "still running", 1: "call_code: no routine at the address", 2: "call_code inside an object's routine",
           3: "ngp_object_end outside the object loop", 4: "ngp_restart with no entry's mark",
           5: "a call through a register to code no recording reached", 6: "a jump no recording took",
           7: "unreachable", 8: "the console's power off", 9: "a ROM struct larger than data_copy's buffers",
           10: "a read of the BIOS's space where table.c has no table", 11: "an interrupt's vector with no function",
           12: "a control register the runtime does not have", 13: "the sound CPU's program left its path",
           14: "a copy of code outside the work RAM", 15: "a flash write or erase outside the save the board keeps",
           0x80: "passed", 0x81: "a frame not the same as spa's"}
SUMS = ("main_ram", "sound_ram", "k2ge", "io")
STACK = range(0x6B4C, 0x6C00)                # spa's stack, which spa's checks skip too


def data_end():
    """the end of the Game Gear RAM's variables (the link map's areas at C000 and after): the stack must stay above"""
    end = 0xC000
    for line in MAP.read_text(encoding="utf-8", errors="replace").splitlines():
        words = line.split()
        if len(words) >= 3 and words[0].startswith("_") and len(words[1]) == 8 and len(words[2]) == 8:
            start, size = int(words[1], 16), int(words[2], 16)
            if 0xC000 <= start < 0xE000:
                end = max(end, start + size)
    return end


def symbols(names):
    """{name: address} of the C symbols in the link's map (lines '     0000C31A  _spa_stopped   layer')"""
    found = {}
    for line in MAP.read_text(encoding="utf-8", errors="replace").splitlines():
        words = line.split()
        if len(words) >= 2 and words[1].lstrip("_") in names and len(words[0]) == 8:
            found[words[1].lstrip("_")] = int(words[0], 16)
    missing = [name for name in names if name not in found]
    if missing:
        sys.exit(f"{MAP}: no {missing}")
    return found


def differences(have, want, base, skip=()):
    """[(spa's address, have, want)] of the bytes that differ"""
    return [(base + offset, a, b) for offset, (a, b) in enumerate(zip(have, want))
            if a != b and base + offset not in skip]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--frames", type=int, default=400000, help="the Game Gear's frames at most")
    parser.add_argument("--show", type=int, default=40, help="the differing bytes shown, at most")
    args = parser.parse_args()
    where = symbols(["spa_stopped", "spa_stopped_at", "spa_test_frame", "spa_test_have", "spa_test_want",
                     "spa_test_time", "spa_test_steps"])
    OUT.mkdir(parents=True, exist_ok=True)
    cart, ram = OUT / "cart_ram.bin", OUT / "ram.bin"
    command = ["node", HERE / "tools" / "ggrun.mjs", ROM, "--frames", str(args.frames),
               "--stop-when", f"{where['spa_stopped']:04X}", "--cart-ram", cart, "--ram", ram]
    print(" ".join(str(part) for part in command), flush=True)
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True)
    print(result.stdout + result.stderr, end="", flush=True)
    if result.returncode:
        sys.exit("ggrun failed")
    # the stack, which grows down to the variables (flash.c's kept save the last of them): a warning near them
    lowest = re.search(r"the stack down to ([0-9A-F]+)", result.stdout)
    if lowest and int(lowest.group(1), 16) < data_end() + 0x40:
        print(f"WARNING: the stack went down to {lowest.group(1)}, the variables end at {data_end():04X}")
    system = ram.read_bytes()

    def at(name, size):
        offset = where[name] - 0xC000
        return system[offset:offset + size]

    reason = at("spa_stopped", 1)[0]
    address = struct.unpack("<I", at("spa_stopped_at", 4))[0]
    frame = struct.unpack("<H", at("spa_test_frame", 2))[0]
    print(f"stopped: {REASONS.get(reason, reason)} ({address:06X}); the last frame checked {frame}, its end at "
          f"{struct.unpack('<Q', at('spa_test_time', 8))[0]:,} (master clocks), "
          f"{struct.unpack('<I', at('spa_test_steps', 4))[0]:,} steps of the console")
    if reason != 0x81:
        sys.exit(0 if reason == 0x80 else 1)
    have = struct.unpack("<4I", at("spa_test_have", 16))
    want = struct.unpack("<4I", at("spa_test_want", 16))
    print("sums not the same: " + ", ".join(f"{name} {a:08X} (spa's {b:08X})"
                                            for name, a, b in zip(SUMS, have, want) if a != b))
    memory = cart.read_bytes()
    found = (differences(memory[:0x3000], (DUMPS / f"{frame}_main_ram.bin").read_bytes(), 0x4000, STACK)
             + differences(memory[0x3000:0x4000], (DUMPS / f"{frame}_sound_ram.bin").read_bytes(), 0x7000)
             + differences(memory[0x4000:0x8000], (DUMPS / f"{frame}_k2ge.bin").read_bytes(), 0x8000))
    print(f"{len(found)} bytes not the same in frame {frame}" + (":" if found else ""))
    for spa_address, a, b in found[:args.show]:
        print(f"  {spa_address:06X}: {a:02X} (spa's {b:02X})")
    sys.exit(1)


if __name__ == "__main__":
    main()
