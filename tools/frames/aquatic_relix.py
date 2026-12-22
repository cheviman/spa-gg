"""Aquatic Relix's frames (tools/object_frames.py)."""
from object_frames import series

STONE = {0x899: 0x079, 0x555: 0x000}            # palette 1BFh's greys: the acts' line 1 has none, and the closest are light blues


def stone(*layouts):
    """a picture of the dry stone, its greys as the level's brown and black; each layout with its place"""
    def draw(rom, named):
        from convert_objects import picture
        image = {}
        for layout, dx, dy in reversed(layouts):
            image |= {(x + dx, y + dy): STONE.get(colour, colour) for (x, y), colour in picture(rom, [(layout, 0x1BF)], named).items()}
        return image
    return [(draw, 0)]


FRAMES = [
    *series("Grounder", 2, 0x85),
    *[(f"WaterGrounder_f{n}", [(f"Grounder_f{n}", 0xFB)]) for n in range(2)],      # (its fourth argument: the ones under water)
    ("GrounderWall", stone(*[("GrndrWall_f0", dx, dy) for dx, dy in ((0, 4), (0, -12), (8, -4), (-8, -4))])),   # Obj41_AniStart
    ("Brick", stone(("GrndrWall_f0", 0, 0))),
    ("ChopChop_f0", [("Obj3A_Loop_f0", 0xFB)]),
    ("ChopChop_f1", [("Obj3A_ChargeLp_f0", 0xFB)]),
    *series("Obj3B_Loop", 2, 0x00),
    *series("Bubble", 6, 0x9B),                 # the spout's two, a big one's as it grows
    ("Bubble_big", [("Obj3C_BubLp_f0", 0x9B)]),
    ("Bubble_pop", [("Bubble_f6", 0x9B)]),
    ("ARCircle_dry", stone(("ARPlfrm_f1", 0, 0))),  # out of the water, in it
    ("ARCircle_wet", [("ARPlfrm_f1", 0x19A)]),
    ("ARLink_dry", stone((0x4E22, 0, 0))),
    ("ARLink_wet", [(0x4E22, 0x19A)]),
    ("ARPlatform_dry", [("ARPlfrm_f0", 0x192)]),
    ("ARPlatform_wet", [("ARPlfrm_f0", 0x19A)]),
    ("ARFalling", [("ARPlfrm_f2", 0x19A)]),
    ("ARBlock", [("ARBrkPlr_f0", 0x19A)]),
    ("ARPillar", stone(("ARPillar_f9", 0, 0))),
    ("ARPillarPiece_0", stone(("ARPillar_f0", 0, 0))),          # the two of its top, and the column's for the other seven
    ("ARPillarPiece_1", stone(("ARPillar_f1", 0, 0))),
    ("ARPillarPiece_2", stone(("ARPillar_f7", 0, 0))),
    ("ARCrumble", [("ARPlfrm_f9", 0x19A)]),
    ("ARCrumblePiece_0", [("ARPlfrm_f6", 0x19A)]),              # one of the three of its top; the three of its bottom
    *[(f"ARCrumblePiece_{k + 1}", [(f"ARPlfrm_f{n}", 0x19A)]) for k, n in enumerate((3, 4, 5))],
    *series("ARSprBrd", 2, 0x85),
    *series("ArrowLnch", 2, 0x85),
    *series("ArrowLnch", 3, 0x89, 2),
    ("Arrow", [("ArrowLnch_f5", 0x89)]),
    *series("WaterSplash", 5, 0x00),
    *[(f"AirLeft_{n}", [(f"hud_f{51 + n}", 0x08)]) for n in range(6)],             # DrownNumSprOfs
]
AS_IT_IS = ("GrounderWall", "Brick", "Bubble", "AR", "Arrow", "WaterSplash", "AirLeft", "KnuxEmerald")
ALL_TURNS = ()

BOSS_ACT = "aquatic_relix_act2"
BOSS_COLOURS = {8: 0xF9C}                       # the emerald's violet, in Knuckles' fight (src/zone_aquatic_relix_boss.c)


def knuckles(name, layout, first, count, second=0x161):
    """his frames: spa's two sprites of each, the eyes, gloves and shoes over the red"""
    return [(f"Knux{name}_{k}", [(f"{layout}_f{first + 2 * k}", second), (f"{layout}_f{first + 2 * k + 1}", 0x160)]) for k in range(count)]


BOSS_FRAMES = [
    *knuckles("Stand", "objKnuckles", 0, 4),
    ("KnuxHurt", [("KnuxCutscn_f0", 0x161), ("KnuxCutscn_f1", 0x160)]),
    *knuckles("Roll", "Knux", 0, 5),
    *knuckles("Defend", "Knux", 10, 2),
    ("KnuxRise", [("Knux_f14", 0x161), ("Knux_f15", 0x160)]),
    *knuckles("Drop", "Knux", 16, 2),
    *knuckles("KO", "Knux", 20, 4),
    *knuckles("Punch", "Knux", 28, 5),
    *knuckles("Charge", "Knux", 38, 4, 0xED),   # (the dust's palette)
    ("KnuxEmerald", [(0x77B4, 0x1A6)]),
]
