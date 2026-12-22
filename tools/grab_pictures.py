"""The screens tools/convert_pictures.py converts, from the reference emulator (spa-decomp's ngpref): build/pictures/NAME.bmp.

Usage: py tools/grab_pictures.py        (only the ones that are not there)
"""
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
SPA = Path("D:/vs-cheviman/spa-decomp")
OUT = HERE / "build" / "pictures"
# the opening's frames: the ring from its first line on the screen to the black before the title (every frame), and the title's
# sky coming up, a level every 2 frames
RING_FRAMES = range(809, 1059)
FADE_FRAMES = range(1061, 1091, 2)
# the title's menu, GO TO ROOM and in it GAME OPTION, each option with and without the cursor
OPTIONS = """1300 press a
1500 press down
1600 press a
1900 press down
1960 press down
2020 press down
2080 press down
2140 press down
2200 press up
2260 press up
2320 press a
2470 press down
2490 press up
2500 press right
2560 press down
2620 press right
2680 press down
2740 press right
2770 press down
2790 press up
2800 press right
2860 press down
2920 press right
2980 press down
"""
# the title's menu once there is a save (StoryNextLevel and ClearedLevel): START, CONTINUE and GO TO ROOM
MENU_SAVED = """1200 poke 6A62 01
1200 poke 6A63 01
1300 press a
1500 press up
1600 press down
1700 press down
"""
# CONTINUE's screen (ZONE SELECT) at an act, with the acts so far reached: a chosen act's line lit, and 10 frames later not
ZONES = "1200 poke 6A62 {:02X}\n1200 poke 6A63 {:02X}\n1300 press a\n1500 press a\n"
ZONES_AT = {0: "zone_0", 1: "zone_1", 2: "zone_2", 4: "zone_4", 6: "zone_6", 8: "zone_8", 9: "zone_9", 10: "zone_10", 12: "zone_12", 13: "zone_13"}
# the options' SOUND TEST, open with the puzzle's boards: its hand moved from PLAY to REW, a song played; and FF through the 33 titles
SOUND_TEST = """1200 poke 6A62 0E
1200 poke 6B4A 07
1200 poke 6B4B 07
1300 press a
1500 press down
1600 press a
""" + "".join(f"{n} press down\n" for n in range(1900, 2160, 60)) + """2200 press up
2260 press up
2320 press a
2470 press down
2500 press down
2530 press down
2560 press down
2600 press a
"""
SOUND_PLAYED = SOUND_TEST + "2700 press left\n2720 press a\n2750 press right\n2780 press a\n"
SOUND_TITLES = SOUND_TEST + "2700 press left\n" + "".join(f"{2760 + 40 * n} press a\n" for n in range(32))
# the acts' cards, 95 frames after the debug menu's level select (tests/controls's scripts): act N-M's in objects_N-M
ACTS = {"1-2": "neo_south_island_act2", "2-1": "secret_plant_act1", "2-2": "secret_plant_act2", "3-1": "cosmic_casino_act1",
        "3-2": "cosmic_casino_act2", "4-1": "aquatic_relix_act1", "4-2": "aquatic_relix_act2", "5-1": "sky_chase", "5-2": "aerobase",
        "6-1": "gigantic_angel_act1", "6-2": "gigantic_angel_act2"}
CARDS = {f"objects_{act}": {845 + 30 * n: name} for n, (act, name) in enumerate(ACTS.items())} | {"last_utopia": {965: "last_utopia"},
                                                                                                   "chaotic_space": {940: "chaotic_space"}}
# the cards again, 44 frames before: the name is in its place and the act's number is not there
NAME_BEFORE = 44
CARDS = {script: {**frames, **{frame - NAME_BEFORE: f"{name}_name" for frame, name in frames.items()}} for script, frames in
         {"objects_1-1": {810: "neo_south_island_act1"}, **CARDS}.items()}
# act 1's start with no lives left and some continues, his fall, the continue screen; then a continue taken
CONTINUE = """600 poke 499C DB
650 press a
720 press a
1020 poke 67AF 00
1020 poke 67B0 0{}
""" + "".join(f"{n} poke 671E 20\n{n} poke 671F 00\n" for n in range(1020, 1024))
CONTINUE_TAKEN = CONTINUE + "1950 press a\n"
# the control script (None: no key; a test's of spa-decomp, or its text) and the frame of each picture
RUNS = {None: {600: "sega", 1200: "title_0", 1240: "title_1", 1260: "title_2", 1220: "title_press",
               **{n: f"opening_{n}" for n in (*RING_FRAMES, *FADE_FRAMES)}},
        **CARDS,
        OPTIONS: {1480: "menu_0", 1580: "menu_1", 2460: "option_0", 2485: "option_1", 2530: "option_2", 2590: "option_3",
                  2650: "option_4", 2710: "option_5", 2755: "option_6", 2785: "option_7", 2815: "option_8", 2875: "option_9",
                  3020: "option_10"},
        **{ZONES.format(13, n): {1610: name, 1620: f"{name}_dim"} for n, name in ZONES_AT.items()},
        ZONES.format(1, 0): {1610: "zone_only"},
        SOUND_PLAYED: {2690: "sound_play", 2714: "sound_rew", 2794: "sound_pose_0", 2796: "sound_pose_1", 2800: "sound_pose_2"},
        SOUND_TITLES: {2755 + 40 * n: f"sound_title_{n}" for n in range(33)},
        MENU_SAVED: {1580: "menu_saved_0", 1680: "menu_saved_1", 1780: "menu_saved_2"},
        CONTINUE.format(9): {**{1790 + 64 * n: f"continue_time_{9 - n}" for n in range(9)}, 2322: "continue_time_0"},
        **{CONTINUE_TAKEN.format(n): {2036: f"continue_left_{n - 1}"} for n in range(1, 10)}}


def grab(script, frames):
    wanted = {frame: name for frame, name in frames.items() if not (OUT / f"{name}.bmp").exists()}
    if not wanted:
        return
    with tempfile.TemporaryDirectory() as folder:
        keys = []
        if script:
            path = SPA / "tests" / "controls" / f"{script}.txt"
            if "\n" in script:
                path = Path(folder) / "keys.txt"
                path.write_text(script, encoding="utf-8", newline="\n")
            keys = ["--script", path]
        subprocess.run([SPA / "build" / "bin" / "ngpref.exe", "--nvram", SPA / "build" / "setup.nv", *keys,
                        "--frames", str(max(wanted) + 1), "--video-dump", *map(str, wanted), "--video-dir", folder],
                       check=True, cwd=SPA, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for frame, name in wanted.items():
            (OUT / f"{name}.bmp").write_bytes((Path(folder) / f"frame_{frame}.bmp").read_bytes())


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(len(RUNS)) as pool:
        list(pool.map(lambda run: grab(*run), RUNS.items()))


if __name__ == "__main__":
    main()
