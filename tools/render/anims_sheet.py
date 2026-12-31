# MuseNX2 — SPDX-License-Identifier: MIT
"""Draws the movements of a .vrma as sticks, to look at them: anims_sheet.py FILE OUT.png [NAME...]"""
import json, struct, sys
import numpy as np
from PIL import Image, ImageDraw
b = open(sys.argv[1], "rb").read(); n = struct.unpack("<I", b[12:16])[0]; g = json.loads(b[20:20 + n]); blob = b[28 + n:]
def read(i):
    a = g["accessors"][i]; v = g["bufferViews"][a["bufferView"]]; k = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[a["type"]]; t = {5122: "<i2", 5126: "<f4"}[a["componentType"]]; d = np.frombuffer(blob, t, a["count"] * k, v["byteOffset"]).reshape(-1, k).astype(float); return d / 32767 if a.get("normalized") else d
N = g["nodes"]; up = [-1] * len(N)
for i, x in enumerate(N):
    for c in x.get("children", []): up[c] = i
def mat(q): x, y, z, w = q / np.linalg.norm(q); return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
names = sys.argv[3:] or [a["name"] for a in g["animations"]]; W, H, C = 150, 190, 8; im = Image.new("RGB", (W * C * 2, H * ((len(names) + 1) // 2)), (16, 20, 34)); d = ImageDraw.Draw(im)
for r, name in enumerate(names):
    a = next(x for x in g["animations"] if x["name"] == name); sec = a["extras"]["seconds"]; ox, oy = (r % 2) * W * C, r // 2 * H
    for f in range(C):
        t = sec * f / C if a["extras"]["loop"] else sec * f / (C - 1); q = {}; mv = np.array(N[0]["translation"])
        for c in a["channels"]:
            s = a["samplers"][c["sampler"]]; k = read(s["input"])[:, 0]; v = read(s["output"]); j = min(max(np.searchsorted(k, t) - 1, 0), len(k) - 1); e = min(j + 1, len(k) - 1); u = 0 if e == j else np.clip((t - k[j]) / (k[e] - k[j]), 0, 1); w = v[j] + (v[e] - v[j]) * u
            if c["target"]["path"] == "translation": mv = w
            else: q[c["target"]["node"]] = w
        P, R = np.zeros((len(N), 3)), [None] * len(N)
        for i in range(len(N)): m = mat(q[i]) if i in q else np.eye(3); R[i] = m if up[i] < 0 else R[up[i]] @ m; P[i] = mv if up[i] < 0 else P[up[i]] + R[up[i]] @ np.array(N[i]["translation"])
        ya = np.radians(38); V = lambda p: (ox + f * W + W / 2 + (p[0] * np.cos(ya) + p[2] * np.sin(ya)) * 78, oy + H - 22 - p[1] * 78 + (p[2] * np.cos(ya) - p[0] * np.sin(ya)) * 14)
        d.line((ox + f * W + 10, oy + H - 22, ox + f * W + W - 10, oy + H - 22), fill=(50, 58, 84))
        for i in range(len(N)):
            if up[i] >= 0: n_ = N[i]["name"]; d.line((*V(P[up[i]]), *V(P[i])), fill=(255, 170, 90) if "left" in n_ else (90, 200, 255) if "right" in n_ else (235, 235, 240), width=1 if any(x in n_ for x in ("Prox", "Inter", "Dist", "Meta")) else 4)
        h = V(P[5] + R[5] @ np.array((0, .11, .02))); d.ellipse((h[0] - 9, h[1] - 10, h[0] + 9, h[1] + 10), outline=(235, 235, 240), width=2)
    d.text((ox + 8, oy + 6), f"{name}  {sec:.1f}s", fill=(255, 255, 255))
im.save(sys.argv[2])
