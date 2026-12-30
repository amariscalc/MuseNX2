# MuseNX2 — SPDX-License-Identifier: MIT
"""Makes the character "candela-plush" out of the parts that plush.py has rendered. How it moves is what Candela's own file
says, as both have the same joints.   python tools/render/plush_pack.py PARTS [SCALE]"""
import json, pathlib, sys
from PIL import Image, ImageFilter
ROOT = pathlib.Path(__file__).resolve().parents[2]; SRC = pathlib.Path(sys.argv[1]); K = float(sys.argv[2]) if len(sys.argv) > 2 else 1.6
OUT = ROOT / "assets/avatars/candela-plush"; OUT.mkdir(parents=True, exist_ok=True)
j = json.loads((ROOT / "assets/avatars/candela/avatar.json").read_text()); up = lambda v: round(v * K, 2)
j["name"] = {"es": "Candela de lana", "en": "Woollen Candela"}; j["text"] = {"es": "Candela en lana y fieltro, hecha en 3D pieza a pieza", "en": "Candela in wool and felt, made in 3D piece by piece"}
j["canvas"] = {"width": up(600), "height": up(720)}; j["scale"] = 1.12
MOVED = ("x", "y")
def moves(list_):
    for m in list_:
        if m.get("what") in MOVED: m["amount"] = up(m["amount"])
layers = []
for l in j["layers"]:
    if l["name"] in ("cheeks", "glow"): continue  # its cheeks are in the wool, and the room lights it
    l["x"], l["y"] = up(l["x"]), up(l["y"])
    if "depth" in l: l["depth"] = up(l["depth"])
    moves(l.get("motions", []))
    if "image" in l:
        im = Image.open(SRC / l["image"]).convert("RGBA"); box = im.getchannel("A").point(lambda a: 255 if a > 3 else 0).getbbox(); box = (max(0, box[0] - 2), max(0, box[1] - 2), min(im.width, box[2] + 2), min(im.height, box[3] + 2))
        part = im.crop(box); part.save(OUT / l["image"], optimize=True); l["pivot_x"], l["pivot_y"] = round(l["x"] - box[0], 2), round(l["y"] - box[1], 2)
    layers.append(l)
names = {l["name"] for l in layers}
for l in layers:
    if l.get("parent") not in names: l.pop("parent", None)
j["layers"] = layers
def deep(o, path=""):
    """Whatever is a distance grows with the canvas: tracks of x and y, and all that the particles have."""
    if isinstance(o, dict):
        for k, v in o.items():
            if path == "particles" and k in ("x", "y", "size", "spread", "speed_x", "speed_y", "gravity") and isinstance(v, (int, float)): o[k] = up(v)
            elif k == "tracks" and isinstance(v, list):
                for t in v:
                    if t.get("what") in MOVED: t["keys"] = [[q[0], up(q[1]), *q[2:]] if isinstance(q, list) else {**q, "value": up(q["value"])} for q in t["keys"]]
                v[:] = [t for t in v if t.get("layer") in names]
            else: deep(v, k if k == "particles" else path)
    elif isinstance(o, list):
        for v in o: deep(v, path)
for k in ("clips", "particles"): deep({k: j[k]}) if k in j else None
whole = Image.open(SRC / "whole.png").convert("RGBA"); whole = whole.crop(whole.getchannel("A").getbbox()); whole.thumbnail((360, 420), Image.LANCZOS); whole.save(OUT / "preview.png", optimize=True)
(OUT / "avatar.json").write_text(json.dumps(j, ensure_ascii=False, indent=1) + "\n"); print(len(layers), "layers,", sum(f.stat().st_size for f in OUT.iterdir()) // 1024, "KB")
