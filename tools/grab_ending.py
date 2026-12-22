"""spa's video memory in the endings, for tools/convert_ending.py, from the reference emulator (spa-decomp's ngpref):
build/ending/bad_FRAME.bin, good_FRAME.bin, ruin_FRAME.bin, the scene after Knuckles, and chaos_FRAME.bin, the one before Chaotic Space
(the K2GE's, 8000-BFFF).

Usage: py tools/grab_ending.py        (only when some are not there)
"""
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
SPA = Path("D:/vs-cheviman/spa-decomp")
OUT = HERE / "build" / "ending"
# the debug menu's DIRECTION (tests/controls/direction.txt): ENDING_1, the bad ending, or ENDING_2, the good one, at 870
MENU = "600 poke 499C DB\n650 press down\n680 press down\n710 press down\n740 press a\n"
SCRIPTS = {"bad": MENU + "800 press down\n870 press a\n9000 end\n",
           "good": MENU + "800 press down\n840 press down\n870 press a\n9000 end\n"}
RUIN_SCRIPT = SPA / "tests" / "controls" / "boss_4-2.txt"     # Knuckles beaten at 2800; then all goes by itself
RUIN, RUIN_PLANE = range(3206, 4576, 2), range(4586, 5060, 2)  # the ruin, the plane: a step is 2 frames
CHAOS_SCRIPT = SPA / "tests" / "controls" / "true_ending.txt"  # Last Utopia's boss beaten with the six emeralds
CHAOS = range(3884, 4316, 2)
STILLS = {"bad": (985, 1141, 1293), "good": (1031, 1271, 1521)}
FALL = range(1438, 1522, 4)                     # the fire comes down, 2 pixels a frame
CROSS = range(1500, 1522)                       # Sonic and Tails's plane before it, all of it on the screen
BLAST = range(1640, 1646)
SKY = 2080
PLANE = range(2100, 2106)
ROLL = range(2240, 6800, 60)
JUMP = range(6986, 7036, 2)
POSE = {"bad": 7180, "good": 6860}              # the word on; then without it; then with THANKS FOR YOUR PLAYING in its place
WORDLESS = {"bad": 7062, "good": 6756}
THANKS = {"bad": 7400, "good": 7100}
EGGMAN = range(7590, 7640, 4)
FRAMES = {"bad": sorted({*STILLS["bad"], *FALL, *CROSS, *BLAST, SKY, *PLANE, *ROLL, *JUMP, POSE["bad"], WORDLESS["bad"], THANKS["bad"], *EGGMAN}),
          "good": sorted({*STILLS["good"], POSE["good"], WORDLESS["good"], THANKS["good"]}),
          "ruin": [*RUIN, *RUIN_PLANE],
          "chaos": [*CHAOS]}


def grab(name):
    if all((OUT / f"{name}_{frame}.bin").exists() for frame in FRAMES[name]):
        return
    with tempfile.TemporaryDirectory() as folder:
        script = Path(folder, "script.txt")
        script.write_text(SCRIPTS[name] if name in SCRIPTS else
                          (RUIN_SCRIPT if name == "ruin" else CHAOS_SCRIPT).read_text(encoding="utf-8"), encoding="utf-8")
        subprocess.run([SPA / "build" / "bin" / "ngpref.exe", "--nvram", "build/setup.nv", "--script", script, "--frames", str(max(FRAMES[name]) + 2),
                        "--dump", *map(str, FRAMES[name]), "--dump-dir", folder], cwd=SPA, check=True, stdout=subprocess.DEVNULL)
        for frame in FRAMES[name]:
            (OUT / f"{name}_{frame}.bin").write_bytes(Path(folder, f"{frame}_k2ge.bin").read_bytes())


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(3) as threads:
        list(threads.map(grab, FRAMES))
