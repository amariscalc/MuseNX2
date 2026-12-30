# MuseNX2 — SPDX-License-Identifier: MIT
"""What the 3D rooms share: materials, furniture and the camera. Blender as a module (pip install bpy)."""
import math, os, random, sys, time
import bpy
from mathutils import Vector
args = sys.argv[1:]
opt = lambda k, d: type(d)(args.pop(args.index(k) + 1)) if k in args else d
SAMPLES, SCALE = opt("--samples", 96), opt("--scale", 1.0)
args = [a for a in args if not a.startswith("--")]
OUT, WHEN = args[0], args[1:]
os.makedirs(OUT, exist_ok=True); random.seed(4)
bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene
S.render.engine = "CYCLES"; S.cycles.samples, S.cycles.use_denoising, S.cycles.max_bounces = SAMPLES, True, 7
S.cycles.use_adaptive_sampling, S.cycles.adaptive_threshold = True, .02
S.cycles.sample_clamp_indirect = 6
S.render.resolution_x, S.render.resolution_y = int(1920 * SCALE), int(1080 * SCALE); S.render.film_transparent = True
S.render.image_settings.file_format, S.render.image_settings.color_mode = "PNG", "RGBA"
S.view_settings.view_transform, S.view_settings.look = "AgX", "AgX - Medium High Contrast"
world = bpy.data.worlds.new("w"); S.world = world; world.use_nodes = True; sky = world.node_tree.nodes["Background"]

def material(name, color, rough=.7, bump=0.0, scale=40.0, stretch=(1, 1, 1), second=None, kind="ShaderNodeTexNoise", **more):
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; b = t.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value, b.inputs["Roughness"].default_value = (*color, 1), rough
    for k, v in more.items(): b.inputs[k.replace("_", " ")].default_value = v
    if bump or second:
        co, mp, tx = t.nodes.new("ShaderNodeTexCoord"), t.nodes.new("ShaderNodeMapping"), t.nodes.new(kind)
        mp.inputs["Scale"].default_value = stretch; tx.inputs["Scale"].default_value = scale
        if kind == "ShaderNodeTexNoise": tx.inputs["Detail"].default_value = 6
        t.links.new(co.outputs["Object"], mp.inputs[0]); t.links.new(mp.outputs[0], tx.inputs["Vector"]); value = tx.outputs["Factor" if "Factor" in tx.outputs else 0] if kind == "ShaderNodeTexNoise" else tx.outputs[1]
        if bump: n = t.nodes.new("ShaderNodeBump"); n.inputs["Strength"].default_value = bump; n.inputs["Distance"].default_value = .02; t.links.new(value, n.inputs["Height"]); t.links.new(n.outputs[0], b.inputs["Normal"])
        if second:
            r = t.nodes.new("ShaderNodeMixRGB"); r.inputs[1].default_value, r.inputs[2].default_value = (*color, 1), (*second, 1); t.links.new(value, r.inputs[0]); t.links.new(r.outputs[0], b.inputs["Base Color"])
    return m
def finish(o, mat, bevel=0.0, smooth=True):
    if mat: o.data.materials.clear(); o.data.materials.append(mat)
    if bevel: m = o.modifiers.new("b", "BEVEL"); m.width, m.segments, m.limit_method = bevel, 4, "ANGLE"
    bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.context.view_layer.objects.active = o
    if smooth: bpy.ops.object.shade_smooth()
    return o
def box(x, y, z, w, d, h, mat, bevel=.01, turn=0.0):
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, z)); o = bpy.context.object; o.scale = (w, d, h); o.rotation_euler[2] = turn; bpy.ops.object.transform_apply(location=False, rotation=False, scale=True); return finish(o, mat, bevel)
def ball(x, y, z, rx, ry, rz, mat, seg=48): bpy.ops.mesh.primitive_uv_sphere_add(segments=seg, ring_count=seg // 2, location=(x, y, z)); o = bpy.context.object; o.scale = (rx, ry, rz); return finish(o, mat)
def rod(a, b, r, mat, r2=None):
    a, b = Vector(a), Vector(b); bpy.ops.mesh.primitive_cone_add(vertices=40, radius1=r, radius2=r if r2 is None else r2, depth=(b - a).length, location=(a + b) / 2); o = bpy.context.object; o.rotation_euler = (b - a).to_track_quat("Z", "Y").to_euler(); return finish(o, mat, .004)
def wire(points, r, mat, smooth=True):
    c = bpy.data.curves.new("w", "CURVE"); c.dimensions, c.bevel_depth, c.bevel_resolution, c.use_fill_caps = "3D", r, 4, True; s = c.splines.new("BEZIER"); s.bezier_points.add(len(points) - 1)
    for p, q in zip(s.bezier_points, points): p.co = q; p.handle_left_type = p.handle_right_type = "AUTO"
    o = bpy.data.objects.new("w", c); S.collection.objects.link(o); c.materials.append(mat); return o
def pillow(x, y, z, w, h, d, mat, turn=(0, 0, 0), fuzz=None):
    """A cushion: a grid blown up, with its corners pulled."""
    n = 28; verts, faces = [], []
    for side in (1, -1):
        for i in range(n + 1):
            for j in range(n + 1):
                u, v = i / n * 2 - 1, j / n * 2 - 1; k = (1 - u ** 4) * (1 - v ** 4); pinch = 1 - .07 * (1 - abs(v)) * u * u
                verts.append((u * w / 2 * (1 - .06 * (1 - v * v)), side * d / 2 * k ** .55 * (1 + .05 * math.sin(u * 7) * math.sin(v * 6)), v * h / 2 * (1 - .06 * (1 - u * u))))
    for s in range(2):
        for i in range(n):
            for j in range(n): a = s * (n + 1) ** 2 + i * (n + 1) + j; f = (a, a + 1, a + n + 2, a + n + 1); faces.append(f if s else f[::-1])
    me = bpy.data.meshes.new("p"); me.from_pydata(verts, [], faces); o = bpy.data.objects.new("p", me); S.collection.objects.link(o); o.location, o.rotation_euler = (x, y, z), turn; w2 = o.modifiers.new("w", "WELD"); w2.merge_threshold = .002; finish(o, mat)
    if fuzz: hair(o, fuzz, 2600, .035)
    return o
def hair(o, mat, count, length, children=26, radius=.6):
    o.data.materials.append(mat); o.modifiers.new("f", "PARTICLE_SYSTEM"); s = o.particle_systems[-1].settings; s.type, s.count, s.hair_length, s.hair_step = "HAIR", count, length, 3; s.child_type, s.rendered_child_count = "INTERPOLATED", children
    s.roughness_1 = s.roughness_2 = .02; s.root_radius, s.tip_radius, s.radius_scale, s.material, s.render_step = radius, radius * .4, .012, len(o.data.materials), 3

glow = material("paper", (1, .80, .55), .8, Emission_Color=(1, .55, .22, 1), Emission_Strength=1.0); lamps = []
def lamp(x, y, z, r, h, power):
    bpy.ops.mesh.primitive_cone_add(vertices=64, radius1=r, radius2=r * .72, depth=h, end_fill_type="NOTHING", location=(x, y, z)); o = finish(bpy.context.object, glow); q = o.modifiers.new("t", "SOLIDIFY"); q.thickness = .006
    l = bpy.data.objects.new("bulb", bpy.data.lights.new("bulb", "POINT")); S.collection.objects.link(l); l.location, l.data.shadow_soft_size, l.data.color = (x, y, z), .07, (1, .58, .28); lamps.append((l, power))
def plant(x, y, z, size, n=26, pot=(.70, .42, .28)):
    rod((x, y, z), (x, y, z + size * .55), size * .26, material("pot", pot, .8, .2, 30), size * .34); leaf = material("leaf", (.045, .17, .05), .5, .1, 20, second=(.10, .30, .075))
    for i in range(n):
        a, lean, l = i * 2.4, .25 + .9 * (i / n), size * (.8 + .7 * random.random()); k, verts, faces = 9, [], []
        for j in range(k + 1):
            u = j / k; r = math.sin(lean * u * 1.7) * l; h = l * (u * 1.15 - .55 * lean * u * u); w = size * .13 * math.sin(math.pi * min(1, u * .96 + .04)) ** .7
            for q in (-1, 0, 1): verts.append((x + math.cos(a) * r - math.sin(a) * w * q, y + math.sin(a) * r + math.cos(a) * w * q, z + size * .52 + h - (abs(q) - .5) * -.02 * size))
        for j in range(k):
            for q in (0, 1): b = j * 3 + q; faces.append((b, b + 1, b + 4, b + 3))
        me = bpy.data.meshes.new("l"); me.from_pydata(verts, [], faces); o = bpy.data.objects.new("l", me); S.collection.objects.link(o); finish(o, leaf); m = o.modifiers.new("s", "SUBSURF"); m.render_levels = 1
def cup(x, y, z): rod((x, y, z), (x, y, z + .10), .045, material("cup", (.82, .78, .70), .35), .052); ball(x, y, z + .098, .046, .046, .004, material("tea", (.16, .05, .015), .1)); o = wire([(x + .05, y, z + .08), (x + .085, y, z + .07), (x + .08, y, z + .03), (x + .045, y, z + .02)], .008, material("cup2", (.82, .78, .70), .35))
def area(where, look, w, h, color):
    o = bpy.data.objects.new("a", bpy.data.lights.new("a", "AREA")); S.collection.objects.link(o); o.data.shape, o.data.size, o.data.size_y, o.data.color = "RECTANGLE", w, h, color; o.location = where; o.rotation_euler = (Vector(look) - Vector(where)).to_track_quat("-Z", "Y").to_euler(); o.visible_camera = False; return o
def camera(where, look, lens, focus, stop):
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam")); S.collection.objects.link(cam); S.camera = cam; cam.location = where; cam.rotation_euler = (Vector(look) - Vector(where)).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens, cam.data.dof.use_dof, cam.data.dof.focus_distance, cam.data.dof.aperture_fstop = lens, True, focus, stop
def depth():
    """How far each thing is, for the camera of the program to move in the room: white is near. python ROOM.py OUT --depth"""
    m = bpy.data.materials.new("depth"); m.use_nodes = True; n, l = m.node_tree.nodes, m.node_tree.links; n.clear()
    cam, fit, emit, out = n.new("ShaderNodeCameraData"), n.new("ShaderNodeMapRange"), n.new("ShaderNodeEmission"), n.new("ShaderNodeOutputMaterial")
    fit.inputs["From Min"].default_value, fit.inputs["From Max"].default_value, fit.inputs["To Min"].default_value, fit.inputs["To Max"].default_value = 3.0, 7.6, 1, .12
    l.new(cam.outputs["View Z Depth"], fit.inputs["Value"]); l.new(fit.outputs["Result"], emit.inputs["Color"]); l.new(emit.outputs[0], out.inputs[0])
    bpy.context.view_layer.material_override = m; S.camera.data.dof.use_dof = False; S.cycles.samples = 8; S.cycles.use_denoising = False; S.render.resolution_percentage = 25; S.render.resolution_x, S.render.resolution_y = 1920, 1080
    S.view_settings.view_transform = "Raw"; S.view_settings.look = "None"; S.view_settings.exposure = 0; S.render.filepath = os.path.join(OUT, "depth-raw.png"); bpy.ops.render.render(write_still=True); print("DEPTH", flush=True); sys.exit(0)
def shot(name, sky_color, sky_power, bulbs, paper, exposure):
    if "--depth" in sys.argv: depth()
    sky.inputs[0].default_value, sky.inputs[1].default_value = (*sky_color, 1), sky_power
    for o, p in lamps: o.data.energy = p * bulbs
    glow.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"].default_value = paper; S.view_settings.exposure = exposure
    S.render.filepath = os.path.join(OUT, f"inside-{name}.png"); t0 = time.time(); bpy.ops.render.render(write_still=True); print("ROOM", name, round(time.time() - t0), "s", flush=True)
