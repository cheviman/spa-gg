"""Builds the Game Gear ROM (build/spa-gg.gg, 4 MB) from src/ with SDCC 4.5 and devkitSMS.

Usage: py tools/build.py [--sdcc D:/vs-cheviman/tools/sdcc] [--devkitsms D:/vs-cheviman/tools/devkitSMS] [--make make]
The act (--act, converted by tools/convert.py) is packed by tools/pack.py into build/gen; the program is src/*.c and
build/gen's sources; bankN.c files (src/ and build/gen/) are data banks (N from 2 to 255), compiled into segment
BANKN and linked at N * 0x10000 + 0x8000, as devkitSMS's README says; makesms writes the ROM.
spa's decompiled C, all of it, comes in under the layer (src/spa/layer.c, plan stage 5): spa's whole ROM in the banks
after the act's data (tools/pack_spa_rom.py --all), its functions __banked in the banks after those
(tools/extract_spa_objects.py --all into build/spa_c: code banks, linked at N * 0x10000 + 0x4000, slot 1), and its
table.c with the program's fixed code. The fixed code (bank 0, slot 0) holds what spa's banked code calls (the
layer, the helpers, the trampolines, SDCC's library) and the frame interrupt's; the port's other modules run in a
code bank of their own (PORT_BANKED, their functions __banked). The sources are compiled in threads, their output
printed in order. --test-spa LAST builds the test ROM build/spa-test.gg instead (build_spa_test).
"""
import concurrent.futures
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]


def run(command, sdcc=None):
    print(" ".join(str(part) for part in command), flush=True)
    # sdcpp runs cc1 through the PATH, as SDCC's installer puts its bin there
    bin_folder = sdcc or Path(command[0]).parent
    environment = dict(os.environ, PATH=str(bin_folder) + os.pathsep + os.environ["PATH"])
    began = time.time()
    result = subprocess.run([str(part) for part in command], env=environment, capture_output=True, text=True,
                            errors="replace")
    sys.stdout.write(result.stdout)
    if time.time() - began > 1:
        print(f"({time.time() - began:.1f} s)", flush=True)
    sys.stderr.write(result.stderr)
    # makesms says "Fatal: Bank N overflow." and leaves the old ROM with its exit code 0
    if result.returncode or "Fatal" in result.stdout + result.stderr:
        sys.exit(1)


# the compilations' cache: an object is kept under the hash of its command, its source and every header of its -I
# folders, and a compilation with the same hash takes it instead of running SDCC (the whole build is ~770 of them)
CACHE = HERE / "build" / "cc_cache"


def header_hashes(commands):
    """{folder: hash of all its .h files} for every -I folder of the commands"""
    folders = {str(command[i + 1]) for command in commands for i, part in enumerate(command) if str(part) == "-I"}
    folders |= {str(Path(command[-1]).parent) for command in commands}     # a quoted include's first place
    hashes = {}
    for folder in sorted(folders):
        digest = hashlib.sha1()
        for header in sorted(Path(folder).rglob("*.h")):
            digest.update(str(header).encode() + b"\0" + header.read_bytes())
        hashes[folder] = digest.hexdigest()
    return hashes


def cache_key(command, headers):
    source = Path(command[-1])
    if re.fullmatch(r"\w+_bank\d+|bank\d+", source.stem) and b"#include" not in (data := source.read_bytes()):
        # a bank of data: nothing but its text and the bank it goes in matter
        options = [str(part) for part in command if str(part).startswith("-") or re.fullmatch(r"BANK\d+", str(part))]
        return hashlib.sha1("\0".join(["data", source.stem, *(o for o in options if not o.startswith("-D"))]).encode() + data).hexdigest()
    digest = hashlib.sha1("\0".join(str(part) for part in command).encode())
    if (HERE / "build" / "widen") in Path(command[-1]).parents:      # (widen_int.py's copies are preprocessed already:
        digest.update(b"preprocessed\0" + Path(command[-1]).read_bytes())       # their headers are in their text)
        return digest.hexdigest()
    for i, part in enumerate(command):
        if str(part) == "-I":
            digest.update(headers[str(command[i + 1])].encode())
    digest.update(headers[str(Path(command[-1]).parent)].encode())
    digest.update(Path(command[-1]).read_bytes())
    return digest.hexdigest()


def run_all(commands, threads=16):
    """the compilations, 16 at a time (half the machine's cores): each one's command and output printed in the
    order given, whatever order they end in; the build stops after them if any failed"""
    headers = header_hashes(commands)

    def one(command):
        result = compiled(command)
        # SDCC 4.5's peephole optimizer can write an instruction the Z80 does not have (`ld hl, a`, from byte
        # arguments that are both A after a test of a byte: Knux_ChkHit(0u, ...) in spa's objects); that file again
        # with tools/peephole_fix.def's rule, which makes it two loads (without the peephole pass the file grew ~4%
        # and its bank went over 16 KB)
        if result.returncode and "Invalid Addressing Mode" in result.stdout + result.stderr:
            retried = compiled([*command[:1], "--peep-file", HERE / "tools" / "peephole_fix.def", *command[1:]])
            retried.stdout = ("(assembly refused SDCC's peephole output: compiled again with "
                              "tools/peephole_fix.def)\n" + retried.stdout)
            return retried
        return result

    def compiled(command):
        key, output = cache_key(command, headers), Path(command[command.index("-o") + 1])
        cached = CACHE / f"{key}.rel"
        if cached.exists() and cached.stat().st_size:       # the same command, source and headers: the object as it came out
            shutil.copyfile(cached, output)
            for kept in (".lst", ".sym"):       # (the listing the profile reads)
                if (CACHE / f"{key}{kept}").exists():
                    shutil.copyfile(CACHE / f"{key}{kept}", output.with_suffix(kept))
            return subprocess.CompletedProcess(command, 0, (CACHE / f"{key}.txt").read_text(encoding="utf-8"), "")
        environment = dict(os.environ, PATH=str(Path(command[0]).parent) + os.pathsep + os.environ["PATH"])
        result = subprocess.run([str(part) for part in command], env=environment, capture_output=True, text=True)
        if not result.returncode and output.exists():
            CACHE.mkdir(parents=True, exist_ok=True)
            (CACHE / f"{key}.txt").write_text(result.stdout + result.stderr, encoding="utf-8")
            for kept in (".lst", ".sym"):
                if output.with_suffix(kept).exists():
                    shutil.copyfile(output.with_suffix(kept), CACHE / f"{key}{kept}")
            shutil.copyfile(output, cached)
        return result

    with concurrent.futures.ThreadPoolExecutor(threads) as pool:
        results = list(pool.map(one, commands))
    for command, result in zip(commands, results):
        print(" ".join(str(part) for part in command) + "\n" + result.stdout + result.stderr, end="", flush=True)
    if any(result.returncode for result in results):
        sys.exit(1)
    # SDCC's int is 16 bits: a constant expression C written for 32 (spa's, its runtime's) can overflow, which SDCC
    # only warns of (warning 165), and the value is wrong (machine.h's 515u * 199u was 36949)
    overflows = [line for result in results for line in (result.stdout + result.stderr).splitlines()
                 if "warning 165" in line]
    if overflows:
        sys.exit("integer overflow in a constant expression (SDCC's int is 16 bits):\n  " + "\n  ".join(overflows))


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
LAST_BANK = 247                             # the game's: the EverDrive GG X7 has its own system in the last 8 of the 256
# the port's modules out of the fixed 16 KB, in one code bank after spa's (14.5 KB): the frame interrupt's (level.c,
# sprites.c) stay fixed
PORT_BANKED = ("player", "camera", "collision", "anim")
# the screens' layer (src/spa/screen.c, --spa's), its code and tables in a bank of their own after the port's
SCREEN_BANKED = ("screen",)
# spa's functions written by hand (src/spa/spa_hand.c, SPA_HAND), the flash cartridge (src/spa/flash.c) and spa's K2GE copies
# (src/spa/spa_video.c), in a bank of their own after the screens' (the last two there since screen.c fills its bank)
HAND_BANKED = ("spa_hand", "flash", "spa_video")
SPRITES_BANKED = ("spa_sprites",)               # and those of the sprites, a bank after
LEFT_OUT_SOURCES = ()                           # src's files not compiled
# the game (every build but --spa and --test-spa) is the port's own code: spa's C, its ROM and the layer under them
# are not in it, and it is built in folders of its own (build/game), in seconds
SOUNDS = 126                                # spa's songs and effects
GAME_PAGES = 0xDC00                         # src/level.c's table at a page of its own: the game's variables end before it
BOSS_ACT = "neo_south_island_act2"
BOSS_BANKED = ("boss", "player_objects", "goal", "tally")           # and the third
OBJECTS_BANKED = ("objects", "anim", "camera")      # the game's second code bank, with their tables (--spa: anim and camera in the first)
SPECIAL_BANKED = ("special_stage", "special_result")   # the special stage: a bank after the zones'; special_main.c is its own ROM's (build_special.py)
ENDING_BANKED = ("ending",)                     # the endings and the credits: a bank after it; ending_main.c is its own ROM's (build_ending.py)
PICTURES_BANKED = ("pictures", "puzzle", "save")          # the title and its screens: the last one
ZONE_BANKED = tuple(path.stem for path in sorted((HERE / "src").glob("zone_*.c")))       # each zone's objects: a bank each after the third, but
ZONE_SHARED = {"zone_cosmic_casino_boss": "zone_aquatic_relix_boss", "zone_sky_chase": "zone_neo_south_island",
               "zone_last_utopia_end": "zone_chaotic_space"}      # these, in another's
GAME_ONLY = ("level", "game", "acts", "sound", "chaotic_sky", *BOSS_BANKED, *SPECIAL_BANKED, *ENDING_BANKED, *PICTURES_BANKED, *ZONE_BANKED)               # --spa has its own level.c, as it was before the rings (src/spa/spa_level.c)
# the folder of what only --spa and --test-spa build: spa's own C on the Game Gear, and the layer under it
SPA_SRC = HERE / "src" / "spa"


def source_of(module):
    path = HERE / "src" / f"{module}.c"
    return path if path.exists() else SPA_SRC / path.name


# the playable ROM's spa (--spa): spa's functions that only copy to the K2GE, written by src/spa/spa_video.c instead
SPA_VIDEO = ("ApplyWindow", "CopySprToVDP", "RefreshScrReg", "ApplyPalettes", "CopyReqTiles", "CopyScr1Buf",
             "CopyScr2Buf", "DrawMapColumn", "DrawMapRow", "DrawLvlBlock")
# and spa's functions the act spends the most in, written by hand in src/spa/spa_hand.c and src/spa/spa_sprites.c (checked against spa's by
# tools/check_hand.py)
SPA_HAND = ("RefreshPalettes", "GetLevelTileXY", "GetCollValue", "GetCollDataPtr", "CopySprites", "AddSpriteObject",
            "BGCollChk1", "BGCollChk2", "BGCollChk3", "BGCollChk4", "WaitSomeFrames", "ChkFloorSens",
            "Plr_GroundColl", "Plr_ProbeGround", "CheckBG1", "CheckBG2", "SomePlrCollChk", "PixPos2LvlBlock",
            "IsInObjectRange", "AddSprObjFromIZ", "AddObjectSprA", "AddPlrSprObjXIZ", "ShowHUD_Time",
            "ShowHUD_Rings", "ShowHUDLifes", "DoSineLookup", "GetHitBoxCoords", "CheckCollision",
            "as_AddSprFlgPos", "as_AddSpriteFlg", "DoAnimScript", "DoSpriteAnimat")


# the game's ROM has these, in spa's order
GAME_ACTS = ("neo_south_island_act1", "neo_south_island_act2", "secret_plant_act1", "secret_plant_act2", "cosmic_casino_act1",
             "cosmic_casino_act2", "aquatic_relix_act1", "aquatic_relix_act2", "sky_chase", "aerobase", "gigantic_angel_act1",
             "gigantic_angel_act2", "last_utopia", "chaotic_space")
FIRST_DUMPS = {"neo_south_island_act1": "zone1", "neo_south_island_act2": "objects_1-2",
               "secret_plant_act1": "objects_2-1", "secret_plant_act2": "objects_2-2",
               "cosmic_casino_act1": "objects_3-1", "cosmic_casino_act2": "objects_3-2",
               "aquatic_relix_act1": "objects_4-1", "aquatic_relix_act2": "objects_4-2", "sky_chase": "objects_5-1",
               "aerobase": "objects_5-2", "gigantic_angel_act1": "objects_6-1", "gigantic_angel_act2": "objects_6-2",
               "last_utopia": "last_utopia",
               "chaotic_space": "last_utopia"}  # (it has none of its own: tools/pack_acts.py's start_of)


# the full dumps (work RAM, Z80 RAM, K2GE, I/O) spa's game starts from in --spa, by act (ngpref --dump's)
SPA_DUMPS = {"neo_south_island_act1": HERE / "build" / "ref" / "dumps" / "865_main_ram.bin"}
SPA_HANDOVER = HERE / "build" / "spatest" / "ref" / "handover_state.bin"     # ngpref --handover-state's


def first_dump(act):
    """the first RAM dump of the act's recording (build/ref/dumps): spa's player and camera as the act starts"""
    folder = HERE / "build" / "ref" / "dumps" / FIRST_DUMPS[act]
    for path in sorted(folder.glob("*_main_ram.bin"), key=lambda path: int(path.name.split("_")[0])):
        with open(path, "rb") as f:             # (the recordings that start at the console's: the player has no state, then
            f.seek(0x2708)                      # the act's title is up, Plr_... 3997A3h)
            if f.read(3) not in (bytes(3), bytes.fromhex("a39739")):
                return path
    sys.exit(f"{folder}: no dump with the player in the act")


SPA_C = HERE / "build" / "spa_c"
SPA_WHOLE = ("spa_ram", "spa_routines")     # extract_spa_objects.py's files of spa's built whole, a bank each
SPA_INCLUDE = ["-I", SPA_C, "-I", HERE / "src", "-I", SPA_SRC]


# C written for a 32-bit int (spa's, its runtime's, the port's helpers checked against spa's runtime on the PC): each
# compiled from its copy with the PC's int operations made 32 bits (tools/widen_int.py; docs/spa_decomp_notes.md 15)
WIDEN = HERE / "build" / "widen"
WIDENED_PORT = {"tlcs900"}


def widened(paths, flags, group, low=False):
    """the copies of `paths` widen_int.py writes in build/widen/GROUP, compiled in their place: {path: copy}. low:
    its rule of the low 16 bits (spa's C)"""
    folder = WIDEN / group
    shutil.rmtree(folder, ignore_errors=True)
    run([sys.executable, "-u", HERE / "tools" / "widen_int.py", "--out", folder, *(["--low"] if low else []),
         *paths, "--", *flags])
    return {path: folder / f"{path.stem}.c" for path in paths}


# SDCC's options for spa's C: none (13-12-2026: --opt-code-speed --max-allocs-per-node 20000 gave the act 1% and
# the build twice the time)
SPA_OPTIMIZE = []


def spa_code(sdcc, build, first_code, left_out=()):
    """spa's decompiled C (tools/extract_spa_objects.py --all into build/spa_c), its functions in the code banks from
    first_code, packed by the bytes of each function (build/spa_code_sizes.txt): measured after it is compiled, and
    packed again when there was no measure yet or a bank came out over 16 KB (a function grew). Returns
    [(bank, source)]; spa_table.c is left to the fixed code. left_out: functions the port writes instead"""
    spa_c, spa_include = SPA_C, SPA_INCLUDE
    # spa's own of the functions left out, as spa_NAME: those the port calls
    port = "".join(path.read_text(encoding="utf-8") for path in sorted([*(HERE / "src").glob("*.c"), *SPA_SRC.glob("*.c")]))
    kept_own = [name for name in left_out if re.search(rf"\bspa_{name}\(", port)]
    # (three tries: a function's bytes move a little with the file it lands in, and spa's typed C of 15-12-2026
    # needed a second measure after its first packing)
    for attempt in range(3):
        shutil.rmtree(spa_c, ignore_errors=True)
        packing = ["--sizes", SPA_CODE_SIZES] if SPA_CODE_SIZES.exists() else ["--lines", "850"]
        run([sys.executable, HERE / "tools" / "extract_spa_objects.py", "--all", "-o", spa_c, *packing,
             "--alone", "NameEnt_Main",       # (SDCC takes minutes in it: a file of its own stays in the cache)
             "--left-out", ",".join(left_out), "--renamed", "spa_", "--kept", ",".join(kept_own)])
        # (spa_ram.c, spa's work RAM's variables and functions, and spa_routines.c, the routines by number: each in
        # a bank of its own with its tables)
        code_banks = list(enumerate(sorted(spa_c.glob("spa_objects_*.c")) + sorted(spa_c.glob("spa_calls_*.c"))
                                    + [spa_c / f"{name}.c" for name in SPA_WHOLE], first_code))
        copies = widened([path for _, path in code_banks], spa_include, "spa_c", low=True)
        # spa's merges into a byte or a word of its 32-bit registers, as stores of that part (SDCC did them on the
        # whole 4 bytes: a byte at bits 8-15 was ~860 cycles)
        run([sys.executable, "-u", HERE / "tools" / "narrow_stores.py", spa_c / "spa_program.h", *copies.values()])
        run_all([[sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11", *SPA_OPTIMIZE, "--codeseg", f"BANK{number}",
                  *(["--constseg", f"BANK{number}"] if path.stem in SPA_WHOLE else []),
                  *spa_include, "-o", build / f"{path.stem}.rel", copies[path]] for number, path in code_banks])
        objects = [path for _, path in code_banks if path.stem.startswith("spa_objects_")]
        sizes, areas = code_sizes(objects, [build / f"{path.stem}.rel" for path in objects])
        over = [(name, size) for name, size in areas if size > BANK_SIZE]
        measured = packing[0] == "--sizes"
        if measured:                    # the functions left out keep their measure for the builds that have them
            kept = dict(line.split() for line in SPA_CODE_SIZES.read_text(encoding="utf-8").splitlines())
            sizes = {name: int(kept[name]) for name in left_out if name in kept} | sizes
            # (kept in the ROM as spa_NAME, extract_spa_objects.py's --renamed: packed by the measure of that)
            sizes |= {name: sizes[f"spa_{name}"] for name in left_out if f"spa_{name}" in sizes}
        SPA_CODE_SIZES.write_text("".join(f"{name} {size}\n" for name, size in sorted(sizes.items())),
                                  encoding="utf-8", newline="\n")
        print(f"spa's code: {sum(size for _, size in areas):,} bytes in {len(areas)} banks, the fullest "
              f"{max(size for _, size in areas):,}" + (f"; over 16 KB: {over}" if over else ""), flush=True)
        if measured and not over:
            break
    else:
        if over:
            sys.exit(f"spa's code is over 16 KB in {over} after it was packed by its sizes")
    return code_banks


def smslib(make, kit, sdcc):
    """devkitSMS's SMSlib_GG.lib is built with SDCC's old calling convention, which the linker refuses with 4.5's:
    it is built again here, from a copy of its sources, with its own Makefile"""
    library = HERE / "build" / "smslib" / "SMSlib_GG.lib"
    if not library.exists():
        shutil.copytree(kit / "SMSlib" / "src", library.parent, dirs_exist_ok=True)
        run([make, "-C", library.parent, "SMSlib_GG.lib"], sdcc)
    return library


# the test ROM of spa's C on spa's runtime (--test-spa): its data's 3 banks, then spa's ROM, spa's code, the runtime
SPA_TEST = HERE / "build" / "spa_test"
SPA_TEST_REF = HERE / "build" / "spatest" / "ref"
SPA_TEST_SCRIPT = Path("D:/vs-cheviman/spa-decomp/tests/controls/objects_1-1.txt")
SPA_RUNTIME = HERE / "build" / "spa_rt"


def held_by(rels, banks):
    """{bank: the bytes that the objects of SDCC put in it}, for these banks"""
    held = dict.fromkeys(banks, 0)
    for rel in rels:
        if rel.suffix == ".rel":
            for number, size in re.findall(r"^A _BANK(\d+) size ([0-9A-F]+)", rel.read_text(encoding="utf-8"), re.M):
                if int(number) in held:
                    held[int(number)] += int(size, 16)
    return held


def fixed_code_fits(map_path):
    """stop if the fixed code (bank 0, slot 0: crt0, the port's fixed files, the libraries) reaches past 0x4000:
    what lies past it is read from whatever bank slot 1 holds then, and runs as garbage (the link does not say)"""
    end, last = 0, ""
    for line in map_path.read_text(encoding="utf-8", errors="replace").splitlines():
        words = line.split()
        if len(words) >= 3 and words[0].startswith("_") and "(REL" in line and len(words[1]) == 8:
            start, size = int(words[1], 16), int(words[2], 16)
            if start < 0xC000 and size and start + size > end:
                end, last = start + size, words[0]
    if end > BANK_SIZE:
        sys.exit(f"{map_path.name}: the fixed code ends at {end:04X} ({last}), past {BANK_SIZE:04X}: "
                 f"{end - BANK_SIZE} bytes must go to a bank")
    print(f"the fixed code ends at {end:04X}, {BANK_SIZE - end:,} bytes left")


STACK_ROOM = 0x180                          # the stack's bytes below 0xDFF0 (crt0's SP): it went down to DED7 (0x119)


def ram_fits(map_path, limit=0xDFF0):
    """stop if the RAM's variables (0xC000 up: _DATA, _INITIALIZED, _BSS, _HEAP) leave the stack less than
    STACK_ROOM: the stack goes down over them (13-12-2026: 192 bytes more of screen.c's and the hand's statics, and
    the act ran a few hundred frames, then into garbage)"""
    symbols = {}
    for line in map_path.read_text(encoding="utf-8", errors="replace").splitlines():
        words = line.split()
        if len(words) >= 2 and re.fullmatch(r"[0-9A-F]{8}", words[0]) and re.fullmatch(r"[sl]__\w+", words[1]):
            symbols[words[1]] = int(words[0], 16)
    end = max(symbols.get(f"s__{area}", 0) + symbols.get(f"l__{area}", 0)
              for area in ("DATA", "INITIALIZED", "BSS", "HEAP"))
    if end > limit:
        sys.exit(f"{map_path.name}: the RAM's variables end at {end:04X}, over the tables at {limit:04X}")
    if end > 0xDFF0 - STACK_ROOM:
        sys.exit(f"{map_path.name}: the RAM's variables end at {end:04X}, leaving the stack {0xDFF0 - end} bytes "
                 f"(it needs {STACK_ROOM}): {end - (0xDFF0 - STACK_ROOM)} bytes too many")
    print(f"the RAM's variables end at {end:04X}, {0xDFF0 - end:,} bytes for the stack")


# the modules whose variables an act's load makes again from 0: a screen between two acts can use their place, and clears it after
ACT_ONLY = ("level", "sprites", "player", "collision", "objects", "anim", "camera", "boss", "player_objects", "goal", "tally", *ZONE_BANKED)


def over_acts(rels):
    """-D options: the two longest stretches of RAM of ACT_ONLY's variables, where the linker is to put them (_DATA from C000h, in the
    objects' order; the special stage's own two structs take none once they are given these)"""
    stretches, at, start = [], 0xC000, None
    for path in [*rels, None]:
        size = 0
        if path and path.stem != "special_stage" and path.suffix == ".rel":
            found = re.search(r"^A _DATA size ([0-9A-F]+)", path.read_text(encoding="utf-8", errors="replace"), re.M)
            size = int(found[1], 16) if found else 0
        if path and (path.stem in ACT_ONLY or not size):
            start = at if start is None else start
        elif start is not None:
            stretches.append((at - start, start))
            start = None
        at += size
    (size, first), (size_2, second) = sorted(stretches, reverse=True)[:2]
    print(f"the acts' variables: {size:,} bytes at {first:04X}, {size_2:,} at {second:04X}")
    return [f"-DSS_RAM=0x{first:04X}", f"-DSS_RAM_SIZE={size}", f"-DSS_RAM_2=0x{second:04X}", f"-DSS_RAM_2_SIZE={size_2}"]


def kept_data(tool, others, command, generated, first_bank):
    """The files a slow tool makes, into GENERATED: kept from one build to the next, by the tool's text, OTHERS' and the first bank
    (spa's assets do not change; without build/special_cache they are made again)"""
    key = hashlib.sha256((HERE / "tools" / tool).read_bytes() + others).hexdigest()[:12]
    kept = HERE / "build" / "special_cache" / f"{Path(tool).stem}_{key}_{first_bank}"
    if not kept.exists():
        made = kept.with_name(f"{kept.name}_{os.getpid()}")
        made.mkdir(parents=True)
        run(["py", "-3.10", HERE / "tools" / tool, *command, made, "--first-bank", str(first_bank)])
        try:
            made.rename(kept)
        except OSError:                         # (another build has just made them)
            kept = made
    for path in kept.iterdir():
        shutil.copyfile(path, generated / path.name)


def special_data(generated, first_bank):
    """the special stages', and their last bank"""
    kept_data("convert_special.py", (HERE / "tools" / "convert_objects.py").read_bytes(), [], generated, first_bank)
    return int(re.search(r"#define SS_LAST_BANK (\d+)", (generated / "special_data.h").read_text()).group(1))


def build_spa_test(args, sdcc, kit):
    """build/spa-test.gg: spa's decompiled C run from the BIOS's hand-over on spa's runtime as it comes, each frame
    checked against spa's dumps to frame --test-spa (src/spa/test, tools/make_spa_test.py, tools/check_spa_test.py)"""
    generated, build = SPA_TEST / "gen", SPA_TEST / "rel"
    shutil.rmtree(SPA_TEST, ignore_errors=True)
    build.mkdir(parents=True)
    first_data = 2
    run([sys.executable, HERE / "tools" / "make_spa_test.py", "--ref", SPA_TEST_REF, "--script", SPA_TEST_SCRIPT,
         "--first-bank", str(first_data), "--last-frame", str(args.test_spa), "-o", generated])
    run([sys.executable, HERE / "tools" / "pack_spa_rom.py", "--all", "--out", generated,
         "--first-bank", str(first_data + 3)])
    code_banks = spa_code(sdcc, build, first_data + 3 + SPA_ROM_BANKS)
    # spa's runtime (tools/extract_spa_runtime.py): a code bank a file, compiled with the port's hosted headers
    run([sys.executable, HERE / "tools" / "extract_spa_runtime.py", "-o", SPA_RUNTIME])
    runtime_banks = list(enumerate(sorted((SPA_RUNTIME / "src").glob("*.c")), code_banks[-1][0] + 1))
    flash, flash_bank = SPA_SRC / "test" / "flash.c", runtime_banks[-1][0] + 1   # the board's flash
    if flash_bank > LAST_CODE_BANK:
        sys.exit(f"the test ROM's code needs banks up to {flash_bank}: past {LAST_CODE_BANK}")
    library = smslib(args.make, kit, sdcc)
    sdcc_c = [sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11"]
    include = ["-I", HERE / "src", "-I", SPA_SRC, "-I", SPA_SRC / "test", "-I", generated, "-I", SPA_RUNTIME / "include",
               "-I", kit / "SMSlib" / "src"]
    runtime_include = ["-D__attribute__(x)=", "-I", SPA_SRC / "hosted", "-I", SPA_RUNTIME / "include"]
    fixed = [SPA_SRC / "test" / "main.c", SPA_SRC / "test" / "board.c", SPA_SRC / "layer.c",
             SPA_SRC / "tlcs900.c", generated / "spa_test_data.c", generated / "spa_rom_map.c"]
    hosted = SPA_SRC / "hosted" / "hosted.c"          # (with the runtime's headers, as the runtime's files)
    data_banks = sorted((int(re.fullmatch(r"\w+_bank(\d+)", path.stem).group(1)), path)
                        for path in generated.glob("*.c") if re.fullmatch(r"\w+_bank\d+", path.stem))
    copies = (widened([SPA_C / "spa_table.c"], SPA_INCLUDE, "spa_table")
              | widened([path for path in fixed if path.stem in WIDENED_PORT], include, "port")
              | widened([path for _, path in runtime_banks], runtime_include, "spa_rt"))
    run_all([[*sdcc_c, *include, "-o", build / f"{path.stem}.rel", copies.get(path, path)] for path in fixed]
            + [[*sdcc_c, *SPA_INCLUDE, "-o", build / "spa_table.rel", copies[SPA_C / "spa_table.c"]]]
            + [[*sdcc_c, *runtime_include, "-o", build / "hosted.rel", hosted]]
            + [[*sdcc_c, "--constseg", f"BANK{number}", *include, "-o", build / f"{path.stem}.rel", path]
               for number, path in data_banks]
            + [[*sdcc_c, "--codeseg", f"BANK{number}", *runtime_include, "-o", build / f"{path.stem}.rel",
                copies[path]] for number, path in runtime_banks]
            + [[*sdcc_c, "--codeseg", f"BANK{flash_bank}", "--constseg", f"BANK{flash_bank}", *include,
                "-o", build / "flash.rel", flash]])
    rom = HERE / "build" / "spa-test.gg"
    run([sdcc / "sdcc", "-o", build / "spa-test.ihx", "-mz80", "--no-std-crt0", "--data-loc", "0xC000",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x8000:X}" for number, _ in data_banks],
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x4000:X}" for number, _ in code_banks + runtime_banks],
         f"-Wl-b_BANK{flash_bank}=0x{flash_bank * 0x10000 + 0x4000:X}",
         kit / "crt0" / "crt0_sms.rel", *[build / f"{path.stem}.rel" for path in fixed], build / "spa_table.rel",
         build / "hosted.rel",
         library, *[build / f"{path.stem}.rel" for _, path in data_banks + code_banks + runtime_banks],
         build / "flash.rel"])
    fixed_code_fits(build / "spa-test.map")
    run([sdcc / "makesms", build / "spa-test.ihx", rom])
    print(f"{rom.relative_to(HERE)}: {rom.stat().st_size:,} bytes, frames {args.test_spa} and before checked; "
          f"the map {(build / 'spa-test.map').relative_to(HERE)}")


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
    parser.add_argument("--tails", action="store_true", help="the option PLAY AS starts on TAILS")
    parser.add_argument("--zone", choices=[path.stem[5:] for path in sorted((HERE / "src").glob("zone_*.c"))], help="a ROM with "
                        "only this zone's acts and objects, to work on them: no other zone's files are compiled")
    parser.add_argument("--name", help="the game's ROM is build/NAME.gg, built in build/game-NAME: several can be built at once")
    parser.add_argument("--direct", action="store_true", help="the game without the logo, the title and the acts' cards: it "
                        "starts in the act (the tests' key scripts count from there)")
    parser.add_argument("--no-edits", action="store_true", help="spa's ROM as it is, without assets/gg_edits.txt's "
                        "changes (the Game Gear's texts: Press 1, Options): to compare")
    parser.add_argument("--play", metavar="DUMP", help="the RAM dump (ngpref --dump) the normal ROM starts from: "
                        "spa's player and camera there (tools/make_play.py); default the act's first dump")
    parser.add_argument("--spa", action="store_true", help="the playable ROM with spa's decompiled C as the game (plan "
                        "stage 5): spa's game from the act's full dump (SPA_DUMPS, or --play's), the port drawing what "
                        "it leaves in spa's RAM (src/spa/spa_play.c)")
    parser.add_argument("--test-dumps", default="build/ref/dumps/zone1", help="ngpref --dump's RAM of those frames")
    parser.add_argument("--test-spa", type=int, metavar="LAST", help="the test ROM build/spa-test.gg instead: spa's "
                        "C on spa's runtime from the hand-over, checked against spa's dumps to frame LAST "
                        "(build_spa_test)")
    args = parser.parse_args()
    sdcc, kit = Path(args.sdcc) / "bin", Path(args.devkitsms)
    if args.test_spa:
        build_spa_test(args, sdcc, kit)
        return
    game = not args.spa
    folder = f"game-{args.name}" if args.name else "game"
    build = HERE / "build" / (f"{folder}/rom" if game else "rom")
    build.mkdir(parents=True, exist_ok=True)
    generated = HERE / "build" / (f"{folder}/gen" if game else "gen")
    shutil.rmtree(generated, ignore_errors=True)      # an act's banks are not another's: no file of the last one is left
    if game:                                    # the game's acts, each with its banks (src/acts.h); a test has only its own
        acts = [act for act in GAME_ACTS if act.startswith(args.zone)] if args.zone else GAME_ACTS if args.act == GAME_ACTS[0] and not (args.test or args.test_chains or args.campath) else [args.act]
        dumps = [Path(args.play) if args.play and act == args.act else first_dump(act) for act in acts]
        if "chaotic_space" in acts:             # (made by a tool of its own, at once: spa has no level there)
            run([sys.executable, HERE / "tools" / "convert_chaotic_space.py"])
        packing = [sys.executable, HERE / "tools" / "pack_acts.py", *[HERE / "build" / "levels" / act for act in acts],
                   "--dumps", *dumps, "--out", generated, "--first-bank", "2", "--room-after", BOSS_ACT]
        text_bank = int(subprocess.run([str(part) for part in [*packing, "--layout"]], capture_output=True, text=True, check=True).stdout.split()[-1])
        last_boss_bank = text_bank + 2 * ("last_utopia" in acts) + (BOSS_ACT not in acts)
        coll_last = last_boss_bank
    else:
        run([sys.executable, HERE / "tools" / "pack.py", HERE / "build" / "levels" / args.act, "--out", generated,])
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
    if game:
        run([sys.executable, HERE / "tools" / "convert_player.py", "--character", "1", "--out", generated, "--first-bank",
             str(player_last + 1)])
        player_last = int(re.search(r"#define TAILS_LAST_BANK (\d+)", (generated / "tails_sprites.h").read_text()).group(1))
    if game:                                    # the logo, the title and the acts' cards
        run([sys.executable, HERE / "tools" / "grab_pictures.py"])
        run([sys.executable, HERE / "tools" / "convert_pictures.py", *GAME_ACTS, "--out", generated, "--first-bank",
             str(player_last + 1)])
        player_last = int(re.search(r"#define PICTURES_LAST_BANK (\d+)", (generated / "pictures_data.h").read_text()).group(1))
        captures, cartridge = HERE / "build" / "sound", next(path for path in sorted((HERE.parent / "spa-decomp" / "rom").iterdir())
                                                             if path.stat().st_size == 2097152)
        if len(list(captures.glob("sound_*.json"))) < SOUNDS:       # spa's driver, run on each of its sounds: once
            run_all([["node", HERE / "tools" / "capture_sound.mjs", cartridge, captures, "--part", f"{part}/12"]
                     for part in range(12)])
        run([sys.executable, HERE / "tools" / "convert_sound.py", captures, generated, "--rom", cartridge, "--first-bank",
             str(player_last + 1)])
        player_last = int(re.search(r"#define SOUND_LAST_BANK (\d+)", (generated / "sound_data.h").read_text()).group(1))
        player_last = special_data(generated, player_last + 1)
        kept_data("convert_puzzle.py", b"".join((HERE / "tools" / name).read_bytes() for name in ("convert_pictures.py", "gg_format.py")), ["--out"],
                  generated, player_last + 1)
        player_last = int(re.search(r"#define PUZZLE_LAST_BANK (\d+)", (generated / "puzzle_data.h").read_text()).group(1))
        run([sys.executable, HERE / "tools" / "grab_ending.py"])
        pack = re.search(r"\ndef pack\(.*?\n\n\n", (HERE / "tools" / "convert.py").read_text(encoding="utf-8"), re.S)[0].encode()
        kept_data("convert_ending.py", b"".join((HERE / "tools" / name).read_bytes() for name in ("grab_ending.py", "k2ge.py", "gg_format.py", "convert_closing.py")) + pack,
                  ["--out"], generated, player_last + 1)
        if "last_utopia" in acts:               # (its boss's banks take frames at their end too)
            run([sys.executable, HERE / "tools" / "convert_boss_last_utopia.py", HERE / "build" / "levels" / "last_utopia",
                 "--out", generated, "--bank", str(text_bank + 1)])
        # the acts, with the objects' frames where the other banks have room at their end, then in banks of their own
        include = ["-I", kit / "SMSlib" / "src", "-I", HERE / "src", "-I", SPA_SRC, "-I", generated]
        ends = {int(path.stem.rsplit("_bank", 1)[1]): path for path in [*generated.glob("*_bank*.c"), *generated.glob("*_bank*.bin")]}
        named = {bank: path for bank, path in ends.items() if path.suffix == ".c"}
        run_all([[sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11", "--constseg", f"BANK{bank}", *include, "-o", build / f"end{bank}.rel", path]
                 for bank, path in named.items()])
        held = {bank: int(re.search(rf"^A _BANK{bank} size ([0-9A-F]+)", (build / f"end{bank}.rel").read_text(), re.M)[1], 16) if bank in named
                else path.stat().st_size for bank, path in ends.items()}
        # the code's banks go before the frames', which take the room at their end too: packed here for their headers and again once
        # the code is linked, when that room is known (frames_in)
        zones = [module for module in ZONE_BANKED if not args.zone or f"{module}_".startswith(f"zone_{args.zone}_")]     # (a zone can have two files)
        owners = [module for module in zones if ZONE_SHARED.get(module) not in zones]
        port_bank = max(ends) + 1
        packing += ["--text-bank", str(text_bank), "--frames-first", str(port_bank + 6 + len(owners))]     # (6: the banks that are no zone's)
        run([*packing, "--holes", json.dumps(held)])
        tiles_banks = json.loads((generated / "tiles_banks.json").read_text())
        boss_banks = {BOSS_ACT: tiles_banks["room"] or last_boss_bank}       # (a ROM without the act: any)
        palettes = generated / BOSS_ACT             # (a test's ROM may not have the act: any colours do)
        run([sys.executable, HERE / "tools" / "convert_boss.py", HERE / "build" / "levels" / BOSS_ACT, "--palettes",
             palettes if palettes.is_dir() else generated / acts[0], "--out", generated, "--bank", str(boss_banks[BOSS_ACT])])
        if "last_utopia" in acts:
            boss_banks["last_utopia"] = text_bank + 2
            last_end = [sys.executable, HERE / "tools" / "convert_last_utopia_end.py", HERE / "build" / "levels" / "last_utopia", "--out", generated]
            run(last_end)
        for act, bank in boss_banks.items():    # level_queue_tile's number has 7 bits for the bank, from the act's first one of tiles
            if act in tiles_banks and not 0 <= bank - tiles_banks[act] < 128:
                sys.exit(f"{act}: its boss's tiles are in bank {bank}, too far from the act's ({tiles_banks[act]})")
    start_x, start_y = (int(value) for value in args.start.split(","))
    include = ["-I", kit / "SMSlib" / "src", "-I", HERE / "src", "-I", SPA_SRC, "-I", generated,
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
        for stale in [*generated.glob("play_bank*.c"), generated / "play_spa.h"]:    # an earlier --spa build's
            stale.unlink(missing_ok=True)
        if args.spa:
            # spa's game from its entry, the BIOS's hand-over (the whole game: the SEGA screen, the title, the
            # acts); with --play, from that full dump (the K2GE's too) instead
            boot = [] if args.play else ["--boot", SPA_HANDOVER]
            dump = Path(args.play) if args.play else first_dump(args.act)
            run([sys.executable, HERE / "tools" / "make_play.py", dump, "-o", generated / "play_data.c",
                 "--spa", str(player_last + 1), *boot])
            include += ["-DSPA", "-I", SPA_C]
        include.append("-DPLAY")
        if args.direct:
            include.append("-DDIRECT")
        if args.tails:
            include.append("-DTAILS_FIRST")
    # spa's decompiled C (plan stage 5): its ROM after the act's data, its code after its ROM; table.c is fixed code
    data_last = max(int(match.group(1)) for path in [*generated.rglob("*.c"), *generated.glob("*.bin")]
                    if (match := re.fullmatch(r"\w+_bank(\d+)", path.stem)))
    if game:
        code_banks = []
    else:
        run([sys.executable, HERE / "tools" / "pack_spa_rom.py", "--all", "--out", generated,
             "--first-bank", str(data_last + 1), *([] if args.no_edits else ["--edits", HERE / "assets" / "gg_edits.txt"])])
        first_code = data_last + 1 + SPA_ROM_BANKS
        code_banks = spa_code(sdcc, build, first_code, SPA_VIDEO + SPA_HAND if args.spa else ())
        port_bank = code_banks[-1][0] + 1
    screen_bank = port_bank + 1
    hand_bank = screen_bank + 1
    if not game:
        zones = owners = []
    if args.zone:
        include.append(f"-DONLY_ZONE=zone_{args.zone}")
    zone_bank = {module: hand_bank + 1 + owners.index(module if module in owners else ZONE_SHARED[module]) for module in zones}
    special_bank = hand_bank + len(owners) + 1
    ending_bank = special_bank + 1
    sprites_bank = ending_bank + 1 if game else hand_bank + 1       # (the game's: the pictures')
    if sprites_bank > LAST_CODE_BANK:
        sys.exit(f"the code needs banks {port_bank} to {sprites_bank}: past {LAST_CODE_BANK}")
    library = smslib(args.make, kit, sdcc)
    sources = sorted(path for folder in (HERE / "src", *(() if game else (SPA_SRC,)), generated) for path in folder.glob("*.c")
                     if not re.fullmatch(r"(\w+_)?bank\d+", path.stem) and path.stem not in PORT_BANKED
                     and not path.stem.startswith(("zone_", "special_", "ending")) and path.stem not in SCREEN_BANKED + OBJECTS_BANKED + BOSS_BANKED + ENDING_BANKED + PICTURES_BANKED + ZONE_BANKED
                     and path.stem not in HAND_BANKED + SPRITES_BANKED
                     and path.stem not in LEFT_OUT_SOURCES + (() if game else GAME_ONLY))
    port_banked = [source_of(module) for module in PORT_BANKED if not game or module not in OBJECTS_BANKED]
    screen_banked = [source_of(module) for module in OBJECTS_BANKED] if game else [source_of(module) for module in SCREEN_BANKED]
    hand_banked = [(hand_bank, source_of(module)) for module in BOSS_BANKED] + [
                   (zone_bank[module], source_of(module)) for module in zones] + [
                   (special_bank, source_of(module)) for module in SPECIAL_BANKED] + [
                   (ending_bank, source_of(module)) for module in ENDING_BANKED] + [
                   (sprites_bank, source_of(module)) for module in PICTURES_BANKED] if game else [(bank, source_of(module)) for bank, modules in
                   ((hand_bank, HAND_BANKED), (sprites_bank, SPRITES_BANKED)) for module in modules]
    sources.sort(key=lambda path: path.stem != "main")       # main first: crt0, then main, as devkitSMS's README
    if not game:
        sources.append(SPA_C / "spa_table.c")
    banks = sorted((int(re.fullmatch(r"(?:\w+_)?bank(\d+)", path.stem).group(1)), path)
                   for folder in (HERE / "src", generated) for path in folder.rglob("*.c")
                   if re.fullmatch(r"(?:\w+_)?bank\d+", path.stem))
    sdcc_c = [sdcc / "sdcc", "-c", "-mz80", "--std-sdcc11"]
    copies = {} if game else (widened([SPA_C / "spa_table.c"], SPA_INCLUDE, "spa_table")
              | widened([path for path in sources if path.stem in WIDENED_PORT], include, "port"))
    run_all([[*sdcc_c, *(SPA_INCLUDE if path.parent == SPA_C else include), "-o", build / f"{path.stem}.rel",
              copies.get(path, path)] for path in sources]
            + [[*sdcc_c, "--constseg", f"BANK{number}", *include, "-o", build / f"bank{number}.rel", path]
               for number, path in banks]
            + [[*sdcc_c, "--codeseg", f"BANK{port_bank}", *include, "-o", build / f"{path.stem}.rel", path]
               for path in port_banked]
            + [[*sdcc_c, "--codeseg", f"BANK{screen_bank}", "--constseg", f"BANK{screen_bank}", *include,
                "-o", build / f"{path.stem}.rel", path] for path in screen_banked]
            + [[*sdcc_c, "--codeseg", f"BANK{number}", "--constseg", f"BANK{number}", *include,
                "-o", build / f"{path.stem}.rel", path] for number, path in hand_banked])
    rels = [*[build / f"{path.stem}.rel" for path in sources], library,
            *[build / f"bank{number}.rel" for number, _ in banks],
            *[build / f"{path.stem}.rel" for _, path in code_banks], *[build / f"{path.stem}.rel" for path in port_banked],
            *[build / f"{path.stem}.rel" for path in screen_banked], *[build / f"{path.stem}.rel" for _, path in hand_banked]]
    if game:                                    # the special stage's variables, over the acts', and the ring of the endings' unpacking
        over = over_acts(rels)
        run_all([[*sdcc_c, "--codeseg", f"BANK{number}", "--constseg", f"BANK{number}", *include, *over,
                  "-o", build / f"{module}.rel", source_of(module)] for number, module in ((special_bank, "special_stage"), (ending_bank, "ending"))])
    run([sdcc / "sdcc", "-o", build / "spa-gg.ihx", "-mz80", "--no-std-crt0", "--data-loc", "0xC000",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x8000:X}" for number, _ in banks],
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x4000:X}" for number, _ in code_banks],
         f"-Wl-b_BANK{port_bank}=0x{port_bank * 0x10000 + 0x4000:X}",
         *[f"-Wl-b_BANK{number}=0x{number * 0x10000 + 0x4000:X}"
           for number in ((screen_bank, *range(hand_bank, sprites_bank + 1)) if game else (screen_bank, hand_bank, sprites_bank))],
         kit / "crt0" / "crt0_sms.rel", *rels])
    fixed_code_fits(build / "spa-gg.map")
    ram_fits(build / "spa-gg.map", *([GAME_PAGES] if game else []))
    if game:                                    # the objects' frames, now with the ends of the code's banks and of the first boss's
        headers = {path: path.read_bytes() for path in [*generated.glob("*.h"), generated / "acts_data.c"]}
        for path in generated.glob("object_sprites_bank*.bin"):
            path.unlink()
        held |= held_by(rels, [*range(port_bank, sprites_bank + 1), *([boss_banks[BOSS_ACT]] if BOSS_ACT in acts else [])])
        run([*packing, "--holes", json.dumps(held)])
        if "last_utopia" in acts:               # (its end is in the tally's bank, which has just been written again)
            run(last_end)
        if changed := [path.name for path, text in headers.items() if path.read_bytes() != text]:
            sys.exit(f"the frames' second packing changes what the code was compiled with: {', '.join(changed)}")
        for bank, (at, frames) in json.loads((generated / "fills.json").read_text()).items():
            if int(bank) in ends and int(bank) not in named:            # (the others' go in the ROM itself, below)
                ends[int(bank)].write_bytes(ends[int(bank)].read_bytes() + bytes.fromhex(frames))
        last = max(int(path.stem.rsplit("_bank", 1)[1]) for path in generated.glob("*_bank*.bin"))
        if max(last, sprites_bank) > LAST_BANK:
            sys.exit(f"the game needs banks up to {max(last, sprites_bank)}: past {LAST_BANK}")
    data = {int(path.stem.rsplit("_bank", 1)[1]): path for path in generated.glob("*_bank*.bin")}
    rom = HERE / "build" / (f"{args.name}.gg" if args.name else "sonic-gg.gg" if game else "spa-gg.gg")
    run([sdcc / "makesms", build / "spa-gg.ihx", rom])
    image = bytearray(rom.read_bytes())
    for number, path in data.items():           # the banks of data that no C names go in as they are
        held = path.read_bytes()
        if number > LAST_CODE_BANK or len(held) > 0x4000 or len(set(image[number * 0x4000:number * 0x4000 + 0x4000])) > 1:
            sys.exit(f"{path.name}: the bank is not free")
        image[number * 0x4000:number * 0x4000 + len(held)] = held
    if game:                                    # and the objects' frames at the end of the ones C names
        for number, (at, frames) in json.loads((generated / "fills.json").read_text()).items():
            at, frames = int(number) * 0x4000 + at, bytes.fromhex(frames)
            if number not in map(str, data):
                if len(set(image[at:at + len(frames)])) > 1:
                    sys.exit(f"bank {number} has something where the objects' frames go")
                image[at:at + len(frames)] = frames
    rom.write_bytes(image)
    print(f"build/{rom.name}: {rom.stat().st_size:,} bytes, the last bank {max(n for n in range(255) if len(set(image[n * 0x4000:n * 0x4000 + 0x4000])) > 1)}")


if __name__ == "__main__":
    main()
