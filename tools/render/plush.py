# MuseNX2 — SPDX-License-Identifier: MIT
"""Renders Candela in wool and felt with Blender (pip install bpy), one picture for each part, so that the program can move
its joints, its eyes and its lips. Original design of the project.
  python tools/render/plush.py OUT [part ...] [--samples N] [--scale S]      then: python tools/render/plush_pack.py OUT"""
import math, os, random, sys
import bpy
from mathutils import Vector

W, H, U = 600, 720, 100.0  # the character's canvas, and how many of its pixels are one unit
args = [a for a in sys.argv[1:]]
opt = lambda k, d: type(d)(args.pop(args.index(k) + 1)) if k in args else d
SAMPLES, SCALE = opt("--samples", 96), opt("--scale", 2.0)
args = [a for a in args if not a.startswith("--")]
OUT, only = args[0], args[1:]
os.makedirs(OUT, exist_ok=True)
at = lambda x, y, d=0.0: Vector(((x - W / 2) / U, d, (H - y) / U))  # a point of the canvas; d: away from the camera

bpy.ops.wm.read_factory_settings(use_empty=True)
S = bpy.context.scene
S.render.engine = "CYCLES"
S.cycles.samples, S.cycles.use_denoising, S.cycles.max_bounces = SAMPLES, True, 6
S.cycles.use_adaptive_sampling, S.cycles.adaptive_threshold = True, 0.02
S.render.film_transparent = True
S.render.resolution_x, S.render.resolution_y = int(W * SCALE), int(H * SCALE)
S.render.image_settings.file_format, S.render.image_settings.color_mode = "PNG", "RGBA"
S.view_settings.view_transform, S.view_settings.look = "AgX", "AgX - Medium High Contrast"
S.view_settings.exposure = 0.35
world = bpy.data.worlds.new("w"); S.world = world; world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (.55, .62, .78, 1)
world.node_tree.nodes["Background"].inputs[1].default_value = .42

cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam")); S.collection.objects.link(cam); S.camera = cam
cam.location, cam.rotation_euler = (0, -40, H / 2 / U), (math.pi / 2, 0, 0)
cam.data.type, cam.data.ortho_scale = "ORTHO", H / U
def light(where, size, power, color, look=(0, 0, 3.2)):
    o = bpy.data.objects.new("l", bpy.data.lights.new("l", "AREA")); S.collection.objects.link(o)
    o.data.size, o.data.energy, o.data.color, o.location = size, power, color, where
    o.rotation_euler = (Vector(look) - Vector(where)).to_track_quat("-Z", "Y").to_euler()
light((-5, -7, 8), 4, 900, (1, .87, .70))   # the key, warm and high
light((6, -6, 4), 5, 170, (.80, .88, 1))    # the fill
light((4.5, 5, 7), 3, 950, (.72, .84, 1))   # a window behind, which draws the fur's edge
light((-5, 4, 4), 3, 420, (1, .66, .40))

def material(name, color, rough=.8, **more):
    m = bpy.data.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1); b.inputs["Roughness"].default_value = rough
    for k, v in more.items(): b.inputs[k.replace("_", " ")].default_value = v
    return m
def add(mesh_op, name, mat, **k):
    mesh_op(**k); o = bpy.context.object; o.name = name; o.data.materials.append(mat); bpy.ops.object.shade_smooth(); return o
def subdivide(o, n):
    m = o.modifiers.new("s", "SUBSURF"); m.levels = m.render_levels = n; return o
def apply(o):
    bpy.context.view_layer.objects.active = o
    for m in list(o.modifiers):
        if m.type != "PARTICLE_SYSTEM": bpy.ops.object.modifier_apply(modifier=m.name)
    return o
def hair_material(name, color, dark, tint=None, glow=0.0):
    """Wool: a plain hair shader, with the strands a little different from each other, and the blush painted by height."""
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; t.nodes.clear()
    out, mixer = t.nodes.new("ShaderNodeOutputMaterial"), t.nodes.new("ShaderNodeMixRGB")
    info, d, tr, mx = t.nodes.new("ShaderNodeHairInfo"), t.nodes.new("ShaderNodeBsdfDiffuse"), t.nodes.new("ShaderNodeBsdfTranslucent"), t.nodes.new("ShaderNodeMixShader")
    mixer.inputs[1].default_value, mixer.inputs[2].default_value = (*dark, 1), (*color, 1)
    ramp = t.nodes.new("ShaderNodeMath"); ramp.operation = "ADD"; ramp.use_clamp = True
    t.links.new(info.outputs["Intercept"], ramp.inputs[0])
    r2 = t.nodes.new("ShaderNodeMath"); r2.operation = "MULTIPLY"; r2.inputs[1].default_value = .35
    t.links.new(info.outputs["Random"], r2.inputs[0]); t.links.new(r2.outputs[0], ramp.inputs[1]); t.links.new(ramp.outputs[0], mixer.inputs[0])
    mx.inputs[0].default_value = .38
    for n in (d, tr): t.links.new(mixer.outputs[0], n.inputs["Color"])
    t.links.new(d.outputs[0], mx.inputs[1]); t.links.new(tr.outputs[0], mx.inputs[2]); t.links.new(mx.outputs[0], out.inputs["Surface"])
    if glow:  # a light inside, that comes out between the strands
        e, plus = t.nodes.new("ShaderNodeEmission"), t.nodes.new("ShaderNodeAddShader"); e.inputs["Color"].default_value, e.inputs["Strength"].default_value = (1, .36, .08, 1), glow
        t.links.new(mx.outputs[0], plus.inputs[0]); t.links.new(e.outputs[0], plus.inputs[1]); t.links.new(plus.outputs[0], out.inputs["Surface"])
    if tint: tint(t, mixer, (d, tr))
    return m
def fur(o, mat, count, length, seed=1, children=40, radius=.55, rough=.05, clump=.35):
    o.data.materials.append(mat)
    o.modifiers.new("fur", "PARTICLE_SYSTEM"); p = o.particle_systems[-1]; p.seed = seed; s = p.settings
    s.type, s.count, s.hair_length, s.hair_step = "HAIR", count, length, 4
    s.child_type, s.rendered_child_count, s.child_percent = "INTERPOLATED", children, 2
    s.roughness_1, s.roughness_2, s.roughness_endpoint, s.clump_factor = rough, rough * .8, rough * .7, clump
    s.child_length_threshold, s.child_length = .5, 1
    s.root_radius, s.tip_radius, s.radius_scale = radius, radius * .35, .012
    s.material = len(o.data.materials); s.render_step = 4; s.factor_random = length * .16; s.use_advanced_hair = True
    s.tangent_factor = 0; s.effector_weights.gravity = 0
    return o
parts = {}
def part(name, *objects): parts.setdefault(name, []).extend(objects); return objects[0]

# ---- Its body: a paper lantern made of wool, with its ribs, and lit from inside ----
BODY = (300, 415); RX, RZ = 1.50, 1.84
def blush(t, mixer, shaders):  # two warm cheeks, painted on the wool itself
    geo = t.nodes.new("ShaderNodeNewGeometry"); last = mixer.outputs[0]
    for x in (190, 410):
        c = at(x, 447); sub, ln, rg, mix = t.nodes.new("ShaderNodeVectorMath"), t.nodes.new("ShaderNodeVectorMath"), t.nodes.new("ShaderNodeMapRange"), t.nodes.new("ShaderNodeMixRGB")
        sub.operation, sub.inputs[1].default_value = "MULTIPLY_ADD", (1, 0, 1.35); sub.inputs[2].default_value = (-c.x, 0, -c.z * 1.35); ln.operation = "LENGTH"
        rg.inputs["From Min"].default_value, rg.inputs["From Max"].default_value, rg.inputs["To Min"].default_value, rg.inputs["To Max"].default_value = .04, .48, .75, 0
        mix.inputs[2].default_value = (1, .24, .16, 1)
        t.links.new(geo.outputs["Position"], sub.inputs[0]); t.links.new(sub.outputs[0], ln.inputs[0]); t.links.new(ln.outputs["Value"], rg.inputs["Value"])
        t.links.new(rg.outputs[0], mix.inputs[0]); t.links.new(last, mix.inputs[1]); last = mix.outputs[0]
    for s in shaders: t.links.new(last, s.inputs["Color"])
wool = hair_material("wool", (1.0, .50, .15), (.74, .23, .045), blush, .035)
skin = material("skin", (.85, .30, .06), .9, Emission_Color=(1, .42, .10, 1), Emission_Strength=.35)
b = add(bpy.ops.mesh.primitive_uv_sphere_add, "body", skin, segments=128, ring_count=96, radius=1, location=at(*BODY))
b.scale = (RX, RX * .92, RZ); bpy.ops.object.transform_apply(location=False, scale=True)
for v in b.data.vertices:  # ribs, and a flatter top and bottom
    z = v.co.z / RZ; k = 1 + .10 * (1 - z ** 4) - .060 * (0.5 + 0.5 * math.cos(z * 7 * math.pi)) ** 5 * (1 - z ** 6)
    v.co.x *= k; v.co.y *= k; v.co.z = RZ * (z if abs(z) < .93 else math.copysign(.93 + (abs(z) - .93) * .3, z))
part("body", fur(b, wool, 10000, .078, 3, 40, .62, .035, .12))
# Knitted rings above and below: a cord that goes round.
knit = material("knit", (.16, .055, .03), .75)
def ring(z_px, rx, rz, name="body", mat=knit, turns=54):
    c = at(300, z_px)
    base = add(bpy.ops.mesh.primitive_torus_add, "ring", mat, major_radius=rx, minor_radius=rz, major_segments=96, minor_segments=16, location=c); base.scale = (1, .92, 1); part(name, base)
    for lane in (-1, 0, 1):
        for i in range(turns):
            a = 2 * math.pi * (i + .5 * (lane & 1)) / turns
            if math.sin(a) > .45: continue
            o = add(bpy.ops.mesh.primitive_uv_sphere_add, "stitch", mat, segments=12, ring_count=8, radius=1, location=(c.x + math.cos(a) * (rx + rz * .72), math.sin(a) * (rx + rz * .72) * .92, c.z + lane * rz * .82))
            o.scale = (rz * .30, rz * .50, rz * .62); o.rotation_euler = (.0, .45 * (1 if lane % 2 else -1), a); part(name, o)
ring(240, .86, .12); ring(592, .86, .13)

# ---- The cord on its head, the leaves of felt ----
def tube(points, r, mat, name):
    c = bpy.data.curves.new(name, "CURVE"); c.dimensions, c.bevel_depth, c.bevel_resolution, c.use_fill_caps = "3D", r, 6, True
    s = c.splines.new("BEZIER"); s.bezier_points.add(len(points) - 1)
    for p, q in zip(s.bezier_points, points): p.co = q; p.handle_left_type = p.handle_right_type = "AUTO"
    o = bpy.data.objects.new(name, c); S.collection.objects.link(o); c.materials.append(mat); return o
cord = material("cord", (.42, .20, .09), .85)
for k in (0, math.pi):  # two strands that twist
    pts = []
    for i in range(26):
        a = math.pi * i / 25; x, y = 300 - 34 * math.cos(a), 236 - 62 * math.sin(a); q = at(x, y); w = a * 7 + k
        pts.append((q.x + .045 * math.cos(w) * math.cos(a), .045 * math.sin(w), q.z + .045 * math.cos(w) * math.sin(a)))
    part("rope", tube(pts, .055, cord, "rope"))
felt = hair_material("felt", (.20, .46, .13), (.07, .20, .05))
green = material("green", (.12, .32, .08), .95)
def leaf(side):
    n, m = 22, 10; verts, faces = [], []
    for i in range(n + 1):
        u = i / n; w = .30 * math.sin(math.pi * u ** .82) ** .9 + .012; x, z = u * 1.12, .62 * u - .25 * u * u + .06 * math.sin(u * 6)
        for j in range(m + 1):
            v = j / m * 2 - 1; verts.append((side * (x - v * w * .42), -.10 - .10 * (1 - v * v) + .22 * u * abs(v), z + v * w))
    for i in range(n):
        for j in range(m): a = i * (m + 1) + j; faces.append((a, a + 1, a + m + 2, a + m + 1))
    me = bpy.data.meshes.new("leaf"); me.from_pydata(verts, [], faces); o = bpy.data.objects.new("leaf", me); S.collection.objects.link(o); o.data.materials.append(green)
    c = at(300 + side * 30, 214); o.location = c; th = o.modifiers.new("t", "SOLIDIFY"); th.thickness = .05; th.offset = 0; subdivide(o, 1); bpy.context.view_layer.objects.active = o; apply(o); bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.ops.object.shade_smooth()
    fur(o, felt, 2600, .035, 5, 24, .5, .03, .1)
    vein = tube([(c.x + side * u * 1.05, c.y - .26 + .02 * u, c.z + .62 * u - .25 * u * u + .06 * math.sin(u * 6)) for u in (0, .2, .4, .6, .8, .95)], .013, material("vein", (.55, .72, .30), .8), "vein")
    return o, vein
part("leaf-left", *leaf(-1)); part("leaf-right", *leaf(1))

# ---- Arms with mittens, and boots ----
cream = hair_material("cream", (.96, .84, .66), (.70, .48, .28)); under = material("under", (.85, .68, .46), .9)
cuff = material("cuff", (.52, .07, .06), .8)
def arm(side):
    x0 = 300 + side * 158; a, b2 = at(x0, 424, -.25), at(x0 + side * 50, 500, -.45)
    pts = [a, a.lerp(b2, .5) + Vector((side * .10, 0, 0)), b2]
    o = tube(pts, .20, skin, "arm"); bpy.context.view_layer.objects.active = o; bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.ops.object.convert(target="MESH"); o = bpy.context.object
    fur(o, wool, 1800, .07, 7, 34, .5, .035, .12)
    hand = add(bpy.ops.mesh.primitive_uv_sphere_add, "hand", under, segments=48, ring_count=32, radius=1, location=at(x0 + side * 62, 538, -.52)); hand.scale = (.27, .24, .33); hand.rotation_euler = (0, side * -.35, 0)
    thumb = add(bpy.ops.mesh.primitive_uv_sphere_add, "thumb", under, segments=32, ring_count=20, radius=1, location=at(x0 + side * 36, 528, -.72)); thumb.scale = (.11, .11, .18); thumb.rotation_euler = (0, side * .7, 0)
    fur(hand, cream, 2000, .045, 9, 30, .5, .03, .1); fur(thumb, cream, 900, .045, 11, 36, .5, .03, .1)
    c = at(x0 + side * 52, 504, -.46); out = [o, hand, thumb]
    for k in (-.055, .04):
        r = add(bpy.ops.mesh.primitive_torus_add, "cuff", cuff, major_radius=.215, minor_radius=.062, major_segments=40, minor_segments=12, location=c + Vector((-side * k * .3, 0, k))); r.rotation_euler = (0, side * -.30, 0); out.append(r)
        for i in range(26):
            q = 2 * math.pi * i / 26; s = add(bpy.ops.mesh.primitive_uv_sphere_add, "knit", cuff, segments=8, ring_count=6, radius=1, location=r.location + Vector((math.cos(q) * .265, math.sin(q) * .265, 0))); s.scale = (.026, .026, .058); s.rotation_euler = (0, side * -.30, 0); out.append(s)
    return out
part("arm-left", *arm(-1)); part("arm-right", *arm(1))
leather, sole = material("leather", (.36, .10, .045), .42, Coat_Weight=.25), material("sole", (.80, .66, .46), .8)
def boot(side):
    x = 300 + side * 50; leg = tube([at(x, 596), at(x, 660)], .15, skin, "leg"); foot = add(bpy.ops.mesh.primitive_uv_sphere_add, "boot", leather, segments=64, ring_count=40, radius=1, location=at(x + side * 6, 678, -.22)); foot.scale = (.40, .56, .27)
    for v in foot.data.vertices:
        if v.co.z < -.55: v.co.z = -.55
    s = add(bpy.ops.mesh.primitive_cylinder_add, "sole", sole, vertices=64, radius=1, depth=1, location=at(x + side * 6, 697, -.22)); s.scale = (.40, .56, .055)
    top = add(bpy.ops.mesh.primitive_torus_add, "cuff", cuff, major_radius=.20, minor_radius=.075, major_segments=48, minor_segments=14, location=at(x, 650)); top2 = add(bpy.ops.mesh.primitive_torus_add, "cuff", cuff, major_radius=.20, minor_radius=.07, major_segments=48, minor_segments=14, location=at(x, 638))
    bpy.context.view_layer.objects.active = leg; bpy.ops.object.select_all(action="DESELECT"); leg.select_set(True); bpy.ops.object.convert(target="MESH"); leg = bpy.context.object; fur(leg, wool, 500, .08, 13, 30)
    return [foot, s, top, top2, leg]
part("foot-left", *boot(-1)); part("foot-right", *boot(1))

# ---- The face: eyes of glass, and mouths of felt with a tongue ----
glass, shine = material("glass", (.004, .003, .004), .16, Specular_IOR_Level=.35), material("shine", (1, 1, 1), .4, Emission_Color=(1, 1, 1, 1), Emission_Strength=2.2)
thread = material("thread", (.050, .018, .016), .55)
FACE = -RX * 1.10 * .92 - .02
def front(x, y, more=0.0):  # on the body's surface, a little out of the wool
    q = at(x, y); c = at(*BODY); k = 1 - ((q.x - c.x) / (RX * 1.1)) ** 2 - ((q.z - c.z) / (RZ * 1.02)) ** 2
    return Vector((q.x, -RX * 1.1 * .92 * math.sqrt(max(.02, k)) - .075 - more, q.z))
def eye(name, x, y, w, h, up=0.0):
    e = add(bpy.ops.mesh.primitive_uv_sphere_add, "eye", glass, segments=64, ring_count=40, radius=1, location=front(x, y)); e.scale = (w, .15, h); part(name, e)
    a = add(bpy.ops.mesh.primitive_uv_sphere_add, "shine", shine, segments=24, ring_count=16, radius=1, location=front(x - 7, y - 11 - up, .15)); a.scale = (.052, .02, .062); part(name, a)
    a = add(bpy.ops.mesh.primitive_uv_sphere_add, "shine", shine, segments=16, ring_count=12, radius=1, location=front(x + 8, y + 9 - up, .15)); a.scale = (.026, .012, .030); part(name, a)
def curve(name, pts, r=.042, mat=thread): part(name, tube([front(x, y, .02) for x, y in pts], r, mat, name))
for sx in (-1, 1):
    x = 300 + sx * 74
    eye("eyes-open", x, 402, .205, .270); eye("eyes-wide", x, 400, .240, .315); eye("eyes-up", x, 394, .205, .262, 5); eye("eyes-sad", x, 408, .200, .235)
    curve("eyes-sad", [(x - sx * 18, 362), (x, 366), (x + sx * 20, 376)], .034)
    curve("eyes-closed", [(x - 22, 402), (x - 11, 409), (x, 411), (x + 11, 409), (x + 22, 402)])
    curve("eyes-happy", [(x - 23, 412), (x - 13, 397), (x, 391), (x + 13, 397), (x + 23, 412)], .046)
hole, tongue, teeth = material("hole", (.055, .010, .012), .7), hair_material("tongue", (.86, .24, .24), (.60, .10, .10)), material("teeth", (.95, .92, .86), .35)
flesh = material("flesh", (.80, .20, .20), .7)
def mouth(name, w, h, flat=.0, tip=.0, tooth=False):
    """An opening with its lip of thread. flat: how straight its upper side is."""
    n = 48; rim = []
    for i in range(n):
        a = 2 * math.pi * i / n; x, z = math.cos(a) * w, math.sin(a) * h
        if z > 0: z *= 1 - flat
        rim.append((300 + x, 462 - z + flat * h * .3 - tip * h * (abs(x) / w) ** 2))
    me = bpy.data.meshes.new(name); pts = [front(*q, .005) for q in rim]; me.from_pydata([Vector(p) for p in pts], [], [tuple(range(n))]); o = bpy.data.objects.new(name, me); S.collection.objects.link(o); me.materials.append(hole); part(name, o)
    c = tube([front(*q, .02) for q in rim], .030, thread, name); c.data.splines[0].use_cyclic_u = True; part(name, c)
    if h > 9:
        g = add(bpy.ops.mesh.primitive_uv_sphere_add, "tongue", flesh, segments=40, ring_count=24, radius=1, location=front(300, 462 + h * .52, .0)); g.scale = (w * .0058, .035, h * .0042); part(name, g)
    if tooth:
        g = add(bpy.ops.mesh.primitive_cube_add, "teeth", teeth, size=1, location=front(300, 462 - h * (1 - flat) * .55 + flat * h * .3, .012)); g.scale = (w * .0125, .02, .055); bv = g.modifiers.new("b", "BEVEL"); bv.width = .02; bv.segments = 3; part(name, g)
curve("mouth-closed", [(276, 458), (287, 466), (300, 469), (313, 466), (324, 458)], .038)
curve("mouth-happy", [(262, 452), (280, 468), (300, 474), (320, 468), (338, 452)], .042)
curve("mouth-sad", [(277, 472), (288, 464), (300, 461), (312, 464), (323, 472)], .038)
mouth("mouth-small", 17, 8); mouth("mouth-open", 24, 15, .35, .15); mouth("mouth-wide", 31, 22, .5, .2, True); mouth("mouth-o", 15, 19); mouth("mouth-aa", 27, 19, .3, .1, True)
mouth("mouth-ee", 33, 12, .3, .25, True); mouth("mouth-oo", 13, 14); mouth("mouth-ss", 28, 8, .1, .1, True); mouth("mouth-sleep", 10, 9)

# ---- Each part by itself: the others are not seen, and still shade it and bounce their colour on it ----
FACES = [k for k in parts if k.startswith(("eyes-", "mouth-"))]
def render(name, seen, there):
    for k, objects in parts.items():
        for o in objects:
            o.hide_render = k not in seen and k not in there
            o.visible_camera = k in seen
            o.show_instancer_for_render = True
    # Only the part of the canvas where it is.
    xs, zs = [], []
    for k in seen:
        for o in parts[k]:
            for c in o.bound_box:
                q = o.matrix_world @ Vector(c); xs.append(q.x), zs.append(q.z)
    S.render.use_border, S.render.use_crop_to_border = True, False
    S.render.border_min_x, S.render.border_max_x = max(0, (min(xs) - .16) * U / W + .5), min(1, (max(xs) + .16) * U / W + .5)
    S.render.border_min_y, S.render.border_max_y = max(0, (min(zs) - .16) * U / H), min(1, (max(zs) + .16) * U / H)
    S.render.filepath = os.path.join(OUT, name + ".png"); bpy.ops.render.render(write_still=True)
still = [k for k in parts if k not in FACES]
jobs = {"whole": (still + ["eyes-open", "mouth-happy"], []), "body": (["body"], ["leaf-left", "leaf-right", "rope"]), "rope": (["rope"], ["body"])}
for k in ("leaf-left", "leaf-right", "arm-left", "arm-right", "foot-left", "foot-right"): jobs[k] = ([k], ["body"])
for k in FACES: jobs[k] = ([k], [])
import time
for k, (seen, there) in jobs.items():
    if only and k not in only: continue
    t = time.time(); render(k, seen, there); print("PART", k, round(time.time() - t, 1), "s", flush=True)
