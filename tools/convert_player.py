"""Converts the player's frames of spa (the Pocket's ROM) into Game Gear sprite tiles, in the ROM's banks.

Usage: py tools/convert_player.py [--rom spa-decomp/rom/sonic.ngc] --out build/gen --first-bank N [--map 10,...,15]

A frame (fid 0 to 0x84, Player_SprList at 3D35F4: 8 bytes a frame, Sonic's two words first, Tails' two after) is two
layers of 2-bit pieces: layer 0 in PalSlot[0] (white, blue, black), layer 1 in PalSlot[1] over it (skin, red, green;
spa draws the frame | 8000h first, AddPlayerSprObj's later sprites going under the earlier). The two become one picture
of composite colours 1 to 6, which --map puts in line 1's entries (convert.py's SPRITE_COLOURS, 10 to 15). The Game
Gear's sprites do not flip, so each frame is kept four times, by spa's flip bits: 00 as it is, 80h mirrored left to
right (a piece at x goes to -(x + 8)), 40h upside down, C0h both. Each is cut into 8x8 tiles on a grid that ends
at its lowest pixel, the empty tiles left out.

Files: player_sprites_bankN.c, the first (--first-bank, PLAYER_DATA_BANK) the player's data: player_anim, spa's
bytes from 398726 (SkidDust_Ani) to 39939E (Plr_AngledAni's end), the animation scripts, the frame tables of the
walk, run and roll and Plr_AngledAni's pointers to them, which src/anim.c reads at their spa addresses; and
player_frames[fid * 4 + flip / 40h], each frame's bank, address and tile count. The next banks are the frames: each
frame's tiles, then its pieces (two signed bytes each, from the point spa draws at); a frame never crosses a bank.
player_sprites.h: the banks, PLAYER_MOST_TILES and the declarations. Tails' (--character 1) are tails_sprites_bankN.c, laid out the
same: with his data bank (tails_sprites.h) mapped, player_frames is his.
"""
import argparse
import os
import struct
from pathlib import Path

from places import SPA_DECOMP

CARTRIDGE_BASE = 0x200000
TAILS_PLACES = (0, 3, 2, 4, 1, 5)  # his six colours' places among line 1's last ones: the acts use Sonic's red (the fifth) and yellow
                                # (the fourth) too, and with Tails they are his red and his orange, the nearest he has
PLAYER_SPR_LIST = 0x3D35F4      # Player_SprList: each fid's layer 0 and layer 1, Sonic's then Tails'
SPRITE_TILES = 0x20CB34         # SpriteTiles: the sprites' 2-bit tiles, 16 bytes each
ANIM_START, ANIM_END = 0x398726, 0x39939E   # the player's scripts and Plr_AngledAni's tables (player_anim.c)


def word(rom, address):
    return struct.unpack_from("<H", rom, address - CARTRIDGE_BASE)[0]


def signed_byte(rom, address):
    return struct.unpack_from("<b", rom, address - CARTRIDGE_BASE)[0]


def pieces_of(rom, layout):
    """A layer's pieces (tile, x, y) as CopySprites reads them: a count, then a tile word and its two signed offsets,
    or FFFFh, a count, a tile and the offsets of a column of tiles that follow each other in SpriteTiles"""
    if layout & 0xFFFF == 0:
        return []
    count, at, pieces = word(rom, layout), layout + 2, []
    while len(pieces) < count:
        tile = word(rom, at)
        if tile == 0xFFFF:
            column, tile = word(rom, at + 2) & 0xFF, word(rom, at + 4)
            x, y = signed_byte(rom, at + 6), signed_byte(rom, at + 7)
            pieces += [(tile + k, x, y + 8 * k) for k in range(column)]
            at += 8
        else:
            pieces.append((tile, signed_byte(rom, at + 2), signed_byte(rom, at + 3)))
            at += 4
    return pieces


def tile_pixels(rom, tile):
    """A 2-bit tile's rows of 8 colours (0 transparent): each row a word, its first pixel in the top 2 bits"""
    rows = [word(rom, SPRITE_TILES + 16 * tile + 2 * r) for r in range(8)]
    return [[row >> (14 - 2 * x) & 3 for x in range(8)] for row in rows]


def build_composite(rom, layer0, layer1):
    """The frame as one picture, {(x, y): colour 1 to 6} from the point spa draws at: layer 0's colours 1 to 3, then
    layer 1's as 4 to 6 over them; in a layer the earlier pieces are over the later (drawn last here)"""
    composite = {}
    for layout, base in ((layer0, 0), (layer1, 3)):
        for tile, x, y in reversed(pieces_of(rom, layout)):
            for r, row in enumerate(tile_pixels(rom, tile)):
                for c, colour in enumerate(row):
                    if colour:
                        composite[(x + c, y + r)] = base + colour
    return composite


def encode_tile(composite, left, top, palette_map):
    """The Game Gear's tile (4 bit planes a row) of the 8x8 cell at (left, top): colour c is palette_map[c - 1]"""
    data = bytearray(32)
    for r in range(8):
        for c in range(8):
            colour = composite.get((left + c, top + r), 0)
            index = palette_map[colour - 1] if colour else 0
            for plane in range(4):
                if index >> plane & 1:
                    data[4 * r + plane] |= 0x80 >> c
    return bytes(data)


def tile_composite(composite, palette_map):
    """The picture cut into 8x8 tiles row by row, the empty cells left out: the tiles' bytes and each tile's place
    (dx, dy) from the point spa draws at. The grid ends at the lowest pixel, so that the lines under his feet keep
    their 8 sprites for what he stands on, and starts up to 7 pixels to the left, where the tiles are fewest"""
    if not composite:
        return b"", []
    right, bottom = max(x for x, _ in composite), max(y for _, y in composite)
    top = bottom + 1 - (bottom - min(y for _, y in composite) + 8) // 8 * 8
    left = min(x for x, _ in composite)
    left -= min(range(8), key=lambda d: len({((x - left + d) // 8, (y - top) // 8) for x, y in composite}))
    tiles, places = bytearray(), []
    for cell_y in range(top, bottom + 1, 8):
        for cell_x in range(left, right + 1, 8):
            if any((cell_x + c, cell_y + r) in composite for r in range(8) for c in range(8)):
                tiles += encode_tile(composite, cell_x, cell_y, palette_map)
                places.append((cell_x, cell_y))
    return bytes(tiles), places


ORIENTATIONS = (lambda c: c, lambda c: {(x, -1 - y): v for (x, y), v in c.items()},      # by flip / 40h
                lambda c: {(-1 - x, y): v for (x, y), v in c.items()},
                lambda c: {(-1 - x, -1 - y): v for (x, y), v in c.items()})
BANK_SIZE = 0x4000


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--rom", default=str(SPA_DECOMP / "rom/sonic.ngc"))
    parser.add_argument("--out", required=True)
    parser.add_argument("--first-bank", type=int, required=True)
    parser.add_argument("--map", default="10,11,12,13,14,15", help="line 1's entry of composite colours 1 to 6")
    parser.add_argument("--character", type=int, default=0, help="0 Sonic, 1 Tails (Player_SprList's second pair)")
    args = parser.parse_args()
    palette_map = [int(x) for x in args.map.split(",")]
    rom = Path(args.rom).read_bytes()
    os.makedirs(args.out, exist_ok=True)
    who = "tails" if args.character else "player"
    data_bank = args.first_bank                 # the scripts, the frame tables and player_frames
    if args.character:
        palette_map = [palette_map[k] for k in TAILS_PLACES]
    banks, entries, most = [bytearray()], [], 0
    for fid in range(0x85):
        base = PLAYER_SPR_LIST + fid * 8 + args.character * 4
        composite = build_composite(rom, CARTRIDGE_BASE | word(rom, base), CARTRIDGE_BASE | word(rom, base + 2))
        for turn in ORIENTATIONS:
            tiles, pieces = tile_composite(turn(composite), palette_map)
            most = max(most, len(pieces))
            data = tiles + bytes(v & 0xFF for piece in pieces for v in piece)
            if len(banks[-1]) + len(data) > BANK_SIZE:
                banks.append(bytearray())
            entries.append((data_bank + len(banks), len(banks[-1]), len(pieces)))
            banks[-1] += data
    for n, data in enumerate(banks):
        number = data_bank + 1 + n
        Path(args.out, f"{who}_sprites_bank{number}.c").write_text(
            f"/* tools/convert_player.py: {who}'s frames, bank {number} */\n"
            + c_array(f"{who}_sprites_{number}", data), encoding="utf-8", newline="\n")
    last = data_bank + len(banks)
    header = Path(args.out, f"{who}_sprites.h")
    if args.character:
        header.write_text(f"/* tools/convert_player.py: Tails' frames, as player_sprites.h's */\n#define TAILS_DATA_BANK {data_bank}\n"
                          f"#define TAILS_LAST_BANK {last}\n", encoding="utf-8", newline="\n")
    else:
        header.write_text(
        "/* tools/convert_player.py: the player's frames and animation data (src/anim.c, src/sprites.c) */\n"
        "#ifndef PLAYER_SPRITES_H\n#define PLAYER_SPRITES_H\n"
        f"#define PLAYER_DATA_BANK {data_bank}\n#define PLAYER_LAST_BANK {last}\n#define PLAYER_MOST_TILES {most}\n"
        f"#define PLAYER_ANIM_START 0x{ANIM_START:06X}UL\n#define PLAYER_ANIM_SIZE {ANIM_END - ANIM_START}\n"
        "/* a frame: its bank, its tiles (then its pieces) and their count */\n"
        "typedef struct { unsigned char bank; const unsigned char *tiles; unsigned char count; } PlayerFrame;\n"
        "extern const PlayerFrame player_frames[0x85 * 4];     /* fid * 4 + flip / 40h, in PLAYER_DATA_BANK */\n"
        "extern const unsigned char player_anim[PLAYER_ANIM_SIZE];     /* in PLAYER_DATA_BANK */\n"
        "#endif\n", encoding="utf-8", newline="\n")
    body = [f"/* tools/convert_player.py: the player's data, bank {data_bank}: spa's bytes {ANIM_START:06X} to "
            f"{ANIM_END:06X} (the animation scripts and the frame tables), then each frame's bank, tiles and count */",
            '#include "player_sprites.h"']
    body += [f"extern const unsigned char {who}_sprites_{data_bank + 1 + n}[];" for n in range(len(banks))]
    body.append(c_array("player_anim" if who == "player" else "tails_anim", rom[ANIM_START - CARTRIDGE_BASE:ANIM_END - CARTRIDGE_BASE]).rstrip("\n"))
    body.append(f"const PlayerFrame {who}_frames[0x85 * 4] = {{")
    body += [f"\t{{ {bank}, {who}_sprites_{bank} + {offset}, {count} }}," for bank, offset, count in entries]
    body.append("};")
    Path(args.out, f"{who}_sprites_bank{data_bank}.c").write_text("\n".join(body) + "\n", encoding="utf-8",
                                                                    newline="\n")
    print(f"{len(entries)} frames, {sum(e[2] for e in entries)} tiles, at most {most} in a frame, banks "
          f"{data_bank} (data) to {last}")


def c_array(name, data):
    lines = [", ".join(f"0x{b:02X}" for b in data[i:i + 24]) for i in range(0, len(data), 24)]
    return f"const unsigned char {name}[{len(data)}] = {{\n" + ",\n".join(lines) + "\n};\n"


if __name__ == "__main__":
    main()
