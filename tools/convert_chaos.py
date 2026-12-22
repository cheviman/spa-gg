"""The scene between Last Utopia and Chaotic Space for src/ending.c (spa's endings.c: CSIntro_*): Eggman comes in his craft, gets into his
machine and its glass closes. For tools/convert_ending.py; a recording as tools/convert_ruin.py's, whose track, streams and frames it has.

The machine is on the background (in spa it is plane 1 and some sprites), before Eggman: its cells have the priority bit, and what is
clear in them is the background's first colour, which does not cover a sprite. Once his craft is gone he is on the background too, in
the blocks that the glass closes on. Its fire changes its 3 colours: they have entries of their own (CHAOS_LIGHTS), and here a code each.
"""
import sys

import numpy as np

from convert_ending import HEIGHT, TOP, WIDTH, Lines, cells_of, dump, set_bytes, words
from convert_ruin import EGGMAN, HERO, Actor, Poses, groups, lines_over, track
from grab_ending import CHAOS
from k2ge import over

LIT = 3920                                      # a frame with its colours whole
FIRE = (0x1001, 0x1002, 0x1003)                 # plane 1's palette 4, which goes through the 3 of CSIntro_PalCycl, 4 frames each
FIRE_LIGHTS = ((0xFFF, 0x0FF, 0x0AF), (0xFFF, 0xFFF, 0xFFF), (0x0FF, 0x0AF, 0x30D))
CRAFT = {1: EGGMAN, 2: EGGMAN}                  # the sprites' palettes: his craft's, his, and the machine's (0)
WHO = {**CRAFT, 4: EGGMAN, 5: EGGMAN}


def chaos(out):
    ks = [dump("chaos", frame) for frame in CHAOS]
    lit = dump("chaos", LIT)
    palettes = [[list(p) for p in kind] for kind in lit.palettes]
    if palettes[1][4][1:] not in map(list, FIRE_LIGHTS):
        sys.exit("chaos: the fire's colours are not the ones known")
    shows = [k for k, frame in zip(ks, CHAOS) if frame < 4320]
    phase = FIRE_LIGHTS.index(tuple(palettes[1][4][1:]))
    palettes[1][4] = [0, *FIRE]
    for k in {id(k): k for k in (*ks, lit)}.values():
        k.palettes, k.back = palettes, lit.back
    seen = [groups(k, WHO, palettes[0]) for k in ks]
    flies = [bool(groups(k, CRAFT, palettes[0])) for k in ks]
    comes, gone = flies.index(True), len(flies) - flies[::-1].index(True)
    him = Actor({n: one[EGGMAN] for n, one in enumerate(seen) if comes <= n < gone})
    sky = over(np.full((256, 256), lit.back), lit.plane(2))[TOP:TOP + HEIGHT, :WIDTH]
    night = int(sky[0, 0])
    front = {0: HERO}                           # the machine's sprites

    def of(k, who):
        """the sprites of who, in the picture"""
        view = np.full((304, 304), -1)          # (their places are from -48 on)
        for x, y, piece in reversed([part for group in groups(k, who, palettes[0]).values() for part in group]):
            there = view[y + 48:y + 56, x + 48:x + 56]
            there[:] = np.where(piece >= 0, piece, there)
        return view[48 + TOP:48 + TOP + HEIGHT, 48:48 + WIDTH]

    def machine(k):
        return over(k.plane(1)[TOP:TOP + HEIGHT, :WIDTH], of(k, front))

    open_ = machine(lit)
    # the cells of the machine that he goes behind: what is clear in them has to be the first colour
    behind_it, before, stars = set(), sky.copy(), 0
    touched = np.zeros((HEIGHT, WIDTH), bool)
    for n, (number, x, y) in him.at.items():
        image = him.images[number]
        for (j, i), c in np.ndenumerate(image):
            if c >= 0 and 0 <= y - TOP + j < HEIGHT and 0 <= x + i < WIDTH:
                touched[y - TOP + j, x + i] = True
    for cell in range(20 * 18):
        y, x = cell // 20 * 8, cell % 20 * 8
        here = np.s_[y:y + 8, x:x + 8]
        if (open_[here] >= 0).any() and touched[here].any():
            behind_it.add(cell)
            stars += int(((before[here] != night) & (open_[here] < 0)).sum())
            before[here] = night
    bare = over(before, open_)
    views, blocks, behind = [], [], [0] * len(ks)
    for n in range(gone, len(ks)):
        k = ks[n]
        if n and (not groups(k, front, palettes[0]) or k.scroll(1) != lit.scroll(1)):
            behind[n] = behind[n - 1]           # (black already)
            continue
        view = over(sky, of(k, WHO), machine(k))
        same = [i for i, other in enumerate(views) if (other == view).all()]
        if not same:
            views.append(view)
        behind[n] = 1 + (same[0] if same else len(views) - 1)
    ys = np.nonzero(np.any([view != bare for view in views], (0, 2)))[0]
    first, last = int(ys.min()) // 8, int(ys.max()) // 8 + 1
    cells = cells_of(bare) + [cell for view in [bare, *views] for cell in cells_of(view[first * 8:last * 8])]
    used = {int(c) for image in him.images for c in image.ravel()} - {-1}
    burning = sorted({c for cell in cells if set(cell) & set(FIRE) for c in cell} | set(FIRE))      # (a cell more, so that they go in one line)
    lines, tiles = Lines("Eggman's machine", [*cells, tuple((burning * 64)[:64])], night, used), {}
    has = [line for line in (0, 1) if FIRE[0] in lines.keys[line]]
    if len(has) != 1 or any(fire not in lines.keys[has[0]] or fire in lines.keys[1 - has[0]] for fire in FIRE):
        sys.exit(f"chaos: the fire's colours are not in one line, {[[hex(c) for c in line] for line in lines.keys]}")
    entries = [has[0] * 16 + lines.keys[has[0]].index(fire) for fire in FIRE]
    data = bytearray(set_bytes("chaos", lines, cells, tiles, lambda c: FIRE_LIGHTS[phase][FIRE.index(c)] if c in FIRE else c))
    for cell in behind_it:
        data[66 + cell * 2 + 1] |= 0x10
    for n, cell in ((720 // 2 + (cell - first * 20), cell) for cell in behind_it if first <= cell // 20 < last):
        data[66 + n * 2 + 1] |= 0x10            # (the first block is the picture's own)
    out.pieces["CHAOS"] = bytes(data)
    poses = Poses("Eggman's craft", lines, him.images)
    places = [{0: (him.at[n][0], him.at[n][1], him.at[n][2] - TOP)} if n in him.at else {} for n in range(len(ks))]
    steps = [[place[0] for place in one.values()] for one in places]
    poses.place(steps)
    out.streams["CHAOS_TILES"], sent = poses.stream(steps, {n for n in range(1, len(ks)) if behind[n] != behind[n - 1]})
    craft = [min(y for _, y, _ in groups(k, CRAFT, palettes[0])[EGGMAN]) if fly else None for k, fly in zip(ks, flies)]
    lefts = [min(x for x, _, _ in groups(k, CRAFT, palettes[0])[EGGMAN]) if fly else None for k, fly in zip(ks, flies)]
    turns = 1 + max(n for n in range(comes, gone - 1) if lefts[n] != lefts[n + 1])
    closes = next(n for n in range(gone, len(ks)) if behind[n] > 1)
    sounds = {0: 0xAD, turns: 0xAE, gone: 0xAF, gone + 1: 0xB0}         # CSIntro_Load, _Craft, _CraftDn, _Anim
    out.pieces["CHAOS_TRACK"] = track([(place, 0, sounds.get(n, 0), behind[n]) for n, place in enumerate(places)])
    out.pieces["CHAOS_POSES"] = poses.bytes()
    out.defines |= {"CHAOS_STEPS": len(ks), "CHAOS_BLOCK": first, "CHAOS_BLOCK_ROWS": last - first, "CHAOS_MORE": (1 + len(views)) * (last - first) * 40,
                    "CHAOS_FIRE": ", ".join(str(e * 2) for e in entries),
                    "CHAOS_LIGHTS": ", ".join(f"{{ {', '.join(f'0x{c:03X}' for c in light)} }}" for light in FIRE_LIGHTS)}
    # what comes out against spa's: the pixels that are not the same
    wrong = []
    for n, k in enumerate(shows):
        view = over(sky, of(k, WHO), machine(k)) if groups(k, front, palettes[0]) else None
        if view is None:
            continue
        ours = bare.copy() if not behind[n] else views[behind[n] - 1].copy()
        if n in him.at:
            number, x, y = him.at[n]
            for (j, i), c in np.ndenumerate(him.images[number]):
                j, i = y - TOP + j, x + i
                if c >= 0 and 0 <= j < HEIGHT and 0 <= i < WIDTH and not (j // 8 * 20 + i // 8 in behind_it and bare[j, i] != night):
                    ours[j, i] = c
        wrong.append(int((ours != view).sum()))
    over_lines, most = lines_over([[(poses.frames[f], x, y) for f, x, y in one.values()] for one in places])
    out.said.append(f"Eggman's machine: {len(tiles)} tiles, his {len(poses.at)} (in {poses.most} places, {sent} sent) in {len(him.images)} frames; {len(ks)} steps, "
                    f"{over_lines} with more than 8 in a line, {most} at most; turns {turns}, in {gone}, closes {closes}, {len(views)} blocks of rows {first} to {last - 1}; "
                    f"{len(behind_it)} cells before him, {stars} pixels of stars less; pixels not as spa's: {max(wrong)} at most")
