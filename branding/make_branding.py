"""Build the TwitchU app's menu icon and boot images from the files in source/.

  - icon.png: the Twitch glitch icon in white on Twitch purple at 128x128, the size the Wii U
    Menu takes.
  - boot-tv.png and boot-drc.png: the Twitch wordmark in white on the same purple, at the fixed
    1280x720 and 854x480 a title's meta carries. The console scales the TV one up for a 1080p
    picture.
  - boot-tv-1080.png: the same TV screen at 1920x1080, for a full-resolution draw.
  - screensaver.png: the wordmark with white letters and a purple outline at 640 px wide, transparent
    around it, for the idle screensaver to draw on black.

Both marks are the pre-2019 ones with a blue Wii U "U" (#0096C8) at the bottom right of the glitch and
to the right of the wordmark. render_source.mjs renders each SVG at 960 and 1920 px wide, whole and
as two layers on the same canvas: -purple (the mark without the U) and -blue (the U alone). The
purple mark turns white with its insides cut out, so the app's purple shows through them, and the
U goes on top in its own color. Sizes and margins count the U as part of the mark. The glitch
and wordmark SVGs are public domain as logos but are Twitch trademarks.
"""
import os

from PIL import Image, ImageChops, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "source")

PURPLE = (0x64, 0x41, 0xA5)  # both SVGs' own fill
BLUE = (0x00, 0x96, 0xC8)  # the U's own fill, kept as it is
WHITE = (255, 255, 255)

ICON_SIZE = 128
ICON_GLYPH = 92  # the glyph's height in the tile, about the share a Home Menu icon gives its mark

WORDMARK_SHARE = 0.64  # the wordmark's width as a share of the frame's

SCREENSAVER_WIDTH = 640

BOOT = {
    "boot-tv.png": (1280, 720),
    "boot-tv-1080.png": (1920, 1080),
    "boot-drc.png": (854, 480),
}


def load(base):
    # The two layers share one canvas. The crop is the box around both, so the U's place against
    # the mark is the SVG's own.
    purple = Image.open(os.path.join(SRC, base + "-purple.png")).convert("RGBA")
    blue = Image.open(os.path.join(SRC, base + "-blue.png")).convert("RGBA")
    box = ImageChops.lighter(purple.getchannel("A"), blue.getchannel("A")).getbbox()
    return purple.crop(box), blue.crop(box)


def solid(layer, color):
    out = Image.new("RGBA", layer.size, color + (255,))
    out.putalpha(layer.getchannel("A"))
    return out


def white_mark(base):
    purple, blue = load(base)
    mark = solid(purple, WHITE)
    mark.alpha_composite(solid(blue, BLUE))
    return mark


def flatten(mark, frame, size):
    # Laid out at the render's own scale and flattened before the one resize, so no transparent
    # edge gets resampled. The render has to be at least as big as the mark ends up, or it blurs.
    tile = Image.new("RGBA", frame, PURPLE + (255,))
    tile.alpha_composite(mark, ((frame[0] - mark.width) // 2, (frame[1] - mark.height) // 2))
    return tile.convert("RGB").resize(size, Image.LANCZOS)


def icon():
    glyph = white_mark("TwitchU_icon_2012-960")
    side = round(glyph.height * ICON_SIZE / ICON_GLYPH)
    return flatten(glyph, (side, side), (ICON_SIZE, ICON_SIZE))


def boot(size):
    wordmark = white_mark("TwitchU_logo_wordmark_only-1920")
    w, h = size
    frame_w = round(wordmark.width / WORDMARK_SHARE)
    if frame_w < w:
        raise SystemExit(f"the wordmark render is too small for {w}x{h}")
    return flatten(wordmark, (frame_w, round(frame_w * h / w)), size)


def screensaver():
    # The source's letters are holes in the purple. Whatever transparent area doesn't connect to the
    # frame's edge is a letter and gets white; the rest stays transparent. The fill runs on the
    # purple layer alone, then the U goes on top.
    mark, blue = load("TwitchU_logo_wordmark_only-1920")
    open_area = mark.getchannel("A").point(lambda a: 255 if a < 255 else 0)
    w, h = mark.size
    for x in range(w):
        for y in (0, h - 1):
            if open_area.getpixel((x, y)) == 255:
                ImageDraw.floodfill(open_area, (x, y), 128)
    for y in range(h):
        for x in (0, w - 1):
            if open_area.getpixel((x, y)) == 255:
                ImageDraw.floodfill(open_area, (x, y), 128)
    letters = open_area.point(lambda v: 255 if v == 255 else 0)
    white = Image.new("RGBA", mark.size, WHITE + (255,))
    white.putalpha(letters)
    white.alpha_composite(mark)
    white.alpha_composite(solid(blue, BLUE))
    # Fully transparent pixels take the purple, so the resize doesn't pull black into the edge.
    outside = open_area.point(lambda v: 255 if v == 128 else 0)
    keep = ImageChops.lighter(outside.point(lambda v: 0 if v else 255), blue.getchannel("A"))
    base = Image.new("RGBA", mark.size, PURPLE + (0,))
    base.paste(white, mask=keep.point(lambda v: 255 if v else 0))
    height = round(h * SCREENSAVER_WIDTH / w)
    return base.resize((SCREENSAVER_WIDTH, height), Image.LANCZOS)


def main():
    icon().save(os.path.join(HERE, "icon.png"))
    for name, size in BOOT.items():
        boot(size).save(os.path.join(HERE, name))
    screensaver().save(os.path.join(HERE, "screensaver.png"))


if __name__ == "__main__":
    main()
