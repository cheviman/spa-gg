"""The scene between Aquatic Relix and Sky Chase for src/ending.c: Knuckles, the emerald, Eggman and the punch in the ruin, then the
plane that picks Sonic up. For tools/convert_ending.py, whose bits it uses.

It is a recording of spa's (tools/grab_ending.py's build/ending/ruin_FRAME.bin, one of every 2 frames: a step): who is in the picture is
told apart by the palettes of the sprites, and each one's different images are his frames. What comes out, besides sets, sprites and
streams as the endings':
- a track: for each step a byte, what changes in it: bits 0 to 3, each one of the four (3 bytes: his frame, FFh when he is not there,
  his x and his y, 48 more), 4 the scroll (a byte), 5 a sound (a byte: a song under 80h, FFh none any more, 2 it fades out), 6 the background's
  other rows (a byte: which);
- the stream of the sprites' tiles goes with it, two VBLANKs a step: each tile has always the same place, and comes before it is needed.
The rocks are src/ending.c's: they fall by chance.
"""
import sys
from collections import Counter

import numpy as np

from convert_ending import (HEIGHT, SPRITES_FROM, TOP, VBLANK_BYTES, VRAM_TILES, WIDTH, Lines, by_vblank, cells_of, dump, pieces_of,
                            set_bytes, stream, tile_chunks, words)
from grab_ending import RUIN, RUIN_PLANE
from k2ge import over

HERO, EMERALD, KNUCKLES, EGGMAN, ROCK = range(5)
RUIN_WHO = {5: HERO, 4: HERO, 9: EMERALD, 8: KNUCKLES, 2: KNUCKLES, 0: EGGMAN, 1: EGGMAN, 10: EGGMAN, 11: ROCK}
PLANE_WHO = {5: HERO, 4: HERO, 0: EMERALD}      # (the plane's propeller: its body is on plane 1)
SAME = {0x00D: 0x00F, 0xBDF: 0x8DF}             # two of Eggman's as others': there is room for 15
FREE = 0xFF
AHEAD = 16                                      # steps a tile may come before it is needed
SPRITES_BYTES = 300                             # of a VBLANK's, when it sends the sprites' places too
SOUND_FADE = 2                                  # src/sound.h's
SHAKE = 1                                       # rows under the picture that a shake shows


def groups(k, who, palettes):
    """{who: [(x, y, 8x8 colours, -1 clear)]}, the first in front; places from -48 on"""
    out, x, y, m = {}, 0, 0, k.memory
    for i in range(64):
        tile, flags, to_x, to_y = map(int, m[0x800 + 4 * i:0x804 + 4 * i])
        x = x + to_x & 255 if flags & 4 else to_x
        y = y + to_y & 255 if flags & 2 else to_y
        palette = int(m[0xC00 + i]) & 15
        if flags & 0x18 and palette in who:
            g = k.tiles[tile | (flags & 1) << 8]
            g = g[:, ::-1] if flags & 0x80 else g
            g = g[::-1] if flags & 0x40 else g
            colours = np.array([-1] + [SAME.get(c, c) for c in palettes[palette][1:]])[g]
            out.setdefault(who[palette], []).append(((x + int(m[0x20]) + 48 & 255) - 48, (y + int(m[0x21]) + 48 & 255) - 48, colours))
    return out


def image_of(sprites):
    left, top = min(x for x, _, _ in sprites), min(y for _, y, _ in sprites)
    image = np.full((max(y for _, y, _ in sprites) + 8 - top, max(x for x, _, _ in sprites) + 8 - left), -1)
    for x, y, piece in reversed(sprites):
        there = image[y - top:y - top + 8, x - left:x - left + 8]
        there[:] = np.where(piece >= 0, piece, there)
    return image, left, top


class Actor:
    """The images of one, in the steps he is in; the ones cut by the picture's edge are part of a whole one"""

    def __init__(self, seen):
        def parts(sprites):
            x0, y0, _ = sprites[0]
            return frozenset((x - x0, y - y0, piece.tobytes()) for x, y, piece in sprites)
        # each different set of sprites, whole ones first
        kept, self.steps = [], {}
        sets = {step: parts(sprites) for step, sprites in seen.items()}
        first = {}
        for step, one in sets.items():
            first.setdefault(one, step)
        for one, step in sorted(first.items(), key=lambda item: -len(item[0])):
            for whole, number in kept:
                at = self.inside(one, whole)
                if at:
                    self.steps[one] = number, at
                    break
            else:
                kept.append((one, step))
                self.steps[one] = step, (0, 0)
        self.images, number_of = [], {}
        self.at = {}
        for step, sprites in seen.items():
            of, (dx, dy) = self.steps[sets[step]]
            if of not in number_of:
                image, left, top = image_of(seen[of])
                number_of[of] = len(self.images), left - seen[of][0][0], top - seen[of][0][1]
                self.images.append(image)
            number, left, top = number_of[of]
            self.at[step] = number, sprites[0][0] + dx + left, sprites[0][1] + dy + top

    @staticmethod
    def inside(one, whole):
        """where the whole's first sprite is from one's, when one is a part of it"""
        some = min(one, key=lambda part: part[2])
        for x, y, piece in whole:
            if piece == some[2]:
                dx, dy = some[0] - x, some[1] - y
                if all((a - dx, b - dy, c) in whole for a, b, c in one):
                    return dx, dy
        return None


class Poses:
    """Everybody's frames, numbered one after the other, their tiles in places that do for the whole scene"""

    def __init__(self, name, lines, images, first=()):
        self.name = name
        self.frames = [{at: tuple(0 if c == -1 else lines.sprite[c] for c in piece) for at, piece in pieces_of(image).items()} for image in images]
        self.first = len(first)
        self.always = [key for n in first for key in self.frames[n].values()]

    def place(self, steps):
        """steps: the frames shown in each"""
        used = {}
        for step, numbers in enumerate(steps):
            for number in numbers:
                for key in self.frames[number].values():
                    used.setdefault(key, set()).update(range(step - 2, step + 2))
        for key in self.always:
            used[key] = set(range(-2, len(steps) + 2))
        shown = {number for numbers in steps for number in numbers} | set(range(len(self.frames) - self.first, len(self.frames)))
        self.frames = [frame if n in shown else {} for n, frame in enumerate(self.frames)]      # (some are only on the background)
        self.at, taken = {}, [set() for _ in range(VRAM_TILES - SPRITES_FROM)]
        for key in sorted(used, key=lambda key: (min(used[key]), -len(used[key]))):
            # from its first step to its last, if a place is free for so long; or only the steps it is seen in. The place free for longest
            for there in (set(range(min(used[key]), max(used[key]) + 1)), used[key]):
                places = [n for n, others in enumerate(taken) if not others & there]
                if places:
                    n = min(places, key=lambda n: max((step for step in taken[n] if step < min(there)), default=-9))
                    taken[n] |= there
                    self.at[key] = SPRITES_FROM + n
                    break
            else:
                sys.exit(f"{self.name}: more tiles of sprites at a time than places")
        self.most = sum(map(bool, taken))

    def stream(self, steps, busy=()):
        """the tiles of the first steps, for the screen off; then two VBLANKs a step. busy: the steps whose first has other work"""
        held, sent = {}, 0
        need = [sorted({self.at[key]: key for number in numbers for key in self.frames[number].values()}.items()) for numbers in steps]
        # when each place is free of what it had: it can take the next one's then
        start = {self.at[key]: key for key in self.always}
        for step in need:
            for at, key in step:
                start.setdefault(at, key)
        held = dict(start)
        out = by_vblank(tile_chunks(sorted(start.items()), 8), 10000)   # (one: there are 192 places)
        # what comes later: (the step it must be there for, from when on its place is free)
        later, last = [], dict.fromkeys(start, 0)
        for n, step in enumerate(need):
            for at, key in step:
                if held[at] != key:
                    later.append((n, last[at] + 1, at, key))
                    held[at] = key
                last[at] = n
        slots = {}
        room = [[0 if n in busy else SPRITES_BYTES, VBLANK_BYTES] for n in range(len(steps))]
        for n, free, at, key in later:           # as late as there is room
            for when in range(n - 1, max(free, n - AHEAD) - 1, -1):
                part = next((part for part in (1, 0) if room[when][part] >= 54), None)
                if part is not None:
                    room[when][part] -= 54
                    slots.setdefault((when, part), []).append((at, key))
                    break
            else:
                sys.exit(f"{self.name}: no VBLANK for a tile of step {n} (its place is free from {free})")
            sent += 1
        parts = [tile_chunks(sorted(slots.get((n, part), ())), 8) for n in range(len(steps)) for part in (0, 1)]
        return stream(out + parts), sent

    def bytes(self):
        head, out = b"", b""
        for frame in self.frames:
            head += words([len(self.frames) * 2 + len(out)])
            out += bytes((len(frame),)) + b"".join(bytes((x, y, self.at[key] - SPRITES_FROM)) for (x, y), key in frame.items())
        return head + out


def track(steps):
    """steps: [({slot: (frame, x, y)}, scroll, sound, background)]"""
    out, now, scroll, ground = [], dict.fromkeys(range(4), (FREE, 0, 0)), None, 0
    for places, to, sound, behind in steps:
        what, data = 0, b""
        for slot in range(4):
            place = places.get(slot, (FREE, 0, 0))
            if place != now[slot]:
                what |= 1 << slot
                data += bytes((place[0],)) + (bytes((place[1] + 48, place[2] + 48)) if place[0] != FREE else b"\0\0")
                now[slot] = place
        if to != scroll:
            what, data, scroll = what | 16, data + bytes((to & 255,)), to
        if sound:
            what, data = what | 32, data + bytes((sound,))
        if behind != ground:
            what, data, ground = what | 64, data + bytes((behind,)), behind
        out.append(bytes((what,)) + data)
    return b"".join(out)


def lines_over(images_at):
    """in how many steps a line has more than 8 sprites, and the most"""
    many = []
    for one in images_at:
        rows = Counter()
        for frame, x, y in one:
            for (px, py), key in frame.items():
                for line in range(y + py, y + py + 8):
                    if 0 <= x + px + 8 and x + px < 160:
                        rows[line] += 1
        many.append(max(rows.values(), default=0))
    return sum(n > 8 for n in many), max(many)


def ruin(out):
    step_of = lambda frame: (frame - RUIN[0]) // 2
    ks = [dump("ruin", frame) for frame in RUIN]
    palettes = {p: dump("ruin", frame).palettes[0][p] for frame in (3900, 3600, 3300) for p in RUIN_WHO
                if any(int(q) & 15 == p for q in dump("ruin", frame).memory[0xC00:0xC40])}
    seen = [groups(k, RUIN_WHO, palettes) for k in ks]
    actors = [Actor({n: one[who] for n, one in enumerate(seen) if who in one}) for who in range(4)]
    big = image_of(groups(dump("ruin", 3840), {11: ROCK}, palettes)[ROCK])[0]
    small = min((sprites for k in ks for sprites in [[s] for s in groups(k, {11: ROCK}, palettes).get(ROCK, ())]
                 if not any((s[2] == t[2]).all() for s in sprites for t in groups(dump("ruin", 3840), {11: ROCK}, palettes)[ROCK])), key=lambda s: 0)
    small = image_of(small)[0]
    # the ruin
    still = dump("ruin", 3300)
    bare = over(np.full((256, 256), still.back), still.plane(2), still.plane(1))[TOP:TOP + HEIGHT + SHAKE * 8, :WIDTH]
    eggman, emerald = actors[EGGMAN], actors[EMERALD]
    shake = [k.scroll(2)[1] - still.scroll(2)[1] for k in ks]
    lands = min(n for n, (_, _, y) in eggman.at.items() if y + shake[n] == eggman.at[step_of(3700)][2])
    leaves = min(n for n in eggman.at if n > step_of(3700) and eggman.at[n][2] != eggman.at[step_of(3700)][2])
    knuckles = actors[KNUCKLES]
    # what is on the background, so that a line has 8 sprites at most: who, in which steps, as long as they are where the first step has them
    # on the picture: Knuckles as he waits for the emerald, Eggman on the ground with it, and Knuckles again as he leaves
    ground = {}                                 # {step: ((who, his frame, x, y), ...)}
    quake = min(n for n in knuckles.at if knuckles.at[n][2] < 97)
    ex, ey = eggman.at[step_of(3700)][1:], emerald.at[step_of(3700)][1:]
    for n in range(lands, leaves):
        ground[n] = (EGGMAN, eggman.at[n][0], *ex), (EMERALD, emerald.at[n][0], *ey)
    for n in range(quake):
        if not shake[n]:
            ground[n] = ((KNUCKLES, *knuckles.at[n]),)
    for n in range(leaves, leaves + 8):
        number, x, y = knuckles.at[n]           # (Sonic's colours do not fit beside the ruin's)
        ground[n] = ((KNUCKLES, number, x, y + shake[n]),)
    everyone = [one for some in ground.values() for one in some]
    first_row = min(y - TOP for _, _, _, y in everyone) // 8
    last_row = max(y - TOP + actors[who].images[number].shape[0] + 7 for who, number, _, y in everyone) // 8
    rows, behind, blocks = [], [0] * len(ks), []
    for n, some in sorted(ground.items()):
        if some not in blocks:
            blocks.append(some)
            view = np.full((256, 256 + 48), -1)  # (from -48 on)
            view[:len(bare), 48:48 + WIDTH] = bare
            for who, number, left, top in some:
                image = actors[who].images[number]
                there = view[top - TOP:top - TOP + image.shape[0], left + 48:left + 48 + image.shape[1]]
                there[:] = np.where(image >= 0, image, there)
            rows.append(view[first_row * 8:last_row * 8, 48:48 + WIDTH])
        behind[n] = 1 + blocks.index(some)
        for who, *_ in some:
            del actors[who].at[n]
    images = [image for actor in actors for image in actor.images] + [big, small]
    start = [sum(len(actor.images) for actor in actors[:who]) for who in range(4)]
    used = {int(c) for image in images for c in image.ravel()} - {-1}
    cells = cells_of(bare) + [cell for view in [bare[first_row * 8:last_row * 8], *rows] for cell in cells_of(view)]
    lines, tiles = Lines("ruin", cells, still.back, used), {}
    out.pieces["RUIN"] = set_bytes("ruin", lines, cells, tiles)
    poses = Poses("ruin", lines, images, (len(images) - 2, len(images) - 1))
    places = [{who: (start[who] + actor.at[n][0], *(actor.at[n][1], actor.at[n][2] - TOP)) for who, actor in enumerate(actors) if n in actor.at}
              for n in range(len(ks))]
    steps = [[place[0] for place in one.values()] for one in places]
    poses.place(steps)
    out.streams["RUIN_TILES"], sent = poses.stream(steps, {n for n in range(1, len(ks)) if behind[n] != behind[n - 1]})
    # spa's sounds: when what they go with is seen; the song goes with the picture (Boss3_FadeOut)
    laughs = min(n for n in range(lands, leaves) if behind[n] != behind[lands])
    rocks = min(n for n, one in enumerate(seen) if ROCK in one)
    punch = min(n for n in actors[HERO].at if n > step_of(4200) and actors[HERO].at[n][2] < 95) - 1
    sounds = {0: 0x27, quake - 1: 0xFF, quake: 0x8A, laughs: 0x28, leaves: 0xAD, rocks + 30: 0xB6, punch: 0xB5, len(ks) - 60: SOUND_FADE}
    out.pieces["RUIN_TRACK"] = track([(place, shake[n], sounds.get(n, 0), behind[n]) for n, place in enumerate(places)])
    out.pieces["RUIN_POSES"] = poses.bytes()
    out.defines |= {"RUIN_STEPS": len(ks), "RUIN_BLOCK": first_row, "RUIN_BLOCK_ROWS": last_row - first_row, "RUIN_ROCKS": rocks,
                    "RUIN_ROCK": len(images) - 2, "RUIN_MORE": (SHAKE + (1 + len(rows)) * (last_row - first_row)) * 40}
    over_lines, most = lines_over([[(poses.frames[f], x, y) for f, x, y in one.values()] for one in places])
    out.said.append(f"the ruin: {len(tiles)} tiles, the sprites' {len(poses.at)} (in {poses.most} places, {sent} sent) in {len(images)} frames; "
                    f"{len(ks)} steps, {over_lines} with more than 8 in a line, {most} at most; quake {quake}, lands {lands}, laughs {laughs}, "
                    f"leaves {leaves}, rocks {rocks}, punch {punch}; shake {min(shake)} to {max(shake)}")


def plane(out):
    """Tails's plane over Sky Chase's sky, Sonic falling on it, and away to the right"""
    ks = [dump("ruin", frame) for frame in RUIN_PLANE]
    lit = dump("ruin", 4700)
    for k in ks:
        k.palettes = lit.palettes
        k.back = lit.back
    seen = [groups(k, PLANE_WHO, lit.palettes[0]) for k in ks]
    hero = Actor({n: one[HERO] for n, one in enumerate(seen) if HERO in one})
    propeller = Actor({n: one[EMERALD] for n, one in enumerate(seen) if EMERALD in one})
    body = np.vectorize(lambda c: SAME.get(c, c))(lit.plane(1)[:152, :WIDTH])
    ys, xs = np.nonzero(body >= 0)
    left, top = int(xs.min()), int(ys.min())
    body = body[top:ys.max() + 1, left:xs.max() + 1]
    at = [(left + (lit.scroll(1)[0] - k.scroll(1)[0]), top + (lit.scroll(1)[1] - k.scroll(1)[1])) for k in ks]
    lands = 1 + max(n for n, (_, _, y) in hero.at.items() if y + hero.images[hero.at[n][0]].shape[0] < 86 and n < (4760 - RUIN_PLANE[0]) // 2)
    images, places, known = [], [], {}

    def number(key, make):
        if key not in known:
            known[key] = len(images)
            images.append(make())
        return known[key]

    def together(parts):
        x0, y0 = min(x for _, x, _ in parts), min(y for _, _, y in parts)
        image = np.full((max(y + i.shape[0] for i, _, y in parts) - y0, max(x + i.shape[1] for i, x, _ in parts) - x0), -1)
        for i, x, y in parts:
            there = image[y - y0:y - y0 + i.shape[0], x - x0:x - x0 + i.shape[1]]
            there[:] = np.where(i >= 0, i, there)
        return image, x0, y0

    for n in range(len(ks)):
        x, y = at[n]
        parts = [(body, 0, 0)]
        key = ()
        if n in propeller.at:
            p, px, py = propeller.at[n]
            parts.append((propeller.images[p], px - x, py - y))
            key = p, px - x, py - y
        one = {}
        if n in hero.at and n >= lands:
            h, hx, hy = hero.at[n]
            parts.append((hero.images[h], hx - x, hy - y))
            key += h, hx - x, hy - y
        elif n in hero.at:
            h, hx, hy = hero.at[n]
            one[HERO] = number(("hero", h), lambda: hero.images[h]), hx, hy - TOP
        whole, dx, dy = together(parts)
        one[EMERALD] = number(key, lambda: whole), x + dx, y + dy - TOP
        places.append({slot: place for slot, place in one.items() if place[1] < 160 and place[2] > -48 and place[2] < 160})
    # the sky, as far as it goes
    gone = [(k.scroll(2)[0] - ks[0].scroll(2)[0]) % 256 for k in ks]
    for n in range(1, len(gone)):
        while gone[n] < gone[n - 1] - 128:
            gone[n] += 256
    wide = (max(gone) + WIDTH + 15) // 8 * 8
    sky = np.zeros((HEIGHT, wide), int)
    for k, x in zip(reversed(ks), reversed(gone)):
        view = over(np.full((256, 256), k.back), k.plane(2))[TOP:TOP + HEIGHT, :WIDTH]
        sky[:, x:x + WIDTH] = view[:, :min(WIDTH, wide - x)]
    sky[:, max(gone) + WIDTH:] = sky[:, max(gone) + WIDTH - 1:max(gone) + WIDTH]
    used = {int(c) for image in images for c in image.ravel()} - {-1}
    cells = cells_of(sky)
    lines, tiles = Lines("the plane's sky", cells, lit.back, used), {}
    view = [cells[y * (wide // 8) + x] for y in range(18) for x in range(20)]
    for cell in cells:                          # (the picture's first: the rest go after them in the same set)
        tiles.setdefault(lines.turned(cell)[0], len(tiles))
    out.pieces["FLIGHT"] = set_bytes("the plane's sky", lines, view, tiles)
    entry = lambda cell: tiles[lines.turned(cell)[0]] | lines.turned(cell)[1]
    out.pieces["FLIGHT_CELLS"] = words(entry(cells[y * (wide // 8) + x]) for x in range(wide // 8) for y in range(18))
    poses = Poses("the plane", lines, images)
    steps = [[place[0] for place in one.values()] for one in places]
    poses.place(steps)
    out.streams["FLIGHT_TILES"], sent = poses.stream(steps)
    jump = min(n for n in hero.at)
    sounds = {0: 0xB3, lands: 0xB4}
    out.pieces["FLIGHT_TRACK"] = track([(place, -(gone[n]) & 255, sounds.get(n, 0), 0) for n, place in enumerate(places)])
    out.pieces["FLIGHT_POSES"] = poses.bytes()
    out.defines |= {"FLIGHT_STEPS": len(ks), "FLIGHT_COLUMNS": wide // 8}
    over_lines, most = lines_over([[(poses.frames[f], x, y) for f, x, y in one.values()] for one in places])
    out.said.append(f"the plane: {len(tiles)} tiles in {wide // 8} columns, the sprites' {len(poses.at)} (in {poses.most} places, {sent} sent) in "
                    f"{len(images)} frames; {len(ks)} steps, {over_lines} with more than 8 in a line, {most} at most; he comes at {jump}, lands at {lands}")
