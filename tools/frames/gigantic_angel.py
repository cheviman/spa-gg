"""Gigantic Angel's frames (tools/object_frames.py)."""
from object_frames import series

BAR = [(0x142F, -56, -3), *[(0x1430, x, -3) for x in (-40, -24, -8, 0, 16, 32)], (0x1431, 48, -3)]
                                                # GAPlfrm_f2 with 6 of its 14 tiles left out: 8 sprites a line
CRAB = [(0x13C7, -8, -23), (0x13E6, -8, -15), (0x13E7, -8, -7), (0x13EB, -16, -15), (0x13EC, -16, -7), (0x13D0, 0, -15),
        (0x13D1, 0, -7), (0x13D2, 8, -15), (0x13D3, 8, -7), (0x13D4, 2, -23)]      # Shellcrk_f4 without its arm
SPARKS = (0, 4, 8, 12, 16, 20, 22)              # Obj4F_Loop's: how far out each frame of the sparks is


def tube_light(rom, named):
    """PathMove_InitDl's sprite (60BEh), in the gap of the tube's door behind the player"""
    return {(x - 4, y + dy): 0xFFF for x in range(8) for y in range(8) for dy in (-19, -11, 5)}


FRAMES = [
    *series("Obj4F_Loop", 3, 0xC1),
    *[(f"PistonSpark_{k}", [(f"Obj4F_Loop_f{k + 3}", 0xC1, dx, 0), (f"Obj4F_Loop_f{k + 3}", 0xC1, dx, 1)])
      for k, dx in enumerate(SPARKS)],
    ("CrusherDown", [("gigantic_angel_f8", 0xC0)]),
    ("CrusherUp", [("gigantic_angel_f9", 0xC0)]),
    *series("GAArrow", 2, 0xC0),
    ("GAPlfrm", [("GAPlfrm_f0", 0xC2)]),
    ("GABall", [("GAPlfrm_f1", 0xC2)]),
    ("GABar", [(BAR, 0xC2)]),
    ("GARotPlfrm", [("GARotPGrp_f0", 0xC2)]),
    *series("GASwitch", 2, 0xC1),
    ("GASwPlfrmWide", [("GASwitch_f2", 0xC2)]),
    ("GASwPlfrm", [("GASwitch_f3", 0xC2)]),
    *[(f"Nut_{k}", [(over, 0xC6), (under, 0xC0)]) for k, (over, under)      # Corkscr_FrmLst
      in enumerate(((0x6040, 0x5FCC), (0x604A, 0x5FEE), (0x605C, 0x6010), (0x607A, 0x602A)))],
    ("Shellcrk_claw", [("Shellcrk_f0", 0xC3)]),
    ("Shellcrk_0", [("Shellcrk_f1", 0xC3)]),
    *[(f"Shellcrk_{k + 1}", [(f"Obj62_StandLp_f{k}", 0xC3)]) for k in range(3)],
    ("Shellcrk_arm_0", [("Shellcrk_f2", 0xC3)]),
    ("Shellcrk_arm_1", [("Shellcrk_f3", 0xC3)]),
    ("Shellcrk_arm_2", [([*CRAB, (0x13EA, -48, -12), (0x13EA, -32, -12)], 0xC3)]),     # (two of the arm's five tiles)
    *series("Slicer", 3, 0xC5),
    *series("Obj63_BladeLp", 4, 0xC5),
    ("Asteron", [("Asteron_f0", 0xC1)]),
    ("Asteron_lit", [("Asteron_f0", 0xC3), ("Obj64_AnimLp_f0", 0xC1)]),
    ("Asteron_up", [("Asteron_f1", 0xC1)]),
    ("Asteron_side", [("Asteron_f2", 0xC1)]),
    ("Asteron_down", [("Asteron_f3", 0xC1)]),
    ("GABridge", [("GAPlfrmC_f0", 0xC2)]),
    *[(f"GA2_Eggman_{k}", [(f"{name}_f{n}", 0x1D3), (f"{name}_f{n + 1}", 0x1D2), (f"GA2Cutscn_f{lever}", 0x1D2)])     # with his lever
      for k, (name, n, lever) in enumerate((("GA2", 0, 6), ("GA2Cutscn", 0, 6), ("GA2Cutscn", 2, 6), ("GA2Cutscn", 4, 7)))],
    ("TubeLight", [(tube_light, None)]),
    ("SPDoor", [("Obj2B_Loop_f0", 0x89), ("Obj2B_Loop_f1", 0x12A)]),        # src/object_2b.h
    *series("MovSpikes", 2, 0x89),                                          # src/object_68.h
]
AS_IT_IS = ("Obj4F_Loop", "PistonSpark", "Crusher", "GAPlfrm", "GABall", "GABar", "GARotPlfrm", "GASw", "Nut_", "Asteron_up", "SPDoor", "TubeLight", "GABridge", "GA2_Eggman",
            "MovSpikes", "GABomb", "GABlast", "GABurst", "GABossShot", "GAEggman")
ALL_TURNS = ("GAArrow",)

BOSS_ACT = "gigantic_angel_act2"
BOSS_COLOURS = {}
BODY = (("Boss5_Def_TMap", 0x270012, 32, 32), {0: 0xC0, 15: 0xC0, 14: 0x103, 13: 0x104, 12: 0x105, 11: 0x108})     # Eggman's machine, spa's on plane 1
BODY_HIT = (*BODY[:1], {0: 0xC0, 15: 0x10A, 14: 0x10B, 13: 0x10C, 12: 0x10D, 11: 0x10E})       # Boss5_PalHit: its black white
BOSS_FRAMES = [
    ("GABoss", [BODY]),
    *[(f"GABossFace_{k}", [(f"Boss5_f{n}", 0x101), (f"Boss5_f{n + 1}", 0x102)]) for k, n in enumerate((0, 2, 4, 6, 8, 10))],
                                                # still, laughing (2), hurt, beaten, looking down: he sits behind the machine
    *[(f"GABossJet_{k}", [(f"Boss5_f{n}", 0x109)]) for k, n in enumerate((13, 15))],        # under it; the ones at its back are left out
    *[(f"GABomb_{k}", [(f"Boss5_f{n}", 0xC0), (f"Boss5_f{n + 1}", 0xC0)]) for k, n in enumerate((16, 18))],     # (spa's upper layer is 0x106: a grey the line lacks)
    *[(f"GABombLow_{k}", [([(tile, -8, 0), (tile + 1, 0, 0)], 0xC0), ([(0x1599, -8, 8), (0x159A, 0, 8)], 0xC0)])
      for k, tile in enumerate((0x1591, 0x1595))],                  # what is seen of it under the machine
    *[(f"GABlast_{k}", [(f"Boss5_f{n}", 0x15C)]) for k, n in enumerate((21, 23, 24, 27, 29))],      # (of ten: VRAM has no room for more)
    *[(f"GABurst_{k}", [(f"Boss5_f{k + 30}", 0x15C)]) for k in range(5)],
    *[(f"GABossShot_{k}", [(f"Boss5_f{k + 35}", 0x15C)]) for k in range(2)],
    ("GAEggman_think", [("Boss5_f37", 0x1D3), ("Boss5_f38", 0x1D2)]),
    ("GAEggman_shock", [("Boss5_f39", 0x1D3), ("Boss5_f40", 0x1D2)]),
    ("GAEggman_shock_2", [("Eggman_ShockLp_f0", 0x1D3), ("Eggman_ShockLp_f1", 0x1D2)]),
    *[(f"GAEggman_run_{k}", [(f"LUIntro_f{2 * k}", 0x1D3), (f"LUIntro_f{2 * k + 1}", 0x1D2)]) for k in range(4)],
    ("GABossHit", [BODY_HIT]),
]
