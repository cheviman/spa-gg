"""Secret Plant's frames (tools/object_frames.py)."""
from object_frames import series

FRAMES = [
    *series("SpinyH", 3, 0x8F),
    *series("SpinyV", 3, 0x8F),
    *[(f"Spiny_shot{k}", [(f"SpinyH_f{n}", 0x84)]) for k, n in enumerate((3, 4))],
    ("SPPlfrm", [("SPPlfrm_f0", 0x7F)]),
    ("SPBlockL", [("SPBlockL_f0", 0x89)]),
    ("SPBlockS", [("SPBlockS_f0", 0x9F)]),
    *series("AniFrm", 5, 0x12B),
    *series("Obj2A_Loop", 2, 0x12C),
    ("SPDoor", [("Obj2B_Loop_f0", 0x89), ("Obj2B_Loop_f1", 0x12A)]),        # (src/object_2b.h's)
    ("SPBullet", [("Bullets_f0", 0x129)]),
    *series("SPPipe", 2, 0x89),
    *series("SPPipeEnd", 8, 0x46),
]
AS_IT_IS = ("Spiny_shot", "SPPlfrm", "SPBlock", "AniFrm", "Obj2A_Loop", "SPBullet", "SPPipe", "SPBoss")
ALL_TURNS = ("SpinyH",)

BOSS_ACT = "secret_plant_act2"
BOSS_COLOURS = {}
BODY = (("Boss1_Def_TMap", 0x26FE1E, 19, 27), {15: 0x12F, 14: 0x189, 13: 0x18C})    # Eggman's machine, spa's on plane 1
BODY_HIT = (*BODY[:1], {15: 0x1BC, 14: 0x1BD, 13: 0x1BE})     # Boss1_PalHit: its black white
BOSS_FRAMES = [
    *[(f"SPBoss_{k}", [(f"Boss1_f{n}", 0x157), (f"Boss1_f{n + 1}", 0x156), BODY]) for k, n in enumerate((0, 2, 4, 6, 8))],
                                                # still, laughing (2), hurt, beaten: the face in the body's frame, for the 8 sprites of a line
    *[(f"SPBossPlate_{k}", [("Boss1_f20", palette), ("Boss1_f21", 0x12F)]) for k, palette in enumerate((0x18B, 0x18A))],
    ("SPBossShot_0", [("Boss1_f18", 0x18A)]),
    ("SPBossShot_1", [("Boss1_f19", 0x12F)]),
    ("SPEscape", [("Boss0_f1", 0x157), ("Boss0_f2", 0x156), ("Boss0_f0", 0x12F)]),
    *[(f"SPBossHit_{k}", [(f"Boss1_f{n}", 0x157), (f"Boss1_f{n + 1}", 0x156), BODY_HIT]) for k, n in enumerate((0, 6))],     # still, hurt
    *[(f"AniFrmWet_f{n}", [(f"AniFrm_f{n}", 0x18F)]) for n in range(5)],    # not the boss's: Obj29's in the water, which only act 2 has
]
