"""Neo South Island's frames (tools/object_frames.py)."""
from object_frames import series

FRAMES = [
    *series("Obj20_Loop", 2, 0x85),
    *series("Coconuts", 3, 0x85),
    ("Coconuts_nut", [("Coconuts_f3", 0x84)]),
    *series("Obj21_FlyLp", 2, 0x84),
    *series("Obj21_TurnLp", 2, 0x84),
    ("Buzzer_aim", [("Buzzer_f0", 0x84)]),
    ("Buzzer_shot", [("Buzzer_f1", 0x84)]),
    ("SIPlfrm", [("SIPlfrm_f2", 0x81), ("SIPlfrm_f3", 0x80)]),
    ("SIPlfrmWide", [("SIPlfrm_f0", 0x81), ("SIPlfrm_f1", 0x80)]),
    ("Debris", [(0x2A34, 0x81)]),
]
AS_IT_IS = ("SIPlfrm", "Debris")
ALL_TURNS = ("BossHammer",)

BOSS_ACT = "neo_south_island_act2"              # src/boss.c; its body is tools/convert_boss.py's
BOSS_COLOURS = {8: 0xBDF, 9: 0x000}             # what src/boss.c puts in line 1 for the fight: Eggman's skin, and the body's own
                                                # black, which turns white when it is hit (only the body's tiles have it)
BOSS_FRAMES = [
    *[(f"BossHammer_{k}", [(f"Boss0_f{n}", 0x12F), (f"Boss0_f{n + 1}", 0x12D)]) for k, n in enumerate((13, 15, 17))],
    *[(f"BossFace_{k}", [(f"Boss0_f{n}", 0x157), (f"Boss0_f{n + 1}", 0x156)]) for k, n in enumerate((3, 5, 7, 9))],
                                                # laughing (2), hurt, beaten
    ("BossEscape", [("Boss0_f1", 0x157), ("Boss0_f2", 0x156), ("Boss0_f0", 0x12F)]),
    ("BossWreck", [("Boss0_f11", 0x12F)]),
]
