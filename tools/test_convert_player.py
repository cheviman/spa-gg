"""Checks tools/convert_player.py: every frame of the player, in its four flips, decoded from the C it writes (the
banks' bytes, player_frames' bank, offset and count, the pieces after the tiles) is the picture drawn here from the
Pocket's ROM by spa's rules (CopySprites: a flipped piece at -(x + 8), layer 1 over layer 0).

Usage: py tools/test_convert_player.py   (exit 0 when all 532 are the same)"""
import re, struct, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
ROM = Path("D:/vs-cheviman/spa-decomp/rom/sonic.ngc").read_bytes()
MAP = [10, 11, 12, 13, 14, 15]
w = lambda a: struct.unpack_from("<H", ROM, a - 0x200000)[0]


def pieces(s):
    if s & 0xFFFF == 0:
        return []
    n, p, out = w(s), s + 2, []
    while len(out) < n:
        t = w(p)
        if t == 0xFFFF:
            c, t = w(p + 2), w(p + 4)
            x, y = struct.unpack_from("<bb", ROM, p + 6 - 0x200000)
            out += [(t + k, x, y + 8 * k) for k in range(c & 0xFF)]
            p += 8
        else:
            x, y = struct.unpack_from("<bb", ROM, p + 2 - 0x200000)
            out.append((t, x, y))
            p += 4
    return out


def picture(fid, flip):
    """spa's own way: each piece drawn at its flipped place, its pixels flipped in it; later pieces under earlier"""
    img = {}
    for layer, base in ((0, 0), (2, 3)):
        for t, x, y in reversed(pieces(0x200000 | w(0x3D35F4 + fid * 8 + layer))):
            px0 = -(x + 8) if flip & 0x80 else x
            py0 = -(y + 8) if flip & 0x40 else y
            for r in range(8):
                v = w(0x20CB34 + 16 * t + 2 * r)
                for c in range(8):
                    colour = (v >> (14 - 2 * c)) & 3
                    if colour:
                        img[(px0 + (7 - c if flip & 0x80 else c), py0 + (7 - r if flip & 0x40 else r))] = MAP[base + colour - 1]
    return img


out = Path(tempfile.mkdtemp())
subprocess.run([sys.executable, HERE / "tools" / "convert_player.py", "--out", out, "--first-bank", "40"], check=True)
banks = {int(m.group(1)): bytes(int(v, 16) for v in re.findall(r"0x([0-9A-F]{2})", m.group(2)))
         for f in out.glob("player_sprites_bank*.c")
         for m in [re.search(r"player_sprites_(\d+)\[\d+\] = \{(.*?)\};", f.read_text(), re.S)] if m}
entries = re.findall(r"\{ (\d+), player_sprites_\d+ \+ (\d+), (\d+) \}", (out / "player_sprites_bank40.c").read_text())
assert len(entries) == 0x85 * 4
bad = 0
for i, (bank, offset, count) in enumerate(entries):
    data, offset, count = banks[int(bank)], int(offset), int(count)
    assert offset + 34 * count <= 0x4000
    got = {}
    for k in range(count):
        tile = data[offset + 32 * k:offset + 32 * k + 32]
        dx, dy = struct.unpack_from("<bb", data, offset + 32 * count + 2 * k)
        for r in range(8):
            for c in range(8):
                v = sum(((tile[4 * r + b] >> (7 - c)) & 1) << b for b in range(4))
                if v:
                    got[(dx + c, dy + r)] = v
    if got != picture(i // 4, (i % 4) * 0x40):
        bad += 1
        print("differs: fid", hex(i // 4), "flip", hex((i % 4) * 0x40))
print(f"{len(entries)} frames checked, {bad} differ")
sys.exit(1 if bad else 0)
