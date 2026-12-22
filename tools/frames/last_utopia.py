"""Last Utopia's frames (tools/object_frames.py)."""

# Eggman and the boss's parts: slot 0's palette, slot 1's (AddObjPalette)
EGGMAN = 0x1D3, 0x1D2
METAL = 0x1E7, 0x1E9
CRAFT = [("b7_f15", 0x1ED), ("b7_f16", 0x1E7)]


def pair(name, first, second, palettes, *under):
    return (name, [(first, palettes[0]), (second, palettes[1]), *under])


RAIL_MAP, RAIL_TILES, RAIL_PALETTE = 0x272592, (0x271BD4, 0x19A), 0x1B6        # Boss6_BadMap2; Boss6_BadTiles2, the first's number


def rail(rom, named):
    """The rail at the platform's end: the last cells of the first two rows of its map in the bad ending"""
    from convert_objects import CARTRIDGE_BASE, palette_of
    word = lambda at: int.from_bytes(rom[at - CARTRIDGE_BASE:][:2], "little")
    colours, image = palette_of(rom, RAIL_PALETTE), {}
    for row in range(2):
        entry = word(RAIL_MAP + 4 + (row * 12 + 11) * 2)
        for y in range(8):
            bits = word(RAIL_TILES[0] + 2 + ((entry & 0x1FF) - RAIL_TILES[1]) * 16 + 2 * y)
            for x in range(8):
                if bits >> (14 - 2 * x) & 3:
                    image[7 - x if entry & 0x8000 else x, row * 8 + (7 - y if entry & 0x4000 else y)] = colours[(bits >> (14 - 2 * x) & 3) - 1]
    return image


FRAMES = [
    *[pair(f"LURun_{k}", f"LUIntro_f{2 * k + 1}", f"LUIntro_f{2 * k}", (0x1D2, 0x1D3)) for k in range(4)],
]
AS_IT_IS = ("LURun", "LULook", "LUHit", "LUEmerald", "LUSuper", "LUDebris", "LURail")
ALL_TURNS = ("LUArm",)

BOSS_ACT = "last_utopia"                        # its body is tools/convert_boss_last_utopia.py's
BOSS_COLOURS = {}
LINE_0 = {11: 0x666, 12: 0x00F, 13: 0x000, 14: 0x080, 15: 0xBE7}       # the body's colours in the act's free entries (13: the
                                                # black that turns white as it is hit, src/level.c's flush_patch)
BOSS_FRAMES = [
    *[pair(f"LUFace_{k}", f"Boss6_f{n}", f"Boss6_f{n + 1}", EGGMAN) for k, n in enumerate((0, 2, 4, 6, 8))],
                                                # still, laughing (2), hurt, beaten
    pair("LUPart_0", "Boss6_f20", "Boss6_f21", EGGMAN),     # in his dash
    pair("LUPart_1", "Boss6_f22", "Boss6_f23", EGGMAN),     # with the emerald (2)
    pair("LUPart_2", "Boss6_f24", "Boss6_f25", EGGMAN),
    pair("LUFront", "Boss6_f16", "Boss6_f17", EGGMAN),      # in its spin: from the front, and half turned (2)
    *[pair(f"LUTurn_{k}", f"Boss6_f{n}", f"Boss6_f{n + 1}", EGGMAN) for k, n in enumerate((14, 18))],
    *[(f"LUExhaust_{k}", [(f"Boss6_f{12 + k}", 0x1EF)]) for k in range(2)],
    *[(f"LUFire_{k}", [(f"Boss6_f{40 + k}", 0x1EF)]) for k in range(2)],
    *[pair(f"LUArm_{k}", f"Boss6_f{26 + k}", f"Boss6_f{29 + k}", METAL) for k in range(3)],
    *[pair(f"LUFist_{k}", f"Boss6_f{32 + 2 * k}", f"Boss6_f{33 + 2 * k}", METAL) for k in range(4)],
    *[(f"LUEmerald_{k}", [("CSEmld_f0", palette)]) for k, palette in enumerate((0x1A6, 0x1A4, 0x1A2, 0x1A3))],
    *[pair(f"LULook_{k}", f"Boss6_f{42 + 2 * k}", f"Boss6_f{43 + 2 * k}", EGGMAN, *CRAFT) for k in range(3)],
    *[pair(f"LUHit_{k}", f"b7_f{21 + 2 * k}", f"b7_f{22 + 2 * k}", EGGMAN, *CRAFT) for k in range(2)],
    ("LUSuper_0", [("SonicTurnSuper_f0", 0x112), ("SonicTurnSuper_f1", 0x110)]),     # PlrAni_TurnSup
    *[(f"LUSuper_{k + 1}", [(f"Plr_f{2 * k + 1}", 0x112), (f"Plr_f{2 * k + 2}", 0x110)]) for k in range(2)],     # PlrAni_SupFly
    *[(f"LUDebris_{k}", [(f"Boss4_f{26 + k}", 0xC3)]) for k in range(3)],     # in the bad ending: DebrisAni
    ("LURail", [(rail, 0)]),
]
# Super Sonic's are Sonic's entries, for Tails too: src/zone_last_utopia.c's super_colours
OWN_ENTRIES = {"LUSuper": {0xFFF: 10, 0x0DF: 11, 0x000: 12, 0x4AF: 13, 0x04F: 14, 0x080: 15}}
