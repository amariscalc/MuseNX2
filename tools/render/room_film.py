# MuseNX2 — SPDX-License-Identifier: MIT
"""From the stills of winter.py, attic.py and garden.py to the rooms' videos: what is behind the window, out of focus, and what
falls or floats there, and lights that breathe. The last picture is followed by the first with no cut.
  python tools/render/room_film.py winter|attic|garden STILLS OUT [day|night]      (numpy, Pillow and ffmpeg)"""
import math, pathlib, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
ROOM, SRC, OUT = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3]); WHEN = sys.argv[4:] or {"winter": ["day", "night"], "attic": ["night"], "garden": ["day"]}[ROOM]
W, H, FPS, SECONDS = 1920, 1080, 30, 8; N = FPS * SECONDS; OUT.mkdir(parents=True, exist_ok=True)

def forest(night, seed=5):
    """Hills, a cabin with its windows lit, and firs with snow on them, each row nearer and less hazy."""
    r = np.random.default_rng(seed); w, h = W, 760
    top, low = ((13, 20, 46), (52, 72, 122)) if night else ((150, 178, 214), (226, 234, 244))
    g = np.linspace(0, 1, h)[:, None, None] ** .8; sky = np.repeat(np.array(top) * (1 - g) + np.array(low) * g, w, 1).astype(np.uint8); im = Image.fromarray(sky)
    haze = np.array(low, float); green = np.array((16, 34, 48) if night else (44, 82, 84), float); snow = np.array((118, 138, 190) if night else (246, 249, 255), float)
    mix = lambda a, b, v: tuple(int(x) for x in np.array(a) * (1 - v) + np.array(b) * v)
    for row in range(5):
        near = row / 4; base = 420 + row * 62; d = ImageDraw.Draw(im)
        hill = [(x, base + 26 * math.sin(x * .004 + row * 2) + 9 * math.sin(x * .013 + row)) for x in range(0, w + 20, 20)]
        for x in np.arange(-40, w + 40, 150 - row * 6) + r.uniform(-46, 46, len(np.arange(-40, w + 40, 150 - row * 6))):
            if row in (2, 3) and 1080 < x < 1420: continue  # the cabin's clearing
            tall = (120 + 250 * near) * r.uniform(.72, 1.18); wide = tall * .24; y0 = base + 12; body, cap = mix(haze, green, .30 + .62 * near), mix(haze, snow, .45 + .5 * near)
            for k in range(8):
                v = k / 8; y = y0 - tall * v; half = wide * (1 - v) ** .85 + 3; hh = tall * .22; jag = [(x + half * (j / 5 * 2 - 1), y + r.uniform(-3, 7) * (1 + near)) for j in range(6)]
                d.polygon([(x, y - hh)] + jag[::-1], fill=body)
                for side in (-1, 1): d.polygon([(x, y - hh), (x + side * half * .96, y - 2), (x + side * half * .60, y - hh * .30 + r.uniform(-3, 3)), (x + side * half * .22, y - hh * .42)], fill=cap if (k + side) % 2 else mix(body, cap, .72))
        d.polygon(hill + [(w, h), (0, h)], fill=mix(haze, snow, .55 + .45 * near))
        if row == 2:
            x, y = 1250, base + 14; wall, warm = mix(haze, (74, 48, 40), .85), (255, 196, 108)
            d.polygon([(x - 86, y), (x - 86, y - 74), (x, y - 132), (x + 86, y - 74), (x + 86, y)], fill=wall); d.polygon([(x - 108, y - 64), (x, y - 142), (x + 108, y - 64), (x + 100, y - 52), (x, y - 122), (x - 100, y - 52)], fill=mix(haze, snow, .95)); d.rectangle((x + 40, y - 146, x + 58, y - 96), fill=wall)
            for q in (-48, 14): d.rectangle((x + q, y - 60, x + q + 34, y - 24), fill=warm)
        im = im.filter(ImageFilter.GaussianBlur(5.5 - row * .5))
    if not night:  # a low sun behind the trees
        glow = Image.new("L", (w, h)); ImageDraw.Draw(glow).ellipse((330, 60, 830, 560), fill=150); im = Image.composite(Image.new("RGB", (w, h), (255, 232, 200)), im, glow.filter(ImageFilter.GaussianBlur(120)).point(lambda v: int(v * .75)))
    im = im.filter(ImageFilter.GaussianBlur(5)); d = ImageDraw.Draw(im, "RGBA")
    for i in range(34 if night else 16):  # lights far away, as discs
        x, y, q = r.uniform(300, w - 260), r.uniform(330, 560), r.uniform(5, 13); d.ellipse((x - q, y - q, x + q, y + q), fill=(255, int(r.uniform(170, 220)), 110, 105 if night else 60))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(1.5)), np.float32)

def city(seed=11):
    """Towers with their windows lit, far to near, and the lights of the street as discs."""
    r = np.random.default_rng(seed); w, h = W, 760; g = np.linspace(0, 1, h)[:, None, None]; im = Image.fromarray(np.repeat(np.array((14, 16, 44)) * (1 - g) + np.array((86, 58, 112)) * g, w, 1).astype(np.uint8))
    for row in range(4):
        near = row / 3; d = ImageDraw.Draw(im); x = -40; tone = (np.array((66, 56, 104)) * (1 - near) + np.array((16, 18, 40)) * near); 
        while x < w:
            wide = int(r.uniform(70, 150) * (1 + near * .5)); top = int(r.uniform(150, 430) + near * 130); d.rectangle((x, top, x + wide, h), fill=tuple(int(v) for v in tone))
            if r.random() < .3: d.rectangle((x + wide // 2 - 3, top - 46, x + wide // 2 + 3, top), fill=tuple(int(v) for v in tone)); d.ellipse((x + wide // 2 - 6, top - 54, x + wide // 2 + 6, top - 42), fill=(255, 70, 80))
            for a in range(x + 10, x + wide - 12, 17):
                for b in range(top + 14, h, 23):
                    if r.random() < .40: c = ((255, 206, 132), (255, 178, 96), (150, 200, 255), (255, 226, 180))[int(r.integers(0, 4))]; q = .35 + .60 * r.random() * (.5 + near * .5); d.rectangle((a, b, a + 9, b + 12), fill=tuple(int(tone[k] * (1 - q) + c[k] * q) for k in range(3)))
            x += wide + int(r.uniform(-6, 22))
        im = im.filter(ImageFilter.GaussianBlur(3.6 - row * .5))
    d = ImageDraw.Draw(im, "RGBA")
    for _ in range(90): x, y, q = r.uniform(120, 1420), r.uniform(330, 640), r.uniform(7, 21); c = ((255, 170, 90), (255, 90, 120), (90, 200, 255), (255, 214, 150), (180, 120, 255))[int(r.integers(0, 5))]; d.ellipse((x - q, y - q, x + q, y + q), fill=(*c, int(r.uniform(50, 125))))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(1.8)), np.float32)

def orchard(seed=21):
    """A garden in the morning: hills, round trees and hedges, and light that comes through the leaves."""
    r = np.random.default_rng(seed); w, h = W, 860; g = np.linspace(0, 1, h)[:, None, None]; im = Image.fromarray(np.repeat(np.array((146, 198, 238)) * (1 - g) + np.array((246, 240, 214)) * g, w, 1).astype(np.uint8)); d = ImageDraw.Draw(im, "RGBA")
    for _ in range(26): x, y, q = r.uniform(0, w), r.uniform(60, 260), r.uniform(40, 120); d.ellipse((x - q * 1.8, y - q * .45, x + q * 1.8, y + q * .45), fill=(255, 255, 255, 70))
    im = im.filter(ImageFilter.GaussianBlur(26))
    for row in range(4):
        near = row / 3; d = ImageDraw.Draw(im); base = 480 + row * 74; hz = np.array((186, 208, 190)) * (1 - near) + np.array((52, 104, 50)) * near
        d.polygon([(x, base + 22 * math.sin(x * .004 + row)) for x in range(0, w + 20, 20)] + [(w, h), (0, h)], fill=tuple(int(v) for v in hz * 1.05))
        for _ in range(9 + row * 2):
            x, tall = r.uniform(-60, w + 60), r.uniform(80, 130) * (1 + near * 1.1); y = base - tall * .5; d.rectangle((x - 5 - near * 5, y, x + 5 + near * 5, base + 30), fill=tuple(int(v) for v in hz * .55))
            for _ in range(70): a, q = r.uniform(0, 6.28), math.sqrt(r.random()); u, v = x + math.cos(a) * q * tall * .62, y + math.sin(a) * q * tall * .56; e = r.uniform(.09, .20) * tall; lit = .72 + .50 * (y + tall * .5 - v) / tall + r.uniform(-.10, .16); d.ellipse((u - e, v - e, u + e, v + e), fill=tuple(int(min(255, k * lit)) for k in hz + (14, 8, -6)))
        im = im.filter(ImageFilter.GaussianBlur(6 - row))
    d = ImageDraw.Draw(im, "RGBA")
    for _ in range(80): x, y, q = r.uniform(0, w), r.uniform(120, 760), r.uniform(6, 26); d.ellipse((x - q, y - q, x + q, y + q), fill=(255, 250, int(r.uniform(150, 220)), int(r.uniform(26, 80))))
    for _ in range(90): x, y, q = r.uniform(0, w), r.uniform(640, 820), r.uniform(5, 11); d.ellipse((x - q, y - q, x + q, y + q), fill=(*((255, 120, 140), (255, 210, 90), (255, 255, 255), (190, 140, 255))[int(r.integers(0, 4))], 190))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(3.5)), np.float32)

def disc(q, soft):
    n = int(q * 2 + 8) | 1; y, x = np.mgrid[:n, :n] - n // 2; d = np.sqrt(x * x + y * y); return np.clip((q - d) / soft + .5, 0, 1).astype(np.float32)

for when in WHEN:
    night = when == "night"; still = np.asarray(Image.open(SRC / f"inside-{when}.png").convert("RGBA").resize((W, H), Image.LANCZOS), np.float32); hole = 1 - still[:, :, 3:] / 255; inside = still[:, :, :3] * (still[:, :, 3:] / 255)
    back = np.zeros((H, W, 3), np.float32); f = {"winter": lambda: forest(night), "attic": city, "garden": orchard}[ROOM](); back[:len(f)] = f; back[len(f):] = f[-1:]
    r = np.random.default_rng(9); flakes = []
    if ROOM == "winter":
        for size, soft, many, falls, light in ((2.2, 1.6, 230, 1, .55), (4.2, 2.6, 110, 2, .62), (9, 4, 34, 3, .42), (17, 6, 9, 4, .20)):
            for _ in range(many): q = size * r.uniform(.7, 1.3); flakes.append((disc(q, soft) * light * r.uniform(.6, 1), r.uniform(300, W - 260), r.uniform(0, 1), falls, r.uniform(8, 30) * size / 4, int(r.integers(1, 3)), r.uniform(0, 6.28)))
    elif ROOM == "attic":
        def streak(long, wide): y = np.linspace(0, 1, long)[:, None]; x = np.abs(np.arange(-3, 4))[None, :]; return (np.sin(np.pi * y ** 1.6) * np.clip(1 - x / wide, 0, 1)).astype(np.float32)
        for long, wide, many, falls, light in ((70, 1.3, 190, 9, .20), (120, 1.8, 90, 12, .26), (200, 2.6, 22, 16, .20)):
            for _ in range(many): flakes.append((streak(long, wide) * light * r.uniform(.5, 1), r.uniform(200, 1400), r.uniform(0, 1), falls, 0, 1, 0))
        for _ in range(420): flakes.append((disc(r.uniform(1.2, 3.8), 1.6) * r.uniform(.12, .42), r.uniform(230, 1380), r.uniform(.05, .72), 0, 0, 1, 0))  # drops that stay on the glass
        for _ in range(26): flakes.append((disc(r.uniform(3, 5), 2) * .5, r.uniform(230, 1380), r.uniform(0, 1), 1, 2, 3, r.uniform(0, 6.28)))  # and some that run down
    else:
        for size, soft, many, falls, light in ((2.4, 2, 90, 0, .55), (5, 4, 26, 0, .30)):
            for _ in range(many): q = size * r.uniform(.6, 1.3); flakes.append((disc(q, soft) * light * r.uniform(.5, 1), r.uniform(0, W), r.uniform(.05, .95), falls, r.uniform(20, 70), int(r.integers(1, 3)), r.uniform(0, 6.28)))
    yy, xx = np.mgrid[:H, :W].astype(np.float32); lamp = np.exp(-(((xx - 0) / 560) ** 2 + ((yy - 430) / 420) ** 2))[:, :, None]; table = np.exp(-(((xx - 245) / 230) ** 2 + ((yy - 810) / 170) ** 2))[:, :, None]
    white = np.array((206, 220, 255) if night else (255, 255, 255) if ROOM == "winter" else (255, 246, 214), np.float32); shafts = np.clip(np.sin((xx + yy * .55) / 150) * .5 + np.sin((xx + yy * .55) / 61 + 1) * .3, 0, 1)[:, :, None] * np.clip(1.1 - yy / H, 0, 1)[:, :, None]; neon = np.exp(-(((xx - 1700) / 260) ** 2 + ((yy - 250) / 230) ** 2))[:, :, None]; out = OUT / ("loop-night.mp4" if night else "loop.mp4")
    p = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p", "-profile:v", "high", "-g", "60", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-movflags", "+faststart", str(out)], stdin=subprocess.PIPE)
    grain = r.normal(0, 1.1, (H, W, 1)).astype(np.float32)  # still: it breaks the bands of the soft shades, and costs nothing in the video
    for n in range(N):
        t = n / N; a = np.zeros((H, W), np.float32)
        for s, x, y, falls, sway, turns, ph in flakes:
            px, py = int(x + sway * math.sin(2 * math.pi * turns * t + ph)), int(((y + falls * t) % 1) * 920) - 60 + (int(22 * math.sin(2 * math.pi * t * turns + ph * 2)) if ROOM == "garden" else 0); (m, k) = s.shape; x0, y0 = px - k // 2, py - m // 2
            u0, v0, u1, v1 = max(0, x0), max(0, y0), min(W, x0 + k), min(H, y0 + m)
            if u1 > u0 and v1 > v0: q = a[v0:v1, u0:u1]; q += s[v0 - y0:v1 - y0, u0 - x0:u1 - x0] * (1 - q)
        a = a[:, :, None]; w = 2 * math.pi
        if ROOM == "garden": frame = inside + back * hole; frame = frame * (1 - a) + white * a + shafts * (24 + 9 * math.sin(w * t)) * np.array((1, .88, .60), np.float32) + grain  # the pollen floats inside
        else:
            breathe = 1 + .020 * math.sin(w * t) * lamp + (.045 * math.sin(w * 5 * t) + .035 * math.sin(w * 11 * t + 1)) * table if ROOM == "winter" else 1 + (.035 * math.sin(w * 2 * t) + .02 * math.sin(w * 13 * t)) * neon
            frame = inside * breathe + (back * (1 - a) + white * a) * hole + grain
        p.stdin.write(np.clip(frame, 0, 255).astype(np.uint8).tobytes())
    p.stdin.close(); p.wait(); print(out, out.stat().st_size // 1024, "KB")
