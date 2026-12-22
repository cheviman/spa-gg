"""generator/captures.py's files against the reference emulator's: build/pictures and build/ending, byte by byte.

Usage: py -3.10 tools/check_captures.py [--rom sonic.ngc]
"""
import argparse
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERE / "tools"), str(HERE / "generator")]
import captures  # noqa: E402
from grab_pictures import SPA  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rom", type=Path, default=SPA / "rom" / "sonic.ngc")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        start = time.time()
        count = captures.make(args.rom.read_bytes(), Path(folder, "pictures"), Path(folder, "ending"))
        took, wrong = time.time() - start, []
        for kind, pattern in (("pictures", "*.bmp"), ("ending", "*.bin")):
            theirs, ours = ({path.name: path.read_bytes() for path in root.glob(pattern)} for root in (HERE / "build" / kind, Path(folder, kind)))
            bad = [name for name in sorted(theirs.keys() | ours.keys()) if theirs.get(name) != ours.get(name)]
            print(f"{kind}: {len(theirs)} files, {len(theirs.keys() & ours.keys())} made, {len(theirs.keys() | ours.keys()) - len(bad)} equal")
            wrong += [f"{kind}/{name}: {'not made' if name not in ours else 'not in build' if name not in theirs else 'not the same'}" for name in bad]
    print(f"{count} captures in {took:.1f} s")
    if wrong:
        sys.exit("\n".join(wrong))


if __name__ == "__main__":
    main()
