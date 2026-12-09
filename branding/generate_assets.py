#!/usr/bin/env python3
"""Generate Termorola's character branding from the pixel-art sprite.

Source: branding/termorola_character.png (32x56 RGBA, transparent). It is never edited; every
output scales it with nearest neighbour by an integer factor, and the "Termorola" wordmark is drawn
on the same pixel grid (a 5x7 pixel font defined below), so nothing is ever smoothed.

Outputs (always):
  branding/assets/character-8x.png          256x448 transparent sprite
  branding/assets/icon-512.png              512x512, the 8x sprite centred on black
  branding/assets/banner.png                sprite on the left, wordmark on the right (README)
  branding/assets/bootanimation-preview.gif part0 once, then part1 twice, at half size
With --tree <lineage-22.2 source tree> also:
  device/sony/rhine-common/bootanimation/bootanimation.zip                 720x1280, 24 fps: the
      current intro (scripts/mkbootanim.py), then the character jumps out of "termorola"
  device/sony/rhine-common/overlay-termorola-art/.../drawable-nodpi/termorola_welcome.png
  device/sony/rhine-common/overlay-termorola-art/.../drawable-night-nodpi/termorola_welcome.png

Usage: branding/generate_assets.py [--tree src/lineage-22.2]
"""
import argparse, io, math, os, zipfile
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SPRITE = os.path.join(HERE, "termorola_character.png")

BLACK = (0, 0, 0, 255)
LIGHT = (238, 240, 243, 255)   # brand light (#eef0f3)
DARK = (32, 33, 36, 255)       # wordmark on light backgrounds
TEAL = (47, 197, 180, 255)     # brand accent (#2fc5b4)
DIM = (40, 52, 54, 255)        # loading indicator, inactive cells

# 5x7 pixel font, just the letters of the name ('#' = pixel). Lowercase use a 5-pixel x-height.
GLYPHS = {
    "T": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."],
    "e": [".....", ".....", ".###.", "#...#", "#####", "#....", ".###."],
    "r": [".....", ".....", "#.##.", "##..#", "#....", "#....", "#...."],
    "m": [".....", ".....", "##.#.", "#.#.#", "#.#.#", "#.#.#", "#.#.#"],
    "o": [".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###."],
    "l": [".##..", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."],
    "a": [".....", ".....", ".###.", "....#", ".####", "#...#", ".####"],
}
NAME = "Termorola"


def sprite():
    im = Image.open(SPRITE).convert("RGBA")
    assert im.size == (32, 56), im.size
    return im


def scale(im, k):
    """Integer nearest-neighbour scaling: the only way anything is resized here."""
    assert isinstance(k, int) and k >= 1
    return im.resize((im.width * k, im.height * k), Image.NEAREST)


def wordmark(color, k=1):
    """The name on the pixel grid, 1 pixel between letters, then scaled by k."""
    w = len(NAME) * 6 - 1
    im = Image.new("RGBA", (w, 7), (0, 0, 0, 0))
    for i, ch in enumerate(NAME):
        for y, row in enumerate(GLYPHS[ch]):
            for x, c in enumerate(row):
                if c == "#":
                    im.putpixel((i * 6 + x, y), color)
    return scale(im, k)


def to_png(im):
    """PNG data, 8-bit palette when that is lossless (<= 256 colours), else plain RGB."""
    rgb = im.convert("RGB")
    colors = rgb.getcolors(256)
    if colors is None:
        buf = io.BytesIO()
        rgb.save(buf, "PNG", optimize=True)
        return buf.getvalue()
    pal = [c for _, c in colors]
    index = {c: i for i, c in enumerate(pal)}
    p = Image.new("P", rgb.size)
    p.putpalette([v for c in pal for v in c])
    p.putdata([index[c] for c in rgb.getdata()])
    buf = io.BytesIO()
    p.save(buf, "PNG", optimize=True)
    return buf.getvalue()


# --- boot animation ----------------------------------------------------------------------------
# The current Termorola intro (scripts/mkbootanim.py: the mark draws in, "termorola" fades in, the
# cursor dot appears) plays unchanged in the upper half; then the character climbs out of the word,
# jumps, and lands below it. The loop keeps the breathing cursor dot, the character idles, and a row
# of pixel cells runs underneath.
W, H, FPS = 720, 1280, 24
MARK_X, MARK_Y = (W - 480) // 2, 230    # where mkbootanim's 480x480 frame sits on the screen
WORD_MID = MARK_Y + 108 + 150 + 34 + 16  # vertical middle of "termorola" (mkbootanim geometry)
K = 4                                   # character scale: 128x224 (in proportion to the mark)
SX = (W - 32 * K) // 2
LAND_Y = 650                            # character top once landed (feet at 874)
CELLS, CELL, GAP = 5, 12, 12            # loading cells: 3x3 sprite pixels each
CELLS_Y = LAND_Y + 56 * K + 48


def _mkbootanim():
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "mkbootanim", os.path.join(os.path.dirname(HERE), "scripts", "mkbootanim.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def frame(mark, spr=None, y=None, clip=None, lit=None):
    """mark: mkbootanim frame (480x480 RGB); the character's top at y, only the rows above the
    clip line drawn (coming out of the word); lit: index of the lit loading cell."""
    f = Image.new("RGBA", (W, H), BLACK)
    f.paste(mark, (MARK_X, MARK_Y))
    if spr is not None:
        s = spr
        if clip is not None:
            if clip <= y:
                s = None
            elif clip < y + spr.height:
                s = spr.crop((0, 0, spr.width, clip - y))
        if s is not None:
            f.alpha_composite(s, (SX, y))
    if lit is not None:
        total = CELLS * CELL + (CELLS - 1) * GAP
        x0 = (W - total) // 2
        for i in range(CELLS):
            x = x0 + i * (CELL + GAP)
            f.paste(TEAL if i == lit else DIM, (x, CELLS_Y, x + CELL, CELLS_Y + CELL))
    return f


def bootanimation_frames():
    mb = _mkbootanim()
    spr = scale(sprite(), K)
    # 1. the existing intro, retimed from 30 to 24 fps (54 frames -> 43)
    n = 43
    intro = []
    for j in range(n):
        i = j * 54 / n
        intro.append(mb.boot_frame(mb.ease(i / 24), mb.ease((i - 12) / 16), mb.ease((i - 22) / 10),
                                   mb.ease((i - 30) / 18), mb.ease((i - 36) / 12)))
    done = mb.boot_frame(1, 1, 1, 1, 1)
    part0 = [frame(m) for m in intro]
    # 2. out of the word: start hidden (top at the word's middle), rise clipped at that line until
    #    clear, peak, then fall in front of the word and land below it. Positions snap to the
    #    sprite's pixel grid so it moves in whole sprite pixels.
    start, peak = WORD_MID, WORD_MID - spr.height - 24
    snap = lambda v: int(round(v / K)) * K
    rise, fall = 9, 10
    for t in range(1, rise + 1):                        # ease out on the way up
        y = snap(start + (peak - start) * (1 - (1 - t / rise) ** 2))
        part0.append(frame(done, spr, y, clip=WORD_MID if y + spr.height > WORD_MID else None))
    part0 += [frame(done, spr, snap(peak))] * 2         # hang
    for t in range(1, fall + 1):                        # ease in on the way down
        part0.append(frame(done, spr, snap(peak + (LAND_Y - peak) * (t / fall) ** 2)))
    part0 += [frame(done, spr, LAND_Y + K)] * 2 + [frame(done, spr, LAND_Y)] * 6  # 1-pixel bounce
    # 3. loop (48 frames = 2 s): breathing dot, idle bob every half second, a cell runs along
    part1 = []
    for i in range(48):
        mark = mb.boot_frame(1, 1, 1, 1, 0.675 + 0.325 * math.cos(2 * math.pi * i / 48))
        bob = -K if (i // 12) % 2 else 0
        part1.append(frame(mark, spr, LAND_Y + bob, lit=(i // 4) % (CELLS + 1)))
    # lit == CELLS lights nothing: a short pause before the run starts again
    return part0, part1


def write_bootanimation(path, part0, part1):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    desc = f"{W} {H} {FPS}\nc 1 0 part0\np 0 0 part1\n"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as z:   # stored: bootanimation mmaps it
        def put(name, data):            # fixed dates: the same frames give the same zip
            z.writestr(zipfile.ZipInfo(name, date_time=(2009, 1, 1, 0, 0, 0)), data)
        put("desc.txt", desc)
        for name, frames in (("part0", part0), ("part1", part1)):
            for i, f in enumerate(frames):
                put(f"{name}/{i:05d}.png", to_png(f))
    print(f"{path}: {os.path.getsize(path) // 1024} KiB, {len(part0)}+{len(part1)} frames")


def write_preview(path, part0, part1):
    frames = [f.convert("RGB").resize((W // 2, H // 2), Image.NEAREST)
              for f in part0 + part1 + part1]
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=1000 // FPS, loop=0)
    print(f"{path}: {len(frames)} frames")


# --- logo assets ---------------------------------------------------------------------------------
def write_logo_assets(out):
    os.makedirs(out, exist_ok=True)
    s8 = scale(sprite(), 8)
    s8.save(os.path.join(out, "character-8x.png"))
    icon = Image.new("RGBA", (512, 512), BLACK)
    icon.alpha_composite(s8, ((512 - s8.width) // 2, (512 - s8.height) // 2))
    icon.save(os.path.join(out, "icon-512.png"))
    # banner: 4x sprite, 6x wordmark, on black so it reads on light and dark READMEs
    s4, wm = scale(sprite(), 4), wordmark(LIGHT, 6)
    pad, gap = 32, 48
    banner = Image.new("RGBA", (pad + s4.width + gap + wm.width + pad, s4.height + 2 * pad), BLACK)
    banner.alpha_composite(s4, (pad, pad))
    banner.alpha_composite(wm, (pad + s4.width + gap, pad + (s4.height - wm.height) // 2))
    banner.save(os.path.join(out, "banner.png"))
    print(f"{out}: character-8x.png, icon-512.png, banner.png")


# --- setup wizard welcome art ----------------------------------------------------------------------
# The welcome screen's ImageView (match_parent, adjustViewBounds, centerCrop) measures 656x328 px on
# amami (uiautomator bounds [32,90][688,418]), and centerCrop scales the image to the view's width:
# a 656 px wide image is shown 1:1, so the 5x pixels stay uniform. 5x sprite (160x280) and 5x
# wordmark side by side, transparent background; the wordmark colour follows the theme (dark text
# in light mode, light text in dark mode). The finish screen shows the same drawable with fitCenter
# in a padded view (552 px wide), so it is scaled there.
WELCOME_W, WELCOME_H, WELCOME_K = 656, 328, 5


def welcome_art(text_color):
    s, wm = scale(sprite(), WELCOME_K), wordmark(text_color, WELCOME_K)
    gap = 8 * WELCOME_K
    x0 = (WELCOME_W - (s.width + gap + wm.width)) // 2
    y0 = (WELCOME_H - s.height) // 2
    im = Image.new("RGBA", (WELCOME_W, WELCOME_H), (0, 0, 0, 0))
    im.alpha_composite(s, (x0, y0))
    im.alpha_composite(wm, (x0 + s.width + gap, y0 + (s.height - wm.height) // 2))
    return im


def write_welcome(res):
    for d, color in (("drawable-nodpi", DARK), ("drawable-night-nodpi", LIGHT)):
        os.makedirs(os.path.join(res, d), exist_ok=True)
        welcome_art(color).save(os.path.join(res, d, "termorola_welcome.png"), optimize=True)
    print(f"{res}: termorola_welcome.png (light and night)")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tree", help="LineageOS 22.2 source tree: also write the device-tree assets")
    args = ap.parse_args()
    out = os.path.join(HERE, "assets")
    write_logo_assets(out)
    part0, part1 = bootanimation_frames()
    write_preview(os.path.join(out, "bootanimation-preview.gif"), part0, part1)
    if args.tree:
        rc = os.path.join(args.tree, "device/sony/rhine-common")
        write_bootanimation(os.path.join(rc, "bootanimation/bootanimation.zip"), part0, part1)
        write_welcome(os.path.join(rc, "overlay-termorola-art/packages/apps/SetupWizard/res"))


if __name__ == "__main__":
    main()
