"""build_ending.py - The endings in a ROM of their own, build/NAME.gg: src/ending_main.c, src/ending.c and the sound, with the sound's banks
of the game's build and tools/convert_ending.py's after them.

  py tools/build_ending.py [--name ending] [--good | --ruin | --chaos] [--sound build/game/gen]
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import HERE, run, run_all, smslib  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description="The endings' ROM")
    parser.add_argument("--name", default="ending")
    parser.add_argument("--good", action="store_true", help="the good ending first")
    parser.add_argument("--ruin", action="store_true", help="the scene after Knuckles first")
    parser.add_argument("--chaos", action="store_true", help="the scene before Chaotic Space first")
    parser.add_argument("--sound", type=Path, default=HERE / "build/game/gen")
    args = parser.parse_args()
    sdcc, kit = Path("D:/vs-cheviman/tools/sdcc/bin"), Path("D:/vs-cheviman/tools/devkitSMS")
    library = smslib("C:/devkitPro/msys2/usr/bin/make", kit, sdcc)
    build = HERE / "build" / args.name
    build.mkdir(parents=True, exist_ok=True)
    banks = sorted((int(path.stem[10:]), path) for path in args.sound.glob("sound_bank*.c"))
    code_bank = banks[-1][0] + 1
    for old in build.glob("ending_bank*.bin"):
        old.unlink()
    run([sys.executable, HERE / "tools" / "grab_ending.py"])
    run(["py", "-3.10", HERE / "tools" / "convert_ending.py", "--out", build, "--first-bank", str(code_bank + 1)])
    include = ["-DPLAY", f"-DENDING_FIRST={3 if args.chaos else 2 if args.ruin else int(args.good)}", "-I", HERE / "src", "-I", build, "-I", args.sound, "-I", kit / "SMSlib/src"]
    sdcc_c = [sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11"]
    fixed = [HERE / "src/ending_main.c", HERE / "src/sound.c"]
    run_all([[*sdcc_c, *include, "-o", build / f"{path.stem}.rel", path] for path in fixed]
            + [[*sdcc_c, "--constseg", f"BANK{number}", *include, "-o", build / f"bank{number}.rel", path] for number, path in banks]
            + [[*sdcc_c, "--codeseg", f"BANK{code_bank}", "--constseg", f"BANK{code_bank}", *include, "-o", build / "ending.rel",
                HERE / "src/ending.c"]])
    run([sdcc / "sdcc", "-o", build / "ending.ihx", "-mz80", "--no-std-crt0", "--data-loc", "0xC000",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x8000:X}" for number, _ in banks],
         f"-Wl-b_BANK{code_bank}=0x{code_bank * 0x10000 + 0x4000:X}",
         kit / "crt0/crt0_sms.rel", *[build / f"{path.stem}.rel" for path in fixed], library,
         *[build / f"bank{number}.rel" for number, _ in banks], build / "ending.rel"])
    rom = HERE / "build" / f"{args.name}.gg"
    run([sdcc / "makesms", build / "ending.ihx", rom])
    image = bytearray(rom.read_bytes())
    for path in build.glob("ending_bank*.bin"):
        at, held = int(re.search(r"\d+", path.stem)[0]) * 0x4000, path.read_bytes()
        image += bytes(max(0, at + 0x4000 - len(image)))
        image[at:at + len(held)] = held
    size = 0x80000
    while size < len(image):
        size *= 2
    rom.write_bytes(image + bytes(size - len(image)))
    text = (build / "ending.map").read_text(encoding="utf-8", errors="replace")
    for name in (f"_BANK{code_bank}", "_CODE", "_DATA"):
        for size in re.findall(rf"^{name}\s+[0-9A-F]+\s+([0-9A-F]+)", text, re.M):
            print(f"{name}: {int(size, 16):,} bytes")


if __name__ == "__main__":
    main()
