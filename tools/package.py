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
for name in (b"valley-study", b"candela", b"ca.pem", b"Figtree-Bold.ttf"): assert name in data[size + romfs:], f"{name.decode()} is not in the NRO"
dist.mkdir(exist_ok=True); out = dist / f"MuseNX2-{version}-SD.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    z.write(nro, "switch/MuseNX2/MuseNX2.nro")
    for f in ("LICENSE", "THIRD_PARTY_LICENSES.md"): z.write(root / f, f"switch/MuseNX2/licenses/{f}")
    for f in sorted((root / "docs/licenses").glob("*")): z.write(f, f"switch/MuseNX2/licenses/{f.name}")
    z.writestr("switch/MuseNX2/import/README.txt", "ZIP files of characters and rooms go here: Avatars or Library, Bring in a ZIP.\n")
    z.writestr("switch/MuseNX2/avatars/README.txt", "Your characters: avatars/NAME/idle.mp4 and the rest. See docs/AVATARS.md.\n")
    z.writestr("switch/MuseNX2/rooms/README.txt", "Your rooms: rooms/NAME/loop.mp4 (H.264), and room.ini if you want a title.\n")
sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(root)}\n" for p in (nro, out))
(dist / "SHA256SUMS").write_text(sums)
print(f"MuseNX2 {version}: MuseNX2.nro ({len(data) / 1e6:.1f} MB) and {out.relative_to(root)}\n{sums}", end="")
