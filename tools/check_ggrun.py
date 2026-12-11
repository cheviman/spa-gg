"""Check for tools/ggrun.mjs (py tools/check_ggrun.py tools/ggrun.mjs): runs Sonic 2 GG 900 frames with Start pressed, and checks the PNG and the cycles."""
import subprocess, sys
from pathlib import Path
from PIL import Image
js, work = Path(sys.argv[1]), Path("build/check_ggrun")
work.mkdir(parents=True, exist_ok=True)
(work / "script.txt").write_text("# start twice\n400 press option\n+200 press option 6\n900 end\n")
if subprocess.run(["node", "--check", str(js)]).returncode: sys.exit(1)
rom = "D:/vs-cheviman/htmlgear/test-roms/Sonic The Hedgehog 2 (World).gg"
r = subprocess.run(["node", str(js), rom, "--frames", "2000", "--script", str(work / "script.txt"), "--png-every", "300",
                    "--png-dir", str(work), "--cycles", str(work / "cycles.txt"), "--idle", "0000",
                    "--watch", "C000", "C00F", str(work / "watch.txt")], capture_output=True, text=True, timeout=600)
print(r.stdout[-600:], r.stderr[-1500:])
if r.returncode: sys.exit(1)
pngs = sorted(work.glob("frame_*.png"))
names = [p.name for p in pngs]
if names != ["frame_000300.png", "frame_000600.png", "frame_000900.png"]: print("pngs:", names); sys.exit(1)
im = Image.open(pngs[-1]).convert("RGB")
if im.size != (160, 144) or len(set(im.get_flattened_data())) < 8: print("png", im.size, len(set(im.get_flattened_data()))); sys.exit(1)
cyc = [l.split() for l in (work / "cycles.txt").read_text().splitlines()]
if len(cyc) != 900 or any(not 59736 <= int(t) <= 62500 or not 0 <= int(b) <= int(t) for _, t, b in cyc):
    print("cycles", len(cyc), cyc[:3]); sys.exit(1)
w = (work / "watch.txt").read_text().splitlines()
if len(w) != 900 or len(w[0].split()) != 2 or len(w[0].split()[1]) != 32: print("watch", len(w), w[:2]); sys.exit(1)
print("ok")
