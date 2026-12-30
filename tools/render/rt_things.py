# MuseNX2 — SPDX-License-Identifier: MIT
"""The things of the 3D library.   python tools/render/rt_things.py assets/things3d"""
import json, math, sys
from rt_kit import *
import rt_kit as K
out = sys.argv[1]; os.makedirs(out, exist_ok=True); M = lambda n: MATS[n]["m"]; lib = []
def colours():
    usual(); mat("mustard", (.70, .40, .07), .95, "weave", .3); mat("rust", (.55, .17, .07), .95, "weave", .3); mat("rug", (.72, .62, .48), 1, "knit", .30); mat("rug2", (.80, .36, .16), 1, "knit", .30); mat("teal", (.06, .30, .30), .95, "weave", .3); mat("glass", (.30, .45, .50), .12); mat("water", (.08, .34, .46), .1, glow=(.03, .16, .22)); mat("neon", (1, .3, .5), .5, glow=(3.0, .30, .9)); mat("flame", (1, .7, .3), .5, glow=(3.5, 1.7, .45)); mat("wax", (.86, .80, .68), .6); mat("paper", (.90, .55, .28), .9, glow=(1.1, .42, .12), both=True)
    mat("art", (.10, .30, .38), .8); mat("art2", (.85, .45, .25), .8); mat("screen", (.05, .12, .22), .3, glow=(.10, .42, .85)); mat("fish", (.95, .40, .08), .5); mat("sand", (.70, .56, .36), 1); mat("earth", (.08, .26, .45), .45); mat("land", (.18, .38, .14), .8)
def thing(id, es, en, build, touch="jump", w=.4, d=.4, **more):
    reset(seed=len(lib) + 3); colours(); build(); o = pack([q for q in K.S.objects if q.type == "MESH"]); c = o.data.color_attributes.new("ao", "FLOAT_COLOR", "CORNER"); o.data.color_attributes.active_color = c; o.data.attributes.render_color_index = 0
    bpy.ops.mesh.primitive_plane_add(size=8, location=(0, 0, -.004)); bpy.context.object.hide_render = "hangs" in more
    bg = K.S.world.node_tree.nodes["Background"]; K.S.world.light_settings.distance = .5; K.S.cycles.samples = 24; bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.context.view_layer.objects.active = o; bpy.ops.object.bake(type="AO", target="VERTEX_COLORS")
    a = np.empty(len(c.data) * 4, np.float32); c.data.foreach_get("color", a); a[0::4] = np.clip(.30 + .72 * a[0::4], 0, 1); c.data.foreach_set("color", a); write(os.path.join(out, id + ".glb"), [(id, o)]); lib.append({"id": id, "es": es, "en": en, "touch": touch, "height": round(max(v.co.z for v in o.data.vertices), 2), "w": w, "d": d, **more})
warm = [1, .58, .28]
thing("plant", "Planta", "Plant", lambda: plant(0, 0, .60, 15))
thing("monstera", "Planta grande", "Big plant", lambda: plant(0, 0, 1.0, 19, seed=8), w=.6, d=.6)
def f():  floorlamp(0, 0, 1.45)
thing("floor-lamp", "Lámpara de pie", "Floor lamp", f, "switch", .3, .3, lamp={"at": [0, 1.45, 0], "color": warm, "power": 1.0})
def f(): tablelamp(0, 0, 0)
thing("table-lamp", "Lámpara de mesa", "Table lamp", f, "switch", .2, .2, lamp={"at": [0, .29, 0], "color": warm, "power": .5})
def f(): b = here(); pendant(0, 0, 0, top=.9); [setattr(o, "location", o.location) for o in ()]
thing("pendant", "Lámpara de techo", "Pendant lamp", f, "switch", 0, 0, hangs=True, lamp={"at": [0, -.06, 0], "color": warm, "power": .8})
def f(): sofa(0, 0, 0, 1.0, "mustard")
thing("armchair", "Butaca", "Armchair", f, "go", 1.0, .9, spot="sit", seat=.50)
def f(): sofa(0, 0, 0, 1.9, "teal"); pillow(-.6, -.06, .62, .40, .36, .15, M("mustard"), (-.3, 0, .2))
thing("sofa", "Sofá", "Sofa", f, "go", 1.9, .9, spot="sit", seat=.50)
def f(): rod((0, 0, .04), (0, 0, .36), .24, M("rust"), .26, 28, .04); rod((0, 0, 0), (0, 0, .05), .20, M("oak"), seg=24)
thing("pouf", "Puf", "Pouf", f, "go", .5, .5, spot="sit", seat=.37)
thing("table", "Mesa baja", "Low table", lambda: table(0, 0, .95, .55, .37, "walnut", "dark"), "none", .95, .55)
thing("side-table", "Mesita redonda", "Side table", lambda: table(0, 0, .48, h=.46, round_=True), "none", .48, .48)
def f(): rod((0, 0, 0), (0, 0, .014), 1.0, M("rug"), seg=48, bevel=.006); rod((0, 0, .012), (0, 0, .018), .74, M("rug2"), seg=48, bevel=0); rod((0, 0, .016), (0, 0, .022), .52, M("rug"), seg=48, bevel=0)
thing("rug", "Alfombra", "Rug", f, "none", 0, 0)
thing("shelf", "Estantería", "Shelf", lambda: shelf(0, 0, .95, 1.7, .28, 5, 0, "oak", 6), "none", .95, .3)
def f(): books(0, 0, 0, 4, seed=3); mug(.02, 0, .128)
thing("books", "Libros y taza", "Books and mug", f, "jump", .2, .2)
thing("cushion", "Cojín", "Cushion", lambda: pillow(0, 0, .09, .46, .44, .19, M("rust"), (math.pi / 2, 0, .3)), "jump", .4, .4)
def f(): rod((0, 0, 0), (0, 0, .014), .075, M("brass"), seg=24); rod((0, 0, .01), (0, 0, .15), .034, M("wax"), .032, 18); rod((0, 0, .148), (0, 0, .165), .003, M("dark"), seg=6, bevel=0); ball(0, 0, .190, .012, .012, .028, M("flame"), 12)
thing("candle", "Vela", "Candle", f, "switch", .1, .1, lamp={"at": [0, .22, 0], "color": [1, .5, .18], "power": .22})
def f(): frame(0, 0, 0, .62, .46, "art"); ball(-.10, -.022, .05, .085, .005, .085, M("cream")); box(0, -.020, -.13, .55, .006, .13, M("art2"), 0)
thing("picture", "Cuadro", "Picture", f, "none", 0, 0, hangs=True)
def f():
    rod((0, .02, 0), (0, -.012, 0), .17, M("oak"), seg=40, bevel=.008); rod((0, -.010, 0), (0, -.016, 0), .150, M("cream"), seg=40, bevel=0); rod((0, -.02, 0), (.055, -.02, .06), .006, M("dark"), seg=6); rod((0, -.022, 0), (-.02, -.022, .115), .004, M("dark"), seg=6)
    for i in range(12): a = i * math.pi / 6; box(math.sin(a) * .128, -.018, math.cos(a) * .128, .006 + .006 * (i % 3 == 0), .003, .018, M("dark"), 0).rotation_euler[1] = a
thing("clock", "Reloj de pared", "Wall clock", f, "spin", 0, 0, hangs=True)
def f():
    box(0, 0, .13, .40, .15, .22, M("walnut"), .025); rod((-.09, -.077, .13), (-.09, -.084, .13), .07, M("dark"), seg=24, bevel=0); box(.09, -.080, .17, .13, .008, .045, M("cream"), 0); [rod((x, -.075, .085), (x, -.095, .085), .017, M("brass"), seg=14) for x in (.055, .125)]; rod((.15, .03, .24), (.24, .03, .48), .004, M("brass"), .003, 6)
thing("radio", "Radio", "Radio", f, "jump", .3, .15)
def f():
    n = 26; v = [((16 * math.sin(t) ** 3) / 17 * .24, (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)) / 17 * .24) for t in [2 * math.pi * i / n for i in range(n)]]
    for i in range(n): rod((v[i][0], 0, v[i][1]), (v[(i + 1) % n][0], 0, v[(i + 1) % n][1]), .013, M("neon"), seg=8, bevel=0)
thing("neon", "Neón", "Neon sign", f, "switch", 0, 0, hangs=True, lamp={"at": [0, 0, .15], "color": [1, .16, .42], "power": .7})
def f():
    rod((0, 0, .0), (0, 0, .02), .10, M("dark"), seg=20); [ring(0, 0, z, r, .004, M("dark"), seg=24) for z, r in ((.06, .10), (.13, .135), (.20, .145), (.27, .135), (.34, .10))]
    v, f_, n = [], [], 24
    for j in range(9):
        z = .04 + .32 * j / 8; r = .145 * math.sin(math.pi * (.16 + .68 * j / 8)) ** .55
        for i in range(n): a = 2 * math.pi * i / n; v.append((math.cos(a) * r, math.sin(a) * r, z))
    for j in range(8):
        for i in range(n): a = j * n + i; b = j * n + (i + 1) % n; f_.append((a, b, b + n, a + n))
    mesh(v, f_, M("paper")); rod((0, 0, .35), (0, 0, .38), .06, M("dark"), seg=18)
thing("lantern", "Farolillo", "Lantern", f, "switch", .25, .25, lamp={"at": [0, .20, 0], "color": [1, .45, .16], "power": .5})
def f():
    box(0, 0, .02, .62, .30, .04, M("dark"), .008); box(0, 0, .19, .58, .26, .29, M("water"), .004); box(0, 0, .055, .585, .265, .03, M("sand"), 0); box(0, 0, .36, .62, .30, .035, M("dark"), .008)
    for x, z, s in ((-.16, .22, 1), (.06, .15, .8), (.18, .27, .9)): ball(x, -.134, z, .035 * s, .008, .020 * s, M("fish"), 12); mesh([(x + .03 * s, -.136, z), (x + .058 * s, -.136, z + .02 * s), (x + .058 * s, -.136, z - .02 * s)], [(0, 1, 2)], M("fish"))
thing("aquarium", "Acuario", "Aquarium", f, "switch", .6, .3, lamp={"at": [0, .25, .25], "color": [.15, .6, .9], "power": .35})
def f(): rod((0, 0, 0), (0, 0, .02), .09, M("walnut"), seg=24); rod((0, 0, .02), (0, 0, .07), .012, M("brass"), seg=10); ball(0, 0, .19, .12, .12, .12, M("earth"), 24); ring(0, 0, .19, .135, .006, M("brass"), (math.pi / 2, .4, 0), 30); [ball(math.cos(a) * .045, math.sin(a) * .045, .19 + z, .085, .085, .05, M("land"), 14) for a, z in ((.4, .04), (2.6, -.03), (4.3, .03))]
thing("globe", "Globo terráqueo", "Globe", f, "spin", .2, .2)
def f(): box(0, 0, .44, 1.2, .56, .035, M("oak"), .008); [rod((s * .52, t * .22, 0), (s * .50, t * .20, .43), .018, M("dark"), seg=8) for s in (-1, 1) for t in (-1, 1)]; box(0, .10, .72, .62, .03, .36, M("dark"), .010); box(0, .083, .72, .59, .004, .33, M("screen"), 0); box(0, .12, .51, .05, .04, .10, M("dark"), 0); box(0, -.12, .468, .36, .12, .016, M("dark"), .004)
thing("desk", "Escritorio", "Desk", f, "switch", 1.2, .56, lamp={"at": [0, .75, .2], "color": [.25, .55, 1], "power": .3})
json.dump({"format": 1, "things": lib}, open(os.path.join(out, "library.json"), "w"), ensure_ascii=False, indent=1)
