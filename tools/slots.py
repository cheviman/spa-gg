"""A place in VRAM for each of an act's tiles, for good: two tiles that a window of the act shows together never have the
same one, so the Game Gear only has to send the tile a place lacks (src/level.c), with no count of who shows it.

assign(cells, count) takes the act's cells as rows of tile sets (a bit each: a ring's cell has the ring's tile and the
one left when it is taken) and gives each tile its (slot, variant), the variant its number among the slot's tiles.
The window is src/level.c's (25x23 cells) and the 2 columns and rows a step may bring.
"""
WINDOW = (27, 25)


def slide(row, k):
    """The union of each k sets in a row"""
    n = len(row)
    before, after = row[:], row[:]
    for i in range(1, n):
        if i % k:
            before[i] |= before[i - 1]
    for i in range(n - 2, -1, -1):
        if (i + 1) % k:
            after[i] |= after[i + 1]
    return [after[i] | before[i + k - 1] for i in range(n - k + 1)]


def assign(cells, count):
    """[(slot, variant)] of the tiles 0 to count - 1"""
    across = [slide(row, min(WINDOW[0], len(row))) for row in cells]
    windows = set()
    for column in zip(*across):
        windows.update(slide(list(column), min(WINDOW[1], len(column))))
    beside = [0] * count
    for window in windows:
        rest = window
        while rest:
            low = rest & -rest
            beside[low.bit_length() - 1] |= window
            rest ^= low
    for tile in range(count):
        beside[tile] &= ~(1 << tile)
    # the tile with the fewest slots left goes first (DSATUR), in the lowest slot none beside it has
    slot, near, left = [None] * count, [0] * count, set(range(count))
    while left:
        tile = max(left, key=lambda t: (near[t].bit_count(), beside[t].bit_count(), -t))
        left.discard(tile)
        n = 0
        while near[tile] >> n & 1:
            n += 1
        slot[tile] = n
        rest = beside[tile]
        while rest:
            low = rest & -rest
            near[low.bit_length() - 1] |= 1 << n
            rest ^= low
    variants, result = [0] * (max(slot) + 1), []
    for n in slot:
        result.append((n, variants[n]))
        variants[n] += 1
    if len(variants) > 255 or max(variants) > 254:
        raise SystemExit(f"the act's tiles need {len(variants)} slots, {max(variants)} tiles in one: past 255")
    return result
