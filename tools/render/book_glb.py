# MuseNX2 — SPDX-License-Identifier: MIT
"""The book that somebody reads: two pages that rise and a cover. Its middle at 0, and what is written looks up (+Y)."""
import json, pathlib, struct
import numpy as np
OUT = pathlib.Path(__file__).resolve().parents[2] / "assets/props/book.glb"; W, D, N = .15, .20, 8; blob = b""; views = []; acc = []
def put(a, kind, ct, dt, b=False):
    global blob
    d = np.asarray(a, dt); views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": d.nbytes}); blob += d.tobytes() + b"\0" * (-d.nbytes % 4); e = {"bufferView": len(views) - 1, "componentType": ct, "count": len(d), "type": kind}
    if b: e["min"], e["max"] = d.min(0).tolist(), d.max(0).tolist()
    acc.append(e); return len(acc) - 1
def sheet(f, y0, wide, deep, mat, flip):
    x = np.linspace(-wide, wide, N * 2 + 1); y = f(np.abs(x) / wide) + y0; P = np.array([[a, b, z] for a, b in zip(x, y) for z in (-deep / 2, deep / 2)]); I = []
    for i in range(N * 2): a = i * 2; I += [a, a + 1, a + 2, a + 2, a + 1, a + 3] if not flip else [a, a + 2, a + 1, a + 2, a + 3, a + 1]
    s = np.gradient(y, x); n = np.stack([-s, np.ones_like(s), 0 * s], 1); n /= np.linalg.norm(n, axis=1, keepdims=True); n = np.repeat(n, 2, 0) * (-1 if flip else 1)
    return {"attributes": {"POSITION": put(P, "VEC3", 5126, "<f4", True), "NORMAL": put(n, "VEC3", 5126, "<f4")}, "indices": put(np.array(I).reshape(-1), "SCALAR", 5123, "<u2"), "material": mat}
page = lambda k: .016 * np.sin(np.minimum(k * 1.25, 1) * np.pi * .75) * (k > 0) + .010 * k; prims = [sheet(page, .004, W * .94, D * .95, 0, False), sheet(lambda k: .012 * k, -.003, W, D, 1, True), sheet(lambda k: .012 * k, -.002, W, D, 1, False)]
m = lambda c, r: {"pbrMetallicRoughness": {"baseColorFactor": [*c, 1], "metallicFactor": 0, "roughnessFactor": r}, "doubleSided": True}
g = {"asset": {"version": "2.0", "copyright": "MuseNX2, MIT"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": "book", "mesh": 0}], "meshes": [{"primitives": prims}], "materials": [m((.86, .82, .72), .95), m((.42, .07, .09), .6)], "accessors": acc, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
t = json.dumps(g, separators=(",", ":")).encode(); t += b" " * (-len(t) % 4); OUT.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(t) + len(blob)) + struct.pack("<I4s", len(t), b"JSON") + t + struct.pack("<I4s", len(blob), b"BIN\0") + blob); print(OUT.name, OUT.stat().st_size)
