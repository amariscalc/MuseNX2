# MuseNX2 — SPDX-License-Identifier: MIT
"""Makes "Candela 3D": a character of the project's own, as a glTF 2.0 file with the skeleton of somebody (hips, a back of three,
neck, shoulders, elbows, knees, ankles), whose points follow several bones at once where it bends, shapes for its eyes and its
mouth, and knitted textures. Its movements are those of assets/animations. Original work, MIT.   python tools/render/candela_glb.py [OUT.glb]   (numpy, Pillow)"""
import io, json, math, pathlib, struct, sys
import numpy as np
from PIL import Image, ImageFilter
OUT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2] / "assets/avatars/candela-3d/candela.glb"
rng = np.random.default_rng(4); tau = 2 * math.pi

# ---- Pictures: knitting, wool and a leaf --------------------------------------------------------------------------------
def png(a): b = io.BytesIO(); Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).save(b, "PNG", optimize=True); return b.getvalue()
def knit(size, across, down, color, dark, blush=None):
    """Rows of stitches, each one two threads that meet in a V."""
    y, x = np.mgrid[0:size, 0:size] / size; u, v = (x * across) % 1, y * down; best = np.full((size, size), -9.0)
    for row in (-1, 0, 1, 2):
        dv = v - np.floor(v) - row + .3
        for side in (-1, 1):
            cx = .5 + side * .235; a = side * .50; px, py = (u - cx + .5) % 1 - .5, dv - .5; rx, ry = px * math.cos(a) + py * math.sin(a), -px * math.sin(a) + py * math.cos(a)
            h = 1 - (rx / .235) ** 2 - (ry / .72) ** 2; twist = .10 * np.sin((ry * 3.2 + rx * 2.2) * tau); best = np.maximum(best, np.where(h > 0, np.sqrt(np.maximum(h, 0)) + twist * (h > .1) - .02 * row, -1))
    lit = np.clip(best, 0, 1.1); lit = .30 + .72 * lit + rng.normal(0, .025, lit.shape); tone = np.array(dark) + (np.array(color) - np.array(dark)) * lit[..., None]
    if blush:
        for cx, cy, r in blush: k = np.exp(-(((x - cx) / r) ** 2 + ((y - cy) / (r * .8)) ** 2))[..., None] * .62; tone = tone * (1 - k) + np.array((236, 84, 66)) * (.55 + .5 * lit[..., None]) * k
    return png(tone)
def wool(size, color, dark, grain=26):
    n = np.zeros((size, size)); 
    for k in (grain, grain * 2, grain * 5): t = rng.random((k, k)); im = Image.fromarray((np.pad(t, ((0, 1), (0, 1)), "wrap") * 255).astype(np.uint8)).resize((size + size // k, size + size // k), Image.BICUBIC); n += np.asarray(im, float)[:size, :size] / 255 / 3
    n = np.clip((n - .28) * 2.2, 0, 1)[..., None]; return png(np.array(dark) + (np.array(color) - np.array(dark)) * n)
def leaf_picture(size=256):
    y, x = np.mgrid[0:size, 0:size] / size; mid = np.abs(x - .5); vein = np.maximum(np.exp(-(mid / .018) ** 2), .75 * np.exp(-((((y * 7 + mid * 6) % 1) - .5) / .09) ** 2) * (mid < .46)); t = np.array((34, 116, 40)) * (.80 + .35 * np.sin(y * 60 + x * 9) ** 2 * .3)[..., None]
    return png(t * (1 - vein[..., None] * .8) + np.array((150, 206, 96)) * vein[..., None] * .8 + rng.normal(0, 5, (size, size, 1)))
PICTURES = [knit(1024, 46, 30, (255, 142, 34), (150, 58, 6), [(.25 - .083, .565, .034), (.25 + .083, .565, .034)]), wool(256, (240, 226, 200), (170, 148, 120)), leaf_picture(), wool(256, (150, 92, 58), (72, 40, 26), 34), wool(256, (206, 74, 58), (120, 30, 26), 34), knit(512, 30, 22, (96, 186, 178), (24, 84, 88)), knit(512, 40, 34, (92, 104, 150), (30, 36, 66))]
lin = lambda *c: [round((v / 255) ** 2.2, 4) for v in c] + [1]
MATERIALS = [dict(name="knit", base=[1, 1, 1, 1], rough=.95, picture=0), dict(name="wool", base=[1, 1, 1, 1], rough=1, picture=1), dict(name="leaf", base=[1, 1, 1, 1], rough=.55, picture=2, both=True), dict(name="cord", base=[1, 1, 1, 1], rough=.9, picture=3), dict(name="cuff", base=[1, 1, 1, 1], rough=.95, picture=4),
             dict(name="boot", base=lin(196, 84, 40), rough=.34), dict(name="eye", base=lin(16, 12, 14), rough=.07), dict(name="gleam", base=[1, 1, 1, 1], rough=.3, glow=[1, 1, 1]), dict(name="mouth", base=lin(86, 22, 26), rough=.6, both=True), dict(name="tongue", base=lin(236, 104, 100), rough=.45, both=True), dict(name="sole", base=lin(92, 44, 26), rough=.8), dict(name="sweater", base=[1, 1, 1, 1], rough=.95, picture=5), dict(name="trousers", base=[1, 1, 1, 1], rough=.95, picture=6)]
M = {m["name"]: i for i, m in enumerate(MATERIALS)}

# ---- The skeleton --------------------------------------------------------------------------------------------------------
K, C1 = .56, np.array((0, 1.43, 0)); ON = lambda *p: tuple((np.array(p, float) - (0, 1.02, 0)) * K + C1)  # the head is made big, round (0, 1.02, 0), and taken to its place
BONES = [("root", None, (0, 0, 0)), ("hips", "root", (0, .685, 0)), ("spine", "hips", (0, .765, -.004)), ("chest", "spine", (0, .865, -.008)), ("upperChest", "chest", (0, .955, -.010)), ("neck", "upperChest", (0, 1.045, -.006)), ("head", "neck", (0, 1.100, 0)), ("stem", "head", ON(0, 1.62, 0)), ("leaf.L", "head", ON(.05, 1.60, 0)), ("leaf.R", "head", ON(-.05, 1.60, 0)), ("eyes", "head", ON(0, 1.06, .50))]
for n, s in (("left", 1), ("right", -1)): BONES += [(n + "Shoulder", "upperChest", (s * .045, 1.005, -.006)), (n + "UpperArm", n + "Shoulder", (s * .132, 1.002, -.006)), (n + "LowerArm", n + "UpperArm", (s * .322, 1.002, -.008)), (n + "Hand", n + "LowerArm", (s * .500, 1.002, 0)), (n + "UpperLeg", "hips", (s * .082, .650, 0)), (n + "LowerLeg", n + "UpperLeg", (s * .082, .382, .006)), (n + "Foot", n + "LowerLeg", (s * .082, .098, -.008)), (n + "Toes", n + "Foot", (s * .082, .034, .078))]
B = {b[0]: i for i, b in enumerate(BONES)}; HEAD = {b[0]: np.array(b[2], float) for b in BONES}

# ---- Meshes. +Y is up and +Z the front ------------------------------------------------------------------------------------
parts = []
def normals(p, f):
    n = np.zeros_like(p); c = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
    for k in range(3): np.add.at(n, f[:, k], c)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
def weld(p, n):  # one normal for the points of a seam
    key = np.round(p, 5); _, i = np.unique(key, axis=0, return_inverse=True); s = np.zeros((i.max() + 1, 3)); np.add.at(s, i.ravel(), n); s = s[i.ravel()]; return s / np.maximum(np.linalg.norm(s, axis=1, keepdims=True), 1e-9)
def grid(nu, nv, fn, flip=False):
    u, v = np.meshgrid(np.linspace(0, 1, nu + 1), np.linspace(0, 1, nv + 1)); p = fn(u.ravel(), v.ravel()); a = (np.arange(nv)[:, None] * (nu + 1) + np.arange(nu)[None]).ravel(); f = np.concatenate([np.stack([a, a + nu + 1, a + 1], 1), np.stack([a + 1, a + nu + 1, a + nu + 2], 1)])
    return p, f[:, ::-1] if flip else f, np.stack([u.ravel(), v.ravel()], 1)
def add(mat, p, f, uv, bone, shapes=None, blend=None):
    if bone in ("head", "stem", "leaf.L", "leaf.R", "eyes"): p = ON(0, 0, 0) + p * K; shapes = {k: v * K for k, v in (shapes or {}).items()}
    n = weld(p, normals(p, f)); w = np.zeros((len(p), 4)); j = np.zeros((len(p), 4), int); j[:, 0] = B[bone]; w[:, 0] = 1
    if blend: other, k = blend; j[:, 1] = B[other]; w[:, 1] = k; w[:, 0] = 1 - k
    parts.append(dict(mat=M[mat], p=p, f=f, uv=uv, n=n, j=j, w=w, shapes=shapes or {}))
R = np.array((.60, .625, .55)); C = np.array((0, 1.02, 0))
def ground(th, ph, more=0.0):
    """The body: an orange with its segments, flatter above and below. th goes round from the front, ph up from the middle."""
    seg = 1 - .020 * np.abs(np.cos(th * 5)) ** .5 * np.cos(ph) ** .6 * 1.0; h = np.sin(ph); h = np.sign(h) * np.abs(h) ** 1.12
    return np.stack([C[0] + (R[0] * seg + more) * np.cos(ph) ** .92 * np.sin(th), C[1] + (R[1] + more) * h, C[2] + (R[2] * seg + more) * np.cos(ph) ** .92 * np.cos(th)], -1)
p, f, uv = grid(120, 80, lambda u, v: ground((u - .25) * tau, (.5 - v) * math.pi * .995)); add("knit", p, f, uv, "head")
def ball(c, r, mat, bone, nu=28, nv=18, bump=0.0, rep=(3, 2), shapes=None, **k):
    r = np.array(r, float) * np.ones(3); c = np.array(c, float); noise = rng.random((nv + 1, nu + 1)); noise[:, -1] = noise[:, 0]; noise[0] = noise[0, 0]; noise[-1] = noise[-1, 0]
    def fn(u, v): t, q = u * tau, (.5 - v) * math.pi; d = np.stack([np.cos(q) * np.sin(t), np.sin(q), np.cos(q) * np.cos(t)], -1); return c + d * r * (1 + bump * (noise.ravel()[:, None] - .5))
    p, f, uv = grid(nu, nv, fn); add(mat, p, f, uv * np.array(rep), bone, {s: g(p, c) for s, g in (shapes or {}).items()}, **k)
def tube(path, r, mat, bone, nu=18, rep=(2, 4), blend=None, ridge=0.0, close=True):
    path = np.array(path, float); r = np.broadcast_to(np.array(r, float), (len(path),)).copy(); t = np.gradient(path, axis=0); t /= np.linalg.norm(t, axis=1, keepdims=True); side = np.cross(t, (0, 0, 1.0)); bad = np.linalg.norm(side, axis=1) < .1; side[bad] = np.cross(t[bad], (1.0, 0, 0)); side /= np.linalg.norm(side, axis=1, keepdims=True); up = np.cross(side, t)
    def fn(u, v): i = np.clip(np.round(v * (len(path) - 1)).astype(int), 0, len(path) - 1); a = u * tau; q = r[i] * (1 + ridge * np.sin(a * 12)); return path[i] + side[i] * (np.cos(a) * q)[:, None] + up[i] * (np.sin(a) * q)[:, None]
    p, f, uv = grid(nu, len(path) - 1, fn, True); add(mat, p, f, uv * np.array(rep), bone, None, blend and (blend[0], np.clip(blend[1](uv[:, 1]), 0, 1)))
def ring(y, r, thick, mat, bone="head", z=1.0, n=54):
    def fn(u, v): a, b = u * tau, v * tau; k = thick * (1 + .20 * np.sin(a * n + np.sin(b) * 1.5)); return np.stack([(r + k * np.cos(b)) * np.sin(a), y + k * np.sin(b), (r * z + k * np.cos(b)) * np.cos(a)], -1)
    p, f, uv = grid(108, 8, fn, True); add(mat, p, f, uv * np.array((14, 1)), bone)
ring(1.585, .235, .042, "cord", z=.94); ring(1.545, .285, .030, "cord", z=.94)
for turn in (0, math.pi): a = np.linspace(0, 1, 26); h = np.sin(a * math.pi); tube(np.stack([-.10 + .20 * a + .022 * np.cos(a * 22 + turn), 1.58 + .20 * h + .022 * np.sin(a * 22 + turn), .022 * np.sin(a * 22 + turn)], 1), .021, "cord", "stem", 10, (1, 6))
for s, n in ((1, "leaf.L"), (-1, "leaf.R")):
    def fn(u, v): w = np.sin(np.clip(v, 0, 1) ** .75 * math.pi) ** .8 * .165; x = (u - .5) * 2; l = v * .56; return np.stack([s * (.06 + l * .93), 1.60 + .16 * np.sin(v * 1.9) - .20 * v ** 3 - x * w * .80 + .006 * np.sin(v * 40) * np.abs(x), x * w * .62 + .10 * v + .05 * np.abs(x) * w / .165], -1)
    p, f, uv = grid(10, 22, fn, s < 0); add("leaf", p, f, uv, n)
# ---- The body: tubes that go along the bones. Each point follows the bone where it is, and near a joint the two of them ---------
def body(path, rx, rz, mat, joints, soft=.05, nu=26, rep=(3, 6), cap=True):
    """`joints`: the bone from which place of the path, in parts of its length; `soft`: how far from a joint both are followed."""
    path = np.array(path, float); long = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]); whole = long[-1]; m = 40; v_ = np.linspace(0, whole, m + 1); path = np.stack([np.interp(v_, long, path[:, k]) for k in range(3)], 1)
    rx, rz = (np.interp(v_ / whole, np.linspace(0, 1, len(x)), x) for x in (rx, rz)); t = np.gradient(path, axis=0); t /= np.linalg.norm(t, axis=1, keepdims=True); front = np.tile((0, 0, 1.0), (m + 1, 1)); side = np.cross(front, t); side /= np.linalg.norm(side, axis=1, keepdims=True); front = np.cross(t, side)
    def fn(u, v): i = np.clip(np.round(v * m).astype(int), 0, m); a = u * tau; return path[i] + side[i] * (np.cos(a) * rx[i])[:, None] + front[i] * (np.sin(a) * rz[i])[:, None]
    p, f, uv = grid(nu, m, fn); at = uv[:, 1]
    if normals(p, f)[(m // 2) * (nu + 1) + 3] @ (p[(m // 2) * (nu + 1) + 3] - path[m // 2]) < 0: f = f[:, ::-1]
    w = np.ones((len(p), len(joints))); k = soft / whole
    for i, (_, a) in enumerate(joints):
        if i: h = np.clip((at - a + k) / (2 * k), 0, 1); h = h * h * (3 - 2 * h); w[:, :i] *= (1 - h)[:, None]; w[:, i] = h
    e = dict(mat=M[mat], p=p, f=f, uv=uv * np.array(rep), n=weld(p, normals(p, f)), shapes={}); o = np.argsort(-w, 1)[:, :4]; q = np.take_along_axis(w, o, 1); n = q.shape[1]
    e["j"] = np.zeros((len(p), 4), int); e["w"] = np.zeros((len(p), 4)); e["j"][:, :n] = np.array([B[b] for b, _ in joints])[o]; e["w"][:, :n] = q / q.sum(1, keepdims=True); parts.append(e)
def round_(c, axis, r, thick, mat, bone, n=30, z=1.0):  # a ring of stitches round a bone
    c = np.array(c, float); a = np.array(axis, float); a /= np.linalg.norm(a); x = np.cross(a, (0, 0, 1.0)); x /= np.linalg.norm(x); y = np.cross(a, x)
    def fn(u, v): q, b = u * tau, v * tau; k = thick * (1 + .16 * np.sin(q * n)); e = x * np.cos(q)[:, None] + y * z * np.sin(q)[:, None]; return c + e * (r + k * np.cos(b))[:, None] + a * (k * np.sin(b))[:, None]
    p, f, uv = grid(72, 8, fn); f = f if ((p[f[0, 1]] - p[f[0, 0]])[None] is not None and normals(p, f)[0] @ (x) > 0) else f[:, ::-1]; add(mat, p, f, uv * np.array((8, 1)), bone)
body([(0, .598, 0), (0, .685, 0), (0, .865, -.006), (0, 1.010, -.008), (0, 1.105, 0)], [.118, .152, .154, .150, .150, .152, .150, .118, .066, .058], [.098, .126, .128, .122, .118, .116, .112, .096, .064, .058], "sweater", [("hips", 0), ("spine", .33), ("chest", .53), ("upperChest", .70), ("neck", .88)], .055, 40, (2.2, 1.6))
round_((0, .617, 0), (0, 1, 0), .126, .020, "cuff", "hips", 44, .85); round_((0, 1.055, -.002), (0, 1, 0), .072, .022, "cuff", "neck", 28, .95)
ball((0, .622, 0), (.128, .070, .108), "trousers", "hips", 28, 16, 0, (2, 1))
for n, s in (("left", 1), ("right", -1)):
    J = lambda b: HEAD[n + b]
    body([J("UpperLeg") + (0, .035, 0), J("LowerLeg"), J("Foot") + (0, -.012, 0)], [.070, .080, .076, .070, .064, .062, .062, .058, .056], [.074, .084, .078, .070, .066, .064, .064, .060, .056], "trousers", [("hips", 0), (n + "UpperLeg", .09), (n + "LowerLeg", .520), (n + "Foot", .965)], .048, 24, (1.4, 2))
    body([(s * .075, 1.002, -.006), J("UpperArm"), J("LowerArm"), J("Hand") + (s * .010, 0, 0)], [.060, .064, .058, .054, .053, .052, .050, .047, .045], [.058, .062, .058, .054, .053, .052, .050, .047, .045], "sweater", [("upperChest", 0), (n + "Shoulder", .06), (n + "UpperArm", .15), (n + "LowerArm", .572), (n + "Hand", .985)], .042, 22, (1.0, 1.7))
    round_(J("Hand") - (s * .012, 0, 0), (1, 0, 0), .046, .016, "cuff", n + "LowerArm", 22); ball(J("Hand") + (s * .062, -.004, .002), (.066, .044, .054), "wool", n + "Hand", 26, 18, .14, (2, 1.4)); ball(J("Hand") + (s * .040, .006, .050), (.034, .024, .028), "wool", n + "Hand", 14, 10, .14, (1, 1))
    x = J("Foot")[0]; round_((x, .128, -.004), (0, 1, 0), .058, .019, "cuff", n + "Foot", 24)
    for c, q, mat, nv in (((x, .066, .030), (.074, .066, .118), "boot", 20), ((x, .017, .032), (.079, .021, .124), "sole", 8)):  # the boot bends where the toes begin
        k = len(parts); ball(c, q, mat, n + "Foot", 30, nv); e = parts[k]; h = np.clip((e["p"][:, 2] - .050) / .050, 0, 1); e["j"][:, 1] = B[n + "Toes"]; e["w"][:, 1] = h; e["w"][:, 0] = 1 - h
# ---- The face, on the front of the body --------------------------------------------------------------------------------------
def on(x, y, more=0.0):
    ph = np.arcsin(np.clip(np.sign(y) * np.abs(np.clip(y / R[1], -1, 1)) ** (1 / 1.12), -1, 1)); th = np.arcsin(np.clip(x / (R[0] * np.maximum(np.cos(ph), .2) ** .92), -1, 1)); return ground(th, ph, more)
def squeeze(k, arch=0.0): return lambda p, c: np.stack([np.zeros(len(p)), (p[:, 1] - c[1]) * (k - 1) + arch * (1 - ((p[:, 0] - c[0]) / .075) ** 2) * (1 if arch else 0), np.zeros(len(p))], 1)
for s in (-1, 1):
    c = on(np.array([s * .205]), np.array([.045]), .008)[0]
    ball(c, (.070, .092, .034), "eye", "eyes", 26, 18, shapes=dict(blink=squeeze(.07), happy=squeeze(.12, .050), wide=squeeze(1.16), sad=lambda p, c: np.stack([np.zeros(len(p)), (p[:, 1] - c[1]) * -.30 - np.maximum(0, s * (p[:, 0] - c[0])) * .35, np.zeros(len(p))], 1)))
    low = lambda p, q, t=c: np.stack([np.zeros(len(p)), -(p[:, 1] - t[1]) * .95, np.full(len(p), -.045)], 1)
    ball(c + np.array((.022, .034, .031)), (.019, .024, .008), "gleam", "eyes", 14, 8, shapes=dict(blink=low, happy=low)); ball(c + np.array((-.022, -.030, .030)), (.009, .011, .006), "gleam", "eyes", 10, 6, shapes=dict(blink=low, happy=low))
def lips(half, up, low, corner, drop=0.0):
    """The points of a mouth between two curves: its corners at `corner`, and what it opens."""
    def fn(u, v): t = u * 2 - 1; k = np.maximum(0, 1 - t * t); a = -.150 + corner * t * t + drop; top = a + up * k ** .7; bottom = a - low * k ** .6; y = top + (bottom - top) * v; return on(t * half, y, .012 + .004 * np.sin(v * math.pi))
    return fn
rest = grid(28, 8, lips(.085, .006, .010, .030)); shape = {}
for n, q in dict(open=(.098, .016, .120, .030), wide=(.122, .014, .070, .040), round=(.052, .036, .072, .006), smile=(.112, .010, .042, .062), sad=(.080, .007, .009, -.034)).items(): shape[n] = grid(28, 8, lips(*q))[0] - rest[0]
add("mouth", rest[0], rest[1], rest[2], "head", shape)
def tongue(half, low, corner):
    def fn(u, v): t = (u * 2 - 1); k = np.maximum(0, 1 - t * t); a = -.150 + corner * .3; b = a - low * .93; h = low * .42 * k ** .5; return on(t * half * .60, b + h * (1 - v) + low * .10 * t * t, .0175)
    return fn
tr = grid(16, 4, lambda u, v: on((u * 2 - 1) * .03, np.full_like(u, -.155), .004)); add("tongue", tr[0], tr[1], tr[2], "head", {n: grid(16, 4, tongue(h, l, c))[0] - tr[0] for n, (h, l, c) in dict(open=(.098, .120, .03), wide=(.122, .070, .04), round=(.052, .072, .0), smile=(.112, .042, .06)).items()})

clips = {}
# ---- The file ------------------------------------------------------------------------------------------------------------------
blob, views, accessors = bytearray(), [], []
def view(d):
    while len(blob) % 4: blob.append(0)
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(d)}); blob.extend(d); return len(views) - 1
def accessor(a, kind, ctype, bounds=False, dtype=None):
    a = np.asarray(a, dtype); e = {"bufferView": view(a.tobytes()), "componentType": ctype, "count": len(a), "type": kind}
    if bounds: b = a.reshape(len(a), -1); e["min"], e["max"] = [float(v) for v in b.min(0)], [float(v) for v in b.max(0)]
    accessors.append(e); return len(accessors) - 1
NAMES = ["blink", "happy", "wide", "sad", "open", "round", "smile", "mouth-wide", "mouth-sad"]; EYES = {"blink", "happy", "wide", "sad"}
order = lambda p: p["mat"]; meshes = []
def primitive(q, names, rename):
    a = {"POSITION": accessor(q["p"], "VEC3", 5126, True, np.float32), "NORMAL": accessor(q["n"], "VEC3", 5126, False, np.float32), "TEXCOORD_0": accessor(q["uv"], "VEC2", 5126, False, np.float32), "JOINTS_0": accessor(q["j"], "VEC4", 5121, False, np.uint8), "WEIGHTS_0": accessor(q["w"], "VEC4", 5126, False, np.float32)}
    o = {"attributes": a, "indices": accessor(q["f"].ravel(), "SCALAR", 5123 if len(q["p"]) < 65536 else 5125, False, np.uint16 if len(q["p"]) < 65536 else np.uint32), "material": q["mat"]}
    if names: o["targets"] = [{"POSITION": accessor(q["shapes"].get(rename.get(n, n), np.zeros_like(q["p"])), "VEC3", 5126, True, np.float32)} for n in names]
    return o
def join(group):  # the parts of a material become one, so that there is one draw for each
    off, out = 0, None
    keys = {k for g in group for k in g["shapes"]}; f = []
    for g in group: f.append(g["f"] + off); off += len(g["p"])
    return dict(mat=group[0]["mat"], f=np.concatenate(f), shapes={k: np.concatenate([g["shapes"].get(k, np.zeros_like(g["p"])) for g in group]) for k in keys}, **{k: np.concatenate([g[k] for g in group]) for k in ("p", "uv", "n", "j", "w")})
def mesh(name, mats, names, rename={}):
    prims = [primitive(join([q for q in parts if q["mat"] == M[m]]), names, rename) for m in mats]; e = {"name": name, "primitives": prims}
    if names: e["weights"], e["extras"] = [0] * len(names), {"targetNames": names}
    meshes.append(e)
mesh("candela", ["knit", "sweater", "trousers", "wool", "leaf", "cord", "cuff", "boot", "sole"], []); mesh("eyes", ["eye", "gleam"], ["blink", "happy", "wide", "sad"]); mesh("mouth", ["mouth", "tongue"], ["open", "round", "smile", "mouth-wide", "mouth-sad"], {"mouth-wide": "wide", "mouth-sad": "sad"})
parent = {b[0]: b[1] for b in BONES}; nodes = [{"name": n, "translation": [float(v) for v in HEAD[n] - (HEAD[p] if p else 0)], **({"children": [B[c[0]] for c in BONES if c[1] == n]} if any(c[1] == n for c in BONES) else {})} for n, p, _ in BONES]
inverse = [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *(-HEAD[b[0]]), 1] for b in BONES]; skin = {"joints": list(range(len(BONES))), "inverseBindMatrices": accessor(inverse, "MAT4", 5126, False, np.float32), "skeleton": 0}
first = len(nodes); nodes += [{"name": m["name"] + "-mesh", "mesh": i, "skin": 0} for i, m in enumerate(meshes)]
anims = []
for name, tracks in clips.items():
    ch, sm = [], []
    for b, kind, t, v in tracks: ch.append({"sampler": len(sm), "target": {"node": B[b], "path": kind}}); sm.append({"input": accessor(t, "SCALAR", 5126, True, np.float32), "output": accessor(v, "VEC4" if kind == "rotation" else "VEC3", 5126, False, np.float32), "interpolation": "LINEAR"})
    anims.append({"name": name, "channels": ch, "samplers": sm})
images = [{"bufferView": view(d), "mimeType": "image/png"} for d in PICTURES]
def material(m):
    e = {"name": m["name"], "pbrMetallicRoughness": {"baseColorFactor": m["base"], "metallicFactor": 0, "roughnessFactor": m["rough"]}}
    if "picture" in m: e["pbrMetallicRoughness"]["baseColorTexture"] = {"index": m["picture"]}
    if "glow" in m: e["emissiveFactor"] = m["glow"]
    if m.get("both"): e["doubleSided"] = True
    return e
g = {"asset": {"version": "2.0", "generator": "MuseNX2 candela_glb.py", "copyright": "MuseNX2, MIT"}, "scene": 0, "scenes": [{"nodes": [0, *range(first, len(nodes))]}], "nodes": nodes, "meshes": meshes, "skins": [skin], **({"animations": anims} if anims else {}), "materials": [material(m) for m in MATERIALS], "textures": [{"source": i, "sampler": 0} for i in range(len(images))], "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}], "images": images, "accessors": accessors, "bufferViews": views}
while len(blob) % 4: blob.append(0)
g["buffers"] = [{"byteLength": len(blob)}]; text = json.dumps(g, separators=(",", ":")).encode(); text += b" " * (-len(text) % 4)
OUT.parent.mkdir(parents=True, exist_ok=True); OUT.write_bytes(b"glTF" + struct.pack("<II", 2, 28 + len(text) + len(blob)) + struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + blob)
print(OUT, OUT.stat().st_size // 1024, "KB,", sum(len(p["p"]) for p in parts), "vertices,", sum(len(p["f"]) for p in parts), "triangles,", len(clips), "clips")
