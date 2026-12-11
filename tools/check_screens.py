"""Checks the runner's screens of stage 2 against the act drawn in Python from the converted files.

Usage: py tools/check_screens.py ACT_FOLDER RUN_FOLDER [--watch-first C000]
RUN_FOLDER holds tools/ggrun.mjs's frame_FFFFFF.png and watch.txt (a watch from --watch-first that holds shown_x and
shown_y at their .noi addresses, given as --shown 0xC006). frame_F.png and watch line F-1 are the same frame (the
runner numbers PNGs by the frames run). HTMLGEAR's VBLANK starts at line 192 of a frame, so level_flush runs in the
frame before the screen it sets: frame_F.png shows shown_x and shown_y of watch line F-2. That holds only while the
flush stays in VBLANK: the runner's --vdp log must show no writes in the display (an overrun step makes the flush
start late, in the middle of a screen). Each screen must be the act's 160x144 at that camera, pixel for pixel.
"""
import argparse
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gg_format  # noqa: E402


def draw_act(folder):
    data = {name: (folder / f"{name}.bin").read_bytes() for name in ("tiles", "palette", "blocks", "map")}
    import json
    info = json.loads((folder / "info.json").read_text())
    width, height = info["size"]
    tiles = [gg_format.decode_tile(data["tiles"][i:i + 32]) for i in range(0, len(data["tiles"]), 32)]
    colours = [gg_format.rgb(int.from_bytes(data["palette"][i:i + 2], "little")) for i in range(0, 64, 2)]
    blocks = [[int.from_bytes(data["blocks"][i + j:i + j + 2], "little") for j in range(0, 32, 2)]
              for i in range(0, len(data["blocks"]), 32)]
    block_map = [int.from_bytes(data["map"][i:i + 2], "little") for i in range(0, len(data["map"]), 2)]
    image = Image.new("RGB", (width, height))
    pixels = []
    for y in range(height):
        for x in range(width):
            entry = blocks[block_map[(y // 32) * (width // 32) + x // 32]][(y % 32 // 8) * 4 + x % 32 // 8]
            tile = gg_format.flip_tile(tiles[entry & 0xFFF], bool(entry & 0x1000), bool(entry & 0x2000))
            pixels.append(colours[(entry >> 14 & 1) * 16 + tile[(y % 8) * 8 + x % 8]])
    image.putdata(pixels)
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("act", type=Path)
    parser.add_argument("run", type=Path)
    parser.add_argument("--watch-first", default="C000")
    parser.add_argument("--shown", default="0xC006", help="shown_x's address (shown_y follows it)")
    args = parser.parse_args()
    act = draw_act(args.act)
    first, shown = int(args.watch_first, 16), int(args.shown, 0)
    watch = {int(f): bytes.fromhex(h) for f, h in (line.split() for line in (args.run / "watch.txt").read_text().splitlines())}
    bad = 0
    shots = sorted(args.run.glob("frame_*.png"))
    for shot in shots:
        frame = int(shot.stem.split("_")[1])
        ram = watch[frame - 2]
        x = int.from_bytes(ram[shown - first:shown - first + 2], "little")
        y = int.from_bytes(ram[shown - first + 2:shown - first + 4], "little")
        want = act.crop((x, y, x + 160, y + 144))
        got = Image.open(shot).convert("RGB")
        differ = sum(a != b for a, b in zip(want.get_flattened_data(), got.get_flattened_data()))
        bad += differ > 0
        print(f"{shot.name}: camera {x},{y}: {differ} pixels differ")
        if differ:
            want.save(args.run / f"want_{frame:06d}.png")
    print(f"{len(shots) - bad} of {len(shots)} screens the same")
    sys.exit(1 if bad or not shots else 0)


if __name__ == "__main__":
    main()
