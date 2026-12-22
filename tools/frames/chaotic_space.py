"""Chaotic Space's frames (tools/object_frames.py)."""

FLY = 0x112, 0x110                              # Super Sonic's: slot 1's palette, slot 0's (Plr_CSInit)
GUN, MOUTH, BURST = 0x114, 0x115, 0x116
EGGMAN = 0x1D3, 0x1D2                           # b7_EndInit's
CRAFT = [("b7_f15", 0x1ED), ("b7_f16", 0x1E7)]  # b7_EndPartIn's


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
]
AS_IT_IS = ("CSFly", "CSKnock", "CSGun", "CSLaunch", "CSShot", "CSBoom", "CSEggman", "CSBlast")
ALL_TURNS = ("CSRocket",)

BOSS_ACT = None                                 # its body is the act's level (tools/convert_chaotic_space.py)
BOSS_COLOURS = {}
BOSS_FRAMES = [
]
