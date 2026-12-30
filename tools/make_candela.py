#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Draws Candela, MuseNX2's own companion: a small spirit that lives in a paper lantern. Its layers, avatar.json and
preview go to assets/avatars/candela. It is also the example of a character with joints (docs/AVATARS.md)."""
import json, math, pathlib
from PIL import Image, ImageDraw, ImageFilter, ImageChops
OUT = pathlib.Path(__file__).resolve().parent.parent / "assets/avatars/candela"; OUT.mkdir(parents=True, exist_ok=True)
S, W, H = 3, 600, 720                      # drawn three times bigger, on this canvas
PAPER, WARM, DEEP, INK, WOOD, LEAF = (255, 226, 178), (255, 170, 92), (226, 92, 70), (62, 30, 40), (92, 52, 48), (92, 170, 120)
layers = []
def mix(a, b, v): return tuple(int(a[i] + (b[i] - a[i]) * v) for i in range(3))
def sheet(): return Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
def p(*v): return [x * S for x in v]
def layer(name, img, x, y, **more):
    """Cuts the drawing to what it has, and says where its joint (x, y of the canvas) falls in it."""
    box = img.getbbox(); a = 6 * S; box = (max(0, box[0] - a) // S * S, max(0, box[1] - a) // S * S, min(W * S, box[2] + a) // S * S, min(H * S, box[3] + a) // S * S)
    img.crop(box).resize(((box[2] - box[0]) // S, (box[3] - box[1]) // S), Image.LANCZOS).save(OUT / f"{name}.png", optimize=True)
    layers.append({"name": name, "image": f"{name}.png", "x": x, "y": y, "pivot_x": x - box[0] // S, "pivot_y": y - box[1] // S, **more})
def move(what, amount, hz=0, with_="always", phase=0): return {"what": what, "amount": amount, "hz": hz, "with": with_, "phase": phase}
def lantern_width(v):                      # v from 0 (top) to 1 (bottom)
    return 178 * (1 - abs(2 * v - 1) ** 2.6 * .42)
TOP, LOW, CX = 210, 590, 300

glow = sheet(); d = ImageDraw.Draw(glow)
for i in range(60, 0, -1): d.ellipse(p(CX - 4.6 * i, 400 - 4.6 * i, CX + 4.6 * i, 400 + 4.6 * i), fill=(*WARM, int(70 * (1 - i / 60) ** 2)))
layer("glow", glow, 300, 400, parent="", alpha=.75, motions=[move("alpha", .14, .27), move("alpha", .25, 0, "voice"), move("scale_x", .10, 0, "voice"), move("scale_y", .10, 0, "voice"), move("alpha", -.55, 0, "sleeping"), move("alpha", .25, 0, "happy")])
layers.append({"name": "hips", "x": 300, "y": 700, "motions": [move("y", -9, .9, "energy"), move("y", -34, 2.2, "happy"), move("scale_y", .013, .33), move("scale_x", -.008, .33), move("scale_y", .035, 0, "voice"), move("scale_y", -.05, 0, "sleeping"), move("scale_y", .07, 0, "surprised"), move("scale_x", -.04, 0, "surprised")]})
for name, x, ph in (("foot-left", 250, 0), ("foot-right", 350, .5)):
    f = sheet(); d = ImageDraw.Draw(f); d.rounded_rectangle(p(x - 13, 600, x + 13, 676), 13 * S, fill=(*WOOD, 255)); d.rounded_rectangle(p(x - 40, 668, x + 40, 700), 14 * S, fill=(*DEEP, 255)); d.rounded_rectangle(p(x - 40, 668, x + 40, 680), 6 * S, fill=(*mix(DEEP, PAPER, .35), 255))
    layer(name, f, x, 604, parent="hips", motions=[move("rotate", 9, 1.1, "happy", ph), move("rotate", 5, .5, "energy", ph)])
layers.append({"name": "sway", "x": 300, "y": 600, "parent": "hips", "motions": [move("rotate", 1.6, .21), move("rotate", 5, 0, "listening"), move("rotate", 2.5, .16, "thinking"), move("rotate", -3, 0, "sad"), move("rotate", 5, .9, "wave"), move("rotate", 6, 0, "sleeping"), move("rotate", 1.4, .12, "sleeping")]})
# Arms of rope, with a paper hand. The right one waves; both rise with joy, and one goes to the chin when it thinks.
for name, side in (("arm-left", -1), ("arm-right", 1)):
    a = sheet(); d = ImageDraw.Draw(a); x0 = CX + side * 158; pts = [(x0 + side * (4 + 46 * math.sin(t / 20 * 1.7)), 420 + t * 5.4) for t in range(21)]
    d.line([c * S for q in pts for c in q], fill=(*WOOD, 255), width=15 * S, joint="curve")
    for q in pts: d.ellipse(p(q[0] - 7.5, q[1] - 7.5, q[0] + 7.5, q[1] + 7.5), fill=(*WOOD, 255))
    hx, hy = pts[-1]; d.ellipse(p(hx - 25, hy - 18, hx + 25, hy + 32), fill=(*mix(PAPER, WARM, .18), 255)); d.ellipse(p(hx - 25 - side * 9, hy - 8, hx - 3 - side * 9, hy + 13), fill=(*mix(PAPER, WARM, .18), 255)); d.ellipse(p(hx - 14, hy - 10, hx + 6, hy + 4), fill=(255, 244, 222, 200))
    motions = [move("rotate", 4, .31, "always", .2 * side), move("rotate", -side * 10, 0, "voice"), move("rotate", -side * 118, 0, "happy"), move("rotate", 14, 2.6, "happy", .25 * side), move("rotate", -side * 60, 0, "surprised"), move("rotate", side * 10, 0, "sad"), move("rotate", 9, .8, "speaking", .3 * side)]
    if side > 0: motions += [move("rotate", -138, 0, "wave"), move("rotate", 22, 2.1, "wave")]
    else: motions += [move("rotate", 128, 0, "thinking"), move("rotate", 4, .5, "thinking")]
    layer(name, a, int(x0), 424, parent="sway", motions=motions)
# The lantern: paper lit from inside, ribs, and two wooden rings.
mask = Image.new("L", (W * S, H * S), 0); d = ImageDraw.Draw(mask); n = 80
edge = [(CX - lantern_width(i / n), TOP + (LOW - TOP) * i / n) for i in range(n + 1)] + [(CX + lantern_width(i / n), TOP + (LOW - TOP) * i / n) for i in range(n, -1, -1)]
d.polygon([c * S for q in edge for c in q], fill=255)
small = Image.new("RGB", (W, H)); px = small.load()
for y in range(H):
    for x in range(W):
        v = min(1, math.hypot((x - CX) / 215, (y - 425) / 250)); c = mix((255, 246, 220), WARM, min(1, v * 1.05)); px[x, y] = mix(c, DEEP, max(0, v - .72) * 1.9)
body = small.resize((W * S, H * S), Image.BICUBIC).convert("RGBA"); ribs = sheet(); d = ImageDraw.Draw(ribs)
for i in range(1, 10):
    v = i / 10; w = lantern_width(v); y = TOP + (LOW - TOP) * v; sag = 15 * math.sin(v * math.pi)
    for off, tone, al in ((0, DEEP, 74), (3.5, (255, 250, 232), 90)): d.line([c * S for k in range(41) for c in (CX - w + 2 * w * k / 40, y + off + sag * (1 - (2 * k / 40 - 1) ** 2))], fill=(*tone, al), width=int(2.6 * S))
body = Image.alpha_composite(body, ribs); body.putalpha(mask); d = ImageDraw.Draw(body)
for y, w in ((TOP, 108), (LOW, 108)): d.rounded_rectangle(p(CX - w, y - 13, CX + w, y + 13), 12 * S, fill=(*WOOD, 255)); d.rounded_rectangle(p(CX - w + 10, y - 8, CX + w - 10, y - 3), 3 * S, fill=(*mix(WOOD, PAPER, .35), 255))
layer("body", body, 300, 590, parent="sway")
# On top: a loop of rope and two leaves that follow what happens as ears would.
rope = sheet(); d = ImageDraw.Draw(rope); d.arc(p(272, 150, 328, 212), 180, 360, fill=(*WOOD, 255), width=9 * S); d.line(p(276, 180, 276, 202), fill=(*WOOD, 255), width=9 * S); d.line(p(324, 180, 324, 202), fill=(*WOOD, 255), width=9 * S)
layer("rope", rope, 300, 202, parent="sway", motions=[move("rotate", 5, .5)])
for name, side in (("leaf-left", -1), ("leaf-right", 1)):
    l = sheet(); d = ImageDraw.Draw(l); x, y = CX + side * 34, 200
    pts = [(x + side * (112 * t + 0) + side * 26 * math.sin(t * math.pi) * -.2, y - 92 * t - 40 * math.sin(t * math.pi)) for t in [i / 30 for i in range(31)]] + [(x + side * 112 * t, y - 92 * t + 28 * math.sin(t * math.pi)) for t in [i / 30 for i in range(30, -1, -1)]]
    d.polygon([c * S for q in pts for c in q], fill=(*LEAF, 255)); d.line(p(x + side * 6, y - 8, x + side * 92, y - 76), fill=(*mix(LEAF, PAPER, .45), 255), width=4 * S)
    layer(name, l, int(x), y, parent="sway", motions=[move("rotate", 4, .37, "always", .1 * side), move("rotate", -side * 26, 0, "listening"), move("rotate", 5, 1.5, "listening", .2 * side), move("rotate", side * 34, 0, "sad"), move("rotate", side * 26, 0, "sleeping"), move("rotate", -side * 30, 0, "surprised"), move("rotate", 14, 2.3, "happy"), move("rotate", side * 9, 0, "voice"), move("rotate", 7, .4, "thinking", .25 * side)])
layers.append({"name": "face", "x": 300, "y": 410, "parent": "sway", "motions": [move("x", 7, .11), move("y", 3, .17), move("y", -14, 0, "thinking"), move("x", 13, .13, "thinking"), move("y", 10, 0, "sad"), move("y", 12, 0, "sleeping"), move("y", -6, 0, "surprised")]})
ch = sheet(); d = ImageDraw.Draw(ch)
for x in (194, 406): d.ellipse(p(x - 27, 428, x + 27, 462), fill=(240, 92, 84, 150))
layer("cheeks", ch.filter(ImageFilter.GaussianBlur(5 * S)), 300, 445, parent="face", alpha=.8, motions=[move("alpha", .2, 0, "happy"), move("alpha", -.4, 0, "sad")])
def eyes(name, shapes, draw, **m):
    e = sheet(); d = ImageDraw.Draw(e)
    for side in (-1, 1): draw(d, CX + side * 66, 402, side)
    layer(name, e, 300, 402, parent="face", eyes=shapes, **m)
def oval(rx, ry, dy=0, gx=0):
    def draw(d, x, y, side): d.ellipse(p(x - rx, y - ry + dy, x + rx, y + ry + dy), fill=(*INK, 255)); d.ellipse(p(x - rx * .1 + gx, y - ry * .72 + dy, x + rx * .62 + gx, y - ry * .10 + dy), fill=(255, 252, 240, 255)); d.ellipse(p(x - rx * .55, y + ry * .30 + dy, x - rx * .15, y + ry * .62 + dy), fill=(255, 214, 160, 230))
    return draw
eyes("eyes-open", ["open"], oval(21, 30)); eyes("eyes-wide", ["wide"], oval(26, 37)); eyes("eyes-up", ["up"], oval(20, 28, -7, 1))
eyes("eyes-sad", ["sad"], lambda d, x, y, s: (oval(20, 26, 6)(d, x, y, s), d.line(p(x - 26 * s, y - 46, x + 20 * s, y - 34), fill=(*INK, 255), width=7 * S)))
eyes("eyes-closed", ["closed"], lambda d, x, y, s: d.arc(p(x - 25, y - 20, x + 25, y + 14), 15, 165, fill=(*INK, 255), width=8 * S))
eyes("eyes-happy", ["happy"], lambda d, x, y, s: d.arc(p(x - 26, y - 12, x + 26, y + 34), 195, 345, fill=(*INK, 255), width=9 * S))
def mouth(name, shapes, draw):
    m = sheet(); draw(ImageDraw.Draw(m)); layer(name, m, 300, 462, parent="face", mouth=shapes)
def gape(rx, ry):
    def draw(d): d.ellipse(p(CX - rx, 464 - ry * .5, CX + rx, 464 + ry * 1.5), fill=(*INK, 255)); d.pieslice(p(CX - rx * .66, 464 + ry * .55, CX + rx * .66, 464 + ry * 1.9), 180, 360, fill=(240, 104, 96, 255))
    return draw
mouth("mouth-closed", ["closed"], lambda d: d.arc(p(CX - 24, 440, CX + 24, 474), 20, 160, fill=(*INK, 255), width=7 * S)); mouth("mouth-small", ["small"], gape(14, 9)); mouth("mouth-open", ["open"], gape(20, 17)); mouth("mouth-wide", ["wide"], gape(26, 27)); mouth("mouth-o", ["o"], lambda d: d.ellipse(p(CX - 15, 452, CX + 15, 490), fill=(*INK, 255)))
mouth("mouth-aa", ["aa"], gape(23, 22)); mouth("mouth-ee", ["ee"], lambda d: (d.rounded_rectangle(p(CX - 30, 454, CX + 30, 480), 13 * S, fill=(*INK, 255)), d.rounded_rectangle(p(CX - 22, 456, CX + 22, 464), 4 * S, fill=(255, 250, 236, 255))))
mouth("mouth-oo", ["oo"], lambda d: (d.ellipse(p(CX - 13, 450, CX + 13, 482), fill=(*INK, 255)), d.ellipse(p(CX - 7, 466, CX + 7, 478), fill=(240, 104, 96, 255))))
mouth("mouth-ss", ["ss"], lambda d: (d.rounded_rectangle(p(CX - 24, 457, CX + 24, 473), 8 * S, fill=(*INK, 255)), d.rounded_rectangle(p(CX - 19, 460, CX + 19, 468), 4 * S, fill=(255, 250, 236, 255))))
mouth("mouth-happy", ["happy"], lambda d: (d.pieslice(p(CX - 34, 424, CX + 34, 498), 0, 180, fill=(*INK, 255)), d.pieslice(p(CX - 20, 472, CX + 20, 512), 180, 360, fill=(240, 104, 96, 255))))
mouth("mouth-sad", ["sad"], lambda d: d.arc(p(CX - 22, 462, CX + 22, 496), 200, 340, fill=(*INK, 255), width=7 * S)); mouth("mouth-sleep", ["sleep"], lambda d: d.ellipse(p(CX - 9, 458, CX + 9, 472), fill=(*INK, 255)))
# What comes behind the rest, what bends, and what is nearer.
for l in layers:
    if l["name"].startswith("leaf"): l["spring"] = {"stiffness": 95, "damping": 5, "follow": 1.2, "limit": 38}; l["bend"] = {"amount": 9, "hz": .37}
    if l["name"] == "rope": l["spring"] = {"stiffness": 140, "damping": 6, "follow": 1}
    if l["name"].startswith("arm"): l["spring"] = {"stiffness": 60, "damping": 7, "follow": .5, "limit": 24}
    if l["name"] in ("face",): l["depth"] = 16
    if l["name"] == "cheeks": l["depth"] = -3
    if l["name"].startswith("eyes"): l["depth"] = 5
def track(layer, what, *keys): return {"layer": layer, "what": what, "keys": [list(k) for k in keys]}
clips = {
    "hop": {"with": "happy", "seconds": 1.1, "priority": 1, "blend": .08, "tracks": [track("hips", "scale_y", (0, 0), (.12, -.12, "out"), (.3, .08, "out"), (.62, -.07, "in"), (.82, .02), (1.1, 0)), track("hips", "y", (0, 0), (.12, 0), (.36, -58, "out"), (.62, 0, "in"), (1.1, 0))]},
    "hello": {"with": "wave", "seconds": 1.6, "priority": 1, "tracks": [track("sway", "rotate", (0, 0), (.3, -7, "back"), (1.2, -5), (1.6, 0)), track("hips", "y", (0, 0), (.25, -16, "out"), (.5, 0, "bounce"))]},
    "startle": {"with": "surprised", "seconds": .9, "priority": 2, "blend": .04, "tracks": [track("hips", "y", (0, 0), (.14, -44, "out"), (.42, 0, "bounce")), track("face", "y", (0, 0), (.12, -10, "out"), (.9, 0))]},
    "sigh": {"with": "sad", "seconds": 1.6, "hold": True, "tracks": [track("hips", "scale_y", (0, 0), (.5, .03, "out"), (1.6, -.05)), track("face", "y", (0, 0), (1.4, 8))]},
    "ponder": {"with": "thinking", "seconds": 4, "loop": True, "blend": .5, "tracks": [track("sway", "rotate", (0, 0), (1, 4), (2, 3), (3, -3), (4, 0))]}}
warm = {"with": "happy", "layer": "sway", "x": 0, "y": -260, "spread": 110, "speed_y": -90, "life": 1.3}
particles = [{**warm, "shape": "spark", "rate": 9, "size": 26, "color": "#FFD27A"}, {**warm, "shape": "heart", "rate": 2.5, "size": 30, "color": "#FF8A7A"},
             {"shape": "z", "with": "sleeping", "x": 420, "y": 240, "rate": .7, "life": 2.6, "size": 34, "speed_x": 24, "speed_y": -46, "spread": 6, "color": "#FFE2B2"},
             {"shape": "note", "with": "listening", "x": 470, "y": 300, "rate": .8, "life": 1.8, "size": 26, "speed_x": 20, "speed_y": -50, "spread": 20, "color": "#9BE0C8"}]
for l in layers: l["parent"] = l.get("parent", ""); l["parent"] or l.pop("parent")
(OUT / "avatar.json").write_text(json.dumps({"format": 1, "name": "Candela", "author": "@amariscalc", "license": "MIT", "accent": "#FFAA5C", "text": {"es": "Un espíritu que vive en un farolillo de papel", "en": "A spirit that lives in a paper lantern"}, "preview": "preview.png", "scale": 1.12, "head": .58, "canvas": {"width": W, "height": H}, "shadow": {"kind": "oval", "wide": .30}, "layers": layers, "clips": clips, "particles": particles}, ensure_ascii=False, indent=1) + "\n")
pre = Image.new("RGBA", (W, H), (0, 0, 0, 0))
for l in layers:
    if "image" in l and ("eyes" not in l or "open" in l["eyes"]) and ("mouth" not in l or "closed" in l["mouth"]): pre.alpha_composite(Image.open(OUT / l["image"]), (l["x"] - l["pivot_x"], l["y"] - l["pivot_y"]))
pre.crop((0, 60, 600, 720)).resize((291, 320), Image.LANCZOS).save(OUT / "preview.png", optimize=True)
print(len(layers), "layers,", sum(f.stat().st_size for f in OUT.iterdir()) // 1024, "KB")
