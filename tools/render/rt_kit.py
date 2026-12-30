# MuseNX2 — SPDX-License-Identifier: MIT
"""What the real-time 3D rooms share: furniture in few triangles, tiles of detail made here, the baking of the light, and a
writer of .glb. Blender as a module (pip install bpy), numpy and OpenCV. Metres; Blender's z goes up, and the file's y."""
import json, math, os, random, struct, sys, time
import bpy, cv2, numpy as np
from mathutils import Matrix, Vector
S = None; MATS = {}; BLOCKS = []; BULBS = []

def reset(seed=4):
    global S
    random.seed(seed); np.random.seed(seed); bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene; MATS.clear(); BLOCKS.clear(); BULBS.clear()
    S.render.engine = "CYCLES"; S.cycles.max_bounces, S.cycles.diffuse_bounces = 8, 6; S.cycles.sample_clamp_indirect = 1.5; S.cycles.sample_clamp_direct = 30; S.cycles.caustics_reflective = S.cycles.caustics_refractive = False
    w = bpy.data.worlds.new("w"); S.world = w; w.use_nodes = True

# ---- Tiles of detail: greys and tints that multiply a colour. 256 pixels, and they repeat.
def noise(n=256, beta=1.6, seed=0):
    r = np.random.default_rng(seed); f = np.fft.fftfreq(n); k = np.hypot(*np.meshgrid(f, f)); k[0, 0] = 1
    v = np.real(np.fft.ifft2(np.fft.fft2(r.standard_normal((n, n))) / k ** beta)); return (v - v.mean()) / v.std()
def tile(kind, n=256):
    y, x = np.mgrid[0:n, 0:n] / n; g = np.ones((n, n))
    if kind == "wood":
        rows, r = 4, np.random.default_rng(5); h = n // rows
        for i in range(rows):
            lines = cv2.resize(noise(n, 1.35, 20 + i)[:h, :n // 16], (n, h), interpolation=cv2.INTER_CUBIC); lines = (lines + np.roll(lines, n // 2, 1)) / 2
            a, at = i * h, int(r.uniform(0, n - 2)); g[a:a + h] = .93 + .035 * lines + r.uniform(-.09, .07); g[a:a + 2] *= .62; g[a:a + h, at:at + 2] *= .66
    elif kind == "grain": b = noise(n, 1.4, 9); g = .95 + .04 * cv2.resize(b[:, :12], (n, n), interpolation=cv2.INTER_CUBIC); g = (g + g[:, ::-1]) / 2
    elif kind == "weave": s = 32; g = .90 + .07 * np.sin(2 * np.pi * x * s) * np.sign(np.sin(2 * np.pi * y * s)) + .05 * np.sin(2 * np.pi * y * s) + .025 * noise(n, .6, 2)
    elif kind == "carpet": g = .88 + .06 * noise(n, .35, 6) + .03 * noise(n, 1.6, 7)
    elif kind == "knit": c = 12; v = (y * c + .33 * np.abs(((x * c) % 1) - .5) * 2) % 1; g = .78 + .24 * np.sin(np.pi * v) ** .7 + .02 * noise(n, .5, 8)
    elif kind == "plaster": g = .97 + .012 * noise(n, 1.2, 11) + .008 * noise(n, .3, 12)
    elif kind == "brick":
        r = np.random.default_rng(8); rows, cols = 8, 4; col = np.zeros((n, n, 3)); mort = 5; h, w = n // rows, n // cols; nn = noise(n, 1.0, 14) * .03 + noise(n, .3, 15) * .025
        for i in range(rows):
            for j in range(cols):
                tint = np.array([1, 1, 1]) * r.uniform(.78, 1.06) * np.array([1, r.uniform(.9, 1.02), r.uniform(.86, 1.02)]); xs = (np.arange(j * w, j * w + w) + (w // 2 if i % 2 else 0)) % n
                for q in range(i * h, i * h + h): col[q, xs] = tint
        yy, xx = np.mgrid[0:n, 0:n]; xo = (xx + np.where((yy // h) % 2, w // 2, 0) * 0 - np.where((yy // h) % 2, w // 2, 0)) % w; m = ((yy % h) < mort) | (xo < mort); col[m] = np.array([1.12, 1.10, 1.06]); return np.clip(col * (1 + nn[..., None]), 0, 1.25) / 1.25
    elif kind == "marble": v = np.abs(np.sin(3 * np.pi * 2 * (x + y) / 2 + 1.3 * noise(n, 1.9, 21))); g = .97 - .22 * (1 - v) ** 6
    elif kind == "leaf": g = .86 + .12 * np.cos(2 * np.pi * (y * 9 + np.abs(x - .5) * 7)) * .5 + .08 * (np.abs(x - .5) < .03) + .02 * noise(n, .8, 5)
    return np.clip(np.repeat(g[..., None], 3, 2), 0, 1)

def mat(name, color, rough=.8, detail=None, every=1.0, metal=0.0, glow=None, both=False, mirror=0.0):
    """`every`: metres of one tile. Colours are linear."""
    if name in MATS: return MATS[name]["m"]
    m = bpy.data.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes["Principled BSDF"]; b.inputs["Base Color"].default_value = (*color, 1); b.inputs["Roughness"].default_value = max(rough, .3)
    if glow: b.inputs["Emission Color"].default_value = (*glow, 1); b.inputs["Emission Strength"].default_value = 1
    MATS[name] = dict(m=m, color=color, rough=rough, detail=detail, every=every, metal=metal, glow=glow, both=both, mirror=mirror); return m

# ---- Shapes
def finish(o, m, bevel=0.0, smooth=True, seg=2):
    if m: o.data.materials.clear(); o.data.materials.append(m)
    bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.context.view_layer.objects.active = o
    if bevel: q = o.modifiers.new("b", "BEVEL"); q.width, q.segments, q.limit_method = bevel, seg, "ANGLE"; q.harden_normals = False
    if smooth: bpy.ops.object.shade_smooth_by_angle(angle=math.radians(40))
    return o
def box(x, y, z, w, d, h, m, bevel=.01, turn=0.0, seg=2): bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, z)); o = bpy.context.object; o.scale = (w, d, h); o.rotation_euler[2] = turn; bpy.ops.object.transform_apply(location=False, rotation=False, scale=True); return finish(o, m, min(bevel, w * .45, d * .45, h * .45), seg=seg)
def ball(x, y, z, rx, ry, rz, m, seg=16): bpy.ops.mesh.primitive_uv_sphere_add(segments=seg, ring_count=max(6, seg // 2), location=(x, y, z)); o = bpy.context.object; o.scale = (rx, ry, rz); bpy.ops.object.transform_apply(location=False, rotation=False, scale=True); return finish(o, m)
def rod(a, b, r, m, r2=None, seg=14, bevel=.004):
    a, b = Vector(a), Vector(b); bpy.ops.mesh.primitive_cone_add(vertices=seg, radius1=r, radius2=r if r2 is None else r2, depth=(b - a).length, location=(a + b) / 2); o = bpy.context.object; o.rotation_euler = (b - a).to_track_quat("Z", "Y").to_euler(); return finish(o, m, bevel, seg=1)
def ring(x, y, z, r, t, m, tilt=(0, 0, 0), seg=24): bpy.ops.mesh.primitive_torus_add(major_segments=seg, minor_segments=8, major_radius=r, minor_radius=t, location=(x, y, z), rotation=tilt); return finish(bpy.context.object, m)
def mesh(verts, faces, m, where=(0, 0, 0), turn=(0, 0, 0), smooth=True, sub=0):
    me = bpy.data.meshes.new("m"); me.from_pydata(verts, [], faces); o = bpy.data.objects.new("m", me); S.collection.objects.link(o); o.location, o.rotation_euler = where, turn
    if sub: q = o.modifiers.new("s", "SUBSURF"); q.levels = q.render_levels = sub
    return finish(o, m, 0, smooth)
def quad(a, b, c, d, m): return mesh([a, b, c, d], [(0, 1, 2, 3)], m, smooth=False)
def pillow(x, y, z, w, h, d, m, turn=(0, 0, 0), n=10):
    v, f = [], []
    for side in (1, -1):
        for i in range(n + 1):
            for j in range(n + 1): p, q = i / n * 2 - 1, j / n * 2 - 1; k = max(0, (1 - p ** 4) * (1 - q ** 4)); v.append((p * w / 2 * (1 - .06 * (1 - q * q)), side * d / 2 * k ** .5, q * h / 2 * (1 - .06 * (1 - p * p))))
    for s in range(2):
        for i in range(n):
            for j in range(n): a = s * (n + 1) ** 2 + i * (n + 1) + j; t = (a, a + 1, a + n + 2, a + n + 1); f.append(t[::-1] if s else t)
    o = mesh(v, f, m, (x, y, z), turn); w2 = o.modifiers.new("w", "WELD"); w2.merge_threshold = .002; return o
def cloth(x, y, z, w, d, m, wave=.02, turn=0.0, drop=0.0, n=14):
    """A blanket or a rug: a grid with folds; `drop` lets its long sides hang."""
    v, f = [], []
    for i in range(n + 1):
        for j in range(n + 1):
            p, q = i / n - .5, j / n - .5; h = wave * (math.sin(p * 17 + q * 5) + math.sin(q * 13 - p * 7)) * .5; e = max(0, abs(p) - .36) / .14; v.append((p * w * (1 - .10 * e * (drop > 0)), q * d, h - drop * e * e * (3 - 2 * e)))
    for i in range(n):
        for j in range(n): a = i * (n + 1) + j; f.append((a, a + n + 1, a + n + 2, a + 1))
    return mesh(v, f, m, (x, y, z), (0, 0, turn))
def block(x, y, w, d, turn=0.0, kind=""): BLOCKS.append([round(x, 3), round(y, 3), round(w, 3), round(d, 3), round(turn, 3)])
def bulb(x, y, z, power, color=(1, .58, .28), size=.07, kind="POINT"):
    l = bpy.data.objects.new("bulb", bpy.data.lights.new("bulb", kind)); S.collection.objects.link(l); l.location = (x, y, z); l.data.energy, l.data.color = power, color
    if kind == "POINT": l.data.shadow_soft_size = size
    BULBS.append(l); return l

# ---- Furniture. (x, y) is its middle on the floor; `turn` in radians, 0 looks at the camera (towards -y).
def group(before, x, y, turn, z=0):
    new = [o for o in S.objects if o not in before]; M = Matrix.Translation((x, y, z)) @ Matrix.Rotation(turn, 4, "Z")
    bpy.context.view_layer.update()
    for o in new: o.matrix_world = M @ o.matrix_world
    return new
def here(): return set(S.objects)
def legs(w, d, h, m, r=.022, slant=.03):
    for i in (-1, 1):
        for j in (-1, 1): rod((i * (w / 2 + slant), j * (d / 2 + slant), 0), (i * w / 2, j * d / 2, h), r * .75, m, r, 10)
def sofa(x, y, turn=0.0, w=2.1, color="sofa", foot="oak"):
    b = here(); c = MATS[color]["m"]; box(0, 0, .22, w, .88, .20, c, .05, seg=3); box(0, .36, .52, w, .20, .62, c, .08, seg=3); n = 3 if w > 1.8 else 2 if w > 1.2 else 1; e = (w - .40) / n
    for i in (-1, 1): box(i * (w / 2 - .09), 0, .42, .20, .88, .42, c, .08, seg=3)
    for i in range(n): X = -w / 2 + .20 + e * (i + .5); box(X, -.07, .40, e - .015, .70, .19, c, .06, seg=3); box(X, .22, .67, e - .03, .18, .42, c, .07, seg=3)
    legs(w - .25, .70, .13, MATS[foot]["m"], .024, .02); group(b, x, y, turn); block(x, y, w, .90, turn)
def table(x, y, w=.95, d=.60, h=.38, top="oak", leg="oak", turn=0.0, round_=False):
    b = here(); m = MATS[top]["m"]; rod((0, 0, h - .035), (0, 0, h), w / 2, m, seg=36, bevel=.01) if round_ else box(0, 0, h - .018, w, d, .036, m, .012); q = .62 if round_ else .86; legs(w * q, (w if round_ else d) * q, h - .03, MATS[leg]["m"]); group(b, x, y, turn); block(x, y, w, w if round_ else d, turn)
def shelf(x, y, w=1.0, h=1.9, d=.30, rows=5, turn=0.0, m="oak", seed=1, full=.8):
    b = here(); r = random.Random(seed); k = MATS[m]["m"]; t = .028
    for i in (-1, 1): box(i * (w / 2 - t / 2), 0, h / 2, t, d, h, k, .004, seg=1)
    box(0, d / 2 - .008, h / 2, w, .014, h, k, 0)
    for i in range(rows + 1): box(0, 0, t / 2 + i * (h - t) / rows, w - 2 * t, d, t, k, .004, seg=1)
    for i in range(rows):
        z0, room, X = t + i * (h - t) / rows, (h - t) / rows - t, -w / 2 + .05
        while X < w / 2 - .09:
            q = r.random()
            if q < full:
                for _ in range(r.randint(2, 6)):
                    bw, bh = r.uniform(.020, .042), room * r.uniform(.58, .88)
                    if X + bw > w / 2 - .05: break
                    box(X + bw / 2, r.uniform(-.02, .02), z0 + bh / 2, bw * .95, d * .62, bh, MATS[r.choice(BOOKS)]["m"], .003, seg=1); X += bw
                X += r.uniform(.01, .10)
            else:
                pick = r.choice(["ball", "vase", "box"]); s = min(.075, room * .35)
                if pick == "ball": ball(X + s, 0, z0 + s, s, s, s, MATS[r.choice(BOOKS)]["m"], 14)
                elif pick == "vase": rod((X + s, 0, z0), (X + s, 0, z0 + s * 1.9), s * .55, MATS["cream"]["m"], s * .75)
                else: box(X + s, 0, z0 + s * .7, s * 1.6, d * .5, s * 1.4, MATS["cream"]["m"], .008)
                X += s * 2.4
    group(b, x, y, turn); block(x, y, w, d + .04, turn)
def plant(x, y, size=.55, n=15, turn=0.0, z=0.0, pot="pot", seed=3, solid=True):
    b = here(); r = random.Random(seed); rod((0, 0, 0), (0, 0, size * .42), size * .20, MATS[pot]["m"], size * .27, 20, .012); rod((0, 0, size * .385), (0, 0, size * .40), size * .245, MATS["soil"]["m"], seg=18, bevel=0); leaf = MATS["leaf"]["m"]
    for i in range(n):
        a, lean, l = i * 2.39996, .30 + .95 * i / n, size * r.uniform(.85, 1.35); k, v, f = 6, [], []
        for j in range(k + 1):
            u = j / k; R = math.sin(lean * u * 1.7) * l; H = l * (u * 1.15 - .55 * lean * u * u); W = size * .15 * math.sin(math.pi * min(1, u * .95 + .05)) ** .7
            for q in (-1, 0, 1): v.append((math.cos(a) * R - math.sin(a) * W * q, math.sin(a) * R + math.cos(a) * W * q, size * .40 + H + abs(q) * W * .35))
        for j in range(k):
            for q in (0, 1): c = j * 3 + q; f.append((c, c + 1, c + 4, c + 3))
        mesh(v, f, leaf)
    group(b, x, y, turn, z)
    if solid and z < .1: block(x, y, size * .6, size * .6)
def hanging(x, y, z, size=.4, n=12, seed=2):
    b = here(); r = random.Random(seed); ball(0, 0, 0, size * .30, size * .30, size * .24, MATS["pot"]["m"]); leaf = MATS["leaf"]["m"]; rod((0, 0, size * .2), (0, 0, 3.2 - z), .004, MATS["dark"]["m"], seg=6, bevel=0)
    for i in range(n):
        a = i * 2.4; L = size * r.uniform(1.0, 2.3)
        for j in range(int(L / .055)):
            u = j * .055; q = a + r.uniform(-.8, .8); X, Y, Z = math.cos(a) * (size * .30 + min(u, .10)), math.sin(a) * (size * .30 + min(u, .10)), size * .14 - max(0, u - .08); s = .036
            mesh([(0, 0, 0), (s * .55, s * .5, .006), (0, s * 1.15, 0), (-s * .55, s * .5, .006)], [(0, 1, 2, 3)], leaf, (X, Y, Z), (r.uniform(-1.9, -.7), 0, q - math.pi / 2))
    group(b, x, y, 0, z)
def floorlamp(x, y, h=1.5, shade="shade", power=34):
    rod((x, y, 0), (x, y, .025), .15, MATS["dark"]["m"], seg=24); rod((x, y, .02), (x, y, h), .012, MATS["dark"]["m"], seg=8); cone(x, y, h, .21, .27, shade); bulb(x, y, h + .02, power); block(x, y, .3, .3); return [x, y, h]
def cone(x, y, z, r, h, shade="shade", top=.70):
    v, f, n = [], [], 28
    for i in range(n): a = 2 * math.pi * i / n; v += [(math.cos(a) * r, math.sin(a) * r, -h / 2), (math.cos(a) * r * top, math.sin(a) * r * top, h / 2)]
    for i in range(n): a = 2 * i; c = 2 * ((i + 1) % n); f.append((a, c, c + 1, a + 1))
    mesh(v, f, MATS[shade]["m"], (x, y, z))
def tablelamp(x, y, z, power=16, shade="shade", foot="cream"):
    ball(x, y, z + .085, .065, .065, .085, MATS[foot]["m"]); rod((x, y, z + .15), (x, y, z + .22), .010, MATS["dark"]["m"], seg=8); cone(x, y, z + .29, .13, .17, shade); bulb(x, y, z + .29, power, size=.05); return [x, y, z + .29]
def pendant(x, y, z, r=.17, power=26, top=3.0, shade="shade2"): rod((x, y, z + .10), (x, y, top), .005, MATS["dark"]["m"], seg=6, bevel=0); cone(x, y, z, r, r * .95, shade, .28); ball(x, y, z - .03, .045, .045, .045, MATS["bulb"]["m"], 12); bulb(x, y, z - .10, power, size=.05); return [x, y, z - .05]
def frame(x, y, z, w, h, art, turn=0.0, border="oak"): b = here(); box(0, 0, 0, w, .025, h, MATS[border]["m"], .006, seg=1); box(0, -.012, 0, w - .05, .010, h - .05, MATS[art]["m"], 0); group(b, x, y, turn, z)
def curtain(x, y, z0, z1, w, m, turn=0.0, folds=6):
    v, f, n = [], [], folds * 6
    for i in range(n + 1):
        for z in (z0, (z0 + z1) / 2, z1): u = i / n; v.append(((u - .5) * w * (1 if z != (z0 + z1) / 2 else .97), .045 * math.sin(u * folds * 2 * math.pi), z))
    for i in range(n):
        for j in (0, 1): a = i * 3 + j; f.append((a, a + 3, a + 4, a + 1))
    b = here(); mesh(v, f, MATS[m]["m"]); group(b, x, y, turn)
def mug(x, y, z, m="cream"): rod((x, y, z), (x, y, z + .085), .036, MATS[m]["m"], .040, 16); ring(x + .044, y, z + .045, .024, .006, MATS[m]["m"], (math.pi / 2, 0, 0), 12)
def books(x, y, z, n=3, turn=.2, seed=1):
    r = random.Random(seed)
    for i in range(n): box(x + r.uniform(-.01, .01), y, z + .016 + i * .032, .22 - i * .015, .16, .030, MATS[r.choice(BOOKS)]["m"], .004, turn + r.uniform(-.25, .25), 1)
BOOKS = ["b1", "b2", "b3", "b4", "b5", "cream"]
def usual():
    """The colours of the house: warm woods, cream, and the teal and orange of Aurora."""
    mat("oak", (.46, .27, .13), .55, "grain", .8); mat("walnut", (.20, .10, .05), .5, "grain", .8); mat("floor", (.42, .25, .13), .38, "wood", 1.1, mirror=.35); mat("wall", (.70, .66, .60), .95, "plaster", 2); mat("cream", (.78, .72, .62), .7)
    mat("dark", (.035, .035, .042), .45, metal=.4); mat("pot", (.60, .30, .17), .85, "plaster", .5); mat("soil", (.05, .03, .02), 1); mat("leaf", (.055, .22, .065), .55, "leaf", .22, both=True); mat("sofa", (.07, .27, .28), .95, "weave", .35)
    mat("shade", (.95, .80, .58), .9, glow=(1.0, .55, .24), both=True); mat("shade2", (.06, .10, .11), .5, both=True); mat("bulb", (1, .9, .7), .5, glow=(1, .75, .42)); mat("brass", (.75, .50, .18), .3, metal=.9)
    for n, c in zip(BOOKS, [(.55, .16, .10), (.08, .22, .30), (.72, .45, .12), (.16, .30, .18), (.30, .13, .28)]): mat(n, c, .8)

# ---- To the file
def pack(objects, name="light"):
    """All in one mesh, with its modifiers applied, and a second set of coordinates where no two faces share a place."""
    for o in objects:
        bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.context.view_layer.objects.active = o
        for m in list(o.modifiers): bpy.ops.object.modifier_apply(modifier=m.name)
    bpy.ops.object.select_all(action="DESELECT"); [o.select_set(True) for o in objects]; bpy.context.view_layer.objects.active = objects[0]; bpy.ops.object.join(); o = bpy.context.object; bpy.ops.object.transform_apply(location=True, rotation=True, scale=True); return o
def unwrap(o, margin=.0016):
    while o.data.uv_layers: o.data.uv_layers.remove(o.data.uv_layers[0])
    o.data.uv_layers.new(name="light"); bpy.context.view_layer.objects.active = o; bpy.ops.object.mode_set(mode="EDIT"); bpy.ops.mesh.select_all(action="SELECT"); bpy.ops.uv.smart_project(angle_limit=math.radians(66), island_margin=margin, area_weight=0, correct_aspect=True, scale_to_bounds=False); bpy.ops.object.mode_set(mode="OBJECT")
def bake(o, size, samples, what):
    """The light that arrives at each point, without the colour of the things: linear, as float."""
    im = bpy.data.images.new("bake", size, size, float_buffer=True)
    for m in o.data.materials: n = m.node_tree.nodes; t = n.get("BAKE") or n.new("ShaderNodeTexImage"); t.name = "BAKE"; t.image = im; n.active = t
    S.cycles.samples = samples; S.cycles.use_adaptive_sampling = False; S.render.bake.margin = 3; S.render.bake.use_pass_direct, S.render.bake.use_pass_indirect, S.render.bake.use_pass_color = True, True, False
    bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); bpy.context.view_layer.objects.active = o; t0 = time.time(); bpy.ops.object.bake(type="DIFFUSE"); a = np.empty(size * size * 4, np.float32); im.pixels.foreach_get(a); a = a.reshape(size, size, 4)[::-1]; print("BAKE", what, round(time.time() - t0), "s, mean", a[..., :3].mean(), "p99", np.percentile(a[..., :3], 99), flush=True); return a[..., :3].copy()
SCALE = 6.0
def lightmap(a, path):
    """Kept as the root of the light over SCALE, in a JPEG, after taking the grain out without crossing the edges."""
    med = np.stack([cv2.medianBlur(a[..., k].astype(np.float32), 5) for k in range(3)], 2); a = np.where(a > med * 1.9 + .02, med, a)  # grains of light that the samples have not settled
    e = np.sqrt(np.clip(a / SCALE, 0, 1)).astype(np.float32); hole = (a.max(2) <= 0).astype(np.uint8); e8 = (e * 255).astype(np.uint8); e8 = cv2.inpaint(e8, hole, 3, cv2.INPAINT_TELEA) if hole.mean() < .6 else e8
    n8 = cv2.fastNlMeansDenoisingColored(cv2.cvtColor(e8, cv2.COLOR_RGB2BGR), None, 5, 5, 5, 15); f = cv2.bilateralFilter(cv2.cvtColor(n8, cv2.COLOR_BGR2RGB).astype(np.float32), 7, 11, 3)
    if "lamps" in path:  # small lamps leave more grain
        for _ in range(3): f = cv2.bilateralFilter(f, 9, 34, 2.6)
    cv2.imwrite(path, cv2.cvtColor(np.clip(f, 0, 255).astype(np.uint8), cv2.COLOR_RGB2BGR), [cv2.IMWRITE_JPEG_QUALITY, 93])

def corner(o, second="light"):
    """Every corner of every triangle: where, which way, the two coordinates, and its colour. By material."""
    me = o.data; me.calc_loop_triangles(); n = len(me.loops); normal = np.empty(n * 3, np.float32); me.corner_normals.foreach_get("vector", normal); normal = normal.reshape(-1, 3)
    vi = np.empty(n, np.int32); me.loops.foreach_get("vertex_index", vi); co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("co", co); co = co.reshape(-1, 3)[vi]
    uv = np.zeros((n, 2), np.float32); layer = me.uv_layers.get(second)
    if layer: q = np.empty(n * 2, np.float32); layer.data.foreach_get("uv", q); uv = q.reshape(-1, 2).copy(); uv[:, 1] = 1 - uv[:, 1]
    ao = None; c = me.color_attributes.get("ao")
    if c: q = np.empty(n * 4, np.float32); c.data.foreach_get("color", q); ao = q.reshape(-1, 4)[:, 0]
    tl = np.empty(len(me.loop_triangles) * 3, np.int32); me.loop_triangles.foreach_get("loops", tl); tm = np.empty(len(me.loop_triangles), np.int32); me.loop_triangles.foreach_get("material_index", tm); return co, normal, uv, ao, tl.reshape(-1, 3), tm
def write(path, objects, nodes=None, embed=True):
    """objects: [(name, object)]. A .glb with one node for each; positions, normals, the detail's coordinates (by the box), the light's and the shade."""
    out, views, acc, meshes, nds, mats, images, index = b"", [], [], [], [], [], [], {}
    def add(a, ctype, kind, lim=False):
        nonlocal out
        views.append({"buffer": 0, "byteOffset": len(out), "byteLength": a.nbytes}); e = {"bufferView": len(views) - 1, "componentType": ctype, "count": len(a), "type": kind}
        if lim: e["min"], e["max"] = a.min(0).tolist(), a.max(0).tolist()
        acc.append(e); out += a.tobytes(); out += bytes(-len(out) % 4); return len(acc) - 1
    def material(name):
        if name in index: return index[name]
        k = MATS[name]; e = {"name": name, "pbrMetallicRoughness": {"baseColorFactor": [*map(float, k["color"]), 1], "metallicFactor": k["metal"], "roughnessFactor": k["rough"]}, "extras": {"mirror": k["mirror"]}}
        if k["glow"]: e["emissiveFactor"] = list(map(float, k["glow"]))
        if k["both"]: e["doubleSided"] = True
        if k["detail"]:
            at = next((i for i, (d, _) in enumerate(images) if d == k["detail"]), None)
            if at is None: images.append((k["detail"], cv2.imencode(".png", cv2.cvtColor((tile(k["detail"]) * 255).astype(np.uint8), cv2.COLOR_RGB2BGR))[1].tobytes())); at = len(images) - 1
            e["pbrMetallicRoughness"]["baseColorTexture"] = {"index": at}
        mats.append(e); index[name] = len(mats) - 1; return index[name]
    total = 0
    for name, o in objects:
        co, no, uv, ao, tl, tm = corner(o); prims = []
        for s, sl in enumerate(o.material_slots):
            t = tl[tm == s]
            if not len(t): continue
            k = MATS[sl.material.name]; c = t.reshape(-1); p, n, l = co[c], no[c], uv[c]; ax = np.repeat(np.abs(np.cross(p[1::3] - p[::3], p[2::3] - p[::3])).argmax(1), 3); d = np.where((ax == 2)[:, None], p[:, [0, 1]], np.where((ax == 0)[:, None], p[:, [1, 2]], p[:, [0, 2]])) / k["every"]; d[:, 1] *= -1
            row = [np.round(p, 4), np.round(n, 2), np.round(d, 4), np.round(l, 5)] + ([np.round(ao[c, None], 2)] if ao is not None else []); u, first, inv = np.unique(np.hstack(row).astype(np.float32), axis=0, return_index=True, return_inverse=True); inv = inv.reshape(-1)
            P, N = p[first][:, [0, 2, 1]].copy(), n[first][:, [0, 2, 1]].copy(); P[:, 2] *= -1; N[:, 2] *= -1
            at = {"POSITION": add(P.astype(np.float32), 5126, "VEC3", True), "NORMAL": add(N.astype(np.float32), 5126, "VEC3"), "TEXCOORD_0": add(d[first].astype(np.float32), 5126, "VEC2"), "TEXCOORD_1": add(l[first].astype(np.float32), 5126, "VEC2")}
            if ao is not None: g = np.clip(ao[c][first] * 255, 0, 255).astype(np.uint8); at["COLOR_0"] = add(np.stack([g, g, g, np.full_like(g, 255)], 1), 5121, "VEC4"); acc[-1]["normalized"] = True
            ix = inv.astype(np.uint16 if len(u) < 65536 else np.uint32); total += len(ix) // 3; prims.append({"attributes": at, "indices": add(ix, 5123 if ix.dtype == np.uint16 else 5125, "SCALAR"), "material": material(sl.material.name)})
        meshes.append({"name": name, "primitives": prims}); nds.append({"name": name, "mesh": len(meshes) - 1})
    ims = []
    for d, data in images: views.append({"buffer": 0, "byteOffset": len(out), "byteLength": len(data)}); out += data; out += bytes(-len(out) % 4); ims.append({"name": d, "bufferView": len(views) - 1, "mimeType": "image/png"})
    j = {"asset": {"version": "2.0", "generator": "MuseNX2 tools/render", "copyright": "@amariscalc, MIT"}, "scene": 0, "scenes": [{"nodes": list(range(len(nds)))}], "nodes": nds, "meshes": meshes, "materials": mats, "accessors": acc, "bufferViews": views, "buffers": [{"byteLength": len(out)}]}
    if ims: j["images"] = ims; j["textures"] = [{"source": i} for i in range(len(ims))]
    t = json.dumps(j, separators=(",", ":")).encode(); t += b" " * (-len(t) % 4); open(path, "wb").write(struct.pack("<4sII", b"glTF", 2, 28 + len(t) + len(out)) + struct.pack("<I4s", len(t), b"JSON") + t + struct.pack("<I4s", len(out), b"BIN\0") + out); print("GLB", path, total, "triangles", (28 + len(t) + len(out)) // 1024, "KB", flush=True)

def sun(way, power, color=(1, .86, .66), soft=.02): l = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN")); S.collection.objects.link(l); l.rotation_euler = Vector(way).to_track_quat("-Z", "Y").to_euler(); l.data.energy, l.data.color, l.data.angle = power, color, soft; return l
def portal(where, look, w, h, power, color): l = bpy.data.objects.new("a", bpy.data.lights.new("a", "AREA")); S.collection.objects.link(l); l.data.shape, l.data.size, l.data.size_y, l.data.energy, l.data.color = "RECTANGLE", w, h, power, color; l.location = where; l.rotation_euler = (Vector(look) - Vector(where)).to_track_quat("-Z", "Y").to_euler(); return l
def room(folder, world, daylight, quick=False, size=1024):
    """Bakes the two lights (that of the window and that of the lamps) and writes the room."""
    os.makedirs(folder, exist_ok=True); o = pack([q for q in S.objects if q.type == "MESH"]); print("MESH", len(o.data.polygons), flush=True); unwrap(o); n = 512 if quick else size; bg = S.world.node_tree.nodes["Background"]
    glowing = [(k["m"].node_tree.nodes["Principled BSDF"], k) for k in MATS.values() if k["glow"]]
    for l in daylight: l.hide_render = False
    for l in BULBS: l.hide_render = True
    for b, k in glowing: b.inputs["Emission Strength"].default_value = 0
    bg.inputs[0].default_value, bg.inputs[1].default_value = (.55, .72, 1, 1), .35; lightmap(bake(o, n, 24 if quick else 144, "day"), os.path.join(folder, "day.jpg"))
    for l in daylight: l.hide_render = True
    for l in BULBS: l.hide_render = False
    bg.inputs[1].default_value = .0; lightmap(bake(o, n, 24 if quick else 144, "lamps"), os.path.join(folder, "lamps.jpg"))
    write(os.path.join(folder, "room.glb"), [("room", o)]); flip = lambda p: [round(p[0], 3), round(p[2], 3), round(-p[1], 3)]
    w = {"format": 1, "base": "room.glb", "light": {"day": "day.jpg", "lamps": "lamps.jpg", "scale": SCALE}}
    for k, v in world.items(): w[k] = v
    w["blocks"] = [[b[0], round(-b[1], 3), b[2], b[3], b[4]] for b in BLOCKS]
    open(os.path.join(folder, "world.json"), "w").write(json.dumps(w, indent=1)); return flip
