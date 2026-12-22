"""Aerobase's frames (tools/object_frames.py)."""
from object_frames import series

FRAMES = [
    *series("MovSpikes", 2, 0x89),
    ("ABPlfrm", [("ABPlfrm_f0", 0xC0)]),
    *[(f"Extending_{k}", [(f"ABPlfrm_f{k + 1}", 0x1A9)]) for k in range(3)],
    *series("ABPropPlfrm", 3, 0xC0),
    ("ABSpeedBst", [("aerobase_f0", 0xC0)]),
    ("AB2x2Box", [("AB2x2Box_f0", 0xC0)]),
    ("AB2x2Boxes", [([(tile, x + dx, y + dy) for dx in (-24, -8) for dy in (-8, 8)
                      for tile, x, y in ((0x1557, -8, -8), (0x1558, -8, 0), (0x1559, 0, -8), (0x155A, 0, 0))], 0xC0)]),     # the four, a draw
    *[(f"ABBox_{k}", [(f"ABBox_f{k}", 0xC0 if k < 3 else 0xC7)]) for k in range(7)],
    *series("HideChkl", 3, 0xC0),
    ("HidePart", [("HideChkl_f3", 0x134), ("HideChkl_f4", 0x133)]),     # the turret, in two pieces only while it comes out
    ("HideOpen", [("HideChkl_f2", 0xC0), ("HideChkl_f3", 0x134), ("HideChkl_f4", 0x133)]),
    ("HideShot_0", [("HideChkl_f5", 0x133)]),
    ("HideShot_1", [("HideChkl_f6", 0x133)]),
    ("ABPlfrmV", [("Obj76_Loop_f0", 0xC0)]),
    ("ABPlfrmV_dim", [("Obj76_Loop_f0", 0x141)]),
    ("ABPropeller", [("Obj77_Loop_f0", 0xC0)]),
]
AS_IT_IS = ("MovSpikes", "ABPlfrm", "Extending", "ABPropPlfrm", "ABSpeedBst", "AB2x2Box", "ABBox")
ALL_TURNS = ("ABPropeller", "SSShot")

BOSS_ACT = "aerobase"
# Silver Sonic (src/zone_aerobase.c): his eyes and his black have entries 8 and 9 of line 1 for the fight, which his step changes; here
# they are two colours nothing else has
EYES, BLACK = 0x0E4, 0x4E0
BOSS_COLOURS = {8: EYES, 9: BLACK}


def silver(body, over=None):
    """his body (palette 11Dh) under its second layer (11Eh and 11Fh by turns)"""
    def draw(rom, named):
        from convert_objects import picture
        image = {at: BLACK if colour == 0 else colour for at, colour in picture(rom, [(body, 0x11D)], named).items()}
        if over:
            image |= {at: EYES if colour == 0xFFF else colour for at, colour in picture(rom, [(over, 0x11E)], named).items()}
        return image
    return [(draw, 0)]


BOSS_FRAMES = [
    ("SSAppear", silver("Boss4_f1", "Boss4_f0")),
    ("SSRise", silver("Boss4_f3", "Boss4_f2")),
    *[(f"SSStand_{k}", silver(f"Boss4_f{5 + k}", "Boss4_f4")) for k in range(3)],
    ("SSCharge", silver("Boss4_f3", "Boss4_f8")),
    *[(f"SSSpin_{k}", silver(f"Boss4_ChargeLp_f{k}")) for k in range(3)],
    ("SSPrepare", silver("Boss4_f9", "Boss4_f8")),
    ("SSBrake_0", silver("Boss4_f11", "Boss4_f10")),
    ("SSBrake_1", silver("Boss4_f13", "Boss4_f12")),
    ("SSSkid", silver("Boss4_f9", "Boss4_f14")),
    ("SSKneel", silver("Boss4_f18", "Boss4_f17")),
    *[(f"SSJet_{k}", [(f"Boss4_f{15 + k}", 0x130)]) for k in range(2)],
    ("SSSparks", [("Boss4_f21", 0x130)]),
    *[(f"SSShot_{k}", [(f"Boss4_f{24 - k}", 0x11D)]) for k in range(3)],         # across, slanted, upright
    ("SSPanel", [("Boss4_f25", 0x131)]),
    *[(f"SSDebris_{k}", [(f"Boss4_f{26 + k}", 0x131)]) for k in range(3)],
    *[(f"SSDebris_{3 + k}", [(f"Boss4_f{26 + k}", 0x0C3)]) for k in range(3)],     # the wall's, as he flees through it
    ("SSUp", silver("Boss4_f20", "Boss4_f19")),
]
