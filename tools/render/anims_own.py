# MuseNX2 — SPDX-License-Identifier: MIT
# The second half of anims.py, which runs it: the movements that are made here, and the file. `U` and `K` are what was read.
S = lambda t, n=1, p=0: np.sin(2 * np.pi * (t * n + p))
def bump(t, a, b, soft=.1): k = np.minimum(np.clip((t - a) / soft, 0, 1), np.clip((b - t) / soft, 0, 1)); return k * k * (3 - 2 * k)
def ease(t, a, b): k = np.clip((t - a) / (b - a), 0, 1); return k * k * (3 - 2 * k)
def over(c, seconds, loop=True):
    """A clip as long as is asked for, out of one that repeats, or of its first picture."""
    n = int(seconds * FPS) + 1; t = np.arange(n) / (n - 1); long = (len(c) - 1) / FPS; turns = max(1, round(seconds / long)); f = (t * turns * (len(c) - 1)) % (len(c) - 1) if loop else t * (len(c) - 1); a = f.astype(int); b = np.minimum(a + 1, len(c) - 1); k = f - a
    return Clip(slerp(c.q[a], c.q[b], np.repeat(k[:, None], len(B), 1)), c.move[a] + (c.move[b] - c.move[a]) * k[:, None], loop), t
def still(c, frame, seconds, loop=True): n = int(seconds * FPS) + 1; return Clip(np.repeat(c.q[frame:frame + 1], n, 0), np.repeat(c.move[frame:frame + 1], n, 0), loop), np.arange(n) / (n - 1)
def fade(a, b, k): return Clip(slerp(a.q, b.q, np.repeat(np.asarray(k)[:, None], len(B), 1)), a.move + (b.move - a.move) * np.asarray(k)[:, None], a.loop)
def curl(c, side, much, k=1.0):  # the fingers close
    s = 1 if side == "left" else -1
    for f in ("Index", "Middle", "Ring", "Little"):
        for p, d in (("Proximal", 62), ("Intermediate", 78), ("Distal", 46)): c.set(side + f + p, rz(np.float64(-s * d * much)), k)
    return c
V = lambda *a: np.stack([np.broadcast_to(np.asarray(x, float), a_shape(a)) for x in a], -1)
def a_shape(a): return np.broadcast_shapes(*[np.shape(x) for x in a])
hand = lambda c, side: c.points()[:, I[side + "Hand"]]
L, R = "left", "right"; out = {}; idle = U["Idle_Loop"]; seat = U["Sitting_Idle_Loop"]
def breathe(c, t, n, k=1.0): c.turn("chest", rx(-1.3 * k * S(t, n))).turn("upperChest", rx(-1.6 * k * S(t, n, -.03))).turn("neck", rx(1.8 * k * S(t, n, -.05))); [c.turn(s + "Shoulder", rz((1 if s == L else -1) * 1.5 * k * S(t, n))) for s in (L, R)]; return c

# ---- As they came ------------------------------------------------------------------------------------------------------------
c, t = over(idle, 7.5); c.turn("hips", rz(1.6 * S(t))).turn("spine", rz(-2.2 * S(t))).turn("head", ry(5 * S(t, 1, .2)) @ rx(1.5 * S(t, 2))); c.move[:, 0] += .022 * S(t); out["idle"] = c
out["walk"], out["stroll"], out["run"], out["sprint"] = U["Walk_Loop"], U["Walk_Formal_Loop"], U["Jog_Fwd_Loop"], U["Sprint_Loop"]
out["speaking"], out["dance"] = U["Idle_Talking_Loop"], U["Dance_Loop"]
out["sit_down"], out["sit"], out["sit_talk"], out["stand_up"] = U["Sitting_Enter"], over(seat, 6.8)[0], U["Sitting_Talking_Loop"], U["Sitting_Exit"]
out["floor_sit_down"], out["floor_sit"], out["floor_stand_up"], out["floor_lie_down"], out["floor_get_up"] = K["Sit_Floor_Down"], K["Sit_Floor_Idle"], K["Sit_Floor_StandUp"], K["Lie_Down"], K["Lie_StandUp"]
out["use"], out["pick_up"], out["push"] = U["Interact"], U["PickUp_Table"], U["Push_Loop"]
for n in ("sit_down", "stand_up", "floor_sit_down", "floor_stand_up", "floor_lie_down", "floor_get_up", "use", "pick_up"): out[n].loop = False

# ---- Made here ----------------------------------------------------------------------------------------------------------------
# Listening: the weight on one leg, the head to a side, small nods, a hand that holds the other.
c, t = over(idle, 5); c.turn("hips", rz(3 + 0 * t) @ ry(-6 + 1.5 * S(t))).turn("spine", rz(-4.5 + 0 * t)).turn("chest", rx(4 + 0 * t)).turn("head", rz(-9 + 1.5 * S(t)) @ ry(4 + 3 * S(t, 1, .3)) @ rx(5 * bump(t, .18, .30, .05) + 7 * bump(t, .32, .42, .05) + 5 * bump(t, .70, .82, .05))); c.move[:, 0] += .03
c.reach(L, V(.07 + 0 * t, 1.02 + .006 * S(t, 2), .25), (.8, -.35, -.5)).reach(R, V(-.03 + 0 * t, 1.00 + .006 * S(t, 2), .27), (-.8, -.35, -.5)); curl(c, L, .45); curl(c, R, .35); out["listening"] = c
# Thinking: a hand at the chin, the other arm under its elbow, the look that goes up and to a side.
c, t = over(idle, 6); c.turn("hips", ry(-5 + 2 * S(t))).turn("chest", rx(3 + S(t, 2))).turn("head", ry(-13 + 8 * S(t)) @ rx(-9 + 4 * S(t, 1, .3)) @ rz(4 + 2 * S(t)))
chin = c.points()[:, I["head"]] + V(-.03, -.055 + .008 * S(t, 6) * bump(t, .3, .7), .135); c.reach(L, V(-.10, 1.10 + .004 * S(t, 2), .21), (.6, -.7, -.1)).reach(R, chin, (-.35, -1, .15)); curl(c, R, .75); curl(c, L, .5); out["thinking"] = c
# Waving: the arm up, and the forearm that goes from side to side, with the hand a little behind.
c, t = over(idle, 2.6, True); k = bump(t, .0, 1, .2); w = S(t, 5, .1) * bump(t, .16, .88); c.turn("spine", rz(3 * k)).turn("chest", rz(3 * k) @ ry(8 * k)).turn("head", rz(-6 * k) @ ry(-5 * k)); c.reach(R, V(-.47 - .13 * w, 1.72 - .03 * np.abs(w), .16), (-1, -.7, -.25), k); c.turn("rightHand", rz(-20 * S(t, 5, .02) * bump(t, .16, .88)), True); curl(c, R, .05); c.loop = False; out["wave"] = c
# Pointing: the arm goes out with the body behind it, stays, and comes back.
c, t = over(idle, 2.8); k = bump(t, .02, .98, .24); c.turn("hips", ry(-12 * k)).turn("chest", ry(-18 * k) @ rx(3 * k)).turn("head", ry(14 * k)); c.reach(R, V(-.42 - .02 * bump(t, .24, .4, .06), 1.42, .47), (-.7, -1, 0), k); curl(c, R, .95, k)
for p in ("Proximal", "Intermediate", "Distal"): c.set("rightIndex" + p, np.eye(3), k)
c.loop = False; out["point"] = c
# Typing: the hands over the keys, a finger after the other, and the look that goes from the screen to them and back.
def typing(base, seconds, y, z):
    c, t = over(base, seconds); c.turn("spine", rx(5 + 0 * t)).turn("chest", rx(6 + S(t, 2))).turn("neck", rx(4 + 9 * bump(t, .55, .75, .08))).turn("head", rx(6 + 8 * bump(t, .55, .75, .08)) @ ry(5 * S(t, 1)))
    for s, x in ((L, 1), (R, -1)):
        tap = np.maximum(0, S(t, 11 if s == L else 13, 0 if s == L else .3)) * (1 - bump(t, .8, .95, .05) * (s == R)); c.reach(s, V(x * .13 + x * .025 * S(t, 3, .2 * x), y + .012 * tap + .05 * bump(t, .8, .95, .05) * (s == R), z + .05 * bump(t, .8, .95, .05) * (s == R)), (x * .8, -.7, -.5), 1, end=rz(np.full_like(t, x * 8)) @ ry(np.full_like(t, x * -72))); curl(c, s, .28)
        for j, f in enumerate(("Index", "Middle", "Ring", "Little")): c.turn(s + f + "Proximal", rz(-x * 26 * np.maximum(0, S(t, 9 + 2 * (j % 2), .23 * j))), True)
    return c
out["type"] = typing(idle, 4, 1.02, .37); out["sit_type"] = typing(seat, 4, REST[0][1] + seat.move[0][1] * LEG + .27, .36 + seat.move[0][2] * LEG + .06)
# Reading: something held with both hands, the eyes that go along it, and a page now and then.
def reading(base, seconds, y, z):
    c, t = over(base, seconds); c.turn("chest", rx(5 + S(t, 2))).turn("neck", rx(12 + 0 * t)).turn("head", rx(13 + 2 * S(t, 1)) @ ry(4 * np.sin(2 * np.pi * ((t * 5) % 1 - .5)))); g = bump(t, .80, .96, .05)
    c.reach(L, V(.115, y + .004 * S(t, 2), z), (.8, -.8, -.4), end=rx(np.full_like(t, -52)) @ ry(np.full_like(t, -88))).reach(R, V(-.115 + .19 * g, y + .06 * np.sin(np.pi * ease(t, .80, .96)) + .004 * S(t, 2), z + .02 * g), (-.8, -.8, -.4), end=rx(np.full_like(t, -52)) @ ry(88 - 60 * g)); curl(c, L, .42); curl(c, R, .42); return c
out["read"] = reading(idle, 8, 1.17, .30); out["sit_read"] = reading(seat, 8, REST[0][1] + seat.move[0][1] * LEG + .33, .30 + seat.move[0][2] * LEG + .02)
# Stretching: up on its toes with the arms over the head and the back that opens, then to each side.
c, t = over(idle, 4.6); k = bump(t, .04, .92, .26); b = bump(t, .30, .66, .12); toes = .055 * bump(t, .24, .56, .12); c.move[:, 1] += toes / LEG; c.turn("spine", rx(-7 * k) @ rz(9 * bump(t, .56, .74, .09) - 9 * bump(t, .72, .90, .09))).turn("chest", rx(-9 * k)).turn("upperChest", rx(-6 * k)).turn("neck", rx(-10 * b)).turn("head", rx(-14 * b))
feet = {s: Clip(idle.q[:1], idle.move[:1]).points()[0, I[s + "Foot"]] for s in (L, R)}; lean = c.points()[:, I["upperChest"]][:, 0:1] * 0
for s, x in ((L, 1), (R, -1)): c.reach(s, c.points()[:, I["head"]] + V(x * .10, .40 + .03 * b, -.02), (x * 1, -.1, -.2), k); c.reach(s, feet[s] + V(0 * t, toes, 0 * t), (x * .1, 0, 1), limb="leg"); c.turn(s + "Foot", rx(toes / .055 * 24), True).turn(s + "Toes", rx(toes / .055 * -24), True)
c.loop = False; out["stretch"] = c
# Surprised: down first, then up and back, with the hands open before the chest.
c, t = over(idle, 1.7); k = bump(t, .03, 1, .15) * (1 - .45 * ease(t, .4, .9)); d = bump(t, 0, .20, .09); c.move[:, 1] += -.07 * d + .012 * k; c.move[:, 2] += -.055 * k; c.turn("spine", rx(9 * d - 7 * k)).turn("chest", rx(-8 * k)).turn("head", rx(8 * d - 9 * k))
for s, x in ((L, 1), (R, -1)): c.turn(s + "Shoulder", rz(x * 13 * k)); c.reach(s, V(x * (.24 + .05 * k), 1.36, .27), (x, -.7, -.2), k, end=rx(np.full_like(t, -75.0)) @ ry(np.full_like(t, x * -80.0))); c.reach(s, feet[s], (x * .1, 0, 1), limb="leg"); curl(c, s, .02)
c.loop = False; out["surprised"] = c
# Happy: KayKit's cheer, and one of small jumps with the arms.
c = K["Cheer"].copy(); c.loop = False; out["happy"] = c
c, t = over(idle, 5); c.turn("spine", rx(9 + S(t, 2))).turn("chest", rx(9 + 0 * t)).turn("neck", rx(10 + 0 * t)).turn("head", rx(12 + 2 * S(t)) @ ry(6 * S(t)))
for s, x in ((L, 1), (R, -1)): c.turn(s + "Shoulder", rz(-x * 7 + 0 * t) @ ry(-x * 9 + 0 * t))
out["sad"] = c
# Looking round: the head first, then the chest, and the hips last, with the weight that changes of leg.
c, t = over(idle, 7); y = bump(t, .05, .42, .13) - bump(t, .50, .90, .13); late = np.interp(t - .035, t, y); later = np.interp(t - .07, t, y); c.move[:, 0] += .04 * later; c.turn("hips", ry(9 * later) @ rz(2.5 * later)).turn("spine", ry(8 * late) @ rz(-2 * later)).turn("chest", ry(11 * late)).turn("neck", ry(12 * y)).turn("head", ry(20 * y) @ rx(-4 * np.abs(y)))
for s, x in ((L, 1), (R, -1)): c.reach(s, feet[s], (x * .1, 0, 1), limb="leg")
out["look"] = c
# Playing: something held before it, that it touches with one hand and the other, and the knees that go with the music.
c, t = over(idle, 3.2); beat = np.abs(S(t, 4)); c.move[:, 1] -= .022 * beat; c.move[:, 0] += .025 * S(t, 2); c.turn("spine", rz(3.5 * S(t, 2)) @ rx(5 + 0 * t)).turn("chest", ry(7 * S(t, 2, .1)) @ rx(5 + 0 * t)).turn("head", rx(9 + 7 * beat) @ rz(5 * S(t, 2)))
for s, x in ((L, 1), (R, -1)): c.reach(s, V(x * (.15 + .06 * S(t, 2, .1 * x)), 1.05 + .07 * np.maximum(0, S(t, 4, 0 if x > 0 else .5)), .36 + .03 * S(t, 2)), (x * .9, -.6, -.3), end=rz(np.full_like(t, x * 6.0)) @ ry(np.full_like(t, x * -60.0))); c.reach(s, feet[s], (x * .15, 0, 1), limb="leg"); curl(c, s, .25)
out["play"] = c
# Turning in its place, a quarter of the way round: each foot stays where it is until it is its time to be taken.
def turning(way):
    c, t = over(idle, 1.1, True); c.move[:] = idle.move[:1] + 0 * c.move; yaw = way * 90 * ease(t, 0, 1); first, second = (L, R) if way > 0 else (R, L); m = lambda d: ry(np.asarray(d, float))
    c.turn("spine", ry(way * 7 * bump(t, 0, .8, .25))).turn("head", ry(way * 16 * bump(t, 0, .75, .2)) ); c.move[:, 1] -= .012 * bump(t, .1, .9, .2)
    for s, (a, b) in ((first, (.06, .48)), (second, (.52, .94))): foot = way * 90 * ease(t, a, b); p = np.einsum("fij,j->fi", m(foot - yaw), feet[s]) + V(0 * t, .07 * np.sin(np.pi * np.clip((t - a) / (b - a), 0, 1)), 0 * t); base = Clip(idle.q[:1], idle.move[:1]).world()[0, I[s + "Foot"]]; c.reach(s, p, m(foot - yaw)[:, :, 2], limb="leg", end=m(foot - yaw) @ base)
    return c
out["turn_left"], out["turn_right"] = turning(1), turning(-1)
# In bed. Lying is KayKit's; to it and from it, from the edge where it sits: the legs go up, the body goes back over an elbow, and it settles.
lie, t = over(K["Lie_Idle"], 6); out["lie"] = lie; s0 = still(seat, 0, 2.6)[0]; l0 = still(K["Lie_Idle"], 0, 2.6)[0]; t = np.arange(len(s0)) / (len(s0) - 1)
def between(a, b, t, legs, trunk, arms, neck, hips):
    c = a.copy(); c.move = a.move + (b.move - a.move) * hips[:, None]
    for i, n in enumerate(B): k = legs if any(x in n for x in ("Leg", "Foot", "Toes")) else arms if any(x in n for x in ("Arm", "Hand", "Shoulder", *("Thumb Index Middle Ring Little".split()))) else neck if n in ("neck", "head") else hips if n == "hips" else trunk; c.q[:, i] = slerp(a.q[:, i], b.q[:, i], k)
    return c
c = between(s0, l0, t, ease(t, .05, .70), ease(t, .10, .85), ease(t, .45, 1), ease(t, .35, 1), ease(t, .12, .82)); c.turn("spine", rx(16 * bump(t, .1, .8, .3)) @ rz(8 * bump(t, .1, .7, .25))); c.loop = False; out["lie_down"] = c
s1, l1 = still(seat, 0, 3.6)[0], still(K["Lie_Idle"], 0, 3.6)[0]; t = np.arange(len(s1)) / (len(s1) - 1); c = between(l1, s1, t, ease(t, .50, .95), ease(t, .40, .85), ease(t, .45, .90), ease(t, .30, .70), ease(t, .42, .88)); g = bump(t, .05, .48, .14); c.turn("chest", rx(-9 * g)).turn("head", ry(12 * S(t, 2) * bump(t, 0, .4)) @ rx(-10 * g))
for s, x in ((L, 1), (R, -1)): c.set(s + "UpperArm", rz(np.full(len(t), x * 58.0)), g).set(s + "LowerArm", rz(np.full(len(t), x * 48.0)) @ ry(np.full(len(t), x * -20.0)), g)
c.loop = False; out["wake_up"] = c
c, t = over(lie, 6); c.turn("head", ry(16 + 0 * t) @ rz(6 + S(t))); breathe(c, t, 2, 2.2); out["sleep"] = c
# Asleep on its feet, or where it sits: the head that falls and comes back a little.
def dozing(base): c, t = over(base, 6.8); n = 16 + 7 * ease(t, .1, .55) - 7 * ease(t, .60, .72); c.turn("chest", rx(7 + 0 * t)).turn("neck", rx(n)).turn("head", rx(n * .9) @ rz(7 + 2 * S(t))); return breathe(c, t, 2, 1.8)
out["sleeping"], out["sit_sleep"] = dozing(idle), dozing(seat)
# Over all the rest, added: the chest that fills, with the shoulders and the head that make up for it.
c = Clip(np.tile([0, 0, 0, 1.0], (int(3.8 * FPS) + 1, len(B), 1)), np.zeros((int(3.8 * FPS) + 1, 3)), True, added=True); t = np.arange(len(c)) / (len(c) - 1); w = .5 - .5 * np.cos(2 * np.pi * np.where(t < .42, t / .42 * .5, .5 + (t - .42) / .58 * .5))
c.turn("spine", rx(-1.0 * w)).turn("chest", rx(-2.4 * w)).turn("upperChest", rx(-2.2 * w)).turn("neck", rx(3.0 * w)).turn("head", rx(1.6 * w)); c.move[:, 1] = .004 * w
for s, x in ((L, 1), (R, -1)): c.turn(s + "Shoulder", rz(x * 3.6 * w)).turn(s + "UpperArm", rz(x * 1.6 * w))
out["breathe"] = c

# ---- How far a step goes: what the foot that is on the floor does under the body --------------------------------------------
def stride(c):  # the toes, while they are flat on it: the heel is already leaving
    p = c.points(); go = []
    for s in (L, R): z, y = p[:, I[s + "Toes"], 2], p[:, I[s + "Toes"], 1]; v = -np.diff(z) * FPS; low = np.maximum(y[1:], y[:-1]); go.append(np.median(v[low < y.min() + .004]))
    return float(np.mean(go)) * (len(c) - 1) / FPS / LEG
for n in ("walk", "stroll", "run", "sprint"): out[n].more["stride"] = round(stride(out[n]), 4)
for n, c in out.items():  # the ends of what repeats meet
    if c.loop and np.abs(c.q[0] - c.q[-1]).max() > .02: print("  does not meet:", n, np.abs(c.q[0] - c.q[-1]).max().round(3))

# ---- The file --------------------------------------------------------------------------------------------------------------------
blob, views, accessors = bytearray(), [], []
def accessor(a, kind, ctype, dtype, normal=False, bounds=False):
    while len(blob) % 4: blob.append(0)
    a = np.asarray(a, dtype); d = a.tobytes(); views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(d)}); blob.extend(d); e = {"bufferView": len(views) - 1, "componentType": ctype, "count": len(a), "type": kind}
    if normal: e["normalized"] = True
    if bounds: e["min"], e["max"] = [float(a.min())], [float(a.max())]
    accessors.append(e); return len(accessors) - 1
nodes = [{"name": b, "translation": [round(float(v), 5) for v in (REST[i] if UP[i] < 0 else REST[i] - REST[UP[i]])], **({"children": [k for k, u in enumerate(UP) if u == i]} if i in UP else {})} for i, b in enumerate(B)]; times, anims = {}, []
def keys(v, most):  # those that a straight line between its neighbours does not give
    keep = [0]; n = len(v)
    while keep[-1] < n - 1:
        a = keep[-1]; b = a + 1
        while b + 1 < n and b - a < 12:
            k = np.linspace(0, 1, b + 1 - a + 1)[1:-1, None]; line = v[a] + (v[b + 1] - v[a]) * k
            if np.abs(line / (np.linalg.norm(line, axis=1, keepdims=True) if v.shape[1] == 4 else 1) - v[a + 1:b + 1]).max() > most: break
            b += 1
        keep.append(b)
    return keep if len(keep) > 2 or np.abs(v - v[0]).max() > most else [0]
for name, c in out.items():
    ch, sm = [], []
    for i in range(-1, len(B)):
        v = c.move * LEG + REST[0] if i < 0 else c.q[:, i].copy()
        if i >= 0:
            for f in range(1, len(v)): v[f] *= 1 if (v[f] * v[f - 1]).sum() >= 0 else -1
        k = tuple(keys(v, .0012)); 
        if i >= 0 and len(k) == 1 and abs(v[0][3]) > .99999: continue
        if k not in times: times[k] = accessor(np.array(k) / FPS, "SCALAR", 5126, "<f4", bounds=True)
        ch.append({"sampler": len(sm), "target": {"node": max(0, i), "path": "translation" if i < 0 else "rotation"}}); sm.append({"input": times[k], "output": accessor(v[list(k)], "VEC3", 5126, "<f4") if i < 0 else accessor(np.round(v[list(k)] * 32767), "VEC4", 5122, "<i2", True), "interpolation": "LINEAR"})
    anims.append({"name": name, "channels": ch, "samplers": sm, "extras": {"loop": c.loop, "seconds": round((len(c) - 1) / FPS, 4), **c.more}})
g = {"asset": {"version": "2.0", "generator": "MuseNX2 anims.py", "copyright": "Quaternius (CC0), KayKit by Kay Lousberg (CC0), MuseNX2 (MIT)"}, "extensionsUsed": ["VRMC_vrm_animation"], "extensions": {"VRMC_vrm_animation": {"specVersion": "1.0", "humanoid": {"humanBones": {b: {"node": i} for i, b in enumerate(B)}}}}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes, "animations": anims, "accessors": accessors, "bufferViews": views}
while len(blob) % 4: blob.append(0)
g["buffers"] = [{"byteLength": len(blob)}]; text = json.dumps(g, separators=(",", ":")).encode(); text += b" " * (-len(text) % 4); OUT.parent.mkdir(parents=True, exist_ok=True); OUT.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(blob)) + struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(blob), b"BIN\0") + blob)
print(OUT.name, OUT.stat().st_size >> 10, "KB,", len(out), "movements:", ", ".join(f"{n} {(len(c) - 1) / FPS:.1f}s" + (f" ({c.more['stride']} legs)" if "stride" in c.more else "") for n, c in out.items()))
