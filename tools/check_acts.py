"""For every act of build/levels (or only the acts given), build a ROM with the camera starting at (0, 0), drive the
camera through the whole act with a serpentine script, and report one line per act.

Usage: py -u tools/check_acts.py [ACT ...] [--threads 16] [--png-every 50]
"""
import argparse
import json
import shutil
import statistics
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]


def build(act):
    took = time.perf_counter()
    subprocess.run([sys.executable, HERE / "tools" / "build.py", "--act", act, "--start", "0,0", "--free-camera"],
                   check=True, capture_output=True)
    dest = HERE / "build" / "acts" / act
    dest.mkdir(parents=True, exist_ok=True)
    shutil.copy2(HERE / "build" / "spa-gg.gg", dest / "spa-gg.gg")
    shutil.copy2(HERE / "build" / "rom" / "spa-gg.noi", dest / "spa-gg.noi")
    print(f"{act}: built ({time.perf_counter() - took:.0f} s)")


def serpentine(width, height):
    most_x = width - 168
    most_y = height - 152
    lines = [f"# check_acts: serpentine over {width}x{height}"]
    f = 120
    passes = most_y // 144 + 1 + (1 if most_y % 144 else 0)
    for p in range(passes):
        key = "right" if p % 2 == 0 else "left"
        lines.append(f"{f} hold {key}")
        f += (most_x // 8 + 2) * 2
        lines.append(f"{f} release {key}")
        if p != passes - 1:
            lines.append(f"{f} hold down")
            f += 18 * 2
            lines.append(f"{f} release down")
    f += 20
    lines.append(f"{f} end")
    return "\n".join(lines) + "\n", f


def parse_noi(folder):
    return {line.split()[1][1:]: int(line.split()[2], 16)
            for line in (folder / "spa-gg.noi").read_text().splitlines() if line.startswith("DEF _")}


MARGIN, WINDOW_W, WINDOW_H = 2, 25, 23           # level.c's window: the screen's 21x19 cells and MARGIN on each side


def window_at(c, cells, size):
    """level.c's window_at: the window's first cell for the camera's first cell c, kept in the act"""
    return 0 if c < MARGIN else min(c - MARGIN, cells - size)


def check_cache(act, noi, frames):
    info = json.loads((HERE / "build" / "levels" / act / "info.json").read_text())
    blocks_wide = info["blocks wide"]
    map_data = (HERE / "build" / "levels" / act / "map.bin").read_bytes()
    blocks_data = (HERE / "build" / "levels" / act / "blocks.bin").read_bytes()

    def cell(x, y):
        block = int.from_bytes(map_data[((y >> 2) * blocks_wide + (x >> 2)) * 2:((y >> 2) * blocks_wide + (x >> 2)) * 2 + 2], "little")
        return int.from_bytes(blocks_data[block * 32 + ((y & 3) * 4 + (x & 3)) * 2:block * 32 + ((y & 3) * 4 + (x & 3)) * 2 + 2], "little")

    watch = [line.split() for line in (HERE / "build" / "acts" / act / "watch.txt").read_text().splitlines()]
    cache_a = noi["cache_resident"]
    most_a = noi["cache_most"]
    full_a = noi["cache_full"]

    def value(frame, addr):
        row = watch[frame]
        data = bytes.fromhex(row[1])
        off = addr - noi["camera_x"]
        return int.from_bytes(data[off:off + 2], "little")

    bad = 0
    n = 0
    max_most = 0
    for i in range(20, frames):           # after level_start (the window brought row by row, the screen off)
        cx, cy = value(i, noi["camera_x"]), value(i, noi["camera_y"])
        if (cx, cy) != (value(i - 1, noi["camera_x"]), value(i - 1, noi["camera_y"])):
            continue
        n += 1
        tiles = set()
        left = window_at(cx >> 3, info["size"][0] // 8, WINDOW_W)
        top = window_at(cy >> 3, info["size"][1] // 8, WINDOW_H)
        for bx in range(left, left + WINDOW_W):
            for by in range(top, top + WINDOW_H):
                tiles.add(cell(bx, by) & 0xFFF)
        resident = value(i, cache_a)
        if len(tiles) != resident:
            bad += 1
        m = value(i, most_a)
        if m > max_most:
            max_most = m
    refused = value(frames - 1, full_a)
    return f"cache {bad} of {n} settled frames differ, most {max_most}, refused {refused}", bad, refused


def check_vdp(act, frames):
    lines = (HERE / "build" / "acts" / act / "vdp.txt").read_text().splitlines()
    count = 0
    for line in lines:
        parts = line.split()
        frame = int(parts[0])
        data = int(parts[1])
        regs = int(parts[2])
        if frame > 20 and (data > 0 or regs > 0):
            count += 1
    return f"{count} frames write in the display", count


def check_cycles(act, frames):
    lines = (HERE / "build" / "acts" / act / "cycles.txt").read_text().splitlines()
    busy = [int(line.split()[2]) for line in lines]
    steps = [busy[i] + busy[i + 1] for i in range(120, frames - 1, 2)]
    med = int(statistics.median(steps))
    mx = max(steps)
    return f"step busy median {med:,} max {mx:,}"


def run_act(act, png_every):
    folder = HERE / "build" / "acts" / act
    noi = parse_noi(folder)
    wait = noi["SMS_waitForVBlank"]
    idle = ",".join(f"{wait + o:X}" for o in (4, 7, 9))
    for old in folder.glob("frame_*.png"):
        old.unlink()
    info = json.loads((HERE / "build" / "levels" / act / "info.json").read_text())
    width, height = info["size"]
    text, frames = serpentine(width, height)
    first = noi["camera_x"]                         # level.c's camera_x to cache_full, one after another
    (folder / "script.txt").write_text(text)
    subprocess.run(["node", HERE / "tools" / "ggrun.mjs", str(folder / "spa-gg.gg"),
                    "--frames", str(frames), "--script", str(folder / "script.txt"),
                    "--png-every", str(png_every), "--png-dir", str(folder),
                    "--watch", f"{first:X}", f"{noi['cache_full'] + 1:X}", str(folder / "watch.txt"),
                    "--cycles", str(folder / "cycles.txt"),
                    "--idle", idle, "--vdp", str(folder / "vdp.txt")],
                   check=True, capture_output=True)
    result = subprocess.run([sys.executable, HERE / "tools" / "check_screens.py",
                             str(HERE / "build" / "levels" / act), str(folder),
                             "--shown", hex(noi["shown_x"]), "--watch-first", f"{noi['camera_x']:X}"],
                            capture_output=True, text=True)
    screens_line = result.stdout.strip().splitlines()[-1]
    cache_msg, cache_bad, cache_refused = check_cache(act, noi, frames)
    vdp_msg, vdp_count = check_vdp(act, frames)
    cycles_msg = check_cycles(act, frames)
    same, _, shown = screens_line.split()[:3]
    failed = cache_bad > 0 or cache_refused > 0 or vdp_count > 0 or same != shown
    return f"{act}: {screens_line}; {cache_msg}; {vdp_msg}; {cycles_msg}", failed


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("acts", nargs="*")
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--png-every", type=int, default=50)
    args = parser.parse_args()
    acts = args.acts
    if not acts:
        acts = sorted(p.name for p in (HERE / "build" / "levels").iterdir() if p.is_dir())
    took = time.perf_counter()
    for act in acts:
        build(act)
    with ThreadPoolExecutor(args.threads) as pool:
        results = list(pool.map(run_act, acts, [args.png_every] * len(acts)))
    for line, _ in results:
        print(line)
    print(f"{time.perf_counter() - took:.0f} s")
    sys.exit(1 if any(failed for _, failed in results) else 0)


if __name__ == "__main__":
    main()
