"""The frames tools/convert_objects.py converts: spa's layouts (the name of the frame in spa-decomp's assets/sprites, or
the low word of the address CopySprites gets) and their palettes of PalCollection (the ObjDef's, or the one the
object's code asks for)."""


def series(name, count, palette, first=0):
    """name_f0, name_f1 ...: the frames of an animation, one after another"""
    return [(f"{name}_f{n}", [(f"{name}_f{n}", palette)]) for n in range(first, first + count)]

HUD_PALETTE = 0x08                              # DoHUD_Main: PalSlot[0]
HUD = ([(0x0296 + 6 * n, HUD_PALETTE) for n in range(10)]           # HexNumSprites: 0 to 9
       + [(0x02D2, HUD_PALETTE)]                                    # the time's colon
       + [(0x28FC + 6 * n, HUD_PALETTE) for n in range(4)]          # HUDRingSprPtrs: the turning ring
       + [(0x2898, 0x00)])                                          # the life icon

ITEM_PALETTES = (0x8B, 0x8B, 0x8B, 0x00, 0x8C)  # Obj0C_IconPals: the shield, ten rings, invincibility, a life, the shoes

# (name, layers): a layer is (layout, palette), the first over the others. src/objects.c counts on the order of each
# animation's frames
FRAMES = [
    *series("RingSparkle", 6, 0x1B),            # RingSparkleInit
    *series("LostRing", 4, 0x1B),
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
    *series("Obj20_Loop", 2, 0x85),
    *series("Coconuts", 3, 0x85),
    ("Coconuts_nut", [("Coconuts_f3", 0x84)]),
    *series("Obj21_FlyLp", 2, 0x84),
    *series("Obj21_TurnLp", 2, 0x84),
    ("Buzzer_aim", [("Buzzer_f0", 0x84)]),
    ("Buzzer_shot", [("Buzzer_f1", 0x84)]),
    ("SIPlfrm", [("SIPlfrm_f2", 0x81), ("SIPlfrm_f3", 0x80)]),
    ("SIPlfrmWide", [("SIPlfrm_f0", 0x81), ("SIPlfrm_f1", 0x80)]),
    ("Debris", [(0x2A34, 0x81)]),
    ("LampPost", [("LampPost_f0", 0x45)]),
    ("LampTop_0", [(0x2A1C, 0x45)]),
    ("LampTop_1", [(0x2A1C, 0x85)]),
    ("Signpost", [("Signpost_f0", 5), ("Signpost_f1", 4)]),
    ("SignSpin_0", [("Obj0F_SpinLp_f0", 5), ("Obj0F_SpinLp_f1", 4)]),
    ("SignSpin_1", [("Obj0F_SpinLp_f2", 4)]),
    ("SignSpin_2", [("Obj0F_SpinLp_f3", 5), ("Obj0F_SpinLp_f4", 4)]),
    ("SignSpin_3", [("Obj0F_SpinLp_f5", 5), ("Obj0F_SpinLp_f6", 4)]),
    *[(f"Puzzle_{k}", [(f"Obj0D_Loop_f{n}", 0x45), ("Obj0D_Loop_f1", 0x89)]) for k, n in enumerate((0, 2, 3, 4))],
    *[(f"TailsTails_{k}", [(layout, 0x1B9)]) for k, layout in enumerate(     # TailsTailsSpr's 3 lists: up or down, across, slanted
        (0xC300, 0xC312, 0xC324, 0xC336, 0xC34C, 0xC362, 0xC374, 0xC38A, 0xC3A0, 0xC3B6, 0xC3CC, 0xC3E2))],
]
