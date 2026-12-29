#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Draws MuseNX2's own rooms (assets/rooms) from nothing: python3 tools/make_rooms.py [ROOM...]
Every movement has a whole number of cycles in the clip, so the last picture leads to the first. Needs numpy and ffmpeg."""
import pathlib, subprocess, sys, tempfile, wave
import numpy as np
W, H, FPS, SECONDS = 640, 360, 30, 6
N, TAU = FPS * SECONDS, 2 * np.pi
Y, X = np.mgrid[0:H, 0:W].astype(np.float32)
U, V = X / W, Y / H
rng = np.random.default_rng(7)
def lerp(a, b, k): return np.array(a, np.float32) + (np.array(b, np.float32) - np.array(a, np.float32)) * k[..., None]
def glow(x, y, r): return np.exp(-(((X - x) ** 2 + (Y - y) ** 2) / (r * r)))
def box(x0, y0, x1, y1): return np.clip(np.minimum(np.minimum(X - x0, x1 - X), np.minimum(Y - y0, y1 - Y)) + .5, 0, 1)
def put(p, m, c): p += (np.array(c, np.float32) - p) * m[..., None]
def base(top, bottom, floor):
    p = lerp(top, bottom, V); edge = .74
    f = np.clip((V - edge) * H, 0, 1); put(p, f, floor)
    p *= (1 - .5 * np.clip((V - edge) / (1 - edge), 0, 1) * f)[..., None]
    return p
def aurora(t):
    p = base((26, 30, 58), (44, 42, 78), (58, 46, 78)); w = box(190, 34, 450, 214); sky = lerp((8, 14, 36), (18, 44, 70), V * 1.5)
    for k, c in enumerate(((60, 232, 170), (90, 170, 255), (170, 110, 255))):
        low = H * (.42 - .07 * k + .05 * np.sin(U * 14 + TAU * t + k) + .02 * np.sin(U * 31 - 2 * TAU * t))
        a = np.where(Y < low, np.exp((Y - low) / 46), np.exp((low - Y) / 5)) * (.55 + .35 * np.sin(U * 60 + 5 * np.sin(U * 9) + TAU * t))
        sky += a[..., None] * np.array(c, np.float32) * .75
    p += (sky - p) * w[..., None]
    for x in (190, 319, 446): put(p, box(x, 34, x + 4, 214), (92, 84, 132))
    for y in (34, 122, 210): put(p, box(190, y, 450, y + 4), (92, 84, 132))
    for x, y, s in ((96, 118, 0), (548, 104, 2)): p += glow(x, y, 74 + 5 * np.sin(TAU * t + s))[..., None] * np.array((150, 92, 40)); put(p, glow(x, y, 13), (255, 226, 160))
    return p + glow(320, 300, 150)[..., None] * np.array((20, 60, 60)) * (1 + .2 * np.sin(TAU * t))
def tide(t):
    p = base((8, 58, 96), (6, 28, 62), (30, 64, 82))
    for k in range(5): p += (np.clip(1 - np.abs(U - .12 - .19 * k - .12 * V - .02 * np.sin(TAU * t + k)) * 16, 0, 1) * (1 - V) * (.7 + .3 * np.sin(TAU * t + 2 * k)))[..., None] * np.array((60, 130, 140))
    for k in range(9):
        x = 40 + 70 * k; sway = np.sin(TAU * t + k + V * 5) * 13 * (1 - V)
        put(p, np.clip(5 - np.abs(X - x - sway), 0, 1) * (Y > 250 - 34 * (k % 3)), (28, 130 + 12 * (k % 4), 110))
    for x, y, s, n in B: r = 2 + 3 * s; put(p, np.clip(1.2 - np.abs(np.hypot(X - x * W - 5 * np.sin(TAU * (t + s)), Y - ((y - t * n) % 1) * H) - r), 0, 1) * .7, (190, 244, 255))
    return p
B = [(rng.random(), rng.random(), rng.random(), rng.integers(1, 3)) for _ in range(26)]
def garden(t):
    p = base((18, 16, 48), (58, 34, 84), (22, 52, 50)); p += glow(500, 78, 90)[..., None] * np.array((90, 84, 110)); put(p, np.clip(34 - np.hypot(X - 500, Y - 78), 0, 1), (250, 240, 214))
    for x, y, s, n in B: p += glow(x * W, y * 170, 1.5)[..., None] * 210 * (.55 + .45 * np.sin(TAU * (n * t + s)))
    for k in range(3): put(p, (Y > 236 + 22 * k - 26 * np.sin(U * (6 + k) + k * 2)).astype(np.float32), (24 - 4 * k, 58 - 9 * k, 70 - 13 * k))
    for x, y, s, n in B[:18]: p += (glow((x + .03 * np.sin(TAU * (t + s))) * W, 190 + 140 * y + 9 * np.sin(TAU * (n * t + s)), 7) * (.5 + .5 * np.sin(TAU * (n * t + 2 * s))))[..., None] * np.array((220, 235, 90))
    return p
ROOMS = {
 '1-aurora-loft': (aurora, 'Aurora Loft', 'Loft Aurora', 'A window to the northern lights', 'Una ventana a las luces del norte', '#40D6C6', (220, 277.18, 329.63)),
 '2-tide-room': (tide, 'Tide Room', 'Sala de la Marea', 'Light and bubbles under the sea', 'Luz y burbujas bajo el mar', '#5CC8FF', (196, 246.94, 293.66)),
 '3-firefly-garden': (garden, 'Firefly Garden', 'Jardín de Luciérnagas', 'A quiet night under the moon', 'Una noche tranquila bajo la luna', '#C49BFF', (174.61, 220, 261.63))}
def sound(path, notes):
    s = np.arange(48000 * SECONDS) / 48000; out = np.zeros((len(s), 2))
    for i, f in enumerate(notes):
        for c in (0, 1):
            whole = round(f * SECONDS + c) / SECONDS  # whole cycles: the loop has no click
            out[:, c] += np.sin(TAU * whole * s) * (.6 + .4 * np.sin(TAU * (i + 1) * s / SECONDS + c)) * .07
    with wave.open(path, 'wb') as w: w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000); w.writeframes((out * 32767).astype('<i2').tobytes())
root = pathlib.Path(__file__).resolve().parent.parent / 'assets/rooms'
for name, (draw, en, es, ten, tes, accent, notes) in ROOMS.items():
    if sys.argv[1:] and name not in sys.argv[1:]: continue
    d = root / name; d.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        sound(tmp + '/s.wav', notes)
        p = subprocess.Popen(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-', '-i', tmp + '/s.wav',
            '-vf', 'scale=1280:720:flags=bicubic:out_color_matrix=bt709', '-c:v', 'libx264', '-preset', 'veryfast', '-crf', '20', '-g', '30', '-bf', '2', '-pix_fmt', 'yuv420p',
            '-colorspace', 'bt709', '-c:a', 'aac', '-b:a', '96k', '-movflags', '+faststart', str(d / 'loop.mp4')], stdin=subprocess.PIPE)
        for i in range(N): p.stdin.write(np.clip(draw(i / N) + .5, 0, 255).astype(np.uint8).tobytes())
        p.stdin.close(); assert p.wait() == 0
    (d / 'room.ini').write_text(f'# Made by tools/make_rooms.py. Original work of the project, MIT.\ntitle = {en}\ntitle_es = {es}\ntext = {ten}\ntext_es = {tes}\naccent = {accent}\navatar = drawn\navatar_x = 0.5\navatar_y = 0.68\navatar_size = 0.36\n', encoding='utf-8')
    print(name)
