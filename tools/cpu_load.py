"""How much of each game step Sonic Pocket Adventure's TLCS-900/H uses on the Neo Geo Pocket Color, act by act.

The game steps once every 2 VBLANKs (Gbl_FrameLoop: FrameWaitCnt = 2): WaitSomeFrames (system.c) spins at 200111
(cp (0x400a),W; jr C: until FrameInc reaches 2) and then at 20011C (cp (0x400a),0x00; jr Z: one frame more).
MAME's TLCS-900/H table (tlcs900/mame/900htbl.hxx) gives a turn of the first 4 + 2 (abs16) + 2 + 3 (jr taken) = 11
cycles, of the second 5 + 2 + 2 + 3 = 12. The reference (spa-decomp's build/bin/ngpref.exe, run as
tools/run_scenarios.py runs it, but with --timing console, the console's own pace) logs every read of FrameInc (--watch 400A 400A --watch-reads), so a frame's
idle cycles are its turns times their cost, and the rest of its 515 x 199 = 102,485 cycles is the game's work
(its code, the interrupts and the micro DMA). A step runs from one exit of the second wait (a read at 20011C
that finds FrameInc not 0) to the next. A second run watches the writes to LevelTime (67CC-67CD, counted only
while an act is played) and CurLevel (67D2), which tell the steps of each act.

Usage: py -u tools/cpu_load.py [--spa D:/vs-cheviman/spa-decomp] [--threads 8] [-o docs/cpu_load.txt] [scenario ...]
"""
import argparse
import statistics
import subprocess
import sys
import threading
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

FRAME = 515 * 199
WAIT1, WAIT2 = "200111", "20011C"
COST = {WAIT1: 11, WAIT2: 12}
LEVEL_TIME, CUR_LEVEL = ("0067CC", "0067CD"), "0067D2"
SCENARIOS = ["zone1", "zone2", "zone3", "zone4", "zone5", "zone6", "last_utopia", "chaotic_space", "special_stage"]
HERE = Path(__file__).resolve().parents[1]
print_lock = threading.Lock()


def say(text):
    with print_lock:
        print(text, flush=True)


def run(spa, scenario, first, last, reads, path):
    import run_scenarios  # run_scenarios.py's own command line for the reference (main put its folder in sys.path)
    cmd = run_scenarios.command_of(run_scenarios.REFERENCE, scenario, [], run_scenarios.CONTROLS)
    cmd[cmd.index("--timing") + 1] = "console"  # the console's pace: "frames" runs it as the C does, with no cycles
    cmd = cmd + ["--watch", first, last, str(path)] + (["--watch-reads"] if reads else [])
    done = subprocess.run(cmd, cwd=spa, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    if done.returncode:
        raise SystemExit(f"{scenario}: ngpref ended with {done.returncode}: {done.stderr[-400:]}")


def waits(path):
    """{frame: idle cycles} and the frames where the second wait ends."""
    idle = defaultdict(int)
    exits = []
    with open(path) as lines:
        for line in lines:
            frame, pc, kind, _, data = line.split()
            if kind != "R" or pc not in COST:
                continue
            frame = int(frame)
            idle[frame] += COST[pc]
            if pc == WAIT2 and data != "00":
                exits.append(frame)
    return idle, exits


def acts(path):
    """[(frame, CurLevel written)] and the frames where LevelTime is written."""
    levels, played = [], set()
    with open(path) as lines:
        for line in lines:
            frame, _, kind, address, data = line.split()
            if kind != "W":
                continue
            if address == CUR_LEVEL:
                levels.append((int(frame), int(data, 16)))
            elif address in LEVEL_TIME:
                played.add(int(frame))
    return levels, played


def measure(spa, scenario, work):
    took = time.perf_counter()
    reads, writes = work / f"{scenario}.reads", work / f"{scenario}.writes"
    run(spa, scenario, "400A", "400A", True, reads)
    run(spa, scenario, "67CC", "67D2", False, writes)
    ran = time.perf_counter()
    idle, exits = waits(reads)
    levels, played = acts(writes)
    reads.unlink()
    writes.unlink()
    steps = []
    for start, end in zip(exits, exits[1:]):
        frames = range(start, end)
        busy = sum(FRAME - idle.get(frame, 0) for frame in frames)
        level = None
        for frame, value in levels:
            if frame <= start:
                level = value
        steps.append((start, end - start, busy, level, any(frame in played for frame in frames)))
    say(f"{scenario}: {len(steps)} steps, ran {ran - took:.0f} s, read {time.perf_counter() - ran:.0f} s")
    return steps


def summary(name, steps):
    loads = sorted(busy / (2 * FRAME) for _, _, busy, _, _ in steps)
    long = sum(1 for _, frames, _, _, _ in steps if frames > 2)
    p90 = statistics.quantiles(loads, n=10, method="inclusive")[8] if len(loads) > 1 else loads[0]
    worst = max(steps, key=lambda step: step[2])
    return (f"{name:<28} {len(steps):>5} {statistics.median(loads):>7.1%} {p90:>7.1%} {loads[-1]:>7.1%}"
            f" {worst[2]:>8,} {long:>5}  (heaviest at frame {worst[0]})")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--spa", default="D:/vs-cheviman/spa-decomp")
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("-o", "--out", default=str(HERE / "docs" / "cpu_load.txt"))
    parser.add_argument("scenarios", nargs="*", default=SCENARIOS)
    args = parser.parse_args()
    spa = Path(args.spa)
    sys.path.insert(0, str(spa / "tools"))
    import run_scenarios  # noqa: F401  (once, before the threads)
    work = HERE / "build" / "cpu_load"
    work.mkdir(parents=True, exist_ok=True)
    took = time.perf_counter()
    with ThreadPoolExecutor(args.threads) as pool:
        results = list(pool.map(lambda scenario: measure(spa, scenario, work), args.scenarios))
    out = [f"Steps of 2 frames ({2 * FRAME:,} cycles at 6.144 MHz): the share the game uses (median, 90th percentile,",
           "heaviest), the heaviest step's cycles, and the steps that took more than 2 frames.",
           "", f"{'':<28} {'steps':>5} {'median':>7} {'p90':>7} {'max':>7} {'cycles':>8} {'long':>5}"]
    for scenario, steps in zip(args.scenarios, results):
        by_level = defaultdict(list)
        for step in steps:
            if step[4]:
                by_level[step[3]].append(step)
        out.append(summary(f"{scenario} (all)", steps))
        for level in sorted(by_level, key=lambda value: -1 if value is None else value):
            name = "?" if level is None else f"{level:02X}"
            out.append(summary(f"  played, CurLevel {name}", by_level[level]))
    text = "\n".join(out) + "\n"
    Path(args.out).write_text(text, encoding="utf-8", newline="\n")
    print(text)
    say(f"all: {time.perf_counter() - took:.0f} s")


if __name__ == "__main__":
    main()
