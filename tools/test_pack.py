"""Checks tools/pack.py (py tools/test_pack.py [path of pack.py]): packs Neo South Island 1 and rebuilds its files."""
import re, subprocess, sys, json, shutil
from pathlib import Path
pack = sys.argv[1] if len(sys.argv) > 1 else "tools/pack.py"
act = Path("build/levels/neo_south_island_act1")
out = Path("build/test_pack")
shutil.rmtree(out, ignore_errors=True)
r = subprocess.run([sys.executable, pack, str(act), "--out", str(out), "--first-bank", "2"], capture_output=True, text=True)
print(r.stdout[-400:], r.stderr[-1500:])
if r.returncode: sys.exit(1)
header = (out / "level_data.h").read_text()
d = {k: int(v, 0) for k, v in re.findall(r"#define (LEVEL_\w+) +(\w+)", header)}
info = json.loads((act / "info.json").read_text())
need = ["LEVEL_WIDTH", "LEVEL_HEIGHT", "LEVEL_TILES", "LEVEL_BLOCKS", "LEVEL_TILES_BANK", "LEVEL_BLOCKS_BANK", "LEVEL_MAP_BANK", "LEVEL_MAP_ROWS_PER_BANK"]
assert all(k in d for k in need), d
assert d["LEVEL_WIDTH"] == info["blocks wide"] and d["LEVEL_HEIGHT"] == info["size"][1] // 32
tiles = d["LEVEL_TILES"] + 3 * d["LEVEL_RING_TILES"]             # the rings' other frames, after them
assert tiles == info["tiles"] and d["LEVEL_BLOCKS"] == info["blocks"]
banks = {}
for f in out.glob("bank*.c"):
    n = int(re.fullmatch(r"bank(\d+)", f.stem).group(1))
    text = f.read_text()
    arrays = re.findall(r"const unsigned char \w+\[\d*\] *= *\{([^}]*)\}", text)
    if len(arrays) != 1:                        # the rings' lists
        continue
    banks[n] = bytes(int(x, 0) for x in arrays[0].replace("\n", " ").split(",") if x.strip())
    assert len(banks[n]) <= 16384
assert min(banks) == 2 and 255 not in banks
def records(first, count, size, per):
    return b"".join(banks[first + i // per][(i % per) * size:(i % per) * size + size] for i in range(count))
assert records(d["LEVEL_TILES_BANK"], tiles, 32, 512) == (act / "tiles.bin").read_bytes()
assert records(d["LEVEL_BLOCKS_BANK"], d["LEVEL_BLOCKS"], 32, 512) == (act / "blocks.bin").read_bytes()
row = d["LEVEL_WIDTH"] * 2
assert records(d["LEVEL_MAP_BANK"], d["LEVEL_HEIGHT"], row, d["LEVEL_MAP_ROWS_PER_BANK"]) == (act / "map.bin").read_bytes()
assert d["LEVEL_MAP_ROWS_PER_BANK"] == 16384 // row
pal = (out / "level_palette.c").read_text()
vals = re.findall(r"level_palette\[64\] *= *\{([^}]*)\}", pal)
assert vals and bytes(int(x, 0) for x in vals[0].split(",") if x.strip()) == (act / "palette.bin").read_bytes()
assert "extern const unsigned char level_palette[64];" in header
print("ok")
