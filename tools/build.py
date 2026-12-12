"""Builds the Game Gear ROM (build/spa-gg.gg, 4 MB) from src/ with SDCC 4.5 and devkitSMS.

Usage: py tools/build.py [--sdcc D:/vs-cheviman/tools/sdcc] [--devkitsms D:/vs-cheviman/tools/devkitSMS] [--make make]
The act (--act, converted by tools/convert.py) is packed by tools/pack.py into build/gen; the program is src/*.c and
build/gen's sources; bankN.c files (src/ and build/gen/) are data banks (N from 2 to 255), compiled into segment
BANKN and linked at N * 0x10000 + 0x8000, as devkitSMS's README says; makesms writes the ROM.
spa's decompiled C, all of it, comes in under the layer (src/layer.c, plan stage 5): spa's whole ROM in the banks
after the act's data (tools/pack_spa_rom.py --all), its functions __banked in the banks after those
(tools/extract_spa_objects.py --all into build/spa_c: code banks, linked at N * 0x10000 + 0x4000, slot 1), and its
table.c with the program's fixed code. The fixed code (bank 0, slot 0) holds what spa's banked code calls (the
layer, the helpers, the trampolines, SDCC's library) and the frame interrupt's; the port's other modules run in a
code bank of their own (PORT_BANKED, their functions __banked). The sources are compiled in threads, their output
printed in order.
"""
import concurrent.futures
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


def run_all(commands, threads=16):
    """the compilations, 16 at a time (half the machine's cores): each one's command and output printed in the
    order given, whatever order they end in; the build stops after them if any failed"""
    def one(command):
        environment = dict(os.environ, PATH=str(Path(command[0]).parent) + os.pathsep + os.environ["PATH"])
        return subprocess.run([str(part) for part in command], env=environment, capture_output=True, text=True)

    with concurrent.futures.ThreadPoolExecutor(threads) as pool:
        results = list(pool.map(one, commands))
    for command, result in zip(commands, results):
        print(" ".join(str(part) for part in command) + "\n" + result.stdout + result.stderr, end="", flush=True)
    if any(result.returncode for result in results):
        sys.exit(1)


def code_sizes(sources, rels):
    """each function's bytes of Z80 code, from SDCC's objects: the distance from its symbol to the next one in its
    bank's area (the area's size after the last); a data symbol's bytes count for the function before it. Also the
    areas' sizes: {function: bytes}, [(object, bytes)]"""
    sizes, areas = {}, []
    for source, rel in zip(sources, rels):
        functions = set(re.findall(r"^[A-Za-z_].*?\b(\w+)\([^;]*\) __banked$",
                                   source.read_text(encoding="utf-8"), re.M))
        area, size, symbols = None, 0, []
        for line in rel.read_text(encoding="utf-8").splitlines():
            if (match := re.match(r"A (_BANK\d+) size ([0-9A-F]+)", line)):
                area, size = match.group(1), int(match.group(2), 16)
            elif area and (match := re.match(r"S _(\w+) Def([0-9A-F]+)", line)):
                symbols.append((int(match.group(2), 16), match.group(1)))
            elif line.startswith("A "):
                area = None
        areas.append((rel.stem, size))
        symbols.sort()
        owner = None
        for (offset, name), (end, _) in zip(symbols, symbols[1:] + [(size, None)]):
            owner = name if name in functions or owner is None else owner
            sizes[owner] = sizes.get(owner, 0) + end - offset
    return sizes, areas


SPA_ROM_BANKS = 0x80                        # spa's cartridge, 200000-3FFFFF, in banks of 16 KB
SPA_CODE_SIZES = HERE / "build" / "spa_code_sizes.txt"     # code_sizes()'s, kept between builds (not the act's)
BANK_SIZE = 0x4000
LAST_CODE_BANK = 254                        # 255 is src/bank255.c's
# the port's modules out of the fixed 16 KB, in one code bank after spa's (14.5 KB): the frame interrupt's (level.c,
# sprites.c) stay fixed
PORT_BANKED = ("player", "camera", "collision", "anim")


FIRST_DUMPS = {"neo_south_island_act1": "zone1", "neo_south_island_act2": "objects_1-2",
               "secret_plant_act1": "objects_2-1", "secret_plant_act2": "objects_2-2",
               "cosmic_casino_act1": "objects_3-1", "cosmic_casino_act2": "objects_3-2",
               "aquatic_relix_act1": "objects_4-1", "aquatic_relix_act2": "objects_4-2", "sky_chase": "objects_5-1",
               "aerobase": "objects_5-2", "gigantic_angel_act1": "objects_6-1", "gigantic_angel_act2": "objects_6-2"}


def first_dump(act):
    """the first RAM dump of the act's recording (build/ref/dumps): spa's player and camera as the act starts"""
    folder = HERE / "build" / "ref" / "dumps" / FIRST_DUMPS[act]
    return min(folder.glob("*_main_ram.bin"), key=lambda path: int(path.name.split("_")[0]))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--sdcc", default="D:/vs-cheviman/tools/sdcc")
    parser.add_argument("--devkitsms", default="D:/vs-cheviman/tools/devkitSMS")
    parser.add_argument("--make", default="C:/devkitPro/msys2/usr/bin/make")
    parser.add_argument("--act", default="neo_south_island_act1", help="the act of build/levels (tools/convert.py)")
    parser.add_argument("--start", default="0,648", help="the camera's first place, X,Y (main.c's START_X, START_Y)")
    parser.add_argument("--test", help="FIRST:STEPS: a test ROM that runs the player from the reference's frame FIRST "
                        "with its pad for STEPS steps (tools/make_test.py; main.c's TEST)")
    parser.add_argument("--test-ref", default="build/ref/zone1_steps.txt", help="the reference's steps (ref_trace.py)")
    parser.add_argument("--test-chains", metavar="TRACE:N", help="a test ROM that runs the first N chains of the dual "
                        "check's TRACE (tools/make_chain_test.py; its reference goes to build/rom/chains_ref.txt)")
    parser.add_argument("--campath", metavar="RECORDING", help="a ROM that moves the level along the camera of one of "
                        "spa's recordings (build/ref/dumps/RECORDING; tools/make_campath.py; main.c's CAMPATH)")
    parser.add_argument("--free-camera", action="store_true", help="stage 2's ROM: the camera moved by the pad, 8 "
                        "pixels a step, from --start (tools/check_acts.py)")
    parser.add_argument("--play", metavar="DUMP", help="the RAM dump (ngpref --dump) the normal ROM starts from: "
                        "spa's player and camera there (tools/make_play.py); default the act's first dump")
    parser.add_argument("--test-dumps", default="build/ref/dumps/zone1", help="ngpref --dump's RAM of those frames")
    args = parser.parse_args()
    sdcc, kit = Path(args.sdcc) / "bin", Path(args.devkitsms)
    build = HERE / "build" / "rom"
    build.mkdir(parents=True, exist_ok=True)
    generated = HERE / "build" / "gen"
    shutil.rmtree(generated, ignore_errors=True)      # an act's banks are not another's: no file of the last one is left
    run([sys.executable, HERE / "tools" / "pack.py", HERE / "build" / "levels" / args.act, "--out", generated])
    last = int(re.search(r"#define LEVEL_LAST_BANK (\d+)", (generated / "level_data.h").read_text()).group(1))
    run([sys.executable, HERE / "tools" / "pack_collision.py", HERE / "build" / "levels" / args.act, "--out", generated,
         "--first-bank", str(last + 1)])
    coll_last = int(re.search(r"#define COLL_LAST_BANK (\d+)", (generated / "collision_data.h").read_text()).group(1))
    # the player's scripts, frame tables and frames (banks after the collision's); the files of an earlier build go
    # first, their bank numbers may have changed
    for path in generated.glob("player_*.c"):
        path.unlink()
    run([sys.executable, HERE / "tools" / "convert_player.py", "--out", generated, "--first-bank", str(coll_last + 1)])
    player_last = int(re.search(r"#define PLAYER_LAST_BANK (\d+)",
                                (generated / "player_sprites.h").read_text()).group(1))
    start_x, start_y = (int(value) for value in args.start.split(","))
    include = ["-I", kit / "SMSlib" / "src", "-I", HERE / "src", "-I", generated,
               f"-DSTART_X={start_x}", f"-DSTART_Y={start_y}"]
    if args.test:
        first, steps = args.test.split(":")
        run([sys.executable, HERE / "tools" / "make_test.py", HERE / args.test_ref, "--first", first, "--steps", steps,
             "-o", generated / "test_data.c", "--dumps", HERE / args.test_dumps])
        include.append("-DTEST")
    elif args.test_chains:
        trace, count = args.test_chains.rsplit(":", 1)
        run([sys.executable, HERE / "tools" / "make_chain_test.py", HERE / trace, "--chains", count,
             "-o", generated / "test_data.c", "--ref", build / "chains_ref.txt"])
        include.append("-DTEST")
    elif args.campath:
        run([sys.executable, HERE / "tools" / "make_campath.py", HERE / "build" / "ref" / "dumps" / args.campath,
             HERE / "build" / "levels" / args.act, "-o", generated, "--first-bank", str(player_last + 1)])
        include.append("-DCAMPATH")
    elif args.free_camera:
        (generated / "test_data.c").unlink(missing_ok=True)      # a test build's, left in the folder
    else:
        (generated / "test_data.c").unlink(missing_ok=True)
        dump = Path(args.play) if args.play else first_dump(args.act)
        run([sys.executable, HERE / "tools" / "make_play.py", dump, "-o", generated / "play_data.c"])
        include.append("-DPLAY")
    # spa's decompiled C (plan stage 5): its ROM after the act's data, its code after its ROM; table.c is fixed code
    data_last = max(int(match.group(1)) for path in generated.glob("*.c")
                    if (match := re.fullmatch(r"\w+_bank(\d+)", path.stem)))
    run([sys.executable, HERE / "tools" / "pack_spa_rom.py", "--all", "--out", generated,
         "--first-bank", str(data_last + 1)])
    # spa's code, packed by the bytes of each function (build/spa_code_sizes.txt): measured after it is compiled, and
    # packed again when there was no measure yet or a bank came out over 16 KB (a function grew)
    spa_c = HERE / "build" / "spa_c"
    spa_include = ["-I", spa_c, "-I", HERE / "src"]
    first_code = data_last + 1 + SPA_ROM_BANKS
    for attempt in range(2):
        shutil.rmtree(spa_c, ignore_errors=True)
        packing = ["--sizes", SPA_CODE_SIZES] if SPA_CODE_SIZES.exists() else ["--lines", "850"]
        run([sys.executable, HERE / "tools" / "extract_spa_objects.py", "--all", "-o", spa_c, *packing])
        code_banks = list(enumerate(sorted(spa_c.glob("spa_objects_*.c")) + sorted(spa_c.glob("spa_calls_*.c")),
                                    first_code))
        run_all([[sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11", "--codeseg", f"BANK{number}", *spa_include,
                  "-o", build / f"{path.stem}.rel", path] for number, path in code_banks])
        objects = [path for _, path in code_banks if path.stem.startswith("spa_objects_")]
        sizes, areas = code_sizes(objects, [build / f"{path.stem}.rel" for path in objects])
        over = [(name, size) for name, size in areas if size > BANK_SIZE]
        measured = packing[0] == "--sizes"
        SPA_CODE_SIZES.write_text("".join(f"{name} {size}\n" for name, size in sorted(sizes.items())),
                                  encoding="utf-8", newline="\n")
        print(f"spa's code: {sum(size for _, size in areas):,} bytes in {len(areas)} banks, the fullest "
              f"{max(size for _, size in areas):,}" + (f"; over 16 KB: {over}" if over else ""), flush=True)
        if measured and not over:
            break
    else:
        if over:
            sys.exit(f"spa's code is over 16 KB in {over} after it was packed by its sizes")
    port_bank = code_banks[-1][0] + 1
    if port_bank > LAST_CODE_BANK:
        sys.exit(f"the code needs banks {first_code} to {port_bank}: past {LAST_CODE_BANK}")
    # devkitSMS's SMSlib_GG.lib is built with SDCC's old calling convention, which the linker refuses with 4.5's:
    # it is built again here, from a copy of its sources, with its own Makefile
    library = HERE / "build" / "smslib" / "SMSlib_GG.lib"
    if not library.exists():
        shutil.copytree(kit / "SMSlib" / "src", library.parent, dirs_exist_ok=True)
        run([args.make, "-C", library.parent, "SMSlib_GG.lib"], sdcc)
    sources = sorted(path for folder in (HERE / "src", generated) for path in folder.glob("*.c")
                     if not re.fullmatch(r"(\w+_)?bank\d+", path.stem) and path.stem not in PORT_BANKED)
    port_banked = [HERE / "src" / f"{module}.c" for module in PORT_BANKED]
    sources.sort(key=lambda path: path.stem != "main")       # main first: crt0, then main, as devkitSMS's README
    sources.append(spa_c / "spa_table.c")
    banks = sorted((int(re.fullmatch(r"(?:\w+_)?bank(\d+)", path.stem).group(1)), path)
                   for folder in (HERE / "src", generated) for path in folder.glob("*.c")
                   if re.fullmatch(r"(?:\w+_)?bank\d+", path.stem))
    sdcc_c = [sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11"]
    run_all([[*sdcc_c, *(spa_include if path.parent == spa_c else include), "-o", build / f"{path.stem}.rel", path]
             for path in sources]
            + [[*sdcc_c, "--constseg", f"BANK{number}", *include, "-o", build / f"bank{number}.rel", path]
               for number, path in banks]
            + [[*sdcc_c, "--codeseg", f"BANK{port_bank}", *include, "-o", build / f"{path.stem}.rel", path]
               for path in port_banked])
    run([sdcc / "sdcc", "-o", build / "spa-gg.ihx", "-mz80", "--no-std-crt0", "--data-loc", "0xC000",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x8000:X}" for number, _ in banks],
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x4000:X}" for number, _ in code_banks],
         f"-Wl-b_BANK{port_bank}=0x{port_bank * 0x10000 + 0x4000:X}",
         kit / "crt0" / "crt0_sms.rel", *[build / f"{path.stem}.rel" for path in sources], library,
         *[build / f"bank{number}.rel" for number, _ in banks],
         *[build / f"{path.stem}.rel" for _, path in code_banks], *[build / f"{path.stem}.rel" for path in port_banked]])
    run([sdcc / "makesms", build / "spa-gg.ihx", HERE / "build" / "spa-gg.gg"])
    print(f"build/spa-gg.gg: {(HERE / 'build' / 'spa-gg.gg').stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
