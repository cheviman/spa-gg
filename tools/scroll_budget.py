#!/usr/bin/env python3
"""Simulate the Game Gear tile cache along recorded camera paths to size the per-flush upload cap.

Run: py tools/scroll_budget.py [--only NAME ...] [--margin M ...] [--cap N ...] [--threads 12]
"""
import argparse
import json
import struct
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
RECORDINGS = [("objects_1-1", "neo_south_island_act1"), ("objects_1-2", "neo_south_island_act2"),
  ("objects_2-1", "secret_plant_act1"), ("objects_2-2", "secret_plant_act2"), ("objects_3-1", "cosmic_casino_act1"),
  ("objects_3-2", "cosmic_casino_act2"), ("objects_4-1", "aquatic_relix_act1"), ("objects_4-2", "aquatic_relix_act2"),
  ("objects_5-1", "sky_chase"), ("objects_5-2", "aerobase"), ("objects_6-1", "gigantic_angel_act1"),
  ("objects_6-2", "gigantic_angel_act2")]


def load_act(act):
    level_dir = HERE / "build" / "levels" / act
    info = json.loads((level_dir / "info.json").read_text())
    W, H = info["size"]
    blocks_data = (level_dir / "blocks.bin").read_bytes()
    map_data = (level_dir / "map.bin").read_bytes()
    n_blocks = len(blocks_data) // 32
    blocks = [struct.unpack_from("<16H", blocks_data, i * 32) for i in range(n_blocks)]
    map_flat = struct.unpack("<%dH" % (len(map_data) // 2), map_data)
    W32 = W // 32
    cell_tile = []
    for cy in range(H // 8):
        row = []
        for cx in range(W // 8):
            entry = blocks[map_flat[(cy // 4) * W32 + cx // 4]][(cy % 4) * 4 + cx % 4]
            row.append(entry & 0xFFF)
        cell_tile.append(row)
    return W, H, cell_tile


def load_camera(recording):
    dump_dir = HERE / "build" / "ref" / "dumps" / recording
    files = sorted(dump_dir.iterdir(), key=lambda p: int(p.name.split("_")[0]))
    cameras = []
    for f in files:
        d = f.read_bytes()
        px, py = struct.unpack_from("<hh", d, 0x106C)
        cameras.append((px, py))
    return cameras


def simulate(W, H, cell_tile, cameras, M, N):
    W8 = W // 8
    H8 = H // 8
    resets = 0
    steps = 0
    uploads_list = []
    entered_max = 0
    pending_max = 0
    late_steps = 0
    late_cells = 0

    prev_gx = None
    prev_gy = None
    prev_wx0 = prev_wx1 = prev_wy0 = prev_wy1 = None
    prev_cells = None
    count = {}
    uploaded = set()
    pending = []
    first = True

    for px, py in cameras:
        gx = min(max(px, 0), W - 168)
        gy = min(max(H - 0x94 - py, 0), H - 152)
        x0 = gx >> 3
        y0 = gy >> 3

        wx0 = max(0, x0 - M)
        wx1 = min(W8 - 1, x0 + 20 + M)
        wy0 = max(0, y0 - M)
        wy1 = min(H8 - 1, y0 + 18 + M)

        is_reset = (
            first
            or abs(gx - prev_gx) > 64
            or abs(gy - prev_gy) > 64
        )
        first = False

        if is_reset:
            resets += 1
            count = {}
            uploaded = set()
            pending = []
            new_cells = set()
            for cy in range(wy0, wy1 + 1):
                for cx in range(wx0, wx1 + 1):
                    t = cell_tile[cy][cx]
                    count[t] = count.get(t, 0) + 1
                    new_cells.add((cx, cy))
            uploaded = set(count.keys())
            prev_cells = new_cells
            prev_wx0 = wx0
            prev_wx1 = wx1
            prev_wy0 = wy0
            prev_wy1 = wy1
            prev_gx = gx
            prev_gy = gy
            continue

        steps += 1

        window_changed = (
            wx0 != prev_wx0 or wx1 != prev_wx1 or
            wy0 != prev_wy0 or wy1 != prev_wy1
        )

        if window_changed:
            new_cells = set()
            for cy in range(wy0, wy1 + 1):
                for cx in range(wx0, wx1 + 1):
                    new_cells.add((cx, cy))

            old_cells = prev_cells
            left = old_cells - new_cells

            for (cx, cy) in left:
                t = cell_tile[cy][cx]
                count[t] -= 1
                if count[t] == 0:
                    del count[t]
                    uploaded.discard(t)
                    if t in pending:
                        pending.remove(t)

            entered = 0
            for (cx, cy) in sorted(new_cells - old_cells):
                entered += 1
                t = cell_tile[cy][cx]
                if t not in count:
                    count[t] = 1
                    pending.append(t)
                else:
                    count[t] += 1

            entered_max = max(entered_max, entered)
            prev_cells = new_cells
        else:
            entered = 0

        up = min(N, len(pending))
        for i in range(up):
            uploaded.add(pending[i])
        pending = pending[up:]

        uploads_list.append(up)
        pending_max = max(pending_max, len(pending))

        late = 0
        for cy in range(y0, y0 + 19):
            for cx in range(x0, x0 + 21):
                if cell_tile[cy][cx] not in uploaded:
                    late += 1
        if late:
            late_steps += 1
            late_cells += late

        prev_wx0 = wx0
        prev_wx1 = wx1
        prev_wy0 = wy0
        prev_wy1 = wy1
        prev_gx = gx
        prev_gy = gy

    if uploads_list:
        s = sorted(uploads_list)
        a = s[len(s) // 2]
        b = s[min(len(s) - 1, len(s) * 99 // 100)]
        c = s[-1]
    else:
        a = b = c = 0

    d = entered_max
    e = pending_max

    return (f"{steps} steps, {resets} resets; "
            f"uploads p50 {a} p99 {b} max {c}; "
            f"cells max {d}; pending max {e}; "
            f"late {late_steps} steps {late_cells} cells")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--only", nargs="+", default=None)
    parser.add_argument("--margin", nargs="+", type=int, default=[0, 1, 2])
    parser.add_argument("--cap", nargs="+", type=int, default=[8, 12, 16, 999])
    parser.add_argument("--threads", type=int, default=12)
    args = parser.parse_args()

    margins = args.margin
    caps = args.cap

    recs = RECORDINGS if args.only is None else [r for r in RECORDINGS if r[0] in args.only]

    act_names = list(dict.fromkeys(r[1] for r in recs))
    act_data = {}
    for act in act_names:
        act_data[act] = load_act(act)

    rec_names = [r[0] for r in recs]
    with ThreadPoolExecutor(max_workers=args.threads) as pool:
        cam_results = list(pool.map(load_camera, rec_names))
    cam_data = dict(zip(rec_names, cam_results))

    jobs = []
    for rec_name, act in recs:
        for M in margins:
            for N in caps:
                jobs.append((rec_name, act, M, N))

    def run_job(job):
        rec_name, act, M, N = job
        W, H, cell_tile = act_data[act]
        cameras = cam_data[rec_name]
        result = simulate(W, H, cell_tile, cameras, M, N)
        return f"{rec_name} margin {M} cap {N}: {result}"

    t0 = time.time()
    with ThreadPoolExecutor(max_workers=args.threads) as pool:
        results = list(pool.map(run_job, jobs))

    for line in results:
        print(line, flush=True)

    elapsed = time.time() - t0
    print(f"{elapsed:.1f} s", file=sys.stderr, flush=True)


if __name__ == "__main__":
    main()
