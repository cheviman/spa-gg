"""The special stage's results on the Pocket, for tools/convert_special.py, from the reference emulator as tools/grab_pictures.py:
build/pictures/special_*.bmp. The first stage passed with the invincibility of its test (spa-decomp's special_stage_1), then all
six emeralds and the flower's continue poked in; and it failed (special_stage).

Usage: py tools/grab_special.py        (only the ones that are not there)
"""
from concurrent.futures import ThreadPoolExecutor

from grab_pictures import OUT, SPA, grab

CONTROLS = SPA / "tests" / "controls"
RESULT = 7400                                   # past the emerald: from here on, no more of the test's keys
SUMS = (7840, 7860, 7880, 7900)                 # the count's: the ten digits are in them


def runs():
    lines = (CONTROLS / "special_stage_1.txt").read_text(encoding="utf-8").splitlines()
    keys = [line for line in lines if line and not line.startswith("#") and int(line.split()[0]) < RESULT]
    keys += ["7450 poke 6A64 3F", "7700 poke 4223 03"]      # EmeraldMask; SSRes.ResultFlags
    return {"\n".join(keys) + "\n": {8040: "special_got", **{n: f"special_sum_{n}" for n in SUMS}}, "special_stage": {3300: "special_failed"}}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(2) as pool:
        list(pool.map(lambda run: grab(*run), runs().items()))


if __name__ == "__main__":
    main()
