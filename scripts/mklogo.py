#!/usr/bin/env python3
"""Make the kernel boot logo (/logo.rle in the boot ramdisk) for amami.

The 3.4 kernel (CONFIG_FB_MSM_LOGO, drivers/video/msm/logo.c) reads /logo.rle from the ramdisk
early in boot and draws it, covering the time from the panel init (~1.5 s) to the boot animation.
Format: little-endian [count u16, rgb565 u16] runs, row-major, filling the whole screen.

  scripts/mklogo.py out.rle --png image.png        # any image, scaled to fit, centred on black
  scripts/mklogo.py out.rle --text SONY [--font F] # white wordmark on black (default)
Needs Pillow (run with python3 -I; no files from the image directory are imported).
"""
import argparse
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 720, 1280
FONTS = ["/usr/share/fonts/TTF/DejaVuSerif-Bold.ttf",
         "/usr/share/fonts/dejavu/DejaVuSerif-Bold.ttf",
         "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"]


SS = 4  # supersampling: draw at 4x, then scale down, so stroke and spacing can be fractional px


def from_text(text, font_path, size=120, spacing=14, stroke=0.0, ypos=0.46, xscale=1.0, kern=None):
    """kern: {"NY": 3.0, ...} extra px (at final scale) between those two letters."""
    img = Image.new("RGB", (W, H), "black")
    d = ImageDraw.Draw(img)
    for path in ([font_path] if font_path else FONTS):
        try:
            font = ImageFont.truetype(path, size * SS)
            break
        except OSError:
            continue
    else:
        sys.exit("no usable font; pass --font")
    kern = kern or {}
    sw = int(round(stroke * SS))
    gaps = [(spacing + kern.get(a + b, 0.0)) * SS for a, b in zip(text, text[1:])] + [0]
    widths = [d.textlength(c, font=font) for c in text]
    total = sum(widths) + sum(gaps)
    asc, desc = font.getmetrics()
    # draw on its own layer, then stretch horizontally (Sony's logotype is extended)
    pad = 4 * SS
    lw, lh = int(total + 4 * sw + 2 * pad), asc + desc + 2 * sw + 2 * pad
    layer = Image.new("L", (lw, lh), 0)
    ld = ImageDraw.Draw(layer)
    x = 2 * sw + pad
    for c, w, g in zip(text, widths, gaps):
        ld.text((x, sw + pad), c, font=font, fill=255, stroke_width=sw, stroke_fill=255)
        x += w + g
    layer = layer.resize((max(1, int(lw * xscale / SS)), max(1, lh // SS)), Image.LANCZOS).convert("RGB")
    img.paste(layer, ((W - layer.width) // 2, int(H * ypos - layer.height / 2)))
    return img


def from_png(path):
    src = Image.open(path).convert("RGB")
    src.thumbnail((W, H))
    img = Image.new("RGB", (W, H), "black")
    img.paste(src, ((W - src.width) // 2, (H - src.height) // 2))
    return img


def rle565(img):
    out, run, prev = bytearray(), 0, None
    raw = img.tobytes()  # RGB, row-major
    for i in range(0, len(raw), 3):
        r, g, b = raw[i], raw[i + 1], raw[i + 2]
        px = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
        if px == prev and run < 0xFFFF:
            run += 1
            continue
        if prev is not None:
            out += struct.pack("<HH", run, prev)
        prev, run = px, 1
    out += struct.pack("<HH", run, prev)
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("out")
    ap.add_argument("--png")
    ap.add_argument("--text", default="SONY")
    ap.add_argument("--font")
    ap.add_argument("--size", type=int, default=120, help="font size in px")
    ap.add_argument("--spacing", type=float, default=14, help="extra px between letters")
    ap.add_argument("--kern", action="append", default=[], metavar="AB=PX",
                    help="extra px between letters A and B, e.g. NY=3 (repeatable)")
    ap.add_argument("--stroke", type=float, default=0, help="outline px (fractional ok), heavier strokes")
    ap.add_argument("--xscale", type=float, default=1.0, help="horizontal stretch of the wordmark")
    ap.add_argument("--ypos", type=float, default=0.46, help="vertical centre, fraction of height")
    ap.add_argument("--preview", help="also save the rendered image as PNG")
    a = ap.parse_args()
    img = from_png(a.png) if a.png else from_text(a.text, a.font, a.size, a.spacing, a.stroke, a.ypos, a.xscale,
                                                       {k: float(v) for k, v in (x.split("=") for x in a.kern)})
    if a.preview:
        img.save(a.preview)
    data = rle565(img)
    with open(a.out, "wb") as f:
        f.write(data)
    print(f"{a.out}: {len(data)} bytes, {W}x{H}")


if __name__ == "__main__":
    main()
