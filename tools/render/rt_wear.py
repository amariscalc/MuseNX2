# MuseNX2 — SPDX-License-Identifier: MIT
"""What a character may wear, for somebody one metre tall with the feet at 0.   python tools/render/rt_wear.py assets/wear"""
import json, math, sys
from rt_kit import *
import rt_kit as K
out = sys.argv[1]; os.makedirs(out, exist_ok=True); M = lambda n: MATS[n]["m"]; lib = []
def wear(id, es, en, build, **more):
    reset(seed=len(lib) + 9); usual(); mat("felt", (.42, .08, .10), .95, "carpet", .3); mat("band", (.80, .62, .30), .8, "weave", .12); mat("wool", (.75, .22, .12), 1, "knit", .10); mat("wool2", (.85, .78, .66), 1, "knit", .10); mat("gold", (.95, .66, .20), .22, metal=1.0); mat("ruby", (.75, .04, .10), .15, glow=(.12, .0, .01)); mat("black", (.02, .02, .025), .3); mat("lens", (.04, .06, .09), .06, metal=.5); mat("silk", (.70, .10, .30), .45, "weave", .08); mat("teal2", (.05, .42, .42), .5)
    build(); o = pack([q for q in K.S.objects if q.type == "MESH"]); write(os.path.join(out, id + ".glb"), [(id, o)]); lib.append({"id": id, "es": es, "en": en, "w": 0, "d": 0, **more})
def torus(z, r, t, m, squash=1.0, tilt=0): o = ring(0, 0, z, r, t, m, (tilt, 0, 0), 32); o.scale[2] = squash; return o
def f(): rod((0, 0, 0), (0, 0, .012), .20, M("felt"), .19, 40, .004); rod((0, 0, .01), (0, 0, .15), .115, M("felt"), .098, 36, .02); rod((0, 0, .014), (0, 0, .040), .118, M("band"), .116, 36, .002)
wear("hat", "Sombrero", "Hat", f, at=[0, .90, 0])
def f(): ball(0, 0, .03, .145, .145, .115, M("wool"), 24); torus(0, .142, .026, M("wool2"), 1.3); ball(0, 0, .155, .040, .040, .040, M("wool2"), 14)
wear("beanie", "Gorro de lana", "Woolly hat", f, at=[0, .88, 0])
def f():
    torus(0, .185, .036, M("wool"), 1.1); torus(.030, .178, .030, M("wool2"), 1.0); box(.10, -.200, -.10, .075, .030, .20, M("wool"), .012, 0); box(.10, -.202, -.185, .075, .031, .025, M("wool2"), .004)
wear("scarf", "Bufanda", "Scarf", f, at=[0, .40, 0])
def f():
    for s in (-1, 1): ring(s * .075, 0, 0, .058, .008, M("black"), (math.pi / 2, 0, 0), 28); rod((s * .075, .002, 0), (s * .075, -.002, 0), .054, M("lens"), seg=28, bevel=0); rod((s * .132, 0, .01), (s * .145, .16, .01), .005, M("black"), seg=8, bevel=0)
    rod((-.02, 0, .012), (.02, 0, .012), .006, M("black"), seg=8, bevel=0)
wear("glasses", "Gafas", "Glasses", f, at=[0, .58, .235])
def f():
    for s in (-1, 1): pillow(s * .055, 0, 0, .10, .085, .035, M("silk"), (0, s * .15, 0))
    ball(0, -.010, 0, .021, .018, .021, M("silk"), 14)
wear("bow", "Lazo", "Bow", f, at=[0, .33, .225])
def f():
    n = 24
    for i in range(n): a = math.pi * i / n; b = math.pi * (i + 1) / n; rod((math.cos(a) * .185, 0, math.sin(a) * .185), (math.cos(b) * .185, 0, math.sin(b) * .185), .013, M("black"), seg=8, bevel=0)
    for s in (-1, 1): rod((s * .165, 0, -.01), (s * .215, 0, -.01), .062, M("black"), .055, 24, .008); rod((s * .155, 0, -.01), (s * .168, 0, -.01), .058, M("teal2"), seg=24)
wear("headphones", "Auriculares", "Headphones", f, at=[0, .70, 0])
def f():
    rod((0, 0, 0), (0, 0, .045), .105, M("gold"), .108, 30, .003)
    for i in range(6): a = i * math.pi / 3 + .52; x, y = math.cos(a) * .100, math.sin(a) * .100; rod((x, y, .03), (x * 1.10, y * 1.10, .105), .024, M("gold"), .003, 10, 0); ball(x * 1.11, y * 1.11, .110, .011, .011, .011, M("ruby"), 10)
wear("crown", "Corona", "Crown", f, at=[0, .90, 0])
def f():
    torus(0, .150, .012, M("silk")); [ball(math.cos(a) * .15, math.sin(a) * .15, .012, .032, .032, .020, M("wool2" if k % 2 else "silk"), 12) for k, a in enumerate([i * math.pi / 5 for i in range(10)])]; [ball(math.cos(a) * .15, math.sin(a) * .15, .030, .012, .012, .010, M("gold"), 8) for a in [i * math.pi / 5 for i in range(10)]]
wear("flowers", "Corona de flores", "Flower crown", f, at=[0, .84, 0])
json.dump({"format": 1, "things": lib}, open(os.path.join(out, "library.json"), "w"), ensure_ascii=False, indent=1)
