"""Chaotic Space's frames (tools/object_frames.py)."""

FLY = 0x112, 0x110                              # Super Sonic's: slot 1's palette, slot 0's (Plr_CSInit)
GUN, MOUTH, BURST = 0x114, 0x115, 0x116
EGGMAN = 0x1D3, 0x1D2                           # b7_EndInit's
CRAFT = [("b7_f15", 0x1ED), ("b7_f16", 0x1E7)]  # b7_EndPartIn's


def cells(*places):
    """some 8x8 cells of the picture behind (LvlCS_TileMap): its column and row in the map, from the first one's corner. Colour 3 is the
    sky's or the sea's, which are the backdrop here"""
    def made(rom, named):
        from convert_chaotic_space import PICTURE_PALETTES, map_rows, palette_of, pixels
        rows, image = map_rows("chaotic_space", "LvlCS_TileMap"), {}
        for column, row in places:
            entry = rows[row][column]
            colours = palette_of(rom, PICTURE_PALETTES[entry >> 9 & 7])
            image |= {((column - places[0][0]) * 8 + x, (row - places[0][1]) * 8 + y): colours[value - 1]
                      for y, line in enumerate(pixels(rom, entry)) for x, value in enumerate(line) if value in (1, 2)}
        return image
    return [(made, None)]


FRAMES = [
    *[(f"CSFly_{k}", [(f"Plr_f{2 * k + 1}", FLY[0]), (f"Plr_f{2 * k + 2}", FLY[1])]) for k in range(2)],        # PlrAni_SupFly
    *[(f"CSKnock_{k}", [(f"Plr_f{2 * k + 5}", FLY[0]), (f"Plr_f{2 * k + 6}", FLY[1])]) for k in range(4)],      # PlrAni_CSKnock
    *[(f"CSGun_{k}", [(layout, GUN)]) for k, layout in enumerate((0x75C6, 0x75A4, 0x75EC))],                    # b7_GunSprs
    *[(f"CSLaunch_{k}", [(f"b7_f{9 + k}", BURST)]) for k in range(6)],                                          # b7_RktAni: by aim, twice
    *[(f"CSRocket_{k}{flame}", [(f"b7_f{flames + n}", BURST), (gun, GUN), (mouth, MOUTH)])                      # b7_RktSprs with b7_BurstSprs:
      for k, (gun, mouth, flames) in enumerate(((0x7632, 0x7650, 34), (0x7620, 0x7646, 36), (0x7612, 0x7640, 38)))   # across, slanted, upright
      for n, flame in enumerate("ab")],
    ("CSShot_0", [("b7_f0", 0x11A)]),
    ("CSShot_1", [("b7_f1", 0x11B)]),
    *[(f"CSBoom_{k}", [(f"b7_f{2 + k}", 0x11C)]) for k in range(7)],                                            # b7_RktBoomAni
    *[(f"CSEggman_{k}", [(f"b7_f{17 + 2 * k}", EGGMAN[0]), (f"b7_f{18 + 2 * k}", EGGMAN[1]), *CRAFT]) for k in range(4)],
                                                # b7_EndAni, b7_EndFallAni
    *[(f"CSBlast_{k}", [(f"BossExplodeLd_f{k}", 0x15C + (k > 1))]) for k in range(4)],
    ("CSStars_0", cells((2, 2), (3, 2), (1, 3), (2, 3))),
    ("CSStars_1", cells((10, 0), (12, 0), (11, 1))),
    ("CSStars_2", cells((9, 5), (8, 7), (7, 8), (12, 8))),
    ("CSStars_3", cells((26, 6), (20, 8), (20, 9), (24, 10))),
    ("CSWave_0", cells((1, 20), (2, 20), (3, 20), (4, 20))),
    ("CSWave_1", cells((15, 22), (16, 22), (17, 22), (18, 22))),
]
AS_IT_IS = ("CSFly", "CSKnock", "CSGun", "CSLaunch", "CSShot", "CSBoom", "CSEggman", "CSBlast", "CSStars", "CSWave")
ALL_TURNS = ("CSRocket",)

BOSS_ACT = None                                 # its body is the act's level (tools/convert_chaotic_space.py)
BOSS_COLOURS = {}
BOSS_FRAMES = [
]
