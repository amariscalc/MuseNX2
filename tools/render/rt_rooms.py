# MuseNX2 — SPDX-License-Identifier: MIT
"""The three rooms in real time.   python tools/render/rt_rooms.py loft|studio|bedroom assets/rooms/ID [--quick]"""
import math, sys
from rt_kit import *
import rt_kit as K
which, folder, quick = sys.argv[1], sys.argv[2], "--quick" in sys.argv
X0, X1, Y0, Y1, TOP = -3.0, 3.0, -2.6, 2.3, 2.75
M = lambda n: MATS[n]["m"]

def shell(back, left, right, hole, floor="floor", ceiling="cream", skirting="cream"):
    x0, x1, z0, z1 = hole; t = .12
    box(0, (Y0 + Y1) / 2, -.03, X1 - X0 + .3, Y1 - Y0 + .3, .06, M(floor), 0); box(0, (Y0 + Y1) / 2, TOP + .03, X1 - X0 + .3, Y1 - Y0 + .3, .06, M(ceiling), 0)
    box(X0 - t / 2, (Y0 + Y1) / 2, TOP / 2, t, Y1 - Y0, TOP, M(left), 0); box(X1 + t / 2, (Y0 + Y1) / 2, TOP / 2, t, Y1 - Y0, TOP, M(right), 0)
    y = Y1 + t / 2
    for a, b, c, d in ((X0, x0, 0, TOP), (x1, X1, 0, TOP), (x0, x1, 0, z0), (x0, x1, z1, TOP)):
        if b - a > .01 and d - c > .01: box((a + b) / 2, y, (c + d) / 2, b - a, t, d - c, M(back), 0)
    for a, b in ((X0, X1),): box((a + b) / 2, Y1 - .012, .05, b - a, .024, .10, M(skirting), .004, seg=1)
    for s in (-1, 1): box((X1 - .012) * s, (Y0 + Y1) / 2, .05, .024, Y1 - Y0, .10, M(skirting), .004, seg=1)
def window(hole, across, down, m="dark", sill="oak", bar=.045):
    x0, x1, z0, z1 = hole; y = Y1 + .06
    for i in range(across + 1): box(x0 + (x1 - x0) * i / across, y, (z0 + z1) / 2, bar, .07, z1 - z0 + bar, M(m), .004, seg=1)
    for j in range(down + 1): box((x0 + x1) / 2, y, z0 + (z1 - z0) * j / down, x1 - x0 + bar, .07, bar, M(m), .004, seg=1)
    box((x0 + x1) / 2, Y1 - .05, z0 - .03, x1 - x0 + .2, .24, .045, M(sill), .008)
flip = lambda p: [round(p[0], 3), round(p[2], 3), round(-p[1], 3)]
def lamp3(p, color=(1, .58, .28), r=1.0): return {"at": flip(p), "color": list(color), "size": r}
def spot(i, do, at, turn, frm=None, **more): return {"id": i, "do": do, "at": flip(at), "turn": round(math.degrees(turn)), **({"from": flip((*frm, 0))[0::2]} if frm else {}), **more}

reset(); usual(); world = {"floor": [X0 + .25, -Y1 + .25, X1 - .25, 1.75], "camera": {"at": [0, 1.42, 5.7], "look": [0, 1.02, -.4], "fov": 27}}
if which == "loft":
    mat("brick", (.62, .27, .17), .95, "brick", .95); mat("rug", (.72, .62, .48), 1, "knit", .30); mat("rug2", (.80, .36, .16), 1, "knit", .30); mat("mustard", (.70, .40, .07), .95, "weave", .3); mat("rust", (.55, .17, .07), .95, "weave", .3); mat("art1", (.85, .45, .25), .8, glow=None); mat("linen", (.74, .69, .60), .95, "weave", .4, both=True); mat("sky1", (.10, .30, .38), .8)
    hole = (-2.55, 1.0, .62, 2.42); shell("wall", "brick", "wall", hole); window(hole, 4, 1)
    sofa(-1.25, 1.62, 0, 2.2)
    pillow(-1.98, 1.52, .66, .44, .40, .17, M("mustard"), (-.30, 0, .30)); pillow(-.52, 1.52, .66, .42, .38, .16, M("rust"), (-.28, .1, -.28))
    rod((-1.0, .15, 0), (-1.0, .15, .014), 1.18, M("rug"), seg=48, bevel=.006); rod((-1.0, .15, .012), (-1.0, .15, .018), .86, M("rug2"), seg=48, bevel=0); rod((-1.0, .15, .016), (-1.0, .15, .022), .62, M("rug"), seg=48, bevel=0)
    table(-1.25, .52, .98, .55, .37, "walnut", "dark"); books(-1.50, .54, .37, 3); mug(-1.05, .50, .37)
    l1 = floorlamp(.62, 1.98, 1.55); shelf(2.35, 2.12, 1.05, 2.0, .30, 5, 0, "oak", 3)
    sofa(2.02, .72, -.80, 1.02, "mustard"); pillow(2.06, .80, .62, .40, .34, .15, M("linen"), (-.3, 0, -.80))
    plant(-2.62, 1.95, .95, 17, seed=5); plant(1.45, 2.02, .50, 13, seed=8); plant(0, 0, .22, 11, z=.37, seed=9, solid=False) if False else None
    frame(1.62, Y1 - .02, 1.72, .50, .66, "art1"); ball(1.62, Y1 - .045, 1.80, .11, .006, .11, M("cream")); box(1.62, Y1 - .042, 1.56, .43, .006, .16, M("sky1"), 0)
    frame(X0 + .02, .35, 1.62, .62, .46, "sky1", math.pi / 2); frame(X0 + .02, 1.05, 1.75, .36, .46, "art1", math.pi / 2)
    box(-2.70, -.05, .26, .42, 1.30, .46, M("walnut"), .012); block(-2.70, -.05, .45, 1.35); l3 = tablelamp(-2.70, .38, .49); box(-2.70, -.22, .53, .36, .40, .07, M("dark"), .01); rod((-2.70, -.22, .565), (-2.70, -.22, .572), .15, M("b1"), seg=28, bevel=0); plant(-2.72, -.55, .26, 11, z=.49, seed=9, solid=False)
    l2 = [pendant(x, .1, 2.05) for x in (-.15, .55)]; hanging(-2.30, 1.7, 2.35, .38, 11, 4); hanging(.72, 2.05, 2.45, .30, 10, 6)
    curtain(1.20, Y1 - .10, .05, 2.60, .50, "linen"); curtain(-2.78, Y1 - .10, .05, 2.60, .34, "linen")
    day = [sun((.42, -1, -.62), 4.2), portal((-.8, Y1 + .5, 1.6), (-.8, 0, .8), 3.5, 1.9, 190, (.74, .86, 1)), portal((0, -4.6, 2.6), (0, 0, .8), 5, 2, 26, (1, .93, .85))]
    world.update(view="city", window=[hole[0], hole[2], hole[1], hole[3], -Y1 - .06], ambience="city", ambienceX=.3, glass=.10,
        lamps=[lamp3(l1), *map(lamp3, l2), lamp3(l3, r=.7)], sun=[-.42, .62, -1], start=[.55, .75],
        spots=[spot("sofa", "sit", (-1.25, 1.34, .56), 0, (-1.95, .95)), spot("armchair", "sit", (1.98, .60, .56), -.80, (1.30, .30)), spot("window", "look", (.30, 1.55, 0), 2.7), spot("records", "play", (-1.86, -.20, 0), -1.45), spot("books", "look", (1.32, 1.42, 0), 2.35), spot("rug", "sleep", (-.35, -.55, 0), .5), spot("middle", "stand", (.55, -.75, 0), 0)])
elif which == "studio":
    mat("wall2", (.10, .16, .20), .95, "plaster", 2); mat("wall3", (.16, .24, .28), .95, "plaster", 2); mat("carpet", (.24, .25, .29), 1, "carpet", .8); mat("screen", (.05, .12, .22), .3, glow=(.10, .42, .85)); mat("line", (.2, .9, .8), .5, glow=(.16, 1.1, .85)); mat("line2", (.9, .5, .2), .5, glow=(1.2, .45, .15)); mat("felt", (.26, .30, .34), 1, "carpet", .5); mat("felt2", (.50, .22, .12), 1, "carpet", .5)
    mat("rug", (.16, .32, .36), 1, "knit", .28); mat("bean", (.62, .28, .10), .95, "weave", .3); mat("neon", (1, .3, .5), .5, glow=(3.2, .32, .95)); mat("guitar", (.52, .20, .06), .3, "grain", .5); mat("linen", (.30, .36, .40), .95, "weave", .4, both=True); mat("white", (.75, .76, .78), .5)
    hole = (-1.15, 1.75, 1.02, 2.38); shell("wall2", "wall3", "wall3", hole, "floor", "wall3", "dark"); window(hole, 3, 1)
    b = here(); box(0, 0, .725, 2.15, .72, .04, M("oak"), .008); [box(s * .98, 0, .355, .05, .62, .70, M("dark"), .006) for s in (-1, 1)]; box(.72, .02, .52, .42, .58, .34, M("walnut"), .008); [box(.72, -.275, .60 - k * .16, .16, .012, .012, M("brass"), 0) for k in (0, 1)]
    box(-.10, .16, 1.09, .86, .035, .50, M("dark"), .012); box(-.10, .140, 1.09, .82, .006, .46, M("screen"), 0); box(-.10, .20, .84, .06, .04, .22, M("dark"), .004); box(-.10, .16, .752, .30, .20, .014, M("dark"), .006)
    for k in range(9): box(-.44 + .02 * (k % 3), .134, 1.26 - k * .042, .10 + .05 * ((k * 7) % 5), .004, .014, M("line" if k % 4 else "line2"), 0).location.x += .05 + .02 * ((k * 5) % 3)
    box(-.10, -.12, .756, .46, .15, .02, M("dark"), .006); [box(-.10 - .20 + .045 * i, -.075 - .038 * j, .770, .036, .029, .012, M("felt" if (i + j) % 5 else "line2"), .002, seg=1) for i in range(10) for j in range(3)]; box(.26, -.12, .756, .07, .11, .026, M("dark"), .012)
    [box(s, .20, .885, .17, .17, .28, M("dark"), .012) for s in (-.72, .52)]; [rod((s, .114, z), (s, .108, z), r, M("felt"), seg=18, bevel=0) for s in (-.72, .52) for z, r in ((.83, .058), (.955, .030))]; mug(.62, -.10, .745, "b1"); group(b, .10, 1.78, 0); block(.10, 1.78, 2.2, .78)
    b = here(); rod((0, 0, .05), (0, 0, .42), .022, M("dark"), seg=10); [rod((0, 0, .07), (math.cos(a) * .27, math.sin(a) * .27, .04), .016, M("dark"), .012, 8) for a in [k * 2 * math.pi / 5 for k in range(5)]]; box(0, 0, .46, .50, .48, .09, M("felt2"), .04, seg=3); box(0, .25, .80, .46, .08, .52, M("felt2"), .04, seg=3); group(b, -.95, .72, -.55); block(-.95, .72, .5, .5)
    shelf(-2.80, 1.05, 1.50, 2.15, .32, 6, math.pi / 2, "walnut", 11, .88); shelf(2.45, 2.12, .95, 2.15, .30, 6, 0, "walnut", 5, .85); l2 = tablelamp(-1.62 + .0, 1.95, .0) if False else None
    b = here(); ball(0, 0, .30, .52, .50, .33, M("bean"), 22); ball(0, .20, .52, .36, .30, .28, M("bean"), 18); group(b, 2.05, .62, -.7); block(2.05, .62, .9, .9)
    b = here(); ball(0, 0, .30, .19, .055, .23, M("guitar"), 20); ball(0, 0, .60, .145, .052, .17, M("guitar"), 18); rod((0, -.056, .46), (0, -.060, .46), .05, M("dark"), seg=18, bevel=0); box(0, -.045, .92, .05, .025, .56, M("walnut"), .006); box(0, -.03, 1.24, .075, .02, .15, M("dark"), .006); group(b, 2.72, -.30, -1.25, .02); [setattr(o, "rotation_euler", o.rotation_euler) for o in ()]; block(2.72, -.3, .35, .4)
    rod((.25, -.25, 0), (.25, -.25, .014), 1.25, M("rug"), seg=48, bevel=.006); l1 = floorlamp(1.62, 1.55, 1.45); l3 = [2.45, 1.9, 2.3]
    for i in range(4):
        for j in range(2): box(X1 - .025, 1.0 - i * .46, 1.62 + j * .46, .05, .42, .42, M("felt" if (i + j) % 2 else "felt2"), .02)
    n = 26; v = [((16 * math.sin(t) ** 3) / 17 * .24, 0, (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)) / 17 * .24) for t in [2 * math.pi * i / n for i in range(n)]]
    for i in range(n): rod((v[i][0] - 2.05, Y1 - .05, v[i][2] + 1.95), (v[(i + 1) % n][0] - 2.05, Y1 - .05, v[(i + 1) % n][2] + 1.95), .013, M("neon"), seg=8, bevel=0)
    bulb(-2.05, Y1 - .25, 1.95, 7, (1, .16, .42), .16); bulb(0.0, 1.55, 1.10, 7, (.25, .55, 1), .16); plant(-1.75, 2.0, .62, 14, seed=5); plant(2.45, 2.1, .30, 11, z=2.15, seed=9, solid=False); frame(-2.05, Y1 - .02, 1.25, .40, .52, "felt2"); frame(X0 + .02, -.35, 1.65, .60, .80, "line", math.pi / 2) if False else None; curtain(-1.32, Y1 - .10, .95, 2.55, .32, "linen", folds=4); curtain(1.92, Y1 - .10, .95, 2.55, .32, "linen", folds=4)
    day = [portal((.3, Y1 + .5, 1.8), (.2, 0, .7), 2.9, 1.5, 230, (.72, .84, 1)), portal((0, -4.6, 2.6), (0, 0, .8), 5, 2, 24, (.8, .9, 1))]
    world.update(view="city", window=[hole[0], hole[2], hole[1], hole[3], -Y1 - .06], ambience="rain", ambienceX=.55, weather="rain", glass=.35,
        lamps=[lamp3(l1), lamp3((-2.05, 2.1, 1.95), (1, .16, .42), 1.3), lamp3((0, 1.75, 1.1), (.25, .55, 1), 1.0)], sun=[-.3, .7, -1], start=[.35, .85],
        spots=[spot("beanbag", "sit", (1.86, .36, .60), -.7, (1.20, .02)), spot("desk", "work", (.05, 1.12, 0), math.pi), spot("window", "look", (1.05, 1.05, 0), 2.9), spot("shelf", "look", (-2.25, .85, 0), -1.5), spot("guitar", "play", (2.15, -.45, 0), 1.35), spot("rug", "sleep", (-.55, -.45, 0), .5), spot("middle", "stand", (.35, -.85, 0), 0)])
else:
    mat("night", (.13, .16, .30), .95, "plaster", 2); mat("night2", (.20, .22, .38), .95, "plaster", 2); mat("sheet", (.70, .70, .78), .95, "weave", .35, both=True); mat("blanket", (.24, .20, .48), 1, "knit", .28, both=True); mat("blanket2", (.78, .55, .28), 1, "knit", .28); mat("rug", (.52, .48, .62), 1, "carpet", .5); mat("star", (1, .85, .5), .6, glow=(1.5, .95, .42)); mat("linen", (.34, .33, .52), .95, "weave", .4, both=True); mat("pink", (.62, .30, .40), .95, "weave", .3); mat("white", (.72, .72, .80), .5, "grain", .7)
    hole = (.05, 2.35, .80, 2.40); shell("night", "night2", "night2", hole, "floor", "night2", "white"); window(hole, 2, 2, "white", "white")
    b = here(); box(0, .98, .55, 1.72, .08, 1.10, M("walnut"), .04, seg=3); box(0, 0, .20, 1.66, 2.0, .20, M("walnut"), .02); box(0, -.02, .39, 1.58, 1.92, .22, M("sheet"), .08, seg=3); cloth(0, -.30, .52, 1.80, 1.44, M("blanket"), .025, drop=.24, n=18); cloth(0, -.72, .545, 1.82, .44, M("blanket2"), .02, drop=.22, n=16)
    pillow(-.40, .74, .60, .64, .44, .19, M("sheet"), (-.95, 0, .06)); pillow(.40, .74, .60, .64, .44, .19, M("sheet"), (-.95, 0, -.08)); pillow(.02, .56, .62, .40, .36, .16, M("pink"), (-.75, 0, .1)); legs(1.5, 1.8, .12, M("dark"), .03, 0); group(b, -1.62, 1.12, 0); block(-1.62, 1.12, 1.76, 2.1)
    b = here(); box(0, 0, .25, .44, .38, .44, M("white"), .015); [box(0, -.195, .16 + k * .19, .36, .012, .15, M("white"), .006) for k in (0, 1)]; [ball(0, -.21, .16 + k * .19, .014, .014, .014, M("brass"), 10) for k in (0, 1)]; group(b, -.42, 2.02, 0); block(-.42, 2.02, .46, .42); l1 = tablelamp(-.42, 2.02, .47, 15); books(-.32, 1.90, .47, 2) if False else None
    b = here(); box(0, 0, 1.05, .56, 1.10, 2.05, M("white"), .015); [box(-.285, s * .27, 1.05, .015, .50, 1.92, M("white"), .008) for s in (-1, 1)]; [ball(-.30, s * .05, 1.05, .016, .016, .016, M("brass"), 10) for s in (-1, 1)]; group(b, 2.70, .55, 0); block(2.70, .55, .6, 1.15)
    b = here(); [rod((0, 0, .78), (math.cos(a) * .30, math.sin(a) * .30, 0), .013, M("oak"), .010, 8) for a in (.4, 2.5, 4.6)]; rod((-.02, -.26, .74), (.04, .30, 1.06), .050, M("cream"), .062, 18); rod((-.03, -.33, .70), (-.02, -.25, .745), .030, M("brass"), .034, 14); rod((.038, .28, 1.05), (.044, .33, 1.08), .068, M("brass"), .068, 18); group(b, 1.50, 1.70, -.35); block(1.50, 1.70, .5, .5)
    rod((.55, -.25, 0), (.55, -.25, .02), 1.05, M("rug"), seg=48, bevel=.010); plant(2.68, 2.02, .60, 14, seed=5); plant(-2.72, -.15, .45, 13, seed=6); b = here(); ball(0, 0, .19, .30, .30, .20, M("pink"), 20); group(b, 1.55, .35, 0); block(1.55, .35, .55, .55)
    for i in range(23):
        u = i / 22; x = X0 + .15 + u * 2.75; z = 2.45 - .22 * math.sin(u * math.pi * 3) ** 2; ball(x, Y1 - .05, z - .035, .021, .021, .028, M("star"), 8)
        if i < 22: u2 = (i + 1) / 22; rod((x, Y1 - .05, z), (X0 + .15 + u2 * 2.75, Y1 - .05, 2.45 - .22 * math.sin(u2 * math.pi * 3) ** 2), .004, M("dark"), seg=5, bevel=0)
    for i in range(4): bulb(X0 + .5 + i * .72, Y1 - .20, 2.32, 2.6, (1, .62, .28), .12)
    b = here(); [rod((x, 0, 0), (x, 0, h), .003, M("dark"), seg=5, bevel=0) for x, h in ((-.28, .5), (0, .72), (.26, .44))]
    for x, h, r in ((-.28, 0, .075), (0, 0, .09), (.26, 0, .065)):
        v = [(math.sin(k * math.pi / 5) * (r if k % 2 == 0 else r * .45) + x, 0, math.cos(k * math.pi / 5) * (r if k % 2 == 0 else r * .45)) for k in range(10)]; mesh([(p[0], -.012, p[2]) for p in v] + [(p[0], .012, p[2]) for p in v] + [(x, -.03, 0), (x, .03, 0)], [(20, k, (k + 1) % 10) for k in range(10)] + [(21, 10 + (k + 1) % 10, 10 + k) for k in range(10)], M("star"), smooth=False)
    group(b, 1.35, .75, 0, 2.03); frame(-1.62, Y1 - .02, 1.72, .80, .52, "linen", 0, "white"); ball(-1.42, Y1 - .042, 1.80, .10, .005, .10, M("cream"), 20); curtain(-.10, Y1 - .10, .05, 2.60, .34, "linen", folds=4); curtain(2.52, Y1 - .10, .05, 2.60, .34, "linen", folds=4)
    day = [sun((-.62, -1, -.72), 3.2, (1, .92, .80)), portal((1.2, Y1 + .5, 1.6), (.3, 0, .7), 2.3, 1.6, 170, (.70, .80, 1)), portal((0, -4.6, 2.6), (0, 0, .8), 5, 2, 20, (.85, .9, 1))]
    world.update(view="hills", window=[hole[0], hole[2], hole[1], hole[3], -Y1 - .06], ambience="night", ambienceX=.75, hours="night", glass=.12,
        lamps=[lamp3(l1), lamp3((-1.6, 2.1, 2.35), (1, .62, .28), 1.5)], sun=[.62, .72, -1], start=[.6, .85],
        spots=[spot("bed", "sleep", (-1.55, .45, .60), .15, (-.42, .45)), spot("bedside", "sit", (-.98, .30, .55), .9, (-.42, .20)), spot("pouf", "sit", (1.55, .33, .37), 0, (1.45, -.35)), spot("telescope", "look", (1.22, 1.15, 0), 2.75), spot("window", "look", (.65, 1.55, 0), 2.9), spot("rug", "sit", (.55, -.30, .02), 0), spot("middle", "stand", (.6, -.85, 0), 0)])
print("BLOCKS", len(K.BLOCKS)); room(folder, world, day, quick)
