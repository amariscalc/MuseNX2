#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""The icon, the logo and the banner of the README: make_brand.py CAPTURE. All drawn here, with the mark that
source/ui/figures.cpp draws; the banner has behind it CAPTURE, a real one of the program."""
import math, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont
ROOT = Path(__file__).resolve().parent.parent
MINT, VIOLET, AMBER = (70, 226, 200), (150, 112, 255), (255, 168, 98)
PX, PY = [.14, .14, .20, .50, .80, .86, .86], [.86, .30, .20, .56, .20, .30, .86]
mix = lambda a, b, t: tuple(round(x + (y - x) * t) for x, y in zip(a, b))

def mark(size):
    k = 4; n = size * k; im = Image.new("RGBA", (n, n)); d = ImageDraw.Draw(im); w = n * .125
    pts = list(zip(PX, PY)); whole = sum(math.dist(a, b) for a, b in zip(pts, pts[1:])); gone = 0
    for a, b in zip(pts, pts[1:]):
        long = math.dist(a, b); steps = max(2, int(long * n / 2))
        for i in range(steps + 1):
            t = i / steps; x, y = (a[0] + (b[0] - a[0]) * t) * n, (a[1] + (b[1] - a[1]) * t) * n; d.ellipse((x - w / 2, y - w / 2, x + w / 2, y + w / 2), fill=mix(MINT, VIOLET, (gone + long * t) / whole) + (255,))
        gone += long
    r = n * .075; d.ellipse((n * .5 - r, n * .8 - r, n * .5 + r, n * .8 + r), fill=(255, 255, 255, 255))
    return im.resize((size, size), Image.LANCZOS)

def glow(size, spots):
    im = Image.new("RGB", size); W, H = size
    for x, y, r, c, a in spots:
        g = Image.radial_gradient("L").resize((int(2 * r * W), int(2 * r * W))).point(lambda v: int(max(0, 255 - v * 1.42) * a)); im.paste(Image.new("RGB", g.size, c), (int((x - r) * W), int(y * H - r * W)), g)
    return im

def icon():
    n = 1024; im = glow((n, n), [(.5, .5, 1.3, (22, 28, 66), 1)]); d = ImageDraw.Draw(im)
    # A window at night, with its aurora, and the light of the one who lives behind it.
    sky = glow((n, n), [(.5, .5, 1.2, (18, 26, 72), 1), (.22, .30, .55, (38, 170, 160), .75), (.80, .26, .55, (118, 82, 220), .8), (.5, .92, .50, (240, 140, 78), .85)])
    m = Image.new("L", (n, n)); ImageDraw.Draw(m).rounded_rectangle((70, 70, n - 70, n - 70), 190, fill=255); im.paste(sky, (0, 0), m)
    d.rounded_rectangle((70, 70, n - 70, n - 70), 190, outline=(196, 214, 255), width=9)
    g = mark(660); shade = Image.new("RGBA", g.size); shade.putalpha(g.getchannel("A").point(lambda v: v * 150 // 255)); shade = shade.filter(ImageFilter.GaussianBlur(20)); at = ((n - 660) // 2, 176)
    im.paste(shade, (at[0], at[1] + 18), shade); lit = Image.new("RGBA", g.size, (255, 255, 255, 0)); im.paste(g, at, g)
    im.resize((256, 256), Image.LANCZOS).save(ROOT / "assets/icons/icon.jpg", quality=95, subsampling=0, progressive=False)

def banner(capture):
    W, H = 1920, 760; im = Image.open(capture).convert("RGB").resize((1920, 1080), Image.LANCZOS).crop((0, 170, W, 170 + H)); dark = Image.new("L", (W, 1)); dark.putdata([int(236 * max(0, 1 - x / 1250) ** .75) for x in range(W)]); im.paste((8, 11, 26), (0, 0), dark.resize((W, H)))
    low = Image.new("L", (1, H)); low.putdata([int(120 * max(0, (y - 520) / 240)) for y in range(H)]); im.paste((8, 11, 26), (0, 0), low.resize((W, H))); d = ImageDraw.Draw(im); f = lambda n, s: ImageFont.truetype(str(ROOT / f"assets/fonts/Figtree-{n}.ttf"), s)
    g = mark(150); im.paste(g, (96, 150), g); d.text((262, 146), "MuseNX2", font=f("Bold", 128), fill="white"); d.text((104, 330), "Rooms that live, and somebody who lives in them", font=f("Medium", 41), fill=(226, 232, 250)); d.text((104, 392), "Talk and write to your Muse, on Nintendo Switch 2", font=f("Light", 34), fill=(180, 192, 224))
    x = 104
    for t, c in (("AURORA LIVING CHARACTERS", AMBER), ("OPENGL ES", MINT), ("OPEN SOURCE", (178, 150, 255))):
        w = d.textlength(t, font=f("Bold", 22)) + 44; d.rounded_rectangle((x, 486, x + w, 534), 24, fill=(20, 26, 50), outline=c, width=2); d.text((x + 22, 497), t, font=f("Bold", 22), fill=c); x += w + 16
    d.text((104, 632), "@amariscalc", font=f("Medium", 26), fill=(170, 182, 214))
    k = 4; m = Image.new("L", (W // 1, H)); ImageDraw.Draw(m).rounded_rectangle((0, 0, W - 1, H - 1), 34, fill=255); out = Image.new("RGB", (W, H), (13, 17, 23)); out.paste(im, (0, 0), m); out.save(ROOT / "docs/images/banner.jpg", quality=90)
    logo = Image.new("RGBA", (320, 320)); g = mark(320); logo.paste(g, (0, 0), g); logo.save(ROOT / "docs/images/logo.png", optimize=True)

icon()
if len(sys.argv) > 1: banner(sys.argv[1])
