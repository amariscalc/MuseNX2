# MuseNX2 — SPDX-License-Identifier: MIT
"""From what "python ROOM.py OUT --depth" leaves to a room's depth.png: 240x135 greys, white is near. The hole of the window is
far.   python tools/render/depth_pack.py OUT/depth-raw.png assets/rooms/NAME/depth.png"""
import sys
from PIL import Image, ImageFilter
im = Image.open(sys.argv[1]).convert("RGBA"); b = Image.new("RGBA", im.size, (18, 18, 18, 255)); b.alpha_composite(im)
b.convert("L").filter(ImageFilter.MedianFilter(5)).resize((240, 135)).filter(ImageFilter.GaussianBlur(1.2)).save(sys.argv[2], optimize=True)
