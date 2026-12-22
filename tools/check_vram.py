"""py tools/check_vram.py ROM NOI ACT SCRIPT FRAME...: the screen's 21x19 cells in VRAM against the act (build/levels/ACT), at
each frame: the name table's bits and the tile's 32 bytes; a ring's cell may show any of its 4 frames or what is under it"""
import json, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

rom, noi, act, script, *frames = sys.argv[1:]
HERE = Path(__file__).resolve().parent.parent
folder = HERE / "build" / "levels" / act
out = HERE / "build" / "check_vram"
out.mkdir(exist_ok=True)
info = json.loads((folder / "info.json").read_text())
read = lambda name: (folder / name).read_bytes()
words = lambda name: memoryview(read(name)).cast("H")
tiles, blocks, level_map, gone = read("tiles.bin"), words("blocks.bin"), words("map.bin"), words("ring_gone.bin")
wide, rings = info["blocks wide"], info["ring tiles"]
first = info["tiles"] - 4 * rings               # the first ring tile
sym = {m[1]: int(m[2], 16) for m in re.finditer(r"DEF (_\w+) 0x([0-9A-Fa-f]+)", Path(noi).read_text())}
tile = lambda n: tiles[n * 32:n * 32 + 32]


def check(frame):
    stem = out / f"{Path(script).stem}_{frame}"
    subprocess.run(["node", HERE / "tools/ggrun.mjs", rom, "--frames", str(int(frame) + 1), "--script", script,
                    "--vram", frame, f"{stem}.vram", "--ram", f"{stem}.ram"], check=True, capture_output=True,
                   stdin=subprocess.DEVNULL)
    vram, ram = Path(f"{stem}.vram").read_bytes(), Path(f"{stem}.ram").read_bytes()
    word = lambda name: int.from_bytes(ram[sym[name] - 0xC000:sym[name] - 0xBFFE], "little")
    x0, y0, bad = word("_shown_x") >> 3, word("_shown_y") >> 3, []
    for y in range(y0, y0 + 19):
        for x in range(x0, x0 + 21):
            entry = blocks[level_map[(y >> 2) * wide + (x >> 2)] * 16 + (y & 3) * 4 + (x & 3)]
            n = entry & 0xFFF
            can = [(entry, n)]
            if n >= first:
                can = [(entry, n + k * rings) for k in range(4)] + [(gone[n - first], gone[n - first] & 0xFFF)]
            at = 0x3800 + (y % 28 * 32 + x % 32) * 2
            shown = vram[at] | vram[at + 1] << 8
            pattern = vram[(shown & 511) * 32:(shown & 511) * 32 + 32]
            if not any(e >> 11 & 0x1E == shown >> 8 & 0x1E and pattern == tile(t) for e, t in can):
                bad.append((x, y))
    return frame, x0, y0, bad


with ThreadPoolExecutor(12) as pool:
    wrong = 0
    for frame, x0, y0, bad in pool.map(check, frames):
        wrong += bool(bad)
        if bad:
            print(f"frame {frame}, camera cell ({x0}, {y0}): {len(bad)} cells differ, first {bad[:6]}")
print(f"{len(frames) - wrong} of {len(frames)} frames as the act")
sys.exit(wrong > 0)
