"""Moves each act's level along the camera of spa's recording of it (tools/build.py --campath: the Game Gear's camera
from spa's, one step a dump) and checks what the screen shows: every PNG the runner writes must be the act at the
camera the flush set (tools/check_screens.py), the flush must stay in VBLANK (the runner's --vdp log: no write while
the screen is drawn), and the window brought whole (a jump past JUMP cells, the screen off for a frame) is counted.
A screen that differs right after a jump is the black frame and is counted apart. One line per recording.

Usage: py -u tools/check_campath.py [RECORDING ...] [--threads 12] [--png-every 2] [--steps N]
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
JUMP_FRAMES = 20
RECORDINGS = {"objects_1-1": "neo_south_island_act1", "objects_1-2": "neo_south_island_act2",
              "objects_2-1": "secret_plant_act1", "objects_2-2": "secret_plant_act2",
              "objects_3-1": "cosmic_casino_act1", "objects_3-2": "cosmic_casino_act2",
              "objects_4-1": "aquatic_relix_act1", "objects_4-2": "aquatic_relix_act2",
              "objects_5-1": "sky_chase", "objects_5-2": "aerobase",
              "objects_6-1": "gigantic_angel_act1", "objects_6-2": "gigantic_angel_act2"}


def build(recording, steps):
    folder = HERE / "build" / "campath" / recording
    folder.mkdir(parents=True, exist_ok=True)
    command = [sys.executable, HERE / "tools" / "build.py", "--act", RECORDINGS[recording], "--campath", recording]
    subprocess.run(command, check=True, capture_output=True)
    shutil.copy2(HERE / "build" / "spa-gg.gg", folder / "spa-gg.gg")
    shutil.copy2(HERE / "build" / "rom" / "spa-gg.noi", folder / "spa-gg.noi")
    steps_made = int(next(line.split()[2] for line in (HERE / "build" / "gen" / "campath.h").read_text().splitlines()
                          if line.startswith("#define CAMPATH_STEPS")))
    return min(steps_made, steps) if steps else steps_made


def parse_noi(folder):
    return {line.split()[1][1:]: int(line.split()[2], 16)
            for line in (folder / "spa-gg.noi").read_text().splitlines() if line.startswith("DEF _")}


def run(recording, steps, png_every):
    folder = HERE / "build" / "campath" / recording
    noi = parse_noi(folder)
    for old in list(folder.glob("frame_*.png")) + list(folder.glob("want_*.png")):
        old.unlink()
    first, last = noi["camera_x"], noi["level_jumps"] + 1        # level.c's camera_x to level_jumps
    frames = steps * 2 + 400                                      # a step overrunning waits for the next VBLANK
    wait = noi["SMS_waitForVBlank"]
    subprocess.run(["node", HERE / "tools" / "ggrun.mjs", str(folder / "spa-gg.gg"), "--frames", str(frames),
                    "--png-every", str(png_every), "--png-dir", str(folder),
                    "--watch", f"{first:X}", f"{last:X}", str(folder / "watch.txt"),
                    "--cycles", str(folder / "cycles.txt"),
                    "--idle", ",".join(f"{wait + o:X}" for o in (4, 7, 9)), "--vdp", str(folder / "vdp.txt")],
                   check=True, capture_output=True)
    result = subprocess.run([sys.executable, HERE / "tools" / "check_screens.py", str(HERE / "build" / "levels" /
                             RECORDINGS[recording]), str(folder), "--shown", hex(noi["shown_x"]),
                             "--watch-first", f"{first:X}"], capture_output=True, text=True)
    watch = {int(f): bytes.fromhex(h) for f, h in (line.split() for line in (folder / "watch.txt").read_text().splitlines())}

    def value(frame, name):
        data = watch[frame]
        return int.from_bytes(data[noi[name] - first:noi[name] - first + 2], "little")

    # a jump brings the whole window with the screen off, which takes several frames: the screens and the VDP's
    # writes of the JUMP_FRAMES frames after the frame whose watch line counts it are the jump's
    jump_frames = {f + k for f in watch if f - 1 in watch and value(f, "level_jumps") != value(f - 1, "level_jumps")
                   for k in range(JUMP_FRAMES)}
    differ, after_jump = 0, 0
    for line in result.stdout.splitlines():
        if not line.startswith("frame_") or line.endswith(": 0 pixels differ"):
            continue
        frame = int(line.split(":")[0][6:12])
        if frame <= 20:                             # level_start's, the screen off
            continue
        if frame in jump_frames:
            after_jump += 1
        else:
            differ += 1
    shown = sum(1 for _ in folder.glob("frame_*.png"))
    display_writes = sum(1 for line in (folder / "vdp.txt").read_text().splitlines()
                         if int(line.split()[0]) > 20 and int(line.split()[0]) not in jump_frames
                         and (int(line.split()[1]) or int(line.split()[2])))
    busy = [int(line.split()[2]) for line in (folder / "cycles.txt").read_text().splitlines()]
    step_cycles = [busy[i] + busy[i + 1] for i in range(40, len(busy) - 1, 2)]
    jumps = value(max(watch), "level_jumps")
    failed = differ > 0 or display_writes > 0
    return (f"{recording}: {steps} steps, {shown} screens, {differ} differ, {after_jump} in the jumps; "
            f"{jumps} jumps; {display_writes} frames write in the display; step busy median "
            f"{int(statistics.median(step_cycles)):,} max {max(step_cycles):,}"), failed


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("recordings", nargs="*")
    parser.add_argument("--threads", type=int, default=12)
    parser.add_argument("--png-every", type=int, default=2)
    parser.add_argument("--steps", type=int, help="only the first N steps of each path")
    args = parser.parse_args()
    recordings = args.recordings or list(RECORDINGS)
    took = time.perf_counter()
    steps = []
    for recording in recordings:                   # one build at a time: build/gen is shared
        steps.append(build(recording, args.steps))
        print(f"{recording}: built, {steps[-1]} steps ({time.perf_counter() - took:.0f} s)", flush=True)
    with ThreadPoolExecutor(args.threads) as pool:
        results = list(pool.map(run, recordings, steps, [args.png_every] * len(recordings)))
    for line, _ in results:
        print(line)
    print(f"{time.perf_counter() - took:.0f} s")
    sys.exit(1 if any(failed for _, failed in results) else 0)


if __name__ == "__main__":
    main()
