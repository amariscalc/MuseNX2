#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""What the skeleton of a .glb can do, by its file alone: audit_rig.py MODEL.glb. Bones, how many of them each point follows,
and by how many degrees each bone turns in each clip."""
import json, struct, sys
import numpy as np
b = open(sys.argv[1], "rb").read(); n = struct.unpack("<I", b[12:16])[0]; g = json.loads(b[20:20 + n]); blob = b[28 + n:]
def read(i):
    a = g["accessors"][i]; v = g["bufferViews"][a["bufferView"]]; k = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]; t = {5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[a["componentType"]]
    at = v.get("byteOffset", 0) + a.get("byteOffset", 0); step = v.get("byteStride", 0); w = np.dtype(t).itemsize * k
    return np.frombuffer(blob, t, a["count"] * k, at).reshape(-1, k) if not step or step == w else np.stack([np.frombuffer(blob, t, k, at + s * step) for s in range(a["count"])])
names = [x.get("name", "") for x in g["nodes"]]; joints = g["skins"][0]["joints"] if g.get("skins") else []
print("bones", len(joints), [names[j] for j in joints][:60]); followed = np.zeros(5, int)
for m in g["meshes"]:
    for p in m["primitives"]:
        if "WEIGHTS_0" in p["attributes"]: w = read(p["attributes"]["WEIGHTS_0"]).astype(float); w = w / np.maximum(w.sum(1, keepdims=True), 1e-9); followed += np.bincount((w > .02).sum(1), minlength=5)[:5]
print("points that follow 1, 2, 3, 4 bones:", followed[1:].tolist())
for a in g.get("animations", []):
    out = {}
    for c in a["channels"]:
        if c["target"]["path"] != "rotation": continue
        q = read(a["samplers"][c["sampler"]]["output"]); out[names[c["target"]["node"]]] = int(np.degrees(2 * np.arccos(np.clip(np.abs(q @ q[0]), 0, 1))).max())
    print(f"  {a.get('name')}: " + ", ".join(f"{k} {v}°" for k, v in sorted(out.items(), key=lambda x: -x[1])[:10] if v > 0))
