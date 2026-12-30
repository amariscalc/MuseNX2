#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Good files of each kind for tests/fuzz.cpp to break: the first byte says which kind."""
import io, json, pathlib, sys, zipfile
root = pathlib.Path(__file__).resolve().parent.parent; out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
def put(kind, name, data): (out / f"{kind}-{name}").write_bytes(bytes([kind]) + data)
put(0, "small", json.dumps({"canvas": {"width": 100, "height": 100}, "layers": [{"name": "a", "image": "a.png", "motions": [{"what": "rotate", "amount": 3, "hz": 1}], "spring": 90, "bend": 5, "depth": 3}, {"name": "b", "parent": "a", "mouth": ["aa", "closed"]}],
    "clips": {"wave": {"with": "happy", "seconds": 1, "loop": True, "tracks": [{"layer": "a", "what": "x", "keys": [[0, 0], [0.5, 9, "back"]]}]}}, "particles": [{"shape": "heart", "with": "happy", "color": "#ff8a7a"}], "shadow": {"kind": "oval"}, "trim": True}).encode())
put(0, "clips", json.dumps({"name": "x", "matte": "border", "animations": {"idle": {"file": "a.png", "matte": "#ffffff"}, "happy": {"sheet": "a.png", "columns": 4, "rows": 2, "frames": 7, "fps": 12}}}).encode())
put(1, "room", (root / "assets/rooms/5-hearth-room/room.ini").read_bytes())
put(2, "props", json.dumps({"props": [{"kind": "lamp", "x": .2, "y": .6, "size": .3, "turn": 5, "front": True, "moves": "sway", "touch": "switch"}, {"kind": "image", "image": "a.png"}]}).encode())
for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w", method) as z: z.writestr("room/room.ini", "title = a\n" * 9); z.writestr("room/loop.mp4", b"x" * 99)
    put(3, f"zip{method}", b.getvalue())
put(4, "config", b"language = es\nvolume = 80\nroom.a = candela,1,0,0,1,0\ncharacter.muse = 1.2,oval\nhush = 45\n")
for f in sorted((root / "assets/avatars/candela").glob("*.png"), key=lambda p: p.stat().st_size)[:2]: put(5, f.name, f.read_bytes()[:16000])
put(6, "frame", b"\x08\x01\x12\x04\x08\xc8\x01\x12" + bytes(80)); put(7, "json", b"\x02\0\0\0{}\0\0\0\0")
put(8, "voice", b"".join(json.dumps(x).encode() + b"\n" for x in ({"type": "session.created"}, {"type": "response.created", "response": {"id": "r"}}, {"type": "response.output_audio.delta", "response_id": "r", "delta": "AAAA"}, {"type": "response.done", "response": {"id": "r"}})))
