"""build_special.py - The special stage in a ROM of its own, build/NAME.gg: src/special_main.c, src/special_stage.c and the sound, with
the sound's banks of the game's build (build/game/gen) and tools/convert_special.py's after them.

  py tools/build_special.py [--name special] [--stage 0] [--data FOLDER]        (convert_special.py's files, from bank DATA_BANK)
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import HERE, run, run_all, smslib  # noqa: E402

SOUND = HERE / "build/game/gen"
STAGE = [HERE / "src/special_stage.c", HERE / "src/special_result.c"]
CODE_BANK, DATA_BANK = 108, 109                 # after the sound's (91 to 107)


def main():
    parser = argparse.ArgumentParser(description="The special stage's ROM")
    parser.add_argument("--name", default="special")
    parser.add_argument("--stage", type=int, default=0)
    parser.add_argument("--data", type=Path, default=HERE / "build/special_gen")
    args = parser.parse_args()
    sdcc, kit = Path("D:/vs-cheviman/tools/sdcc/bin"), Path("D:/vs-cheviman/tools/devkitSMS")
    library = smslib("C:/devkitPro/msys2/usr/bin/make", kit, sdcc)
    build = HERE / "build" / args.name
    build.mkdir(parents=True, exist_ok=True)
    include = ["-DPLAY", f"-DSPECIAL_FIRST={args.stage}", "-I", HERE / "src", "-I", args.data, "-I", SOUND, "-I", kit / "SMSlib/src"]
    sdcc_c = [sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11"]
    banks = sorted((int(path.stem[10:]), path) for path in SOUND.glob("sound_bank*.c"))
    fixed = [HERE / "src/special_main.c", HERE / "src/sound.c"]
    run_all([[*sdcc_c, *include, "-o", build / f"{path.stem}.rel", path] for path in fixed]
            + [[*sdcc_c, "--constseg", f"BANK{number}", *include, "-o", build / f"bank{number}.rel", path] for number, path in banks]
            + [[*sdcc_c, "--codeseg", f"BANK{CODE_BANK}", "--constseg", f"BANK{CODE_BANK}", *include, "-o", build / f"{path.stem}.rel",
                path] for path in STAGE])
    run([sdcc / "sdcc", "-o", build / "special.ihx", "-mz80", "--no-std-crt0", "--data-loc", "0xC000",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x8000:X}" for number, _ in banks],
         f"-Wl-b_BANK{CODE_BANK}=0x{CODE_BANK * 0x10000 + 0x4000:X}",
         kit / "crt0/crt0_sms.rel", *[build / f"{path.stem}.rel" for path in fixed], library,
         *[build / f"bank{number}.rel" for number, _ in banks], *[build / f"{path.stem}.rel" for path in STAGE]])
    rom = HERE / "build" / f"{args.name}.gg"
    run([sdcc / "makesms", build / "special.ihx", rom])
    image = bytearray(rom.read_bytes())
    for path in args.data.glob("special_bank*.bin"):
        at, held = int(re.search(r"\d+", path.stem)[0]) * 0x4000, path.read_bytes()
        image += bytes(max(0, at + 0x4000 - len(image)))
        image[at:at + len(held)] = held
    image += bytes(0x200000 - len(image))
    rom.write_bytes(image)
    text = (build / "special.map").read_text(encoding="utf-8", errors="replace")
    for name in (f"_BANK{CODE_BANK}", "_CODE", "_DATA"):
        for size in re.findall(rf"^{name}\s+[0-9A-F]+\s+([0-9A-F]+)", text, re.M):
            print(f"{name}: {int(size, 16):,} bytes")
    print(f"build/{rom.name}: {len(image):,} bytes")


if __name__ == "__main__":
    main()
