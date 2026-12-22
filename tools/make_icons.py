"""The generator's pictures, from assets/chevimanports.png: the window's (assets/generator.png, twice its size, and generator_icon.png) and the
program's icon (generator/icon). Usage: py -3.10 tools/make_icons.py"""
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parents[1]
logo = Image.open(HERE / "assets" / "chevimanports.png").convert("RGB")
box = Image.eval(logo.convert("L"), lambda v: 255 - v).getbbox()
logo = logo.crop((0, max(0, box[1] - 6), 160, min(144, box[3] + 4)))
logo.resize((logo.width * 3, logo.height * 3), Image.NEAREST).quantize(16).save(HERE / "assets" / "generator.png")
side = max(logo.size)
square = Image.new("RGB", (side, side), (255, 255, 255))
square.paste(logo, ((side - logo.width) // 2, (side - logo.height) // 2))
square.resize((128, 128), Image.LANCZOS).save(HERE / "assets" / "generator_icon.png")
(HERE / "generator" / "icon").mkdir(exist_ok=True)
large = square.resize((1024, 1024), Image.NEAREST)
large.save(HERE / "generator" / "icon" / "icon.ico", sizes=[(n, n) for n in (16, 32, 48, 64, 128, 256)])
large.save(HERE / "generator" / "icon" / "icon.icns")
