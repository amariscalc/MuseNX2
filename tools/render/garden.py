# MuseNX2 — SPDX-License-Identifier: MIT
"""The Glasshouse: plants, a bench and a hammock under a glass roof in the sun of the morning. Original work of the project.
  python tools/render/garden.py OUT [--samples N] [--scale S]"""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
tile, tile2, grout = material("tile", (.52, .23, .13), .55, .15, 30, second=(.42, .17, .09)), material("tile2", (.62, .32, .19), .55, .15, 30), material("grout", (.40, .34, .28), .95)
paint = material("paint", (.78, .80, .74), .45, .05, 30); oak = material("oak", (.50, .30, .15), .5, .12, 9, (.6, 9, 9), (.34, .18, .08)); brass = material("brass", (.80, .52, .22), .25, Metallic=1.0); clay, zinc = material("clay", (.55, .24, .13), .85, .2, 40), material("zinc", (.42, .46, .47), .4, .1, 20, Metallic=.8)
box(0, -1, -.06, 9, 6, .06, grout, 0)
for i in range(26):
    for k in range(18): box(-4 + i * .32 + (.16 if k % 2 else 0), -3.6 + k * .30, -.02, .308, .288, .03, tile if random.random() < .8 else tile2, .006)
Y = 1.3
for i in range(11): box(-3.6 + i * .72, Y, 1.7, .055, .08, 3.4, paint, .008)
for z in (.50, 1.55, 2.62): box(0, Y, z, 7.6, .07, .05, paint, .008)
box(0, Y, .24, 7.6, .16, .50, material("wall", (.70, .62, .52), .9, .5, 60), .01); box(0, Y - .10, .51, 7.6, .30, .04, oak, .008)
for i in range(6): x = -3.6 + i * 1.44; rod((x, Y, 2.62), (x, -3.2, 3.9), .035, paint)
for q in (.0, -1.5, -3): box(0, q, 2.62 + (Y - q) * .285, 7.6, .05, .06, paint, .008)
# ---- Benches with pots, hanging baskets, a watering can, a chair ----
def bench(x, y, w):
    box(x, y, .72, w, .46, .05, oak, .01); box(x, y, .30, w * .94, .40, .035, oak, .01); [rod((x + a * w * .46, y + b * .19, 0), (x + a * w * .46, y + b * .19, .70), .022, zinc) for a in (-1, 1) for b in (-1, 1)]
bench(-2.35, .75, 1.7); bench(2.45, .75, 1.7)
def flowers(x, y, z, size, tone, n=9):
    plant(x, y, z, size, 16, (.55, .24, .13)); petal, heart = material("petal", tone, .6, Subsurface_Weight=.3), material("heart", (.85, .50, .06), .8)
    for i in range(n):
        a, r = i * 2.4, size * (.20 + .55 * (i / n)); c = Vector((x + math.cos(a) * r, y + math.sin(a) * r * .8 - .04, z + size * (1.55 - .40 * i / n))); rod((x, y, z + size * .55), c, size * .012, material("stem", (.10, .26, .07), .7))
        for k in range(6): b = k * math.pi / 3; p = ball(c.x + math.cos(b) * size * .085, c.y - size * .02, c.z + math.sin(b) * size * .085, size * .075, size * .025, size * .050, petal, 16); p.rotation_euler[1] = -b
        ball(c.x, c.y - size * .045, c.z, size * .045, size * .03, size * .045, heart, 16)
flowers(-2.95, .72, .745, .34, (.88, .22, .30)); plant(-2.42, .76, .745, .30, 24, (.80, .74, .66)); flowers(-1.85, .70, .745, .30, (.90, .70, .85)); flowers(1.90, .72, .745, .32, (.96, .74, .16)); plant(2.45, .78, .745, .34, 26, (.13, .28, .30)); flowers(3.05, .70, .745, .30, (.45, .30, .86))
for x in (-2.9, -2.3, -1.8, 2.0, 2.6, 3.1): rod((x, .74, .32), (x, .74, .52), .085, clay, .11)
plant(-3.25, -.45, 0, .80, 34, (.55, .24, .13)); plant(3.35, -.35, 0, .86, 34, (.80, .74, .66)); plant(1.35, 1.0, .53, .17, 14, (.13, .28, .30)); plant(-1.05, 1.0, .53, .17, 14, (.80, .74, .66)); plant(.55, 1.02, .53, .14, 12, (.55, .24, .13))
def basket(x, y, z):
    ball(x, y, z, .19, .19, .13, material("moss", (.16, .22, .07), .95, .9, 60), 32); [wire([(x + math.cos(a) * .18, y + math.sin(a) * .18, z + .02), (x, y, z + .62)], .005, brass) for a in (.3, 2.4, 4.5)]; vine = material("vine", (.07, .22, .06), .6, second=(.14, .36, .10))
    for i in range(26):
        a, l = i * 2.4, random.uniform(.25, .75); pts = [(x + math.cos(a) * (.16 + .07 * u) + .02 * math.sin(u * 9 + i), y + math.sin(a) * (.16 + .07 * u), z + .05 - l * u ** 1.4) for u in (0, .25, .5, .75, 1)]; wire(pts, .005, vine)
        for p in pts[1:]: o = ball(p[0] + random.uniform(-.02, .02), p[1] - .01, p[2], .034, .010, .042, vine, 10); o.rotation_euler = (random.uniform(-.6, .6), random.uniform(-.8, .8), random.uniform(-1, 1))
basket(-1.45, .35, 2.45); basket(1.75, .40, 2.55); basket(-3.1, .10, 2.35)
rod((1.05, .35, 0), (1.05, .35, .24), .13, zinc, .11); wire([(1.17, .35, .06), (1.33, .33, .22), (1.44, .31, .33)], .018, zinc); wire([(.95, .35, .22), (.98, .35, .42), (1.10, .35, .42), (1.13, .35, .22)], .010, zinc)
wicker = material("wicker", (.60, .40, .20), .8, .9, 90, (1, 1, 6)); cx, cy = -1.95, -.30
bpy.ops.mesh.primitive_uv_sphere_add(segments=64, ring_count=40, location=(cx, cy + .12, .92)); o = bpy.context.object; bm = o.data; import bmesh; b = bmesh.new(); b.from_mesh(bm); bmesh.ops.delete(b, geom=[v for v in b.verts if v.co.y < -.28 and v.co.z > -.35], context="VERTS"); b.to_mesh(bm); b.free(); o.scale = (.52, .46, .60); q = o.modifiers.new("t", "SOLIDIFY"); q.thickness = .05; finish(o, wicker); rod((cx, cy + .12, 0), (cx, cy + .12, .36), .30, wicker, .16)
cream = material("cream", (.82, .74, .60), .95, .5, 90); pillow(cx, cy - .02, .62, .74, .66, .20, cream, (1.45, 0, 0)); pillow(cx + .02, cy + .30, .98, .50, .46, .18, material("sage", (.28, .38, .22), .95, .6, 60), (-.25, .1, .1))
rugm = bpy.data.materials.new("r"); rugm.use_nodes = True; rugm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (.70, .58, .40, 1); rugm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = .95
bpy.ops.mesh.primitive_circle_add(vertices=96, radius=1, fill_type="NGON", location=(.3, -.95, .02)); rug = bpy.context.object; rug.scale = (1.5, .80, 1); bpy.ops.object.transform_apply(location=False, scale=True); finish(rug, cream); hair(rug, rugm, 9000, .03, 22, .9)
camera((.15, -5.9, 1.28), (.15, 1, 1.22), 41, 4.9, .55)
sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN")); S.collection.objects.link(sun); sun.data.energy, sun.data.angle, sun.data.color = 4.6, .02, (1, .86, .64); sun.rotation_euler = Vector((.62, -.95, -1.0)).to_track_quat("-Z", "Y").to_euler()
f = area((-2.4, -5.2, 3.6), (0, 0, .8), 2.6, 2.0, (1, .92, .80)); f.data.energy = 120
shot("day", (.62, .80, 1), 1.0, 0, 0, .0)
