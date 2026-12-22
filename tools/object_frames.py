"""The frames tools/convert_objects.py converts: spa's layouts (the name of the frame in spa-decomp's assets/sprites, or
the low word of the address CopySprites gets) and their palettes of PalCollection (the ObjDef's, or the one the
object's code asks for)."""
import importlib.util
import re
from pathlib import Path


def series(name, count, palette, first=0):
    """name_f0, name_f1 ...: the frames of an animation, one after another"""
    return [(f"{name}_f{n}", [(f"{name}_f{n}", palette)]) for n in range(first, first + count)]

HUD_PALETTE = 0x08                              # DoHUD_Main: PalSlot[0]
HUD = ([(0x0296 + 6 * n, HUD_PALETTE) for n in range(10)]           # HexNumSprites: 0 to 9
       + [(0x02D2, HUD_PALETTE)]                                    # the time's colon
       + [(0x28FC + 6 * n, HUD_PALETTE) for n in range(4)]          # HUDRingSprPtrs: the turning ring
       + [(0x2898, 0x00)])                                          # the life icon
HUD_LETTERS = (0x240F9A, 0x240F5A, 0x240F7A, 0x240F8A, 0x240F6A)     # the pause's: SmallFnt_P, A, U, S, E
HUD_RED = [(0x03A0 + 6 * n, 0x20) for n in range(10)]     # HUDNumbers in FlashPal: the 0 while there are no rings (ShowHUD_Rings), all with the time near its end


def power_up(k):
    """PowerUp_fK, its light blue (F99) a chequer of the white and the blue: in the player's own colours it is the same in all the acts"""
    def made(rom, named):
        from convert_objects import picture
        return {(x, y): c if c != 0xF99 else 0xF55 if x + y & 1 else 0xFFF for (x, y), c in picture(rom, [(f"PowerUp_f{k}", 0x9B)], named).items()}
    return made


POWER_UP = ({0xFFF: 10, 0xF55: 11}, {0xFFF: 10, 0xF55: 15})           # its entries, with Sonic's line and with Tails'
PAUSE_GREY = 0xAAA                              # the pause's band

ITEM_PALETTES = (0x8B, 0x8B, 0x8B, 0x00, 0x8C)  # Obj0C_IconPals: the shield, ten rings, invincibility, a life, the shoes

# (name, layers): a layer is (layout, palette), the first over the others. src/objects.c counts on the order of each
# animation's frames
FRAMES = [
    *series("RingSparkle", 6, 0x1B),            # RingSparkleInit
    *series("LostRing", 4, 0x1B),
    *series("SkidDust", 4, 0x00),               # SkidDust_Show
    *[(f"Item_{k}", [(f"Item_f{k}", palette), ("Item_f6", 0x89)]) for k, palette in enumerate(ITEM_PALETTES)],
    ("Item_static", [("Item_f5", 0x89), ("Item_f6", 0x89)]),
    *[(f"Icon_{k}", [(f"Item_f{k}", palette), ("Item_f7", 0x89)]) for k, palette in enumerate(ITEM_PALETTES)],
    ("Item_shell", [("Item_f8", 0x89)]),
    *series("BadnikDestroy", 5, 0x89),
    *[(f"Flicky_{k}", [(layout, palette)]) for k, (layout, palette)     # FlickySprs, FlickyPals
      in enumerate(((0x4802, 0x85), (0x480C, 0x45), (0x4816, 0x85), (0x482A, 0x45)))],
    *[(f"{spring}{colour}_f{k}", [(f"{spring}_f{k}", palette)]) for spring, count in
      (("SpringU", 3), ("SpringL", 3), ("SpringLU", 6)) for colour, palette in (("Y", 0x45), ("R", 0x85))
      for k in range(count)],                   # the yellow ones, the red ones
    ("LampPost", [("LampPost_f0", 0x45)]),
    ("LampTop_0", [(0x2A1C, 0x45)]),
    ("LampTop_1", [(0x2A1C, 0x85)]),
    ("Signpost", [("Signpost_f0", 5), ("Signpost_f1", 4)]),
    ("SignSpin_0", [("Obj0F_SpinLp_f0", 5), ("Obj0F_SpinLp_f1", 4)]),
    ("SignSpin_1", [("Obj0F_SpinLp_f2", 4)]),
    ("SignSpin_2", [("Obj0F_SpinLp_f3", 5), ("Obj0F_SpinLp_f4", 4)]),
    ("SignSpin_3", [("Obj0F_SpinLp_f5", 5), ("Obj0F_SpinLp_f6", 4)]),
    *[(f"Puzzle_{k}", [(f"Obj0D_Loop_f{n}", 0x45), ("Obj0D_Loop_f1", 0x89)]) for k, n in enumerate((0, 2, 3, 4))],
    *[(f"BigRing_{k}", [(f"Obj11_Loop_f{k}", 0x1B)]) for k in range(3)],     # the special stage's
    *[(f"Shield_{k}", [(power_up(k), 0)]) for k in range(3)],                # PowerUp_Ani
    *[(f"Star_{k}", [(power_up(k + 3), 0)]) for k in range(3)],              # PowerUp_StarSpr
    ("GameOver", [(0x4602, 0x00)]),             # Game_GetOverTxt's, each word a line here (convert_objects.py's stacked)
    ("TimeOver", [(0x465C, 0x00)]),
    *[(f"TailsTails_{k}", [(layout, 0x1B9)]) for k, layout in enumerate(     # TailsTailsSpr's 3 lists: up or down, across, slanted
        (0xC300, 0xC312, 0xC324, 0xC336, 0xC34C, 0xC362, 0xC374, 0xC38A, 0xC3A0, 0xC3B6, 0xC3CC, 0xC3E2))],
]

# the ones of the acts with a boss (its explosions) and with a capsule (src/goal.c): empty in the others
BOSS_ACTS = ("neo_south_island_act2", "secret_plant_act2", "cosmic_casino_act2", "aquatic_relix_act2", "aerobase",
             "gigantic_angel_act2", "last_utopia")
BOSS_COMMON = [
    *[(f"BossBoom_{k}", [(f"BossExplodeLd_f{k}", 0x15C + (k > 1))]) for k in range(4)],
    # the capsule's (src/goal.c): its lock, its middle, left and right doors, the two animals
    ("CapsuleLock", [("Capsule_f0", 0x15F), ("Capsule_f1", 0x163)]),
    ("CapsuleDoor_0", [("Capsule_f4", 0x15F)]),
    ("CapsuleDoor_1", [("Capsule_f5", 0x163), ("Capsule_f6", 0x15F)]),
    ("CapsuleDoor_2", [("Capsule_f7", 0x163), ("Capsule_f8", 0x15F)]),
    *[(f"Animal_{k}", [(layout, 0x180 + (k > 1))]) for k, layout in enumerate((0x4802, 0x480C, 0x482A, 0x4820))],
]

# the turns the game shows (convert_objects.py): two (mirrored or not), but these, only as they are, and these, all four
AS_IT_IS = ("Shield", "Star_", "RingSparkle", "SkidDust", "LostRing", "Item_", "Icon_", "BadnikDestroy", "Lamp", "Sign", "Puzzle_", "GameOver", "TimeOver",
            "Capsule", "BossBoom")
ALL_TURNS = ("SpringU", "TailsTails")

# Each zone's own are in tools/frames/ZONE.py: FRAMES, the ones of its enemies and things (src/zone_ZONE.c); BOSS_FRAMES, its
# boss's, which only BOSS_ACT has; BOSS_COLOURS, what the fight puts in entries of line 1; AS_IT_IS, ALL_TURNS as above;
# OWN_ENTRIES, for the frames whose names begin so, each colour's entry of line 1, which the zone's code gives its colours
ZONES = ("neo_south_island", "secret_plant", "cosmic_casino", "aquatic_relix", "sky_chase", "aerobase", "gigantic_angel", "last_utopia",
         "chaotic_space")


def zone_of(act):
    return re.sub(r"_act\d$", "", act)


def zone_frames(name):
    """tools/frames/NAME.py"""
    spec = importlib.util.spec_from_file_location(f"frames_{name}", Path(__file__).resolve().parent / "frames" / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module
