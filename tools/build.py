"""Builds the Game Gear ROM (build/spa-gg.gg, 4 MB) from src/ with SDCC 4.5 and devkitSMS.

Usage: py tools/build.py [--sdcc D:/vs-cheviman/tools/sdcc] [--devkitsms D:/vs-cheviman/tools/devkitSMS] [--make make]
src/main.c is the program; src/bankN.c files are data banks (N from 2 to 255), compiled into segment BANKN and
linked at N * 0x10000 + 0x8000, as devkitSMS's README says; makesms writes the ROM.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]


def run(command, sdcc=None):
    print(" ".join(str(part) for part in command), flush=True)
    # sdcpp runs cc1 through the PATH, as SDCC's installer puts its bin there
    bin_folder = sdcc or Path(command[0]).parent
    environment = dict(os.environ, PATH=str(bin_folder) + os.pathsep + os.environ["PATH"])
    if subprocess.run([str(part) for part in command], env=environment).returncode:
        sys.exit(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--sdcc", default="D:/vs-cheviman/tools/sdcc")
    parser.add_argument("--devkitsms", default="D:/vs-cheviman/tools/devkitSMS")
    parser.add_argument("--make", default="C:/devkitPro/msys2/usr/bin/make")
    args = parser.parse_args()
    sdcc, kit = Path(args.sdcc) / "bin", Path(args.devkitsms)
    build = HERE / "build" / "rom"
    build.mkdir(parents=True, exist_ok=True)
    include = ["-I", kit / "SMSlib" / "src"]
    # devkitSMS's SMSlib_GG.lib is built with SDCC's old calling convention, which the linker refuses with 4.5's:
    # it is built again here, from a copy of its sources, with its own Makefile
    library = HERE / "build" / "smslib" / "SMSlib_GG.lib"
    if not library.exists():
        shutil.copytree(kit / "SMSlib" / "src", library.parent, dirs_exist_ok=True)
        run([args.make, "-C", library.parent, "SMSlib_GG.lib"], sdcc)
    run([sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11", *include, "-o", build / "main.rel", HERE / "src" / "main.c"])
    banks = sorted((int(re.fullmatch(r"bank(\d+)", path.stem).group(1)), path)
                   for path in (HERE / "src").glob("bank*.c"))
    for number, path in banks:
        run([sdcc / "sdcc", "-c", "-mz80", "--constseg", f"BANK{number}", *include, "-o", build / f"bank{number}.rel", path])
    run([sdcc / "sdcc", "-o", build / "spa-gg.ihx", "-mz80", "--no-std-crt0", "--data-loc", "0xC000",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x8000:X}" for number, _ in banks],
         kit / "crt0" / "crt0_sms.rel", build / "main.rel", library,
         *[build / f"bank{number}.rel" for number, _ in banks]])
    run([sdcc / "makesms", build / "spa-gg.ihx", HERE / "build" / "spa-gg.gg"])
    print(f"build/spa-gg.gg: {(HERE / 'build' / 'spa-gg.gg').stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
