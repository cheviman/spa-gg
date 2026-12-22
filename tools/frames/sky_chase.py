"""Sky Chase's frames (tools/object_frames.py)."""
from object_frames import series

# Tails's plane, which spa draws on its second scroll plane (TailsPln_TMap, Propl_TMapList) with a sprite of 3 tiles over it: here it
# is 8 sprites of 8x8 wide with its propeller, all that a line shows, in three pieces. The lines of the player's feet have more: what they
# drop is the last piece's, the front's top, which is behind him
PLANE_TILES = 0x2440A6
PLANE_PALETTES = {10: 0x207, 11: 0x208, 12: 0x209, 13: 0x20A, 14: 0x20B, 15: 0x20C}     # TlsPlane_PalLst


def plane(left, right, propeller=None):
    """its pixels from left to right (from the player's X), with one of its propeller's maps"""
    def made(rom, named):
        from convert_objects import map_picture, picture
        image = {}
        if propeller is not None:
            image |= map_picture(rom, f"sky_chase/Propl_TMapList_{propeller}", PLANE_TILES, PLANE_PALETTES, 0x30 - 64, 2 - 8, 0x190)
        image |= map_picture(rom, "sky_chase/TailsPln_TMap", PLANE_TILES, PLANE_PALETTES, 0x30, 2, 0x190)
        image |= picture(rom, [("TlsPln_f0", 0x20D)], named)
        return {(x, y): colour for (x, y), colour in image.items() if left <= x < right}
    return [(made, None)]


def column(tile, x, y, count):
    return [(tile + k, x, y + 8 * k) for k in range(count)]


# The Balkiry in each of its three pictures: what stays, and the flame's two that change each step
BALKIRY = {
    "Balkiry": ([(0x150B, 10, -15), *column(0x150E, -6, -7, 2), *column(0x1510, 2, -10, 2)], "Obj66_Loop_f1",
                [(0x150A, 18, -3), *column(0x150C, 10, -7, 2)], [(0x1514, 18, -3), *column(0x1512, 10, -7, 2)]),
    "BalkiryTurn": ([(0x151B, 10, -13), *column(0x151E, 2, -13, 3), *column(0x1521, -6, -9, 2), (0x1523, -14, -7)], "Balkiry_f1",
                    [*column(0x1519, 18, -8, 2), *column(0x151C, 10, -5, 2)], [*column(0x1524, 18, -8, 2), *column(0x1526, 10, -5, 2)]),
    "BalkiryDash": ([*column(0x152F, 4, -16, 4), *column(0x1533, -4, -12, 3), *column(0x1536, -12, -8, 2)], "Obj66_DashLp_f1",
                    [*column(0x152B, 18, -8, 2), *column(0x152D, 10, -8, 2)], [*column(0x153A, 18, -8, 2), *column(0x1538, 10, -8, 2)]),
}

FRAMES = [
    *series("MovSpikes", 2, 0x89),
    ("PlaneTail", plane(-42, -10)),
    ("PlaneFront", plane(-10, 14)),
    *[(f"PlanePropeller_{k}", plane(14, 22, n)) for k, n in enumerate((0, 2, 3))],
    ("Nebula", [("Obj65_Loop_f1", 0xC8), ("Obj65_Loop_f2", 0x89)]),
    *[(f"NebulaRotor_{k}", [(f"Obj65_Loop_f{n}", 0x89)]) for k, n in enumerate((0, 3, 4, 5))],
    *series("Obj65_BombLp", 2, 0xC3),
    *[frame for name, (body, marks, *tails) in BALKIRY.items() for frame in
      ((name, [(body, 0xC3), (marks, 0xC1)]), *((f"{name}Tail_{k}", [(tail, 0xC3)]) for k, tail in enumerate(tails)))],
]
AS_IT_IS = ("MovSpikes", "Plane", "Nebula", "Obj65_BombLp", "Balkiry")
ALL_TURNS = ()
BY_COLUMN = ("Plane",)                          # (tools/convert_objects.py's tiles_of)

BOSS_ACT = None
BOSS_COLOURS = {}
BOSS_FRAMES = [
]
