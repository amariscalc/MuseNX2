#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Good files of each kind for tests/fuzz.cpp to break: the first byte says which kind."""
import io, json, pathlib, sys, zipfile
root = pathlib.Path(__file__).resolve().parent.parent; out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
def put(kind, name, data): (out / f"{kind}-{name}").write_bytes(bytes([kind]) + data)
def small_glb():
    """A triangle with a skin of two joints, a shape and a clip: all that the reader reads, in few bytes."""
    import struct
    v = b""; views = []; acc = []
    def add(fmt, rows, ctype, kind):
        nonlocal v
        views.append({"buffer": 0, "byteOffset": len(v), "byteLength": struct.calcsize("<" + fmt) * len(rows)}); acc.append({"bufferView": len(views) - 1, "componentType": ctype, "count": len(rows), "type": kind})
        v += b"".join(struct.pack("<" + fmt, *r) for r in rows); v += bytes(-len(v) % 4); return len(acc) - 1
    at = add("3f", [(0, 0, 0), (1, 0, 0), (0, 1, 0)], 5126, "VEC3"); no = add("3f", [(0, 0, 1)] * 3, 5126, "VEC3"); uv = add("2f", [(0, 0), (1, 0), (0, 1)], 5126, "VEC2"); jo = add("4B", [(0, 1, 0, 0)] * 3, 5121, "VEC4")
    we = add("4f", [(.5, .5, 0, 0)] * 3, 5126, "VEC4"); ix = add("H", [(0,), (1,), (2,)], 5123, "SCALAR"); sh = add("3f", [(0, 0, .1)] * 3, 5126, "VEC3"); ib = add("16f", [(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)] * 2, 5126, "MAT4")
    ti = add("f", [(0,), (1,)], 5126, "SCALAR"); tr = add("3f", [(0, 0, 0), (0, 1, 0)], 5126, "VEC3")
    j = json.dumps({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0, 1]}], "nodes": [{"mesh": 0, "skin": 0}, {"name": "body", "children": [2]}, {"name": "head", "translation": [0, 1, 0]}], "meshes": [{"weights": [0], "extras": {"targetNames": ["aa"]}, "primitives": [{"attributes": {"POSITION": at, "NORMAL": no, "TEXCOORD_0": uv, "JOINTS_0": jo, "WEIGHTS_0": we}, "indices": ix, "material": 0, "targets": [{"POSITION": sh}]}]}],
        "materials": [{"pbrMetallicRoughness": {"baseColorFactor": [1, .5, 0, 1], "roughnessFactor": .9}}], "skins": [{"joints": [1, 2], "inverseBindMatrices": ib}], "animations": [{"name": "idle", "samplers": [{"input": ti, "output": tr}], "channels": [{"sampler": 0, "target": {"node": 1, "path": "translation"}}]}], "buffers": [{"byteLength": len(v)}], "bufferViews": views, "accessors": acc}).encode()
    j += b" " * (-len(j) % 4); return struct.pack("<4sII", b"glTF", 2, 28 + len(j) + len(v)) + struct.pack("<I4s", len(j), b"JSON") + j + struct.pack("<I4s", len(v), b"BIN\0") + v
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
put(10, "glb", small_glb())
put(6, "frame", b"\x08\x01\x12\x04\x08\xc8\x01\x12" + bytes(80)); put(7, "json", b"\x02\0\0\0{}\0\0\0\0")
put(8, "voice", b"".join(json.dumps(x).encode() + b"\n" for x in ({"type": "session.created"}, {"type": "response.created", "response": {"id": "r"}}, {"type": "response.output_audio.delta", "response_id": "r", "delta": "AAAA"}, {"type": "response.done", "response": {"id": "r"}})))

ev = lambda e, **p: json.dumps({"type": "event", "event": e, "seq": 1, "payload": p}).encode() + b"\n"
put(11, "chat", ev("delta.message_start", message_id="r1") + ev("delta.text_append", message_id="r1", text="Hola") + ev("message.assistant", role="assistant", message_id="assistant-msg-r1", display_text="Hola", transcript={"messages": [{"id": "r1", "role": "assistant", "content": [{"type": "text", "text": "x"}]}]}) + ev("agent.status", activity_code="thinking"))
put(11, "past", json.dumps({"ok": True, "result": {"chat_events": [{"role": "user", "event_name": "message.user", "message_id": "a", "display_text": "b"}]}}).encode())
put(12, "world", (root / "assets/rooms/0c-aurora-loft-3d/world.json").read_bytes())
put(13, "changes", json.dumps({"format": 1, "things": [{"kind": "lantern", "at": [1, 0, 1], "turn": [1, 2, 3], "size": 1, "group": 2, "tint": [1, 1, 1], "touch": "spin", "on": False}], "camera": {"at": [0, 1, 5], "look": [0, 1, 0], "fov": 30}, "light": {"window": 1, "lamps": 1, "when": 1, "tint": [1, 1, 1]}}).encode())
put(14, "dress", json.dumps({"clips": {"wave": "a"}, "shapes": {"open": "-"}, "materials": {"m": {"tint": [1, 2, 3], "hidden": True}}, "wear": [{"what": "hat", "at": [0, 1, 0], "size": 1}], "turn": 3, "size": 1, "up": 0}).encode())

def small_vrma():
    """Somebody made of fifteen bones that lifts an arm, as a VRM Animation."""
    import struct
    names = ["hips", "spine", "chest", "neck", "head", "leftUpperArm", "leftLowerArm", "leftHand", "rightUpperArm", "rightLowerArm", "rightHand", "leftUpperLeg", "leftLowerLeg", "leftFoot", "rightUpperLeg", "rightLowerLeg", "rightFoot"]
    up = [-1, 0, 1, 2, 3, 2, 5, 6, 2, 8, 9, 0, 11, 12, 0, 14, 15]; at = [(0, 1, 0), (0, .1, 0), (0, .2, 0), (0, .2, 0), (0, .1, 0), (.2, .1, 0), (.3, 0, 0), (.3, 0, 0), (-.2, .1, 0), (-.3, 0, 0), (-.3, 0, 0), (.1, 0, 0), (0, -.45, 0), (0, -.45, 0), (-.1, 0, 0), (0, -.45, 0), (0, -.45, 0)]
    b = struct.pack("<2f", 0, 1) + struct.pack("<8f", 0, 0, 0, 1, 0, 0, .7071, .7071); nodes = [{"name": n, "translation": at[i], **({"children": [k for k, u in enumerate(up) if u == i]} if i in up else {})} for i, n in enumerate(names)]
    g = {"asset": {"version": "2.0"}, "extensions": {"VRMC_vrm_animation": {"specVersion": "1.0", "humanoid": {"humanBones": {n: {"node": i} for i, n in enumerate(names)}}}}, "scenes": [{"nodes": [0]}], "nodes": nodes, "animations": [{"channels": [{"sampler": 0, "target": {"node": 5, "path": "rotation"}}], "samplers": [{"input": 0, "output": 1}]}], "accessors": [{"bufferView": 0, "componentType": 5126, "count": 2, "type": "SCALAR"}, {"bufferView": 1, "componentType": 5126, "count": 2, "type": "VEC4"}], "bufferViews": [{"buffer": 0, "byteLength": 8}, {"buffer": 0, "byteOffset": 8, "byteLength": 32}], "buffers": [{"byteLength": len(b)}]}
    t = json.dumps(g).encode(); t += b" " * (-len(t) % 4); return struct.pack("<4sII", b"glTF", 2, 28 + len(t) + len(b)) + struct.pack("<I4s", len(t), b"JSON") + t + struct.pack("<I4s", len(b), b"BIN\0") + b
put(10, "vrma", small_vrma())
