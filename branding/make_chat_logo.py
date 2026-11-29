"""Build chat-logo.png, the mark the GamePad's chat screen draws where the stream's video isn't.

The slot is 192x108 and the logo sits in it with 8 px around, so the art is 92 px high: the glitch
icon with its U, 81x92 (960x1094 scaled by 92/1094), drawn 1:1 in the slot. Everything else the
screen draws it in is smaller, so it only ever scales down.

  make_chat_logo.py [out.png]          the SVG's own colors: purple mark with its insides cut out,
                                       so the screen's background shows through, and the #0096C8 U
  make_chat_logo.py --tile [out.png]   icon.png's art: white mark and blue U on a purple tile with
                                       rounded corners, 92x92

Needs Pillow. The default output is chat-logo.png next to this file, which the app ships.
"""
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "source", "TwitchU_icon_2012-960.png")
ICON = os.path.join(HERE, "icon.png")

HEIGHT = 92
TILE_RADIUS = 12


def scaled(image, size):
    # Resize with the color weighted by alpha, so the cut-out edges don't pick up a dark fringe.
    return image.convert("RGBa").resize(size, Image.LANCZOS).convert("RGBA")


def mark():
    art = Image.open(SRC).convert("RGBA")
    width = round(art.width * HEIGHT / art.height)
    return scaled(art, (width, HEIGHT))


def tile():
    art = scaled(Image.open(ICON), (HEIGHT, HEIGHT))
    mask = Image.new("L", (HEIGHT * 4, HEIGHT * 4), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, HEIGHT * 4 - 1, HEIGHT * 4 - 1), TILE_RADIUS * 4, fill=255)
    art.putalpha(mask.resize((HEIGHT, HEIGHT), Image.LANCZOS))
    return art


def main(argv):
    args = [a for a in argv if a != "--tile"]
    out = args[0] if args else os.path.join(HERE, "chat-logo.png")
    image = tile() if "--tile" in argv else mark()
    image.save(out, optimize=True)
    print("%s: %dx%d" % (out, image.width, image.height))


if __name__ == "__main__":
    main(sys.argv[1:])
