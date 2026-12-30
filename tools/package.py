#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""dist/MuseNX2-VERSION-SD.zip (to extract at the root of the card) and SHA256SUMS."""
import hashlib, pathlib, struct, zipfile
root = pathlib.Path(__file__).resolve().parent.parent
version, nro, dist = (root / "VERSION").read_text().strip(), root / "MuseNX2.nro", root / "dist"
data = nro.read_bytes()
size = struct.unpack_from("<I", data, 0x18)[0]
assert data[0x10:0x14] == b"NRO0" and data[size:size + 4] == b"ASET", "MuseNX2.nro is not whole"
icon, icon_size, nacp, nacp_size, romfs, romfs_size = struct.unpack_from("<6Q", data, size + 8)
assert icon_size and nacp_size and size + romfs + romfs_size == len(data) and version.encode() in data[size + nacp:size + nacp + nacp_size], "an asset is missing"
inside = data[size + romfs:]
for f in (root / "assets").rglob("*"):  # all that comes with the program, but the icon, which goes apart
    if f.is_file() and f.parent.name != "icons": assert f.name.encode() in inside and f.parent.name.encode() in inside, f"{f} is not in the NRO"
dist.mkdir(exist_ok=True); out = dist / f"MuseNX2-{version}-SD.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    z.write(nro, "switch/MuseNX2/MuseNX2.nro")
    for f in ("LICENSE", "THIRD_PARTY_LICENSES.md"): z.write(root / f, f"switch/MuseNX2/licenses/{f}")
    for f in sorted((root / "docs/licenses").glob("*")): z.write(f, f"switch/MuseNX2/licenses/{f.name}")
    z.writestr("switch/MuseNX2/import/README.txt", "Characters (.glb, .gltf, .vrm or ZIP) and rooms (ZIP) go here: then Avatars or Library, Bring in.\n")
    z.writestr("switch/MuseNX2/things3d/README.txt", "Your .glb models for Aurora Creator. See docs/WORLDS.md.\n")
    z.writestr("switch/MuseNX2/wear/README.txt", "Your .glb clothes, for somebody one metre tall. See docs/AVATARS.md.\n")
    z.writestr("switch/MuseNX2/avatars/README.txt", "Your characters: avatars/NAME/idle.mp4 and the rest. See docs/AVATARS.md.\n")
    z.writestr("switch/MuseNX2/rooms/README.txt", "Your rooms: rooms/NAME/loop.mp4 (H.264), and room.ini if you want a title.\n")
sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(root)}\n" for p in (nro, out))
def folder_zip(folder, to):  # stored: what MuseNX2 brings in with "Bring in a ZIP"
    with zipfile.ZipFile(to, "w", zipfile.ZIP_STORED) as z:
        for f in sorted(folder.rglob("*")):
            if f.is_file(): z.write(f, f"{folder.name}/{f.relative_to(folder)}")
packs = dist / "packages"; packs.mkdir(exist_ok=True)
for f in sorted((root / "assets/rooms").iterdir()): folder_zip(f, packs / f"room-{f.name}.zip")
folder_zip(root / "assets/avatars/candela", packs / "avatar-candela.zip")  # Lumi is drawn by the program
(dist / "SHA256SUMS").write_text(sums)
print(f"MuseNX2 {version}: MuseNX2.nro ({len(data) / 1e6:.1f} MB) and {out.relative_to(root)}\n{sums}", end="")
