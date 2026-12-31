# MuseNX2 — SPDX-License-Identifier: MIT
"""The library of movements, as one file of VRM Animation 1.0 (a glTF whose bones are named): python tools/render/anims.py UAL.fbx ROGUE.glb
Most of it was made by people: Quaternius' Universal Animation Library and KayKit's Adventurers, both CC0. The rest is made
here over them, with the hands and the feet taken to where they have to be. Needs Blender as a module (bpy) and numpy.
Every turn is kept apart from the skeleton that it came from: how much the bone has turned from the T pose, seen from the room."""
import json, math, pathlib, struct, sys
import bpy, numpy as np
from mathutils import Matrix
OUT = pathlib.Path(__file__).resolve().parents[2] / "assets/animations/library.vrma"; FPS = 30
FINGERS = [f"{s}{f}{p}" for s in ("left", "right") for f, ps in (("Thumb", ("Metacarpal", "Proximal", "Distal")), *((f, ("Proximal", "Intermediate", "Distal")) for f in ("Index", "Middle", "Ring", "Little"))) for p in ps]
PARENT = {"hips": None, "spine": "hips", "chest": "spine", "upperChest": "chest", "neck": "upperChest", "head": "neck"}
for s in ("left", "right"):
    PARENT.update({s + "Shoulder": "upperChest", s + "UpperArm": s + "Shoulder", s + "LowerArm": s + "UpperArm", s + "Hand": s + "LowerArm", s + "UpperLeg": "hips", s + "LowerLeg": s + "UpperLeg", s + "Foot": s + "LowerLeg", s + "Toes": s + "Foot"})
    for f, a, b, c in (("Thumb", "Metacarpal", "Proximal", "Distal"), *((f, "Proximal", "Intermediate", "Distal") for f in ("Index", "Middle", "Ring", "Little"))): PARENT.update({s + f + a: s + "Hand", s + f + b: s + f + a, s + f + c: s + f + b})
B = list(PARENT); I = {b: i for i, b in enumerate(B)}; UP = [I[PARENT[b]] if PARENT[b] else -1 for b in B]
UAL = {"hips": "hips", "spine": "spine.001", "chest": "spine.002", "upperChest": "spine.003", "neck": "neck", "head": "head"}; KAY = {"hips": "hips", "spine": "spine", "chest": "chest", "head": "head"}
for s, x in (("left", "L"), ("right", "R")):
    UAL.update({s + "Shoulder": "shoulder." + x, s + "UpperArm": "upper_arm." + x, s + "LowerArm": "forearm." + x, s + "Hand": "hand." + x, s + "UpperLeg": "thigh." + x, s + "LowerLeg": "shin." + x, s + "Foot": "foot." + x, s + "Toes": "toe." + x})
    KAY.update({s + "UpperArm": "upperarm." + x.lower(), s + "LowerArm": "lowerarm." + x.lower(), s + "Hand": "hand." + x.lower(), s + "UpperLeg": "upperleg." + x.lower(), s + "LowerLeg": "lowerleg." + x.lower(), s + "Foot": "foot." + x.lower(), s + "Toes": "toes." + x.lower()})
    for f, g in (("Thumb", "thumb"), ("Index", "f_index"), ("Middle", "f_middle"), ("Ring", "f_ring"), ("Little", "f_pinky")):
        for k, p in enumerate(("Metacarpal", "Proximal", "Distal") if f == "Thumb" else ("Proximal", "Intermediate", "Distal")): UAL[s + f + p] = f"{g}.0{k + 1}.{x}"
UAL = {k: "DEF-" + v for k, v in UAL.items()}

# ---- Turns, as matrices of 3 x 3 (…, 3, 3) ---------------------------------------------------------------------------------
def rx(d): a = np.radians(d); c, s, o, z = np.cos(a), np.sin(a), np.ones_like(a), np.zeros_like(a); return np.stack([np.stack([o, z, z], -1), np.stack([z, c, -s], -1), np.stack([z, s, c], -1)], -2)
def ry(d): a = np.radians(d); c, s, o, z = np.cos(a), np.sin(a), np.ones_like(a), np.zeros_like(a); return np.stack([np.stack([c, z, s], -1), np.stack([z, o, z], -1), np.stack([-s, z, c], -1)], -2)
def rz(d): a = np.radians(d); c, s, o, z = np.cos(a), np.sin(a), np.ones_like(a), np.zeros_like(a); return np.stack([np.stack([c, -s, z], -1), np.stack([s, c, z], -1), np.stack([z, z, o], -1)], -2)
def quat(m):
    q = np.zeros(m.shape[:-2] + (4,)); t = m[..., 0, 0] + m[..., 1, 1] + m[..., 2, 2]
    c = np.stack([1 + m[..., 0, 0] - m[..., 1, 1] - m[..., 2, 2], 1 - m[..., 0, 0] + m[..., 1, 1] - m[..., 2, 2], 1 - m[..., 0, 0] - m[..., 1, 1] + m[..., 2, 2], 1 + t], -1); k = c.argmax(-1); s = np.sqrt(np.maximum(np.take_along_axis(c, k[..., None], -1)[..., 0], 1e-12)) * 2
    a, b, e = m[..., 2, 1] - m[..., 1, 2], m[..., 0, 2] - m[..., 2, 0], m[..., 1, 0] - m[..., 0, 1]; xy, xz, yz = m[..., 0, 1] + m[..., 1, 0], m[..., 0, 2] + m[..., 2, 0], m[..., 1, 2] + m[..., 2, 1]
    for n, v in enumerate(((s / 4, xy / s, xz / s, a / s), (xy / s, s / 4, yz / s, b / s), (xz / s, yz / s, s / 4, e / s), (a / s, b / s, e / s, s / 4))): q = np.where((k == n)[..., None], np.stack(v, -1), q)
    return q / np.linalg.norm(q, axis=-1, keepdims=True)
def mat(q):
    x, y, z, w = np.moveaxis(q / np.linalg.norm(q, axis=-1, keepdims=True), -1, 0)
    return np.stack([np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], -1), np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], -1), np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1)], -2)
def slerp(a, b, t):
    d = (a * b).sum(-1, keepdims=True); b = np.where(d < 0, -b, b); d = np.clip(np.abs(d), 0, 1); o = np.arccos(d); s = np.maximum(np.sin(o), 1e-6); t = np.asarray(t, float); t = t[..., None] if t.ndim == a.ndim - 1 else t
    q = np.where(d > .9995, a + (b - a) * t, (np.sin((1 - t) * o) * a + np.sin(t * o) * b) / s); return q / np.linalg.norm(q, axis=-1, keepdims=True)
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)

class Clip:
    """`q`: each bone's turn against its parent's, all of them straight in the T pose (frames, bones, 4); `move`: the hips, from the T pose, in legs."""
    def __init__(self, q, move, loop=True, **more): self.q, self.move, self.loop, self.more = np.array(q, float), np.array(move, float), loop, more
    def copy(self): return Clip(self.q, self.move, self.loop, **self.more)
    def __len__(self): return len(self.q)
    def world(self):
        w = np.zeros((len(self), len(B), 3, 3)); m = mat(self.q)
        for i, u in enumerate(UP): w[:, i] = m[:, i] if u < 0 else w[:, u] @ m[:, i]
        return w
    def points(self, w=None):
        w = self.world() if w is None else w; p = np.zeros((len(self), len(B), 3)); p[:, 0] = REST[0] + self.move * LEG
        for i, u in enumerate(UP):
            if u >= 0: p[:, i] = p[:, u] + np.einsum("fij,j->fi", w[:, u], REST[i] - REST[u])
        return p
    def turn(self, bone, m, after=False):  # over what it does; `m`: seen from its parent, or, after, from itself
        i = I[bone]; k = mat(self.q[:, i]); m = np.broadcast_to(m, k.shape); self.q[:, i] = quat(k @ m if after else m @ k); return self
    def set(self, bone, m, k=1): i = I[bone]; self.q[:, i] = slerp(self.q[:, i], np.broadcast_to(quat(m), self.q[:, i].shape), np.broadcast_to(np.asarray(k, float), (len(self),))); return self
    def reach(self, side, to, pole, k=1.0, limb="arm", end=None):
        """Takes a hand or a foot to a point of the room, in metres of the skeleton, by its elbow or knee, that looks to `pole`. `k`: how much. `end`: the turn that it has there."""
        a, b, c = (I[side + n] for n in (("UpperArm", "LowerArm", "Hand") if limb == "arm" else ("UpperLeg", "LowerLeg", "Foot"))); w = self.world(); p = self.points(w); to = np.broadcast_to(np.asarray(to, float), (len(self), 3)); k = np.broadcast_to(np.asarray(k, float), (len(self),))
        l1, l2 = np.linalg.norm(REST[b] - REST[a]), np.linalg.norm(REST[c] - REST[b]); d = to - p[:, a]; n = np.clip(np.linalg.norm(d, axis=1), abs(l1 - l2) + .01, (l1 + l2) * .998); d = unit(d); pole = np.broadcast_to(np.asarray(pole, float), d.shape); side_ = unit(pole - d * (pole * d).sum(1, keepdims=True))
        cos = np.clip((l1 * l1 + n * n - l2 * l2) / (2 * l1 * n), -1, 1); el = p[:, a] + d * (l1 * cos)[:, None] + side_ * (l1 * np.sqrt(1 - cos * cos))[:, None]; hand = p[:, a] + d * n[:, None]
        def aim(way, rest, up, restup):  # the turn that takes `rest` to `way` and, as far as it can, `restup` to `up`
            f = lambda x, y: np.stack([x, unit(np.cross(np.cross(x, y), x)), np.cross(x, unit(np.cross(np.cross(x, y), x)))], -1); return f(way, up) @ np.swapaxes(f(np.broadcast_to(unit(rest), way.shape), np.broadcast_to(unit(restup), way.shape)), -1, -2)
        bend = np.array((0, 0, 1.0)) if limb == "leg" else np.array((0, 0, -1.0)); wa = aim(unit(el - p[:, a]), REST[b] - REST[a], side_, bend); wb = aim(unit(hand - el), REST[c] - REST[b], side_, bend); up = w[:, UP[a]]; T = lambda m: np.swapaxes(m, -1, -2)
        old = w[:, c].copy(); self.q[:, a] = slerp(self.q[:, a], quat(T(up) @ wa), k); self.q[:, b] = slerp(self.q[:, b], quat(T(wa) @ wb), k); wc = old if end is None and limb == "leg" else wb @ mat(self.q[:, c]) if end is None else np.broadcast_to(end, old.shape); self.q[:, c] = slerp(self.q[:, c], quat(T(wb) @ wc), k); return self

def read(path, names, turned, wanted, fix=()):
    bpy.ops.wm.read_factory_settings(use_empty=True); (bpy.ops.import_scene.fbx if path.endswith("fbx") else bpy.ops.import_scene.gltf)(filepath=path); rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    acts = {a.name.split("|")[-1]: a for a in bpy.data.actions}; rig.animation_data_create(); C = np.array(((1, 0, 0), (0, 0, 1), (0, -1, 0)), float) @ (np.diag((-1.0, -1, 1)) if turned else np.eye(3))
    def pose(name, frame):
        a = acts[name]; rig.animation_data.action = a
        if hasattr(rig.animation_data, "action_slot") and a.slots: rig.animation_data.action_slot = a.slots[0]
        bpy.context.scene.frame_set(int(frame), subframe=frame - int(frame)); out = {}
        for h, b in names.items(): m = rig.matrix_world @ rig.pose.bones[b].matrix; out[h] = (C @ np.array(m.to_3x3().normalized()) @ C.T, C @ np.array(m.translation))
        return out
    t = pose(next(n for n in acts if "Pose" in n and n.replace("_", "-").endswith("T-Pose") or n == "A_TPose"), 1); leg = t["leftUpperLeg"][1][1] - 0; clips = {}
    for name in wanted:
        a, b = acts[name].frame_range; n = max(2, int(round((b - a) * FPS / bpy.context.scene.render.fps)) + 1); q = np.zeros((n, len(B), 4)); q[..., 3] = 1; mv = np.zeros((n, 3))
        for f in range(n):
            p = pose(name, a + (b - a) * f / (n - 1)); w = {}
            for h in B:
                u = PARENT[h]; up = w[u] if u else np.eye(3); w[h] = p[h][0] @ t[h][0].T if h in names else up; q[f, I[h]] = quat(up.T @ w[h])
            mv[f] = (p["hips"][1] - t["hips"][1]) / leg
        clips[name] = Clip(q, mv)
    return {h: v[1] for h, v in t.items()}, leg, clips

TPOSE, LEG, U = read(sys.argv[1], UAL, True, ["Idle_Loop", "Idle_Talking_Loop", "Walk_Loop", "Walk_Formal_Loop", "Jog_Fwd_Loop", "Sprint_Loop", "Dance_Loop", "Sitting_Enter", "Sitting_Idle_Loop", "Sitting_Talking_Loop", "Sitting_Exit", "Interact", "PickUp_Table", "Push_Loop"])
REST = np.array([TPOSE[b] for b in B]); _, _, K = read(sys.argv[2], KAY, False, ["Cheer", "Lie_Down", "Lie_Idle", "Lie_StandUp", "Sit_Floor_Down", "Sit_Floor_Idle", "Sit_Floor_StandUp", "Use_Item"])
print("legs", LEG, "Sitting", U["Sitting_Idle_Loop"].move[0], U["Sitting_Enter"].move[[0, -1]].round(2).tolist(), "lie", K["Lie_Idle"].move[0])
# Hands with no fingers of their own hold them as somebody at rest does.
for c in K.values():
    for b in FINGERS: c.q[:, I[b]] = U["Idle_Loop"].q[0, I[b]]
np.save("/tmp/musenx2-anims.npy", 0) if False else None
exec(compile((pathlib.Path(__file__).with_name("anims_own.py")).read_text(), "anims_own.py", "exec"))
