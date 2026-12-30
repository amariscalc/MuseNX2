# MuseNX2 — SPDX-License-Identifier: MIT
"""Makes "Candela 3D": a character of the project's own, as a glTF 2.0 file with a skeleton, shapes for its eyes and its
mouth, knitted textures and animations. Original work, MIT.   python tools/render/candela_glb.py [OUT.glb]   (numpy, Pillow)"""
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
PICTURES = [knit(1024, 46, 30, (255, 142, 34), (150, 58, 6), [(.25 - .083, .565, .034), (.25 + .083, .565, .034)]), wool(256, (240, 226, 200), (170, 148, 120)), leaf_picture(), wool(256, (150, 92, 58), (72, 40, 26), 34), wool(256, (206, 74, 58), (120, 30, 26), 34)]
lin = lambda *c: [round((v / 255) ** 2.2, 4) for v in c] + [1]
MATERIALS = [dict(name="knit", base=[1, 1, 1, 1], rough=.95, picture=0), dict(name="wool", base=[1, 1, 1, 1], rough=1, picture=1), dict(name="leaf", base=[1, 1, 1, 1], rough=.55, picture=2, both=True), dict(name="cord", base=[1, 1, 1, 1], rough=.9, picture=3), dict(name="cuff", base=[1, 1, 1, 1], rough=.95, picture=4),
             dict(name="boot", base=lin(196, 84, 40), rough=.34), dict(name="eye", base=lin(16, 12, 14), rough=.07), dict(name="gleam", base=[1, 1, 1, 1], rough=.3, glow=[1, 1, 1]), dict(name="mouth", base=lin(86, 22, 26), rough=.6, both=True), dict(name="tongue", base=lin(236, 104, 100), rough=.45, both=True), dict(name="sole", base=lin(92, 44, 26), rough=.8)]
M = {m["name"]: i for i, m in enumerate(MATERIALS)}

# ---- The skeleton --------------------------------------------------------------------------------------------------------
BONES = [("root", None, (0, 0, 0)), ("body", "root", (0, .42, 0)), ("stem", "body", (0, 1.62, 0)), ("leaf.L", "body", (.05, 1.60, 0)), ("leaf.R", "body", (-.05, 1.60, 0)), ("arm.L", "body", (.55, 1.04, .04)), ("hand.L", "arm.L", (.80, .74, .10)), ("arm.R", "body", (-.55, 1.04, .04)), ("hand.R", "arm.R", (-.80, .74, .10)), ("foot.L", "root", (.21, .36, .02)), ("foot.R", "root", (-.21, .36, .02)), ("eyes", "body", (0, 1.06, .50))]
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
    n = weld(p, normals(p, f)); w = np.zeros((len(p), 4)); j = np.zeros((len(p), 4), int); j[:, 0] = B[bone]; w[:, 0] = 1
    if blend: other, k = blend; j[:, 1] = B[other]; w[:, 1] = k; w[:, 0] = 1 - k
    parts.append(dict(mat=M[mat], p=p, f=f, uv=uv, n=n, j=j, w=w, shapes=shapes or {}))
R = np.array((.60, .625, .55)); C = np.array((0, 1.02, 0))
def ground(th, ph, more=0.0):
    """The body: an orange with its segments, flatter above and below. th goes round from the front, ph up from the middle."""
    seg = 1 - .020 * np.abs(np.cos(th * 5)) ** .5 * np.cos(ph) ** .6 * 1.0; h = np.sin(ph); h = np.sign(h) * np.abs(h) ** 1.12
    return np.stack([C[0] + (R[0] * seg + more) * np.cos(ph) ** .92 * np.sin(th), C[1] + (R[1] + more) * h, C[2] + (R[2] * seg + more) * np.cos(ph) ** .92 * np.cos(th)], -1)
p, f, uv = grid(120, 80, lambda u, v: ground((u - .25) * tau, (.5 - v) * math.pi * .995)); add("knit", p, f, uv, "body")
def ball(c, r, mat, bone, nu=28, nv=18, bump=0.0, rep=(3, 2), shapes=None, **k):
    r = np.array(r, float) * np.ones(3); c = np.array(c, float); noise = rng.random((nv + 1, nu + 1)); noise[:, -1] = noise[:, 0]; noise[0] = noise[0, 0]; noise[-1] = noise[-1, 0]
    def fn(u, v): t, q = u * tau, (.5 - v) * math.pi; d = np.stack([np.cos(q) * np.sin(t), np.sin(q), np.cos(q) * np.cos(t)], -1); return c + d * r * (1 + bump * (noise.ravel()[:, None] - .5))
    p, f, uv = grid(nu, nv, fn); add(mat, p, f, uv * np.array(rep), bone, {s: g(p, c) for s, g in (shapes or {}).items()}, **k)
def tube(path, r, mat, bone, nu=18, rep=(2, 4), blend=None, ridge=0.0, close=True):
    path = np.array(path, float); r = np.broadcast_to(np.array(r, float), (len(path),)).copy(); t = np.gradient(path, axis=0); t /= np.linalg.norm(t, axis=1, keepdims=True); side = np.cross(t, (0, 0, 1.0)); bad = np.linalg.norm(side, axis=1) < .1; side[bad] = np.cross(t[bad], (1.0, 0, 0)); side /= np.linalg.norm(side, axis=1, keepdims=True); up = np.cross(side, t)
    def fn(u, v): i = np.clip(np.round(v * (len(path) - 1)).astype(int), 0, len(path) - 1); a = u * tau; q = r[i] * (1 + ridge * np.sin(a * 12)); return path[i] + side[i] * (np.cos(a) * q)[:, None] + up[i] * (np.sin(a) * q)[:, None]
    p, f, uv = grid(nu, len(path) - 1, fn, True); add(mat, p, f, uv * np.array(rep), bone, None, blend and (blend[0], np.clip(blend[1](uv[:, 1]), 0, 1)))
def ring(y, r, thick, mat, bone="body", z=1.0, n=54):
    def fn(u, v): a, b = u * tau, v * tau; k = thick * (1 + .20 * np.sin(a * n + np.sin(b) * 1.5)); return np.stack([(r + k * np.cos(b)) * np.sin(a), y + k * np.sin(b), (r * z + k * np.cos(b)) * np.cos(a)], -1)
    p, f, uv = grid(108, 8, fn, True); add(mat, p, f, uv * np.array((14, 1)), bone)
ring(1.585, .235, .042, "cord", z=.94); ring(1.545, .285, .030, "cord", z=.94); ring(.445, .285, .044, "cord", z=.94); ring(.405, .255, .030, "cord", z=.94)
for turn in (0, math.pi): a = np.linspace(0, 1, 26); h = np.sin(a * math.pi); tube(np.stack([-.10 + .20 * a + .022 * np.cos(a * 22 + turn), 1.58 + .20 * h + .022 * np.sin(a * 22 + turn), .022 * np.sin(a * 22 + turn)], 1), .021, "cord", "stem", 10, (1, 6))
for s, n in ((1, "leaf.L"), (-1, "leaf.R")):
    def fn(u, v): w = np.sin(np.clip(v, 0, 1) ** .75 * math.pi) ** .8 * .165; x = (u - .5) * 2; l = v * .56; return np.stack([s * (.06 + l * .93), 1.60 + .16 * np.sin(v * 1.9) - .20 * v ** 3 - x * w * .80 + .006 * np.sin(v * 40) * np.abs(x), x * w * .62 + .10 * v + .05 * np.abs(x) * w / .165], -1)
    p, f, uv = grid(10, 22, fn, s < 0); add("leaf", p, f, uv, n)
    arm, hand = HEAD["arm." + n[-1]], HEAD["hand." + n[-1]]; a = np.linspace(0, 1, 16)[:, None]; path = arm - np.array((s * .10, -.03, 0)) + (hand - arm + np.array((s * .10, -.03, 0))) * a + np.array((s * .035, 0, 0)) * np.sin(a * math.pi); path = np.concatenate([path]); tube(path, np.linspace(.105, .088, 16), "knit", "arm." + n[-1], 18, (.30, .24))
    ball(arm - np.array((s * .07, -.01, 0)), (.115, .118, .112), "knit", "arm." + n[-1], 18, 12, 0, (.30, .16)); d = (hand - arm) / np.linalg.norm(hand - arm)
    for k in range(3): c = hand - d * (.035 - k * .030); q = np.linspace(0, 1, 4)[:, None]; tube(c + d * (q - .5) * .034, [.080, .104, .104, .080], "cuff", "hand." + n[-1], 18, (3, 1), ridge=.03)
    ball(hand + d * .125, (.112, .112, .106), "wool", "hand." + n[-1], 30, 20, .16); ball(hand + d * .075 + np.array((-s * .075, .03, .055)), .050, "wool", "hand." + n[-1], 16, 12, .16)
    x = HEAD["foot." + n[-1]][0]; tube([(x, .47, 0), (x, .36, 0), (x, .22, .005)], [.112, .100, .096], "knit", "foot." + n[-1], 18, (.30, .16))
    for k in range(3): tube([(x, .245 - k * .028 - q, .005) for q in (0, .010, .020, .030)], [.088, .116, .116, .088], "cuff", "foot." + n[-1], 18, (3, 1), ridge=.03)
    ball((x, .115, .055), (.128, .118, .185), "boot", "foot." + n[-1], 28, 18); ball((x, .030, .058), (.137, .036, .196), "sole", "foot." + n[-1], 28, 8)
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
add("mouth", rest[0], rest[1], rest[2], "body", shape)
def tongue(half, low, corner):
    def fn(u, v): t = (u * 2 - 1); k = np.maximum(0, 1 - t * t); a = -.150 + corner * .3; b = a - low * .93; h = low * .42 * k ** .5; return on(t * half * .60, b + h * (1 - v) + low * .10 * t * t, .0175)
    return fn
tr = grid(16, 4, lambda u, v: on((u * 2 - 1) * .03, np.full_like(u, -.155), .004)); add("tongue", tr[0], tr[1], tr[2], "body", {n: grid(16, 4, tongue(h, l, c))[0] - tr[0] for n, (h, l, c) in dict(open=(.098, .120, .03), wide=(.122, .070, .04), round=(.052, .072, .0), smile=(.112, .042, .06)).items()})

# ---- Animations: keys for each bone ----------------------------------------------------------------------------------------
def quat(x=0, y=0, z=0): x, y, z = (math.radians(v) / 2 for v in (x, y, z)); cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z); return [sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz]
clips = {}
def clip(name, seconds, turns=None, moves=None, scales=None, fps=30):
    """Each value is a function of the turn of the clip, 0 to 1, which begins where it ends when it repeats."""
    t = np.linspace(0, seconds, max(2, int(seconds * fps / 2)) + 1); clips[name] = [(b, kind, t, np.array([fn(x / seconds) for x in t], np.float32)) for kind, group in (("rotation", turns), ("translation", moves), ("scale", scales)) for b, fn in (group or {}).items()]
S = lambda t, n=1, p=0: math.sin(tau * (t * n + p))
def bump(t, a, b, soft=.10): up = min(1, max(0, (t - a) / soft)); dn = min(1, max(0, (b - t) / soft)); k = min(up, dn); return k * k * (3 - 2 * k)
breath = lambda n=2, k=.012: (lambda t: [1 - k * .5 * S(t, n), 1 + k * S(t, n), 1 - k * .5 * S(t, n)])
arms = lambda l, r: {"arm.L": l, "arm.R": r}
leaves = lambda k=4, n=2, z=0: {"leaf.L": lambda t: quat(0, 0, z + k * S(t, n)), "leaf.R": lambda t: quat(0, 0, -z - k * S(t, n, .13))}
at = lambda b: (lambda dx=0, dy=0, dz=0: [float(v) for v in HEAD[b] - (HEAD[dict((x[0], x[1]) for x in BONES)[b]] if b != "root" else 0) + np.array((dx, dy, dz))])
body = at("body")
clip("idle", 8, {"body": lambda t: quat(1.2 * S(t, 2, .1), 3.2 * S(t), 1.8 * S(t, 1, .25)), **arms(lambda t: quat(0, 0, 2.5 * S(t, 2)), lambda t: quat(0, 0, -2.5 * S(t, 2, .06))), **leaves()}, {"body": lambda t: body(.012 * S(t, 1, .25), .006 * S(t, 2), 0)}, {"body": breath()})
clip("look", 9, {"body": lambda t: quat(-3 * bump(t, .1, .42), 24 * bump(t, .08, .40) - 20 * bump(t, .52, .86), 3 * bump(t, .1, .4) - 3 * bump(t, .55, .85)), **arms(lambda t: quat(0, 0, 4 * bump(t, .1, .4)), lambda t: quat(0, 0, -4 * bump(t, .5, .85))), **leaves(6, 3)}, None, {"body": breath(3)})
clip("stretch", 5, {"body": lambda t: quat(-7 * bump(t, .2, .75, .2), 0, 3 * S(t, 2) * bump(t, .3, .7)), **arms(lambda t: quat(0, 0, 118 * bump(t, .15, .78, .2)), lambda t: quat(0, 0, -118 * bump(t, .15, .78, .2))), **leaves(8, 2, 8)}, {"root": lambda t: [0, .03 * bump(t, .25, .7, .15), 0]}, {"body": lambda t: [1 - .03 * bump(t, .2, .75, .2), 1 + .07 * bump(t, .2, .75, .2), 1 - .03 * bump(t, .2, .75, .2)]})
clip("listening", 4, {"body": lambda t: quat(5 + 1.2 * S(t, 2), 4 * S(t), 6 + 1.5 * S(t, 1, .2)), **arms(lambda t: quat(0, 0, 8 + 2 * S(t, 2)), lambda t: quat(-20, 0, -14 - 2 * S(t, 2))), **leaves(3, 2, 12)}, {"body": lambda t: body(.01 * S(t), .004 * S(t, 2), .03)}, {"body": breath(2, .010)})
clip("thinking", 5, {"body": lambda t: quat(-4 + S(t, 2), -10 + 4 * S(t), -6 + 2 * S(t, 1, .3)), **arms(lambda t: quat(0, 0, -4 + 2 * S(t, 2)), lambda t: quat(-62 + 4 * S(t, 3), 30, 50)), "hand.R": lambda t: quat(-24, 0, 40 + 6 * S(t, 3)), **leaves(5, 1, 5)}, None, {"body": breath(2)})
clip("speaking", 7.2, {"body": lambda t: quat(2 * S(t, 3), 7 * S(t, 1) + 3 * S(t, 3, .2), 2.6 * S(t, 2, .1)), **arms(lambda t: quat(-46 * bump(t, .02, .28, .08) - 34 * bump(t, .62, .92, .09), 0, 26 * bump(t, .02, .28, .08) + 40 * bump(t, .62, .92, .09) + 3 * S(t, 4)), lambda t: quat(-50 * bump(t, .32, .58, .08) - 34 * bump(t, .62, .92, .09), 0, -28 * bump(t, .32, .58, .08) - 40 * bump(t, .62, .92, .09) - 3 * S(t, 4, .1))),
    "hand.L": lambda t: quat(0, 0, 22 * S(t, 6) * bump(t, .02, .28, .08)), "hand.R": lambda t: quat(0, 0, -22 * S(t, 6) * bump(t, .32, .58, .08)), **leaves(5, 4)}, {"body": lambda t: body(.014 * S(t, 2), .008 * abs(S(t, 4)), .012 * S(t, 1))}, {"body": breath(4, .012)})
clip("wave", 2, {"body": lambda t: quat(0, 5 * bump(t, .05, .95, .2), -5 * bump(t, .05, .95, .2)), **arms(lambda t: quat(0, 0, 132 * bump(t, .02, .98, .2) + 13 * S(t, 4) * bump(t, .2, .85)), lambda t: quat(0, 0, -5 * bump(t, .1, .9))), "hand.L": lambda t: quat(0, 0, 22 * S(t, 4, .1) * bump(t, .18, .85)), **leaves(9, 3)}, None, {"body": breath(2)})
hop = lambda t: max(0, S(t, 1.0 if False else 2)) if t < .5 else max(0, S(t, 2)) * .7
clip("happy", 1.8, {"body": lambda t: quat(-3 * hop(t), 0, 5 * S(t, 2) * bump(t, 0, 1, .15)), **arms(lambda t: quat(0, 0, 96 * bump(t, 0, 1, .22) + 16 * S(t, 4)), lambda t: quat(0, 0, -96 * bump(t, 0, 1, .22) - 16 * S(t, 4))), "foot.L": lambda t: quat(18 * hop(t), 0, 0), "foot.R": lambda t: quat(18 * hop(t), 0, 0), **leaves(16, 4)}, {"root": lambda t: [0, .20 * hop(t), 0]}, {"body": lambda t: [1 - .05 * hop(t) + .03 * (1 - hop(t)) * bump(t, 0, 1, .1), 1 + .07 * hop(t) - .04 * (1 - hop(t)) * bump(t, 0, 1, .1), 1]})
clip("surprised", 1.2, {"body": lambda t: quat(-9 * bump(t, 0, 1, .16), 0, 0), **arms(lambda t: quat(-20 * bump(t, 0, 1, .14), 0, 62 * bump(t, 0, 1, .14)), lambda t: quat(-20 * bump(t, 0, 1, .14), 0, -62 * bump(t, 0, 1, .14))), **leaves(4, 4, 0)}, {"root": lambda t: [0, .07 * bump(t, 0, .4, .18), -.03 * bump(t, 0, 1, .16)]}, {"body": lambda t: [1 - .04 * bump(t, 0, 1, .16), 1 + .06 * bump(t, 0, 1, .16), 1]})
clip("sad", 5, {"body": lambda t: quat(9 + S(t, 2), 3 * S(t), 2 * S(t, 1, .2)), **arms(lambda t: quat(6, 0, -9 + S(t, 2)), lambda t: quat(6, 0, 9 - S(t, 2))), **{"leaf.L": lambda t: quat(0, 0, -26 + 2 * S(t)), "leaf.R": lambda t: quat(0, 0, 26 - 2 * S(t))}}, {"body": lambda t: body(0, -.012, .01)}, {"body": breath(2, .009)})
clip("sleeping", 6, {"body": lambda t: quat(11 + 1.6 * S(t), 0, 7 + 1.4 * S(t, 1, .3)), **arms(lambda t: quat(4, 0, -7 + 1.5 * S(t)), lambda t: quat(4, 0, 7 - 1.5 * S(t))), **{"leaf.L": lambda t: quat(0, 0, -20 + 3 * S(t)), "leaf.R": lambda t: quat(0, 0, 20 - 3 * S(t))}}, {"body": lambda t: body(0, -.02 + .008 * S(t), 0)}, {"body": breath(1, .030)})

# How it stands, over what it does: only the bones that are named here are moved. The walk is one step of each foot.
clip("walk", 1, {"body": lambda t: quat(4, 5 * S(t), 5.5 * S(t, 1, .25)), "foot.L": lambda t: quat(34 * S(t), 0, 0), "foot.R": lambda t: quat(-34 * S(t), 0, 0), **arms(lambda t: quat(-26 * S(t), 0, 6), lambda t: quat(26 * S(t), 0, -6)), **leaves(9, 2, 3)}, {"root": lambda t: [.018 * S(t, 1, .25), .042 * abs(S(t)), 0], "foot.L": lambda t: at("foot.L")(0, .07 * max(0, S(t, 1, .25)), 0), "foot.R": lambda t: at("foot.R")(0, .07 * max(0, -S(t, 1, .25)), 0)})
clip("sit", 4, {"foot.L": lambda t: quat(-76 + 5 * S(t, 2), 0, 7), "foot.R": lambda t: quat(-76 + 5 * S(t, 2, .5), 0, -7)}, {"root": lambda t: [0, -.40, 0]})
clip("lie", 6, {"root": lambda t: quat(-52, 0, 9), "foot.L": lambda t: quat(-26, 0, 8), "foot.R": lambda t: quat(-26, 0, -8), **arms(lambda t: quat(-20, 0, -4), lambda t: quat(-20, 0, 4))}, {"root": lambda t: [0, .10, .34]})
clip("work", 2.4, {"body": lambda t: quat(9, 2 * S(t), 1.5 * S(t, 2)), **arms(lambda t: quat(-74 + 7 * S(t, 6), 0, 10), lambda t: quat(-74 - 7 * S(t, 6, .1), 0, -10))})
clip("play", 3.2, {"body": lambda t: quat(5 + 2 * S(t, 4), 9 * S(t), 5 * S(t, 2)), **arms(lambda t: quat(-52 + 12 * S(t, 4), 0, 18 + 8 * S(t, 2)), lambda t: quat(-46 - 14 * S(t, 4, .2), 0, -14 - 8 * S(t, 2))), **leaves(10, 4)}, {"body": lambda t: body(.02 * S(t, 2), .012 * abs(S(t, 4)), 0)})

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
mesh("candela", ["knit", "wool", "leaf", "cord", "cuff", "boot", "sole"], []); mesh("eyes", ["eye", "gleam"], ["blink", "happy", "wide", "sad"]); mesh("mouth", ["mouth", "tongue"], ["open", "round", "smile", "mouth-wide", "mouth-sad"], {"mouth-wide": "wide", "mouth-sad": "sad"})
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
g = {"asset": {"version": "2.0", "generator": "MuseNX2 candela_glb.py", "copyright": "MuseNX2, MIT"}, "scene": 0, "scenes": [{"nodes": [0, *range(first, len(nodes))]}], "nodes": nodes, "meshes": meshes, "skins": [skin], "animations": anims, "materials": [material(m) for m in MATERIALS], "textures": [{"source": i, "sampler": 0} for i in range(len(images))], "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}], "images": images, "accessors": accessors, "bufferViews": views}
while len(blob) % 4: blob.append(0)
g["buffers"] = [{"byteLength": len(blob)}]; text = json.dumps(g, separators=(",", ":")).encode(); text += b" " * (-len(text) % 4)
OUT.parent.mkdir(parents=True, exist_ok=True); OUT.write_bytes(b"glTF" + struct.pack("<II", 2, 28 + len(text) + len(blob)) + struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + blob)
print(OUT, OUT.stat().st_size // 1024, "KB,", sum(len(p["p"]) for p in parts), "vertices,", sum(len(p["f"]) for p in parts), "triangles,", len(clips), "clips")
