"""spa-gg: checks the hand-written functions (src/spa/spa_hand.c, tools/build.py's SPA_HAND) against spa's own on the PC.

    py tools/check_hand.py [FUNCTION...] [--fuzz N] [--seed S]

Builds tools/host/hand.c with src/spa/spa_hand.c (each hand function renamed hand_Name, tools/host/hand/spa_program.h
for the Game Gear's header) and spa-decomp's MSVC libraries (Visual Studio Build Tools' cl, as tools/host_test.py),
then runs it on act 1's dumps (build/ref/dumps/zone1, the work RAM of the odd frames of ngpref's zone1 recording)
for each function: the dump's own state and N fuzzed ones a frame. Exit 1 if any case differs."""
import argparse, os, re, subprocess, sys, time
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
SPA = Path("D:/vs-cheviman/spa-decomp")
# the generation of spa's C checked against, and its libraries: spa-decomp's own, or a copy (its next round changes them)
DECOMPILED = Path(os.environ.get("SPA_DECOMPILED", SPA / "build/decompiled")).as_posix()
LIBRARIES = Path(os.environ.get("SPA_LIBRARIES", SPA / "build/msvc/Release")).as_posix()
VCVARS = r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
DUMPS = HERE / "build" / "ref" / "dumps" / "zone1"


def hand_functions():
    text = (HERE / "tools" / "build.py").read_text(encoding="utf-8")
    return re.findall(r'"(\w+)"', re.search(r"SPA_HAND = \(([^)]*)\)", text).group(1))


def build(functions, out):
    out.mkdir(parents=True, exist_ok=True)
    spa_include = f"/I{DECOMPILED} /I{SPA}/build/decompiled_sound /I{SPA}/tools/console/ngp/runtime/include"
    flags = "/nologo /O2 /W3 /utf-8 /std:c11 /MD /D_CRT_SECURE_NO_WARNINGS"
    renamed = " ".join(f"/D{name}=hand_{name}" for name in functions)
    present = " ".join(f"/DHAND_{name}" for name in functions)     # hand.c's table: the functions SPA_HAND has
    libs = " ".join(["spa_decompiled.lib", "spa_decompiled_sound.lib", "ngp_game.lib", "ngp_runtime.lib",
                     "spa_frame_waits.lib"])
    script = out / "build.bat"
    script.write_text("\r\n".join([
        "@echo off",
        f'call "{VCVARS}" >nul 2>nul',
        f'cd /d "{out}"',
        f"cl {flags} /c {present} {spa_include} {HERE / 'tools/host/hand.c'} || exit /b 1",
        f"cl {flags} /c /DSPA {renamed} /I{HERE / 'tools/host/hand'} {spa_include} spa_hand.c spa_sprites.c || exit /b 1",
        f"link /nologo /OUT:hand.exe hand.obj spa_hand.obj spa_sprites.obj /LIBPATH:{LIBRARIES} {libs} || exit /b 1",
        ""]))
    # a copy, so that program.h's own includes (ngp/game.h) are spa-decomp's, not src/'s beside spa_hand.c
    for name in ("spa_hand.c", "spa_sprites.c", "spa_hand.h"):
        (out / name).write_bytes((HERE / "src" / "spa" / name).read_bytes())
    for old in out.glob("*.obj"):
        old.unlink()
    result = subprocess.run(["cmd.exe", "/c", str(script)], capture_output=True, text=True, errors="replace")
    if result.returncode != 0:
        print(result.stdout[-4000:], result.stderr[-2000:])
        sys.exit("check_hand: the build failed")
    return out / "hand.exe"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("functions", nargs="*", help="the hand functions to check (all of SPA_HAND's)")
    parser.add_argument("--fuzz", type=int, default=20, help="fuzzed cases a frame (20)")
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    functions = hand_functions()
    wanted = args.functions or functions
    if set(wanted) - set(functions):
        parser.error(f"not in SPA_HAND: {sorted(set(wanted) - set(functions))}")
    start = time.perf_counter()
    exe = build(functions, HERE / "build" / "hand")
    print(f"check_hand: built in {time.perf_counter() - start:.1f} s", flush=True)
    frames = sorted(int(p.name.split("_")[0]) for p in DUMPS.glob("*_main_ram.bin"))
    failed = 0
    for name in wanted:
        start = time.perf_counter()
        result = subprocess.run([exe, SPA / "assets", DUMPS, name, *map(str, frames), "--fuzz", str(args.fuzz),
                                 str(args.seed)], capture_output=True, text=True, errors="replace")
        lines = result.stdout.splitlines()
        print("\n".join(lines[:40] + (["..."] if len(lines) > 41 else []) + lines[-1:]), flush=True)
        print(f"check_hand: {name} in {time.perf_counter() - start:.1f} s", flush=True)
        if result.returncode != 0:
            print(result.stderr[-2000:])
            failed = 1
    sys.exit(failed)


if __name__ == "__main__":
    main()
