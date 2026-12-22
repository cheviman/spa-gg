"""ChevimanPorts's splash for the Game Gear, 160x144, from the logo (ChevimanPorts_pixel_logo.svg, whose picture is a PNG in it).

Usage: py tools/make_splash.py LOGO.svg --out assets/chevimanports.png [--colour]

In the SEGA screen's colours, blues on white: the black around the logo is white, the black in it SEGA's blue, the letters and
the pig white with one shade, the sun and the lines light blue. --colour: the logo's own colours, 15 of them, on black.
"""
import argparse
import base64
import io
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

WIDTH, HEIGHT, WIDE = 160, 144, 156
GAP = 9                                         # the outline's gaps closed, in 4 pixels of the logo
KEYS = {"black": (0, 0, 0), "navy": (22, 34, 50), "white": (255, 255, 255), "yellow": (255, 224, 10), "orange": (255, 160, 45),
        "red": (255, 90, 80), "skin": (255, 125, 150), "hot": (255, 30, 140), "wine": (190, 0, 150), "plum": (90, 10, 95),
        "violet": (150, 20, 255), "magenta": (215, 25, 250), "cyan": (0, 240, 250)}
BLUE, WHITE = (0, 0, 238), (255, 255, 255)
SKY, SHADE = (170, 187, 255), (204, 221, 255)
SHADES = [(0, 0, 238), (68, 68, 255), (119, 119, 255), (170, 187, 255), (204, 221, 255), (255, 255, 255)]
SEGA = {"black": BLUE, "navy": BLUE, "white": WHITE, "yellow": WHITE, "orange": WHITE, "red": WHITE, "skin": WHITE, "hot": SHADE,
        "wine": SKY, "plum": (68, 68, 255), "violet": SKY, "magenta": SKY, "cyan": BLUE}


def near(colour, colours):
    return min(colours, key=lambda c: sum((a - b) ** 2 for a, b in zip(colour, c)))


def logo_of(path):
    data = re.search(r'base64,([^"]+)"', path.read_text(encoding="utf-8")).group(1)
    return Image.open(io.BytesIO(base64.b64decode(data))).convert("RGB").resize((1536, 1024), Image.BOX)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("logo", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--colour", action="store_true")
    args = parser.parse_args()
    logo = logo_of(args.logo)
    names = {rgb: name for name, rgb in KEYS.items()}
    keys = logo.quantize(palette=palette_of(KEYS.values()), dither=Image.Dither.NONE).convert("RGB")
    if not args.colour:
        table = {KEYS[name]: colour for name, colour in SEGA.items()}
        out = Image.new("RGB", keys.size)
        inside = inside_of(keys)
        pixels = []
        for i, colour in enumerate(keys.getdata()):
            if not inside[i] and colour != KEYS["cyan"]:      # the sun and the lines at its sides
                pixels.append(SKY if colour != KEYS["black"] else WHITE)
            else:
                pixels.append(table[colour])
        out.putdata(pixels)
        shades, ground = SHADES, WHITE
    else:
        out, shades, ground = keys, None, (0, 0, 0)
    box = Image.eval(logo.convert("L"), lambda v: 255 if v > 40 else 0).getbbox()
    out = out.crop(box)
    small = out.resize((WIDE, round(WIDE * out.height / out.width)), Image.BOX)
    screen = Image.new("RGB", (WIDTH, HEIGHT), ground)
    screen.paste(small, ((WIDTH - WIDE) // 2, (HEIGHT - small.height) // 2))
    if shades:
        screen.putdata([near(colour, shades) for colour in screen.getdata()])
    else:
        screen = screen.quantize(15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert("RGB")
        screen.putdata([tuple(round(v / 17) * 17 for v in colour) for colour in screen.getdata()])
    screen.save(args.out)
    print(args.out, len(screen.getcolors()), "colours")


def palette_of(colours):
    image = Image.new("P", (1, 1))
    flat = [v for colour in colours for v in colour]
    image.putpalette(flat + flat[:3] * (256 - len(flat) // 3))
    return image


def inside_of(keys):
    """by pixel: in the cyan outline (the pig and the name), its gaps closed, and not reached from the picture's border"""
    mask = Image.new("L", keys.size)
    mask.putdata([255 if colour in (KEYS["cyan"], KEYS["white"]) else 0 for colour in keys.getdata()])
    closed = mask.resize((384, 256), Image.BOX).point(lambda v: 255 if v > 60 else 0).filter(ImageFilter.MaxFilter(GAP))
    for corner in ((0, 0), (383, 0), (0, 255), (383, 255)):
        ImageDraw.floodfill(closed, corner, 128)
    reached = closed.point(lambda v: 255 if v == 128 else 0).filter(ImageFilter.MaxFilter(GAP - 2))
    return [not v for v in reached.resize(keys.size, Image.NEAREST).getdata()]


if __name__ == "__main__":
    main()
