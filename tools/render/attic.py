# MuseNX2 — SPDX-License-Identifier: MIT
"""The Rainy Attic: a desk with a turntable and a neon sign, under a big window over a city at night. Original work of the
project.   python tools/render/attic.py OUT [--samples N] [--scale S]"""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
brick = material("brick", (.20, .075, .055), .9, .5, 60, second=(.13, .05, .04)); joint = material("joint", (.10, .085, .08), .95); wood = material("floor", (.12, .06, .035), .35, .12, 7, (.35, 9, 1), (.06, .028, .016)); steel = material("steel", (.03, .034, .042), .4, Metallic=.6)
walnut = material("walnut", (.26, .12, .055), .38, .10, 9, (.6, 9, 9), (.13, .055, .025)); brass = material("brass", (.80, .52, .22), .25, Metallic=1.0); black = material("black", (.012, .012, .014), .35); white = material("white", (.74, .72, .70), .5)
for i in range(18): box(0, -3.4 + i * .28, -.03, 8, .274, .06, wood, .005)
Y, WX, WZ, WW, WH = 1.3, -.35, 1.95, 3.6, 2.0
def bricks(x0, x1, z0, z1):
    z, row = z0, 0
    while z < z1:
        x = x0 - (.12 if row % 2 else 0)
        while x < x1:
            a, b = max(x, x0), min(x + .235, x1)
            if b - a > .03: box((a + b) / 2, Y + .02 + random.uniform(-.006, .006), z + .036, b - a - .010, .10, .066, brick, .006)
            x += .24
        z += .078; row += 1
bricks(-3.7, WX - WW / 2, 0, 3.3); bricks(WX + WW / 2, 3.7, 0, 3.3); bricks(WX - WW / 2, WX + WW / 2, 0, WZ - WH / 2)
for q in ((-2.95, 1.6, 1.6, 3.4), (2.6, 1.6, 2.3, 3.4), (WX, .47, WW, .95)): box(q[0], Y + .10, q[1], q[2], .06, q[3], joint, 0)
box(WX, Y + .1, 3.1, WW, .2, .3, joint, 0)
for i in range(5): x = WX - WW / 2 + i * WW / 4; box(x, Y + .02, WZ, .07 if i % 4 else .11, .12, WH, steel, .008)
for z in (WZ - WH / 2, WZ - .05, WZ + WH / 2): box(WX, Y + .02, z, WW + .1, .13, .07, steel, .008)
beam = material("beam", (.10, .05, .03), .8, .4, 12, (.4, 8, 8)); [box(x, -.6, 3.06, .18, 4.4, .24, beam, .015) for x in (-2.9, -.35, 2.2)]
# ---- The desk: a turntable, records, an amplifier, a lamp ----
dx, dz = 2.15, .78
box(dx, .72, dz, 2.0, .72, .06, walnut, .012); [rod((dx + a * .88, .72 + b * .28, 0), (dx + a * .80, .72 + b * .24, dz - .03), .022, steel, .028) for a in (-1, 1) for b in (-1, 1)]
px, pz = dx - .42, dz + .03; box(px, .66, pz + .06, .60, .46, .10, walnut, .015); box(px, .66, pz + .115, .58, .44, .012, black, .006)
bpy.ops.mesh.primitive_cylinder_add(vertices=96, radius=.185, depth=.022, location=(px - .07, .66, pz + .135)); finish(bpy.context.object, material("disc", (.010, .010, .012), .22, .3, 160, kind="ShaderNodeTexNoise"), .004); bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=.062, depth=.004, location=(px - .07, .66, pz + .148)); finish(bpy.context.object, material("label", (.85, .22, .10), .6)); rod((px + .20, .80, pz + .12), (px + .20, .80, pz + .19), .022, brass); wire([(px + .20, .80, pz + .185), (px + .19, .66, pz + .185), (px + .10, .56, pz + .165)], .007, brass)
box(dx + .42, .80, dz + .14, .46, .34, .20, walnut, .015); box(dx + .42, .622, dz + .14, .43, .01, .17, black, .004); warm = material("dial", (1, .6, .3), .5, Emission_Color=(1, .55, .2, 1), Emission_Strength=5); box(dx + .36, .614, dz + .175, .24, .006, .05, warm, .003); [rod((dx + .28 + k * .09, .612, dz + .09), (dx + .28 + k * .09, .59, dz + .09), .020, brass) for k in range(4)]
lamp(dx + .82, .82, dz + .52, .13, .17, 16); rod((dx + .82, .82, dz + .03), (dx + .82, .82, dz + .46), .010, brass); rod((dx + .82, .82, dz + .03), (dx + .82, .82, dz + .05), .075, brass)
tones = [(.42, .07, .05), (.05, .18, .24), (.62, .38, .10), (.12, .22, .13), (.60, .52, .42), (.22, .09, .16)]
sleeves = [material(f"s{i}", c, .7) for i, c in enumerate(tones)]; box(dx - .35, .72, .30, .95, .34, .04, walnut, .008)
for i in range(26): box(dx - .78 + i * .033, .70, .49, .010 + .012 * random.random(), .31, .315, random.choice(sleeves), .002, random.uniform(-.03, .03))
cup(dx - .02, .52, dz + .03)
# ---- The neon on the bricks, headphones, a poster, a plant, an armchair ----
pink, cyan = material("pink", (1, .2, .5), .5, Emission_Color=(1, .10, .38, 1), Emission_Strength=16), material("cyan", (.2, .9, 1), .5, Emission_Color=(.06, .75, 1, 1), Emission_Strength=13)
nx, nz = 2.55, 2.12; wire([(nx - .42, Y - .10, nz - .26), (nx - .42, Y - .10, nz + .08), (nx, Y - .10, nz + .42), (nx + .42, Y - .10, nz + .08), (nx + .42, Y - .10, nz - .26)], .014, cyan)
wire([(nx + .021 * 11 * math.sin(a) ** 3 * 1.05, Y - .10, nz - .04 + .0135 * (13 * math.cos(a) - 5 * math.cos(2 * a) - 2 * math.cos(3 * a) - math.cos(4 * a))) for a in [k * 2 * math.pi / 28 for k in range(29)]], .013, pink)
for c, e, q in (((1, .16, .42), 16, 0), ((.15, .75, 1), 14, .25)): l = bpy.data.objects.new("n", bpy.data.lights.new("n", "POINT")); S.collection.objects.link(l); l.location, l.data.color, l.data.energy, l.data.shadow_soft_size = (nx, Y - .32, nz + q), c, e, .16
plant(-3.0, .55, 0, .66, 30, (.13, .14, .17)); plant(dx - .85, .86, dz + .03, .15, 14, (.62, .30, .18))
velvet = material("velvet", (.20, .045, .09), .75, .15, 120, Sheen_Weight=1.0, Sheen_Roughness=.35, Sheen_Tint=(1, .55, .65, 1)); ax, ay = -2.05, .10
box(ax, ay, .34, .92, .86, .26, velvet, .09); box(ax, ay + .36, .78, .92, .22, .78, velvet, .11); [box(ax + k * .48, ay - .02, .50, .19, .88, .46, velvet, .09) for k in (-1, 1)]; box(ax, ay - .06, .53, .76, .76, .17, velvet, .075); [rod((ax + a * .36, ay + b * .32, 0), (ax + a * .34, ay + b * .30, .22), .018, brass, .024) for a in (-1, 1) for b in (-1, 1)]
fluff = bpy.data.materials.new("fluff"); fluff.use_nodes = True; fluff.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (.80, .74, .66, 1); pillow(ax + .05, ay + .10, .86, .44, .42, .2, white, (-.3, .1, .1), fluff)
lamp(-3.15, 1.0, 1.75, .22, .30, 42); rod((-3.15, 1.0, 0), (-3.15, 1.0, 1.65), .013, brass); rod((-3.15, 1.0, 0), (-3.15, 1.0, .03), .15, brass)
rugm = bpy.data.materials.new("r"); rugm.use_nodes = True; rugm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (.045, .10, .17, 1); rugm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = .95
bpy.ops.mesh.primitive_circle_add(vertices=96, radius=1, fill_type="NGON", location=(.2, -.95, .02)); rug = bpy.context.object; rug.scale = (1.6, .85, 1); bpy.ops.object.transform_apply(location=False, scale=True); finish(rug, black); hair(rug, rugm, 9000, .035, 22, .8)
camera((.15, -5.9, 1.28), (.15, 1, 1.22), 41, 4.9, .55)
w = area((WX, Y + .5, WZ + .2), (WX, -3, .3), 3.4, 1.9, (.30, .42, 1)); w.data.energy = 60; f = area((-2.6, -5, 3.4), (0, 0, .8), 2.4, 2, (1, .72, .52)); f.data.energy = 62; g = area((3.4, -3.2, 2.8), (.8, .3, .8), 1.5, 1.5, (1, .35, .60)); g.data.energy = 26
shot("night", (.10, .12, .28), .30, 1.5, 3.0, .55)
