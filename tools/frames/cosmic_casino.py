"""Cosmic Casino's frames (tools/object_frames.py)."""
from object_frames import series

FRAMES = [
    ("CCBlock", [("CCBlock_f0", 0x186)]),
    *series("Obj31_Loop", 4, 0x187),
    ("CCSqBump", [("CCSqBump_f0", 0x184)]),
    ("RoundBumpHit", [("Obj34_HitLp_f0", 0x183)]),
    ("RectFlat", [("CCRctBump_f0", 0x185)]),
    ("RectFlatLast", [("CCRctBump_f0", 0x182)]),        # with one hit left
    ("RectSlant", [("CCRctBump_f1", 0x185)]),
    ("RectSlantLast", [("CCRctBump_f1", 0x182)]),
    *series("CCFlipper", 6, 0x182),
    *series("InitChargeSprng", 4, 0x185),
    ("CCPoints", [("CCPoints_f0", 0x183)]),
    ("PtsSprite", [("ShowPtsSprite_f0", 0x00)]),
    ("BadPrize", [(0x36CE, 0x9C)]),             # Spr_0258_36CE
    *series("MovSpikes", 2, 0x89),              # src/object_68.h
]
AS_IT_IS = ("CCBlock", "Obj31_Loop", "CCSqBump", "RoundBumpHit", "RectFlat", "InitChargeSprng", "CCPoints", "PtsSprite", "BadPrize",
            "MovSpikes", "CCBoss", "CCEscape")
ALL_TURNS = ("CCFlipper_f0",)                   # (its flip shows it upside down)

BOSS_ACT = "cosmic_casino_act2"
BOSS_COLOURS = {}
NOSE = {0x66F: 0x00F}                           # its pink, which line 1 has not: red, and not the yellow that is the closest


LINES = {15: 0x12F, 14: 0x18C, 12: 0x1CC, 11: 0x1CD, 10: 0x16E}
HIT = {15: 0x1BC, 14: 0x1BE, 12: 0x1CC, 11: 0x1CD, 10: 0x1BC}     # Boss2_PalHit: its black white


def boss(top, bottom, corner, *layers, glow=0x1D9, lines=LINES):
    """what the lines top to bottom of spa's body (on plane 1) and the sprites over it show, its tiles cut from the line corner"""
    body = (("Boss2_Def_TMap", 0x26FF30, 19, 19), lines | {13: glow})

    def draw(rom, named):
        from convert_objects import picture
        image = {(x, y): NOSE.get(c, c) for (x, y), c in picture(rom, [*layers, body], named).items() if top <= y <= bottom}
        return image | {(min(x for x, _ in image), corner): None} if min(y for _, y in image) > corner else image
    return [(draw, 0)]


def top(name, first, glow=0x1D9, lines=LINES):
    return boss(-24, -4, -27, (f"{name}_f{first}", 0x157), (f"{name}_f{first + 1}", 0x156), glow=glow, lines=lines)


# the boss in three frames, one under another, 5 sprites a line: only the burning band is sent again and again
BOSS_FRAMES = [
    ("CCBossTop", top("Boss1", 0)),
    ("CCBossTop_lit", top("Boss1", 0, 0x1D7)),
    *[(f"CCBossLaugh_{k}", top("Boss1", 2 + 2 * k)) for k in range(2)],
    ("CCBossHurt_0", top("Boss2", 3)),
    ("CCBossHurt_1", top("Boss2", 1)),
    ("CCBossLost", top("Boss1", 8)),
    *[(f"CCBossLook_{k}", top("Boss1", 10 + 2 * k)) for k in range(4)],
    *[(f"CCBossBand_{k}", boss(-3, 4, -3, (name, 0x1CF))) for k, name in enumerate(("Boss2_f5", "Boss2_AnimF6_f0", "Boss2_f6"))],
    ("CCBossBottom", boss(5, 24, 5)),
    ("CCBossBottom_lit", boss(5, 24, 5, glow=0x1D7)),
    ("CCEscape", [("Boss1_f0", 0x157), ("Boss1_f1", 0x156), ("Boss2_f0", 0x12F)]),
    ("CCBossHitTop", top("Boss1", 0, 0x1CE, HIT)),
    *[(f"CCBossHitHurt_{k}", top("Boss2", n, 0x1CE, HIT)) for k, n in enumerate((3, 1))],
    ("CCBossHitBottom", boss(5, 24, 5, glow=0x1CE, lines=HIT)),
]
