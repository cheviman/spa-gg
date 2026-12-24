"""generator/layout.json: the numbers of a build of the game (build/game-NAME, its log in local/base/NAME/bl.log) that the generator repeats:
each tool's first bank, the banks' lengths, the acts and the start of each (the bytes of spa's RAM tools/pack_acts.py reads), the ROM's hash.

Usage: py tools/make_layout.py NAME
"""
import hashlib
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "tools"))
import build  # noqa: E402

# pack_acts.py's start_of: (from 4000h) the player, the camera's, and single words and bytes
STARTS = [(0x2708, 76), (0x106C, 22), *((at - 0x4000, 2) for at in (0x67A4, 0x67A6, 0x67B8, 0x67BA, 0x67BC, 0x67BE, 0x67CE, 0x4000)),
          *((at - 0x4000, 1) for at in (0x5088, 0x67B4, 0x67B5, 0x67D2, 0x67AE))]
LEVEL_TIMES = {}


def main():
    name = sys.argv[1]
    log, rom = (HERE / "local" / "base" / name / "bl.log").read_text(encoding="utf-8", errors="replace"), (HERE / "build" / f"{name}.gg").read_bytes()
    gen = HERE / "build" / f"game-{name}" / "gen"

    def option(script, name, nth=0):            # (pack_acts.py's: its last run, the one of the ROM)
        lines = [line for line in log.splitlines() if f"{script}.py" in line and name in line]
        return re.search(rf"{name} (\{{.*?\}}|\S+)", lines[nth])[1]

    def last(header, name):
        return int(re.search(rf"#define {name} (\d+)", (gen / header).read_text())[1])
    first = {"player": option("convert_player", "--first-bank"), "tails": option("convert_player", "--first-bank", 1),
             "pictures": option("convert_pictures", "--first-bank"), "sound": option("convert_sound", "--first-bank"),
             "special": last("sound_data.h", "SOUND_LAST_BANK") + 1, "puzzle": last("special_data.h", "SS_LAST_BANK") + 1,
             "ending": last("puzzle_data.h", "PUZZLE_LAST_BANK") + 1,
             "acts": option("pack_acts", "--first-bank", -1), "text": option("pack_acts", "--text-bank", -1), "frames": option("pack_acts", "--frames-first", -1),
             "boss": option("convert_boss", "--bank")}
    acts = list(build.GAME_ACTS)
    starts = {}
    dumps = re.search(r"pack_acts\.py .*--dumps (.*?) --out", log)[1].split()
    for act, dump in zip(acts, dumps, strict=True):
        ram = Path(dump).read_bytes()
        starts[act] = {f"{at:X}": ram[at:at + length].hex() for at, length in STARTS}
    layout = {"acts": acts, "boss_act": build.BOSS_ACT, "first_banks": {name: int(bank) for name, bank in first.items()},
              "holes": json.loads(option("pack_acts", "--holes", -1)), "starts": starts, "level_times": LEVEL_TIMES, "sha256": hashlib.sha256(rom).hexdigest()}
    (HERE / "generator" / "layout.json").write_text(json.dumps(layout, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(first, layout["sha256"])


if __name__ == "__main__":
    main()
