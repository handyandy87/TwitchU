"""Checks the TwitchU app's committed pictures: the sizes the app takes, the glitch and wordmark in white
on #6441A5 (Menu icon, boot screens) or with a purple outline (screensaver), and the blue U in its
own #0096C8 with no tint.

    python3 branding-test.py

Needs Pillow, like make_branding.py, and nothing else.
"""
import os
import sys
from collections import Counter

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
BRANDING = os.path.join(HERE, "..")

PURPLE = (0x64, 0x41, 0xA5)
BLUE = (0x00, 0x96, 0xC8)
WHITE = (255, 255, 255)
SLACK = 4  # levels per channel

SIZES = {
    "icon.png": (128, 128),
    "boot-tv.png": (1280, 720),
    "boot-tv-1080.png": (1920, 1080),
    "boot-drc.png": (854, 480),
}
SCREENSAVER_WIDTH = 640

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL " + what)


def pixels(im):
    raw = im.tobytes()
    return zip(raw[0::4], raw[1::4], raw[2::4], raw[3::4])


def near(px, color):
    return all(abs(px[i] - color[i]) <= SLACK for i in range(3))


def count(im, color):
    # Only opaque pixels count, so a half-transparent edge can't be mistaken for a color.
    return sum(1 for px in pixels(im) if px[3] == 255 and near(px, color))


def main():
    for name, size in SIZES.items():
        im = Image.open(os.path.join(BRANDING, name)).convert("RGBA")
        check(im.size == size, "%s is %dx%d, wanted %dx%d" % (name, im.width, im.height, size[0], size[1]))
        top = Counter(px[:3] for px in pixels(im)).most_common(1)[0][0]
        check(top == PURPLE, "%s: the background is %s, wanted %s" % (name, top, PURPLE))
        check(count(im, WHITE) > im.width * im.height // 200, "%s: hardly any white pixels" % name)
        check(count(im, BLUE) > im.width * im.height // 1000, "%s: hardly any #0096C8 pixels" % name)
        for x, y in ((0, 0), (im.width - 1, 0), (0, im.height - 1), (im.width - 1, im.height - 1)):
            check(near(im.getpixel((x, y)), PURPLE), "%s: the corner (%d, %d) isn't the purple" % (name, x, y))

    # The 128 px icon's U sits at the bottom right of the glitch: the left arm's middle.
    icon = Image.open(os.path.join(BRANDING, "icon.png")).convert("RGB")
    check(near(icon.getpixel((88, 102)), BLUE), "icon.png: (88, 102) inside the U is %s" % (icon.getpixel((88, 102)),))

    ss = Image.open(os.path.join(BRANDING, "screensaver.png")).convert("RGBA")
    check(ss.width == SCREENSAVER_WIDTH, "screensaver.png is %d wide, wanted %d" % (ss.width, SCREENSAVER_WIDTH))
    check(ss.getpixel((ss.width - 1, ss.height - 1))[3] == 0, "screensaver.png: the bottom right corner isn't transparent")
    check(count(ss, WHITE) > 1000, "screensaver.png: hardly any white letter pixels")
    check(count(ss, PURPLE) > 1000, "screensaver.png: hardly any purple outline pixels")
    check(count(ss, BLUE) > 500, "screensaver.png: hardly any #0096C8 pixels")

    print("branding-test: %s" % ("FAILED" if failures else "passed"))
    return 1 if failures else 0


sys.exit(main())
