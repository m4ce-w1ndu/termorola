#!/usr/bin/env python3
"""Render Termorola's boot animation and recovery graphics (logo A: a lowercase t in a rounded
square with a cursor dot; Sora for the name; teal accent).

Boot animation (480x480 frames that bootanimation centers on the black screen):
  part0, once: the square draws in, then the t, then the name and the cursor dot fade in.
  part1, looping until Android has started: the cursor dot breathes.
Recovery (overlay for device/sony/amami/recovery/res/images):
  logo_image(.png, _switch.png), fastbootd.png: the mark over a spaced label, 512x320.
  loop00000-00029.png: installing animation, a light runs around the square, 400x400.

Everything is drawn at 4x and downsampled.
Usage: scripts/mkbootanim.py [--bootanimation out.zip] [--preview out.gif] [--recovery-res DIR]
"""
import argparse, io, math, os, zipfile
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = os.path.join(ROOT, "branding/fonts/Sora-Variable.ttf")
SS = 4
BG, FG, ACCENT, ACCENT_LIGHT = (0, 0, 0), (238, 240, 243), (47, 197, 180), (141, 227, 217)


def rounded_rect_path(x, y, w, h, r, n=24):
    pts = [(x + r, y)]
    for cx, cy, a0 in [(x + w - r, y + r, -90), (x + w - r, y + h - r, 0),
                       (x + r, y + h - r, 90), (x + r, y + r, 180)]:
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    pts.append((x + r, y))
    return pts


def cubic(p0, p1, p2, p3, n=24):
    return [tuple((1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d
                  for a, b, c, d in zip(p0, p1, p2, p3)) for t in (i / n for i in range(n + 1))]


# The mark in a 100-unit box (same geometry as the concept SVG).
SQUARE = rounded_rect_path(8, 8, 84, 84, 24)
STEM = [(38, 30), (38, 64)] + cubic((38, 64), (38, 70), (42, 73), (48, 73))[1:] + [(58, 73)]
BAR = [(28, 44), (60, 44)]
DOT = (70, 68, 5)


def ease(t):
    t = max(0.0, min(1.0, t))
    return 1 - (1 - t) ** 3


def mix(c, a):
    return tuple(round(BG[i] + (c[i] - BG[i]) * a) for i in range(3))


def font(size, weight):
    f = ImageFont.truetype(FONT, size * SS)
    f.set_variation_by_axes([weight])
    return f


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new("RGB", (w * SS, h * SS), BG)
        self.d = ImageDraw.Draw(self.im)

    def place(self, x, y, size):
        """Put the 100-unit mark box at (x, y) with the given size in px."""
        self.mx, self.my, self.ms = x, y, size

    def u(self, p):
        s = self.ms / 100
        return ((self.mx + p[0] * s) * SS, (self.my + p[1] * s) * SS)

    def stroke(self, pts, width, color, start=0.0, end=1.0):
        """Stroke the [start, end] fraction of a polyline with round caps: brush dabs every pixel."""
        if end <= start:
            return
        px = [self.u(p) for p in pts]
        seg = [math.dist(a, b) for a, b in zip(px, px[1:])]
        total = sum(seg); a_len, b_len = total * start, total * min(end, 1)
        r = width * self.ms / 100 * SS / 2
        pos = 0.0
        for (a, b), L in zip(zip(px, px[1:]), seg):
            if pos + L >= a_len and pos <= b_len and L:
                n = max(1, int(L))
                for i in range(n + 1):
                    s = pos + L * i / n
                    if a_len <= s <= b_len:
                        x, y = a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n
                        self.d.ellipse([x - r, y - r, x + r, y + r], fill=color)
            pos += L

    def dot(self, color):
        x, y = self.u(DOT[:2]); r = DOT[2] * self.ms / 100 * SS
        self.d.ellipse([x - r, y - r, x + r, y + r], fill=color)

    def text(self, s, y, f, color, tracking=0.0):
        """Centered text at y (top, px); tracking in em adds letter-spacing."""
        if not tracking:
            l, t, rr, _ = self.d.textbbox((0, 0), s, font=f)
            self.d.text(((self.w * SS - (rr - l)) / 2 - l, y * SS - t), s, font=f, fill=color)
            return
        gap = tracking * f.size
        widths = [self.d.textlength(ch, font=f) for ch in s]
        x = (self.w * SS - (sum(widths) + gap * (len(s) - 1))) / 2
        t = self.d.textbbox((0, 0), s, font=f)[1]
        for ch, cw in zip(s, widths):
            self.d.text((x, y * SS - t), ch, font=f, fill=color); x += cw + gap

    def out(self):
        return self.im.resize((self.w, self.h), Image.LANCZOS)


# ---- boot animation -------------------------------------------------------------------------
BW = BH = 480
FPS = 30
WORD = font(44, 500)


def boot_frame(square, stem, bar, word, dot):
    c = Canvas(BW, BH); c.place((BW - 150) / 2, 108, 150)
    c.stroke(SQUARE, 6, ACCENT, end=square)
    c.stroke(STEM, 8, FG, end=stem)
    c.stroke(BAR, 8, FG, end=bar)
    if dot > 0:
        c.dot(mix(ACCENT, dot))
    if word > 0:
        c.text("termorola", 108 + 150 + 34 + (1 - word) * 10, WORD, mix(FG, word))
    return c.out()


def boot_parts():
    intro = [boot_frame(ease(i / 24), ease((i - 12) / 16), ease((i - 22) / 10),
                        ease((i - 30) / 18), ease((i - 36) / 12)) for i in range(54)]
    loop = [boot_frame(1, 1, 1, 1, 0.675 + 0.325 * math.cos(2 * math.pi * i / 60)) for i in range(60)]
    return intro, loop


def png(im):
    b = io.BytesIO(); im.save(b, "PNG", optimize=True); return b.getvalue()


def write_bootanimation(path, preview=None):
    intro, loop = boot_parts()
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as z:    # bootanimation needs STORED
        z.writestr("desc.txt", f"{BW} {BH} {FPS}\nc 1 0 part0\np 0 0 part1\n")
        for name, frames in (("part0", intro), ("part1", loop)):
            for i, im in enumerate(frames):
                z.writestr(f"{name}/{i:05d}.png", png(im))
    print(f"{path}: {len(intro)} + {len(loop)} frames, {os.path.getsize(path)} bytes")
    if preview:
        seq = intro + loop * 2
        seq[0].save(preview, save_all=True, append_images=seq[1:], duration=1000 // FPS, loop=0)
        print("preview", preview)


# ---- recovery -------------------------------------------------------------------------------
LABEL = font(26, 600)


def recovery_logo(label):
    c = Canvas(512, 320); c.place((512 - 150) / 2, 48, 150)
    c.stroke(SQUARE, 6, ACCENT); c.stroke(STEM, 8, FG); c.stroke(BAR, 8, FG); c.dot(ACCENT)
    c.text(label, 248, LABEL, ACCENT_LIGHT, tracking=0.32)
    return c.out()


def recovery_loop(i, n=30):
    c = Canvas(400, 400); c.place(100, 100, 200)
    c.stroke(SQUARE, 6, mix(ACCENT, 0.28))
    head = i / n
    for k in range(48):                      # a light with a fading tail runs around the square
        a = head - 0.0055 * (k + 1)
        seg = (a % 1, (a + 0.0055) % 1 or 1.0)
        col = mix(ACCENT, 0.28 + 0.72 * (1 - k / 48))
        if seg[0] < seg[1]:
            c.stroke(SQUARE, 6, col, *seg)
        else:
            c.stroke(SQUARE, 6, col, seg[0], 1.0); c.stroke(SQUARE, 6, col, 0.0, seg[1])
    c.stroke(STEM, 8, FG); c.stroke(BAR, 8, FG); c.dot(ACCENT)
    return c.out()


def write_recovery(d):
    os.makedirs(d, exist_ok=True)
    rec = recovery_logo("RECOVERY")
    rec.save(os.path.join(d, "logo_image.png"), optimize=True)
    rec.save(os.path.join(d, "logo_image_switch.png"), optimize=True)
    recovery_logo("FASTBOOTD").save(os.path.join(d, "fastbootd.png"), optimize=True)
    for i in range(30):
        recovery_loop(i).save(os.path.join(d, f"loop{i:05d}.png"), optimize=True)
    print(f"{d}: logo_image, logo_image_switch, fastbootd, loop00000-00029")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bootanimation")
    ap.add_argument("--preview")
    ap.add_argument("--recovery-res")
    a = ap.parse_args()
    if a.bootanimation:
        write_bootanimation(a.bootanimation, a.preview)
    if a.recovery_res:
        write_recovery(a.recovery_res)


if __name__ == "__main__":
    main()
