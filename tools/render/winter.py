# MuseNX2 — SPDX-License-Identifier: MIT
"""Models and renders the Winter Lounge with Blender (pip install bpy): the inside, with its window open to nothing, so that
tools/render/winter_film.py can put behind it a forest where it snows. Original work of the project.
  python tools/render/winter.py OUT [day|night] [--samples N] [--scale S]"""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
WHEN = WHEN or ["day", "night"]
# ---- What the room is: 6.4 m wide, the window in its back wall ----
plaster = material("plaster", (.50, .31, .22), .92, .25, 90); wood = material("floor", (.30, .15, .075), .42, .12, 7, (.35, 9, 1), (.17, .075, .035)); dark = material("frame", (.050, .075, .085), .45, .08, 30)
walnut = material("walnut", (.24, .115, .055), .40, .10, 9, (9, .6, 9), (.12, .05, .025)); brass = material("brass", (.80, .52, .22), .25, Metallic=1.0); black = material("black", (.02, .02, .022), .5)
for i in range(16):  # boards
    y = -3.2 + i * .30
    for k, x in enumerate((-3.4 + .9 * (i % 2), -.6 + .9 * (i % 2), 2.2 + .9 * (i % 2))): box(x, y, -.03, 2.79, .294, .06, wood, .006)
Y = 1.2; WX, WZ, WW, WH = .15, 1.86, 3.9, 1.86  # the window
box(-3.05, Y + .1, 1.6, 2.5, .2, 3.4, plaster, 0); box(3.35, Y + .1, 1.6, 2.5, .2, 3.4, plaster, 0); box(WX, Y + .1, .44, 4.0, .2, 1.0, plaster, 0); box(WX, Y + .1, 3.05, 4.0, .2, .54, plaster, 0)
box(-3.6, -1, 1.6, .2, 5, 3.4, plaster, 0); box(3.7, -1, 1.6, .2, 5, 3.4, plaster, 0); box(0, Y - .02, .07, 7.2, .05, .16, walnut, .01)
for x in (WX - WW / 2, WX + WW / 2): box(x, Y + .03, WZ, .12, .18, WH + .12, dark, .012)
for z in (WZ - WH / 2, WZ + WH / 2): box(WX, Y + .03, z, WW + .12, .18, .12, dark, .012)
for x in (WX - WW / 6, WX + WW / 6): box(x, Y + .05, WZ, .075, .10, WH, dark, .01)
box(WX, Y + .05, WZ + .42, WW, .08, .05, dark, .01); box(WX, Y - .14, WZ - WH / 2 - .10, WW + .5, .42, .07, walnut, .015)
snow = material("snow", (.92, .95, 1), .85, .5, 14, Subsurface_Weight=.3)
for i in range(26): ball(WX - WW / 2 + .1 + i * WW / 26, Y + .16, WZ - WH / 2 + .07, .13, .08, .05 + .035 * random.random(), snow, 20)

# ---- Curtains, sofa, cushions, a blanket ----
linen = material("linen", (.62, .53, .43), .95, .35, 260)
for side in (-1, 1):
    n, m = 90, 12; verts, faces = [], []
    for i in range(n + 1):
        for j in range(m + 1): u, v = i / n, j / m; verts.append((WX + side * (WW / 2 + .02 + u * .56), Y - .20 + .055 * math.sin(u * 40) * (.6 + .4 * v), .10 + v * 2.95))
    for i in range(n):
        for j in range(m): a = i * (m + 1) + j; faces.append((a, a + 1, a + m + 2, a + m + 1))
    me = bpy.data.meshes.new("c"); me.from_pydata(verts, [], faces); o = bpy.data.objects.new("c", me); S.collection.objects.link(o); q = o.modifiers.new("t", "SOLIDIFY"); q.thickness = .012; finish(o, linen)
rod((WX - 2.7, Y - .2, 3.02), (WX + 2.7, Y - .2, 3.02), .022, brass)
velvet = material("velvet", (.030, .155, .165), .75, .15, 120, Sheen_Weight=1.0, Sheen_Roughness=.35, Sheen_Tint=(.45, .85, .85, 1))
sx, sy = -2.15, .30
box(sx, sy, .36, 1.75, .86, .24, velvet, .07); box(sx, sy + .36, .74, 1.75, .24, .74, velvet, .10)
for k in (-1, 1): box(sx + k * .93, sy - .02, .52, .22, .92, .52, velvet, .10); box(sx + k * .42, sy - .06, .54, .82, .78, .19, velvet, .075); [rod((sx + k * .80, sy + q, 0), (sx + k * .76, sy + q * .95, .25), .018, brass, .026) for q in (-.34, .34)]
mustard = material("mustard", (.72, .36, .045), .95, .6, 60, (1, 1, 3)); cream = material("cream", (.80, .70, .56), .95, .5, 90); rust = material("rust", (.50, .115, .045), .9, .4, 160)
fluff = bpy.data.materials.new("fluff"); fluff.use_nodes = True; fluff.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (.86, .78, .66, 1); fluff.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = .8
pillow(sx - .48, sy + .10, .88, .50, .48, .22, mustard, (-.28, .12, .15)); pillow(sx - .10, sy + .02, .84, .44, .42, .20, cream, (-.35, -.18, -.12), fluff); pillow(sx + .62, sy + .10, .87, .48, .46, .21, rust, (-.28, -.1, -.2))
# ---- A lamp of paper by the sofa, and another on the shelf ----
lamp(-3.18, .62, 1.72, .27, .34, 70); rod((-3.18, .62, 0), (-3.18, .62, 1.62), .014, brass); rod((-3.18, .62, 0), (-3.18, .62, .03), .17, brass)
# ---- The shelf at the right: books, a plant, a radio, a clock ----
rx = 2.98
for z in (.62, 1.18, 1.74, 2.30): box(rx, .92, z, 1.02, .34, .045, walnut, .008)
for x in (rx - .50, rx + .50): box(x, .92, 1.3, .045, .34, 2.6, walnut, .008)
box(rx, 1.08, 1.3, 1.0, .02, 2.6, walnut, 0)
tones = [(.42, .07, .05), (.05, .18, .24), (.62, .38, .10), (.12, .22, .13), (.70, .62, .50), (.22, .09, .16), (.045, .07, .13)]
covers = [material(f"book{i}", c, .6, .1, 200) for i, c in enumerate(tones)]
for z, a, b in ((1.20, -.44, .10), (1.76, -.10, .44), (.64, -.44, .44)):
    x = rx + a
    while x < rx + b:
        w, h = .028 + .03 * random.random(), .28 + .15 * random.random(); box(x + w / 2, .90, z + .02 + h / 2, w * .94, .22, h, random.choice(covers), .004); x += w
lamp(rx + .30, .86, 1.45, .12, .15, 14); rod((rx + .30, .86, 1.20), (rx + .30, .86, 1.40), .035, material("ceramic", (.10, .22, .24), .3), .02)
plant(rx - .22, .86, 2.33, .24, 18, (.80, .74, .66)); plant(2.05, .55, 0, .62, 30, (.62, .30, .18)); plant(WX - 1.35, Y - .16, WZ - WH / 2 - .06, .17, 16, (.12, .24, .27))
box(rx + .18, .84, 1.88, .40, .16, .21, rust, .03); ball(rx + .28, .755, 1.89, .055, .02, .055, brass); ball(rx + .10, .755, 1.89, .085, .012, .085, black)
# ---- A rug, a low table with a cup, books and a candle ----
rugc = bpy.data.materials.new("rugh"); rugc.use_nodes = True; t = rugc.node_tree; b = t.nodes["Principled BSDF"]; b.inputs["Roughness"].default_value = .9; geo, sep, wv, mix = t.nodes.new("ShaderNodeNewGeometry"), t.nodes.new("ShaderNodeVectorMath"), t.nodes.new("ShaderNodeMath"), t.nodes.new("ShaderNodeMixRGB")
sep.operation = "LENGTH"; sc = t.nodes.new("ShaderNodeVectorMath"); sc.operation, sc.inputs[1].default_value, sc.inputs[2].default_value = "MULTIPLY_ADD", (1 / 1.75, 1 / .95, 0), (-.25 / 1.75, .95 / .95, 0); wv.operation, wv.inputs[1].default_value = "PINGPONG", .16; gt = t.nodes.new("ShaderNodeMath"); gt.operation, gt.inputs[1].default_value = "GREATER_THAN", .112
t.links.new(geo.outputs["Position"], sc.inputs[0]); t.links.new(sc.outputs[0], sep.inputs[0]); t.links.new(sep.outputs["Value"], wv.inputs[0]); t.links.new(wv.outputs[0], gt.inputs[0]); t.links.new(gt.outputs[0], mix.inputs[0]); mix.inputs[1].default_value, mix.inputs[2].default_value = (.74, .64, .50, 1), (.42, .10, .05, 1); t.links.new(mix.outputs[0], b.inputs["Base Color"])
bpy.ops.mesh.primitive_circle_add(vertices=96, radius=1, fill_type="NGON", location=(.25, -.95, .02)); rug = bpy.context.object; rug.scale = (1.75, .95, 1); bpy.ops.object.transform_apply(location=False, scale=True); finish(rug, cream); hair(rug, rugc, 9000, .035, 22, .8)
tx, ty = -1.35, -1.05
bpy.ops.mesh.primitive_cylinder_add(vertices=80, radius=.42, depth=.05, location=(tx, ty, .42)); finish(bpy.context.object, walnut, .015); [rod((tx + math.cos(a) * .30, ty + math.sin(a) * .30, 0), (tx + math.cos(a) * .22, ty + math.sin(a) * .22, .40), .016, walnut, .022) for a in (.5, 2.6, 4.7)]
box(tx - .12, ty + .04, .465, .27, .20, .035, covers[1], .005, .2); box(tx - .11, ty + .04, .498, .24, .18, .030, covers[2], .005, -.1); cup(tx + .17, ty - .10, .445)
rod((tx - .10, ty + .04, .513), (tx - .10, ty + .04, .60), .032, material("wax", (.92, .84, .68), .5, Subsurface_Weight=.6)); flame = material("flame", (1, .7, .3), .5, Emission_Color=(1, .52, .16, 1), Emission_Strength=22); ball(tx - .10, ty + .04, .632, .009, .009, .024, flame, 20)
l = bpy.data.objects.new("candle", bpy.data.lights.new("candle", "POINT")); S.collection.objects.link(l); l.location, l.data.shadow_soft_size, l.data.color = (tx - .10, ty + .04, .68), .02, (1, .50, .18); lamps.append((l, 3.2))
# ---- Small lights round the window ----
bulb = material("tiny", (1, .8, .5), .4, Emission_Color=(1, .60, .26, 1), Emission_Strength=26); cable = material("cable", (.03, .05, .035), .7); pts = []
for i in range(61): u = i / 60; pts.append((WX - 2.1 + 4.2 * u, Y - .10, 2.90 - .16 * abs(math.sin(u * math.pi * 4))))
wire(pts, .006, cable); [ball(p[0], p[1] - .012, p[2] - .035, .016, .016, .024, bulb, 16) for p in pts[1::3]]
# ---- Three pictures on the left wall's front ----
def frame(x, z, w, h, c1, c2): box(x, Y - .02, z, w, .035, h, walnut, .006); box(x, Y - .04, z, w * .84, .01, h * .86, material("pic", c1, .8), 0); ball(x + w * .1, Y - .046, z + h * .08, w * .17, .004, w * .17, material("sun", c2, .8), 32); box(x, Y - .048, z - h * .26, w * .84, .004, h * .30, material("hill", tuple(v * .45 for v in c1), .8), 0)
frame(-2.55, 2.12, .44, .56, (.70, .45, .28), (.92, .82, .60)); frame(-3.05, 2.36, .34, .42, (.12, .26, .30), (.86, .50, .24))

camera((.15, -5.9, 1.30), (.15, 1, 1.18), 41, 4.9, .55)
window = area((WX, Y + .5, WZ + .2), (WX, -3, .4), 3.8, 1.9, (.62, .78, 1)); front = area((-2.4, -5.2, 3.6), (0, 0, .8), 2.6, 2.0, (1, .80, .60))
for when in WHEN:
    night = when == "night"
    window.data.energy, window.data.color, front.data.energy = (45, (.36, .52, 1), 55) if night else (330, (.70, .84, 1), 190)
    shot(when, (.10, .15, .32) if night else (.60, .74, 1), .35 if night else .75, 1.5 if night else .75, 3.2 if night else 1.5, .55 if night else .30)
