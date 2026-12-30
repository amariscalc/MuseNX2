# MuseNX2 — SPDX-License-Identifier: MIT
"""From what "link-probe portraits CA 0 0 FOLDER" leaves to the small pictures of the library and the still ones of the rooms:
python tools/render/rt_portraits.py FOLDER"""
import pathlib, sys
from PIL import Image
for f in sorted(pathlib.Path(sys.argv[1]).glob("*.bmp")):
    if "@" in f.stem: i, when = f.stem.split("@"); Image.open(f).convert("RGB").save(f"assets/rooms/{i}/still-{when}.jpg", quality=88)
    else: folder, i = f.stem.split("-", 1); Image.open(f).convert("RGBA").resize((128, 128), Image.LANCZOS).quantize(255, method=Image.Quantize.FASTOCTREE).save(f"assets/{folder}/{i}.png", optimize=True)
