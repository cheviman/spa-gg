"""check_sound_driver.py - generator/sound_driver.py against tools/capture_sound.mjs: the same sounds, byte for byte, and the same streams.

make's files, from the cartridge's dump, in a temporary folder against build/sound's (what the .mjs caught); then
tools/convert_sound.py on a copy of each, and its files compared. Nothing is written in build.
  py tools/check_sound_driver.py [--rom ROM] [--captures FOLDER] [--workers N] [--no-streams]
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / "generator"))
import sound_driver  # noqa: E402

FIRST_BANK = 175                                                # any


def compare(ours, theirs, pattern):
    """The names in either folder, and those whose files are not the same or are only in one"""
    names = sorted({path.name for folder in (ours, theirs) for path in folder.glob(pattern)})
    return names, [name for name in names if not (ours / name).exists() or not (theirs / name).exists()
                   or (ours / name).read_bytes() != (theirs / name).read_bytes()]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rom", type=Path, default=HERE.parent / "spa-decomp" / "rom" / "sonic.ngc")
    parser.add_argument("--captures", type=Path, default=HERE / "build" / "sound")
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--no-streams", action="store_true", help="only the captures, not convert_sound.py's files")
    args = parser.parse_args()
    good = True
    with tempfile.TemporaryDirectory(prefix="check_sound_") as scratch:
        ours, theirs = Path(scratch, "ours"), Path(scratch, "theirs")
        start = time.time()
        count = sound_driver.make(args.rom.read_bytes(), ours, args.workers)
        print(f"{count} sounds made in {time.time() - start:.1f} s, {args.workers} workers", flush=True)
        names, different = compare(ours, args.captures, "sound_*.json")
        print(f"captures: {len(names)} files, {len(names) - len(different)} equal", *different, flush=True)
        good = bool(names) and not different
        if not args.no_streams:
            theirs.mkdir()
            for path in args.captures.glob("sound_*.json"):     # (convert_sound.py keeps its files by its captures)
                shutil.copy2(path, theirs)
            runs = []
            for folder in (ours, theirs):
                out = Path(scratch, folder.name + "_streams")
                out.mkdir()
                runs.append((out, subprocess.Popen([sys.executable, str(HERE / "tools" / "convert_sound.py"), str(folder), str(out),
                                                    "--rom", str(args.rom), "--first-bank", str(FIRST_BANK)])))
            failed = [run.wait() for _, run in runs]
            names, different = compare(runs[0][0], runs[1][0], "*")
            print(f"convert_sound.py: {len(names)} files, {len(names) - len(different)} equal", *different)
            good = good and not any(failed) and bool(names) and not different
    print("all equal" if good else "NOT EQUAL")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
