#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""MuseNX2's link and pairing against Meta's own code: python3 tests/interop.py build/host/link-probe
The other end of the Noise session is musegadget.noise from muse-gadget-sdk (MUSE_SDK, its checkout), and the phone is
xplat/mg_link_setup/tests/phone.py. The servers are local MOCKS of api.muse.ai and hatch.metaaivm.com with certificates of
a throwaway authority: nothing here talks to Muse. Needs websockets and cryptography."""
import threading, asyncio, datetime, json, os, pathlib, socket, ssl, struct, subprocess, sys, tempfile, threading
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID
ROOT = pathlib.Path(__file__).resolve().parent.parent
SDK = pathlib.Path(os.environ.get("MUSE_SDK", ROOT / ".deps/muse-gadget-sdk"))
sys.path[:0] = [str(SDK / "linux/src"), str(ROOT / "third_party/muse-gadget-sdk/xplat/mg_link_setup/tests")]
from musegadget.noise import noise_xx, framing, envelope as env
from websockets.asyncio.server import serve
from websockets.http11 import Response
from websockets.datastructures import Headers
PROBE, TMP = sys.argv[1], pathlib.Path(tempfile.mkdtemp())
bad = total = 0
def check(name, ok):
    global bad, total
    total += 1; bad += not ok; print(("ok      " if ok else "FAILED  ") + name)
def cert(names, issuer=None, days=(-1, 30)):
    key = ec.generate_private_key(ec.SECP256R1()); now = datetime.datetime.now(datetime.timezone.utc)
    subject = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, names[0])])
    b = (x509.CertificateBuilder().subject_name(subject).issuer_name(issuer[0].subject if issuer else subject).public_key(key.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(now + datetime.timedelta(days=days[0])).not_valid_after(now + datetime.timedelta(days=days[1]))
         .add_extension(x509.BasicConstraints(ca=issuer is None, path_length=None), True))
    if issuer: b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(n) for n in names]), False)
    return b.sign(issuer[1] if issuer else key, hashes.SHA256()), key
def files(name, c, chain=()):
    p = TMP / name
    p.write_bytes(b"".join(x.public_bytes(serialization.Encoding.PEM) for x in (c[0], *chain)) + c[1].private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
    s = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); s.load_cert_chain(p); return s
CA = cert(["Test CA"]); (TMP / "ca.pem").write_bytes(CA[0].public_bytes(serialization.Encoding.PEM))
HOSTS = ["api.muse.ai", "hatch.metaaivm.com", "api.open-meteo.com", "geocoding-api.open-meteo.com"]; GOOD = files("good.pem", cert(HOSTS, CA))
class Muse:
    """The mock: HTTP and WebSocket on one port."""
    def __init__(self): self.seen, self.refuse_upgrade, self.results, self.registered, self.drop_after = [], [], [], None, False
    async def http(self, conn, req):
        self.seen.append(req.path); auth = req.headers.get("Authorization", "")
        def answer(status, body): d = json.dumps(body).encode(); return Response(status, "x", Headers({"Content-Length": str(len(d)), "Connection": "close"}), d)
        if req.path.startswith("/v1/search?"): return answer(200, {"results": [{"name": "Madrid", "latitude": 40.4165, "longitude": -3.70256, "country_code": "ES"}]} if "name=Madrid&" in req.path else {})
        if req.path.startswith("/v1/forecast?"): return answer(200, {"current": {"time": "2026-12-30T12:00", "temperature_2m": 8.5, "weather_code": 71}})
        if req.path == "/fetch_vms":
            if auth not in ("Bearer ACCESS-1", "Bearer ACCESS-2", "Bearer ACCESS-NEW") or (auth == "Bearer ACCESS-1" and self.expired): return answer(401, {})
            return answer(200, {"vm_list": [{"vm_id": "other", "vm_url": "wss://x", "vm_auth_token": "n"}, {"vm_id": "vm 1", "vm_url": "wss://x", "vm_auth_token": "VMTOKEN", "default": True}]})
        if req.path.startswith("/v1/noise"):
            if auth != "Bearer VMTOKEN" or req.path != "/v1/noise?vm_id=vm%201": return answer(401, {})
            if self.refuse_upgrade: return answer(self.refuse_upgrade.pop(0), {})
            return None
        return answer(404, {})
    expired = False
    async def ws(self, ws):
        r = noise_xx.NoiseXXResponder(); r.initialize()
        await ws.send(r.read_message1_and_write_message2(await ws.recv())); r.read_message3(await ws.recv()); send, recv = r.split()
        dec, buf, stream = framing.NoiseFrameDecoder(), bytearray(), None
        async def out(frame, size=65489):
            data = env.encode_service_response(env.ServiceResponse(env.encode_service_frame(frame)))
            n = max(1, -(-len(data) // size))
            for i in range(n): await ws.send(send.encrypt_with_ad(b"", framing.encode_noise_frame(framing.NoiseTransportFrame(99 + len(data), i, n, data[i * size:(i + 1) * size]))))
        msg = lambda o: struct.pack("<I", len(json.dumps(o))) + json.dumps(o).encode()
        async for raw in ws:
            whole = dec.decode(recv.decrypt_with_ad(b"", raw))
            if whole is None: continue
            q = env.decode_service_request(whole); f = env.decode_service_frame(q.payload)
            if f.kind == "request":
                self.seen.append((int(q.service), f.value.verb, f.value.path))
                if f.value.path.startswith("/fs/raw/"):
                    a, b = (int(x) for x in next(h.value for h in f.value.headers if h.key.lower() == "range")[6:].split("-")); whole_file = self.files_.get(f.value.path[8:])
                    if whole_file is None: await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(404, end_body=True))); continue
                    part = whole_file[a:b + 1]; await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(206, headers=[env.Header("Content-Range", f"bytes {a}-{a + len(part) - 1}/{len(whole_file)}")])))
                    await out(env.ServiceFrame.body_chunk(f.stream_id, env.BodyChunk(part, end_body=True)))
                elif f.value.path == "/api/gadget/identity" and self.look:
                    await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(200, body=json.dumps({"ok": True, "result": {"updated_ms": 7 + len(self.asked), "avatar": {"image": {"light": LOOK + "still", "dark": LOOK + "darkstill"}, "video_variants": {k: {"light": LOOK + k, "dark": LOOK + "dark" + k} for k in ("idle", "working")}}}}).encode(), end_body=True)))
                elif f.value.path.startswith(LOOK):
                    a, b = (int(x) for x in next(h.value for h in f.value.headers if h.key.lower() == "range")[6:].split("-")); data = self.look[f.value.path[len(LOOK):]]; part = data[a:b + 1]; self.asked.append(f.value.path)
                    if any(h.key.lower() == "if-none-match" and h.value == '"1"' for h in f.value.headers): self.same.append(f.value.path); await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(304, end_body=True))); continue
                    if self.asked.count(f.value.path) == 1 and f.value.path.endswith("working"): await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(202, headers=[env.Header("Retry-After", "1")], end_body=True))); continue
                    await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(206, headers=[env.Header("Content-Range", f"bytes {a}-{a + len(part) - 1}/{len(data)}"), env.Header("ETag", '"1"')])))
                    await out(env.ServiceFrame.body_chunk(f.stream_id, env.BodyChunk(part, end_body=True)))
                elif f.value.path == "/chat/stream" and self.talker: await self.said(json.loads(f.value.body), f.stream_id, out, ws)
                elif f.value.path == "/chat/subscribe" and self.talker:
                    self.follows[f.stream_id] = json.loads(f.value.body).get("session_id", ""); await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(200)))
                    await out(env.ServiceFrame.body_chunk(f.stream_id, env.BodyChunk(b'{"type":"event","event":"approvals.snapshot","payload":{"x":"' + b"y" * 17000 + b'"}}\n')))
                elif f.value.path.startswith("/chat/history") and self.talker:
                    self.pasts.append(f.value.path); await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(200, body=json.dumps({"ok": True, "result": {"chat_events": [{"event_name": "message.user", "role": "user", "message_id": "old-1", "display_text": "Good morning!"}, {"event_name": "message.assistant", "role": "assistant", "message_id": "assistant-msg-old-2", "display_text": "Good morning, Alberto. \u00bfUn caf\u00e9?"}]}}).encode(), end_body=True)))
                elif f.kind == "request" and f.value.path == "/chat/stream": self.chats.append(json.loads(f.value.body)); await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(200, body=b"ok", end_body=True)))
                elif f.value.path == "/api/gadget/control": stream = f.stream_id; await out(env.ServiceFrame.response(stream, env.ApplicationResponse(200)))
                else: await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(200, body=b'{"result":{"muse_name":"Jolly"}}', end_body=True)))
            elif f.kind == "body_chunk":
                buf += f.value.data
                while len(buf) >= 4 and len(buf) >= 4 + struct.unpack_from("<I", buf)[0]:
                    n = struct.unpack_from("<I", buf)[0]; m = json.loads(buf[4:4 + n]); del buf[:4 + n]
                    if m.get("method") == "link.register":
                        self.registered = m["params"]
                        invoke = lambda i, c, p: msg({"method": "link.invoke", "id": i, "command": c, "params": p})
                        both = b"\0\0\0\0" + msg({"id": m["id"], "ok": True}) + invoke("a", "rooms.show", {"room": "x" * 3000}) + invoke("b", "nope", {}) + invoke("c", "rooms.show", {}) + invoke("d", "device.guide", {})
                        await out(env.ServiceFrame.body_chunk(stream, env.BodyChunk(both)), 700)  # in pieces
                        async def ask():
                            for i, (c, p) in enumerate(self.more): await out(env.ServiceFrame.body_chunk(stream, env.BodyChunk(invoke("m%d" % i, c, p)))); await asyncio.sleep(self.pause)
                        self.job = asyncio.create_task(ask())
                        await ws.ping()
                    elif m.get("method") == "link.result":
                        self.results.append(m)
                        if len(self.results) == 4 and self.drop_after: self.drop_after = False; await ws.close(); return
                        if len(self.results) == 4 and self.unpair: await out(env.ServiceFrame.body_chunk(stream, env.BodyChunk(msg({"event": "link.unpaired"}))))
    async def said(self, body, stream, out, ws):
        """What the SDK's clients expect of the chat: the acknowledgement, a status, the reply in pieces, and its row."""
        self.chats.append(body); n = len(self.chats); side = body.get("session_id", "")
        if body["message"].startswith("refuse"): return await out(env.ServiceFrame.response(stream, env.ApplicationResponse(422, body=b'{"ok":false}', end_body=True)))
        if body["message"].startswith("cut"): return await ws.close()
        where = [k for k, v in self.follows.items() if v == side]
        async def line(event, **p):
            self.seq += 1; p = {**p, **({"session_id": side} if side else {})}; data = json.dumps({"type": "event", "event": event, "seq": self.seq, "payload": p}, ensure_ascii=False).encode() + b"\n"
            for k in [k for k, v in self.follows.items() if v == side][-1:]:
                for i in range(0, len(data), 50): await out(env.ServiceFrame.body_chunk(k, env.BodyChunk(data[i:i + 50])))  # in pieces, and in the middle of a letter
        await line("message.user", role="user", message_id=f"u{n}", display_text=body["message"])
        await out(env.ServiceFrame.response(stream, env.ApplicationResponse(200, body=json.dumps({"ok": True, "result": {"message_id": f"u{n}", "session_id": side or "main", "is_thread": bool(side)}}).encode(), end_body=True)))
        async def answer():
            if side: await asyncio.sleep(.6)
            await line("agent.status", activity_code="thinking", activity_text="Looking at Mars", reply_to_message_id=f"u{n}"); await asyncio.sleep(1.6)
            whole = "On Mars it is about -60 \u00b0C and very dry, with fine dust in the air. Today I would stay at home, by the window, with something warm."
            await line("delta.message_start", message_id=f"r{n}", reply_to_message_id=f"u{n}")
            for i in range(0, len(whole), 9): await line("delta.text_append", message_id=f"r{n}", text=whole[i:i + 9]); await asyncio.sleep(.03)
            await line("message.assistant", role="assistant", message_id=f"assistant-msg-r{n}", display_text=whole); await line("task.status", status="completed", task_id="t"); await line("agent.status", activity_code="idle")
        self.answers.append(asyncio.create_task(answer()))
    talker, follows, seq = False, {}, 0
    unpair, files_, more, pause, look, same = False, {}, [], 0, {}, ()
LOOK = "/api/gadget/identity/avatar?asset="
class Caller(Muse):
    """The mock of a VM's voice: takes /voice/realtime and /voice/end-call. What it says is a tone made here."""
    def __init__(self, plan=""):
        super().__init__(); self.plan, self.calls, self.ends, self.paths = plan, [], [], []
    async def http(self, conn, req):
        self.paths.append(req.path)
        if req.path.startswith("/v1/noise"):
            if self.plan == "refused": return Response(403, "x", Headers({"Content-Length": "0", "Connection": "close"}), b"")
            return None if req.path == "/v1/noise?vm_id=vm%201&app_id=hatch-web" else Response(400, "x", Headers({"Content-Length": "0"}), b"")
        return await super().http(conn, req)
    async def ws(self, ws):
        import base64, math, time
        r = noise_xx.NoiseXXResponder(); r.initialize()
        await ws.send(r.read_message1_and_write_message2(await ws.recv())); r.read_message3(await ws.recv()); send, recv = r.split()
        dec, buf, stream, number, lock = framing.NoiseFrameDecoder(), b"", None, 0, asyncio.Lock()
        async def out(frame):
            nonlocal number
            async with lock:
                data = env.encode_service_response(env.ServiceResponse(env.encode_service_frame(frame))); number += 1
                await ws.send(send.encrypt_with_ad(b"", framing.encode_noise_frame(framing.NoiseTransportFrame(number, 0, 1, data))))
        line = lambda **e: out(env.ServiceFrame.body_chunk(stream, env.BodyChunk((json.dumps(e) + "\n").encode())))
        call = {"lines": [], "mic": [], "at": time.monotonic()}; self.calls.append(call); cancelled = asyncio.Event()
        def sound(ms, n=0): return base64.b64encode(b"".join(struct.pack("<h", int(6000 * math.sin((n + i) * .1))) for i in range(24 * ms))).decode()
        async def reply():
            await line(type="input_audio_buffer.speech_started", item_id="i1"); await asyncio.sleep(.3)
            await line(type="hatch.voice.turn_started", submission_message_id="m1", item_id="i1")
            await line(type="response.created", response={"id": "r1", "submission_message_id": "m1"}); call["reply"] = time.monotonic()
            await line(type="response.output_audio_transcript.delta", delta="PALABRA-PRIVADA")
            for i in range(0 if self.plan == "flaky" else 20 if self.plan != "interrupt" else 100):
                if cancelled.is_set(): break
                await line(type="continuous_audio_video.delta", response_id="p1", audio_delta={"audio_frames": sound(80, i * 1920), "format": {"type": "audio/pcm", "rate": 24000}, "num_channels": 1})
                await asyncio.sleep(.07 if not (self.plan == "late" and i == 8) else .35)
            if self.plan == "flaky": return
            await line(type="response.done", response={"id": "r1", "status": "cancelled" if cancelled.is_set() else "completed"}); await line(type="hatch.voice.turn_settled", response_message_id="m1", async_handoffs_pending=0); call["done"] = time.monotonic()
            if self.plan == "cut" and len(self.calls) == 1: await ws.close()
            if self.plan == "stop": await line(type="conversation.item.added", item={"type": "session_control", "call_id": "x", "name": "stop"})
        job = None
        async for raw in ws:
            whole = dec.decode(recv.decrypt_with_ad(b"", raw))
            if whole is None: continue
            q = env.decode_service_request(whole); f = env.decode_service_frame(q.payload)
            if f.kind == "request":
                self.seen.append((int(q.service), f.value.verb, f.value.path))
                if f.value.path.startswith("/voice/realtime"): stream = f.stream_id; call["path"] = f.value.path
                else: self.ends.append((f.value.path, json.loads(f.value.body or b"{}"))); await out(env.ServiceFrame.response(f.stream_id, env.ApplicationResponse(200, body=b'{"ok":true,"result":{"ok":true}}', end_body=True)))
            elif f.kind == "body_chunk" and f.stream_id == stream:
                buf += f.value.data
                *lines, buf = buf.split(b"\n")
                for l in lines:
                    e = json.loads(l)
                    if e["type"] == "input_audio_buffer.append":
                        pcm = base64.b64decode(e["audio"]); loud = max((abs(x[0]) for x in struct.iter_unpack("<h", pcm)), default=0); call["mic"].append((time.monotonic(), len(pcm) // 2, loud))
                        if loud > 1000 and not job and self.plan != "quiet": job = asyncio.create_task(reply())
                        continue
                    call["lines"].append(e)
                    if e["type"] == "response.cancel": cancelled.set()
                    if len(call["lines"]) == 2 and self.plan == "gone" and "thread_id" in call["lines"][0]: await ws.close(); continue
                    if len(call["lines"]) == 2 and self.plan == "flaky" and len(self.calls) <= 12: asyncio.get_running_loop().call_later(.7, lambda: asyncio.create_task(ws.close()))
                    if len(call["lines"]) == 2:
                        await out(env.ServiceFrame.response(stream, env.ApplicationResponse(200)))
                        await line(type="hatch.voice.session", call_id=call["lines"][0]["call_id"], session_id="s", thread_id=call["lines"][0].get("thread_id", "thread-1"))
class Whole(Caller):
    """Both connections at once, as the application opens them."""
    async def http(self, conn, req):
        if req.path == "/v1/noise?vm_id=vm%201": self.paths.append(req.path); return None
        return await super().http(conn, req)
    async def ws(self, ws): await (Caller.ws if "app_id" in ws.request.path else Muse.ws)(self, ws)
class Sleeper:
    """The mock of the edge and the API before a VM that is suspended: 502 until somebody asks for it with POST /vm/wake, and
    then for as long as it takes to resume. `answer` is what /vm/wake says; the pipe goes to the usual mock."""
    def __init__(self, m, takes=2., answer=200, slow=0., headers=""): self.m, self.takes, self.answer, self.slow, self.headers, self.asked, self.up, self.knocks, self.cut = m, takes, answer, slow, headers, [], None, 0, 0
    async def __aenter__(self):
        self.back = serve(self.m.ws, "127.0.0.1", 0, process_request=self.m.http, compression=None); s = await self.back.__aenter__(); self.port = s.sockets[0].getsockname()[1]
        self.front = await asyncio.start_server(self.one, "127.0.0.1", 0, ssl=GOOD); return self.front.sockets[0].getsockname()[1]
    async def __aexit__(self, *_): self.front.close(); await self.back.__aexit__(None, None, None)
    async def one(self, r, w):
        now = asyncio.get_running_loop().time
        try:
            head = await r.readuntil(b"\r\n\r\n"); first = head.split(b"\r\n")[0].decode()
            if first.startswith("POST /vm/wake"):
                n = int(next(l.split(b":")[1] for l in head.split(b"\r\n") if l.lower().startswith(b"content-length"))); body = json.loads(await r.readexactly(n)); await asyncio.sleep(self.slow)
                if r.at_eof(): self.cut += 1; w.close(); return   # whoever asked has gone before the answer
                self.asked.append((now(), body, b"Bearer ACCESS-1" in head)); code = self.answer.pop(0) if isinstance(self.answer, list) else self.answer
                if code == 200 and not self.up: self.up = now() + self.takes
                w.write(f"HTTP/1.1 {code} x\r\nContent-Length: 2\r\n{self.headers}Connection: close\r\n\r\n{{}}".encode()); await w.drain(); w.close(); return
            if "/v1/noise" in first and not (self.up and now() > self.up): self.knocks += 1; w.write(b"HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); await w.drain(); w.close(); return
            br, bw = await asyncio.open_connection("127.0.0.1", self.port); bw.write(head)
            async def pipe(a, b):
                try:
                    while d := await a.read(65536): b.write(d); await b.drain()
                except Exception: pass
                b.close()
            await asyncio.gather(pipe(r, bw), pipe(br, w))
        except Exception: w.close()
class Talker(Muse):
    def __init__(self): super().__init__(); self.talker, self.follows, self.chats, self.pasts, self.answers = True, {}, [], [], []
async def writing():
    """The chat: the SDK's own examples of what a reply says, and then the application writing to the mock."""
    cases = json.loads((SDK / "protocols/test-vectors/reply-text-v1.json").read_text())["cases"]
    feed = "".join("new\n" + "".join(json.dumps({"type": "event", **e}) + "\n" for e in c["events"]) + "end\n" for c in cases)
    got = subprocess.run([PROBE, "chat"], input=feed, capture_output=True, text=True).stdout.splitlines()
    wrong = [c["name"] for c, g in zip(cases, got) if json.loads(g) != c["replies"]]
    check(f"chat: Meta's {len(cases)} examples of the text of a reply", len(got) == len(cases) and not wrong)
    for w in wrong: print("   ", w)
    m = Talker()
    async with serve(m.ws, "127.0.0.1", 0, ssl=GOOD, process_request=m.http, compression=None) as s: out, err = await probe("writing", TMP / "ca.pem", s.sockets[0].getsockname()[1], 60)
    check("chat: what was said before is there", value(out, "history") == "1 Good morning, Alberto. \u00bfUn caf\u00e9?" and m.pasts and m.pasts[0] == "/chat/history?limit=20")
    check("chat: it goes as the SDK's client sends it", bool(m.chats) and m.chats[0] == {"message": "What is the weather like on Mars?", "output_modality": "text", "device_id": m.chats[0]["device_id"]} and m.chats[0]["device_id"].startswith("gadget-"))
    check("chat: the character thinks, the reply comes in pieces, once, and it rests", value(out, "thinks") == "1" and value(out, "answer").startswith("1 On Mars it is about -60 \u00b0C") and value(out, "count") == "4" and value(out, "rests") == "1")
    check("chat: one that is refused or cut is not sent again by itself", value(out, "refused") == "1" and value(out, "lost") == "1" and value(out, "back") == "1" and sum(c["message"].startswith(("refuse", "cut")) for c in m.chats) == 2)
    check("chat: a side chat has its own id, in what is sent and in what is followed", value(out, "side").startswith("1 On Mars") and value(out, "thread") == m.chats[-1].get("session_id") and value(out, "thread") in m.follows.values())
    check("chat: what is heard twice is one, and all is kept, encrypted, until the pairing goes", value(out, "aloud") == "3" and value(out, "kept").startswith("2 ") and value(out, "dropped") == "1")
    check("chat: not a word in the log", not any(x in err for x in ("Mars", "refuse this", "a side of it")))
    if bad: print(out, err[-1500:])
    if os.environ.get("SHOTS"): [shutil.copy(f, os.environ["SHOTS"]) for f in (TMP / "data").glob("chat*.bmp")]
async def sleepers():
    m = Muse(); s = Sleeper(m, takes=2, slow=.4)
    async with s as port: out, err = await probe("link", TMP / "ca.pem", port, 12)
    check("asleep: a VM that is suspended is woken, and the session opens with nobody touching a phone", s.cut == 0 and len(s.asked) == 1 and s.asked[0][1] == {"vm_id": "vm 1"} and s.asked[0][2] and "session open" in out)
    m = Whole(); m.asked, m.chats = [], []; s = Sleeper(m, takes=5)
    async with s as port: out, err = await probe("asleep", TMP / "ca.pem", port, 9)
    check("asleep: the application says so, and then it is there", "session open" in out)
    if os.environ.get("SHOTS"): [shutil.copy(f, os.environ["SHOTS"]) for f in (TMP / "data").glob("link-*.bmp")]
    m = Muse(); s = Sleeper(m, answer=404)
    async with s as port: out, err = await probe("link", TMP / "ca.pem", port, 9)
    check("asleep: with no wake for it, it is asked once and not again and again", len(s.asked) == 1 and s.knocks >= 2 and "session open" not in out)
    m = Muse(); s = Sleeper(m, answer=429, headers="Retry-After: 600\r\n")
    async with s as port: out, err = await probe("link", TMP / "ca.pem", port, 6)
    check("asleep: a limit is respected", len(s.asked) == 1)
    m = Caller(""); s = Sleeper(m, takes=14)
    async with s as port: out, err = await probe("call", TMP / "ca.pem", port, 24)
    check("asleep: a conversation waits for a VM that takes 14 s to resume", len(s.asked) == 1 and len(m.calls) == 1 and value(out, "end") != "unreachable")
async def leaving():
    """The application ends in the middle of something. None of its threads stays, and it does not take long."""
    async def leave(what, s, seconds, name, was):
        async with s as port: out, err = await probe("leave", TMP / "ca.pem", port, seconds, what)
        ms = int(value(out, "left") or 99999); check(f"leaving {name}: {ms} ms, and nothing stays", ms < 2500 and was in value(out, "was") and int(value(out, "threads") or 99) <= 2)
        if ms >= 2500 or was not in value(out, "was") or int(value(out, "threads") or 99) > 2: print(out, err[-900:])
    def whole(plan=""): m = Whole(plan); m.asked, m.chats = [], []; return m
    await leave("call", Sleeper(whole(), takes=-1), 5, "in a conversation", "open talking")
    s = Sleeper(whole(), takes=60, slow=8); await leave("link", s, .8, "while the link asks to wake its Muse", "connecting")
    await leave("call", Sleeper(whole(), takes=60), 1.5, "while a call waits for a Muse that sleeps", "waking")
    m = whole(); s = Sleeper(m); s.up = 0; await leave("video", s, .4, "with a video, just connected", "")
    m = whole("quiet"); s = Sleeper(m); s.up = 0; await leave("call", s, 0, "in the first instant of a call", "talking")
async def way_out():
    data = TMP / "stuck"; data.mkdir(exist_ok=True); e = dict(os.environ, MUSENX2_DATA=str(data)); t = asyncio.get_event_loop().time()
    p = await asyncio.create_subprocess_exec(PROBE, "stuck", str(ROOT / "assets/certs/ca.pem"), "0", "0", env=e, stderr=subprocess.DEVNULL); code = await asyncio.wait_for(p.wait(), 10)
    check("way out: one that does not end is ended by force, and it is written where", code == 70 and asyncio.get_event_loop().time() - t < 5 and "a thing that never ends" in (data / "start.txt").read_text() and "by force" in (data / "musenx2.log").read_text())
async def application():
    m = Whole(); m.asked, m.chats, m.same = [], [], [1]; white = lambda f: subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "color=white:320x320:r=24:d=1", "-i", str(ROOT / "assets/avatars/candela/preview.png"), "-filter_complex", f"overlay=14:'0+6*sin(6.28*t*{f})'", "-c:v", "libx264", "-pix_fmt", "yuv420p", str(TMP / f"w{f}.mp4")], check=True) and (TMP / f"w{f}.mp4").read_bytes()
    def bust(ground):  # one that is all white, invented here: on white it is lost, so the one on black has to be chosen
        import io; from PIL import Image, ImageDraw; i = Image.new("RGB", (320, 320), ground); d = ImageDraw.Draw(i); d.ellipse((60, 60, 260, 400), fill="white", outline=(30, 30, 60), width=3); d.ellipse((130, 140, 145, 160), fill=(200, 40, 40)); b = io.BytesIO(); i.save(b, "PNG"); return b.getvalue()
    m.look = {"still": bust("white"), "darkstill": bust("black"), "idle": white(1), "working": white(3), "darkidle": white(2), "darkworking": white(4)}  # made here: nothing of Meta's is in the tests
    video = (ROOT / "assets/rooms/2-tide-room/loop.mp4").read_bytes(); m.files_ = {"workspace/my%20room.mp4": video, "workspace/bad.mp4": b"not a video" * 9000}; m.pause = .8
    m.more = [("display.set_scene", {"path": "/workspace/bad.mp4"}), ("display.set_scene", {"path": "workspace/none.mp4"}), ("display.set_scene", {"path": "../etc/x.mp4"}), ("display.set_scene", {"path": "workspace/my room.mp4"})]
    async with serve(m.ws, "127.0.0.1", 0, ssl=GOOD, process_request=m.http, compression=None) as s: out, err = await probe("app", TMP / "ca.pem", s.sockets[0].getsockname()[1])
    r = {x["id"]: x for x in m.results}
    check("app: a scene that Muse made is copied whole, checked and shown", value(out, "scene") == "1" and value(out, "chosen") == "muse-scene" and r.get("m3", {}).get("payload", {}).get("bytes") == len(video) and (TMP / "data/rooms/muse-scene/background.mp4").read_bytes() == video)
    check("app: a bad file, a missing one and a path that climbs are refused", all(r.get(k, {}).get("ok") is False for k in ("m0", "m1", "m2")) and not (TMP / "data/rooms/muse-scene/coming.part").exists())
    check("app: the avatar listens, thinks and speaks as the call does", all(value(out, k) == "1" for k in ("open", "calling", "listening", "thinking", "speaking", "again")))
    check("app: the conversation goes on out of the full screen, and the room does not start again", value(out, "still") == "1" and value(out, "same") == "1")
    check("app: the owner's Muse gives its look, and it is the character", value(out, "muse") == "1" and value(out, "shows") == "muse" and value(out, "look") == "%d %d" % (len(m.look["darkidle"]), len(m.look["darkworking"])) and not any(p.endswith("=idle") for p in m.asked))
    check("app: looked at again, what has not changed is not copied again", value(out, "again-look") == "1 4" and len(m.same) >= 5)
    check("app: changing the character does not touch the conversation", value(out, "swap") == "1 1"); check("app: the personality goes to the chat when it is asked, and to the guide", len(m.chats) == 1 and "curious friend" in m.chats[0]["message"] and m.chats[0]["output_modality"] == "text")
    check("app: the look goes with the pairing", value(out, "gone") == "1")
    check("app: it hangs up, and Muse acknowledges it", value(out, "over") == "1" and value(out, "end") == "user 1"); check("app: nothing said nor secret in the log", not any(t in err for t in ("PALABRA", "ACCESS-1", "VMTOKEN")))
    print("   ", value(out, "bars"))
    if bad: print("\n".join(out), err[-3000:], json.dumps(m.results)[:1500])
    if os.environ.get("SHOTS"): import shutil; [shutil.copy(f, os.environ["SHOTS"]) for f in (TMP / "data").glob("*.bmp")]
async def talk(plan, does="", seconds=4):
    m = Caller(plan)
    async with serve(m.ws, "127.0.0.1", 0, ssl=GOOD, process_request=m.http, compression=None) as s:
        out, err = await probe("call", TMP / "ca.pem", s.sockets[0].getsockname()[1], seconds, *([does] if does else []))
    return m, out, err
def value(out, key): return next((l.split(" ", 1)[1] for l in out if l.startswith(key + " ")), "")
async def voices():
    m, out, err = await talk(""); c = m.calls[0] if m.calls else {}; start = (c.get("lines") or [{}])[0]
    check("voice: a connection of its own, to the daemon", m.paths[-1:] == ["/v1/noise?vm_id=vm%201&app_id=hatch-web"] and (0, "POST", "/voice/realtime?call_id=" + start.get("call_id", "")) in m.seen)
    check("voice: the admission is as Meta's client's, for a device with a screen", set(start) == {"type", "call_id", "device_id", "call_media_type", "proactive_greeting_enabled"} and c["lines"][1] == {"type": "hatch.voice.capability.offer", "end_call_stop": 1})
    mic = c.get("mic", []); quiet = [x for x in mic if c["reply"] + .35 < x[0] < c["done"] - .1]; rate = sum(x[1] for x in mic if x[0] < c["reply"]) / max(.01, c["reply"] - mic[0][0]) if mic else 0
    check("voice: 24 kHz in blocks of 40 ms, in real time (%.0f/s)" % rate, all(x[1] == 960 for x in mic) and 21000 < rate < 28500)
    check("voice: half duplex, the microphone rests while Muse sounds", not quiet); check("voice: and comes back after", any(x[0] > c["done"] + .5 for x in mic))
    check("voice: all the reply sounds, with no holes (%s)" % value(out, "heard"), 76000 < int(value(out, "heard")) < 77500 and value(out, "gaps") == "0")
    check("voice: the user hangs up and Muse acknowledges it", value(out, "end") == "user" and value(out, "ack") == "1" and m.ends and m.ends[0][0] == "/voice/end-call" and m.ends[0][1]["thread_id"] == "thread-1" and m.ends[0][1]["call_ended_at"] > m.ends[0][1]["call_started_at"])
    check("voice: the log has neither secrets nor what is said", not any(t in err for t in ("ACCESS-1", "REFRESH-1", "VMTOKEN", "PALABRA")) and "words PALABRA-PRIVADA" in out)
    if bad: print("\n".join(out), err[-1500:], c.get("lines"))
    m, out, _ = await talk("late"); check("voice: a reply that comes late breaks once, and goes on (%s)" % value(out, "gaps"), value(out, "gaps") == "1" and int(value(out, "heard")) > 76000)
    m, out, _ = await talk("cut", seconds=5); check("voice: a call that is cut is made again, in the same thread", value(out, "calls") == "2" and len(m.calls) == 2 and m.calls[1]["lines"][0].get("thread_id") == "thread-1" and m.calls[1]["lines"][0]["call_id"] != m.calls[0]["lines"][0]["call_id"])
    m, out, _ = await talk("stop", "wait"); check("voice: Muse hangs up, after what it was saying", value(out, "end") == "muse" and value(out, "ack") == "1" and int(value(out, "heard")) > 76000)
    m, out, _ = await talk("interrupt", "interrupt"); check("voice: the user cuts Muse off", "flush" in out and {"type": "response.cancel", "response_id": "r1"} in m.calls[0]["lines"] and int(value(out, "heard")) < 96000)
    m, out, _ = await talk("interrupt", "over"); c = m.calls[0]; i = next((k for k, x in enumerate(c["mic"]) if x[0] > c["reply"] + .1 and x[2] > 8000), None); check("voice: who speaks over Muse is heard from the first word", "flush" in out and any(l.get("type") == "response.cancel" for l in c["lines"]) and i is not None and sum(x[2] > 8000 for x in c["mic"][i:i + 10]) >= 9)
    m, out, _ = await talk("flaky", "flaky", 2); check("voice: cut twelve times, it goes on in the same conversation (%s calls)" % value(out, "calls"), len(m.calls) >= 13 and int(value(out, "calls")) >= 13 and value(out, "end") == "user" and len({x["lines"][0].get("thread_id") for x in m.calls[1:]}) == 1)
    m, out, _ = await talk("quiet", "before", 1); check("voice: a new call goes on with the conversation of before", m.calls[0]["lines"][0].get("thread_id") == "thread-9")
    m, out, _ = await talk("gone", "before", 2); check("voice: and begins another if Muse no longer has it", value(out, "calls") == "1" and "thread_id" not in m.calls[-1]["lines"][0])
    m, out, _ = await talk("quiet", "idle"); check("voice: nobody speaks, and it ends", value(out, "end") == "idle" and value(out, "ack") == "1")
    m, out, _ = await talk("quiet", "mute", 1.5); mic = m.calls[0]["mic"]; check("voice: muted, it sends silence and not the microphone", len(mic) > 25 and all(x[2] == 0 for x in mic[2:]))
    m, out, _ = await talk("refused"); check("voice: refused, it does not insist", value(out, "end") == "refused" and len([p for p in m.paths if "noise" in p]) == 1)
    m, out, _ = await talk("", "unpaired"); check("voice: with no pairing there is no call", value(out, "end") == "unpaired" and not m.paths)
async def probe(*args, data=None):
    e = dict(os.environ, MUSENX2_DATA=str(TMP / "data"))
    p = await asyncio.create_subprocess_exec(PROBE, *map(str, args), stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=e)
    out, err = await p.communicate(); return out.decode().splitlines(), err.decode()
async def link(muse, seconds, *extra, context=GOOD):
    async with serve(muse.ws, "127.0.0.1", 0, ssl=context, process_request=muse.http, compression=None) as s:
        return await probe("link", TMP / "ca.pem", s.sockets[0].getsockname()[1], seconds, *extra)
async def tls(context, name="api.muse.ai"):
    async def hold(r, w): w.close()
    s = await asyncio.start_server(hold, "127.0.0.1", 0, ssl=context)
    async with s: return (await probe("tls", TMP / "ca.pem", s.sockets[0].getsockname()[1], 5, name))[0][0]
async def post_server(tokens):
    """A plain HTTP/1.1 mock for the POST calls, which the websockets server does not take."""
    calls = []
    async def handle(r, w):
        head = (await r.readuntil(b"\r\n\r\n")).decode(); line = head.split("\r\n")[0]; n = next((int(h.split(":")[1]) for h in head.split("\r\n") if h.lower().startswith("content-length")), 0)
        body = (await r.readexactly(n)).decode() if n else ""; auth = next((h.split(": ")[1] for h in head.split("\r\n") if h.startswith("Authorization")), "")
        calls.append((line, auth, body)); status, d = tokens(line, auth); b = json.dumps(d).encode()
        w.write(f"HTTP/1.1 {status} x\r\nTransfer-Encoding: chunked\r\n\r\n{len(b):x}\r\n".encode() + b + b"\r\n0\r\n\r\n"); await w.drain(); w.close()
    return await asyncio.start_server(handle, "127.0.0.1", 0, ssl=GOOD), calls
import shutil, threading
sys.path.insert(0, str(ROOT / "tools")); import bridge_link
CODE, FINDS = "ABCDEFGHJKLMNP23", 39721
def pair_phone(port, tokens, result, code=None, pipe=None):
    """The phone of the SDK's tests, over a bridge like tools/ble_bridge.py with no radio."""
    import time
    from phone import Phone
    class Bridge:
        def __init__(self):
            self.s = pipe if pipe else bridge_link.find(code, FINDS, 9) if code else socket.create_connection(("127.0.0.1", port)); self.s.settimeout(.05); self.b = b""; self.notes = []; self.name = None; self.paired = False; result["bridge"] = self; self.put(b"S", b"test|-40|1|2") if code or pipe else self.put(b"H", b"MNX2BRIDGE1")
            while not self.name: self.pump()
        def put(self, t, d): self.s.sendall(t + struct.pack("<H", len(d)) + d)
        def pump(self):
            try: self.b += self.s.recv(4096)
            except TimeoutError: pass
            while len(self.b) >= 3 and len(self.b) >= 3 + struct.unpack_from("<H", self.b, 1)[0]:
                n = struct.unpack_from("<H", self.b, 1)[0]; t, d, self.b = self.b[:1], self.b[3:3 + n], self.b[3 + n:]
                if t == b"A": self.name = d.decode()
                if t == b"P": self.paired = True
                if t == b"N": self.notes.append(d)
        def cmd(self, line):
            w = line.split()
            if w[0] == "connect": self.put(b"C", struct.pack("<H", 247))
            elif w[0] == "mtu": self.put(b"M", struct.pack("<H", int(w[1])))
            elif w[0] == "rx": self.put(b"W", bytes.fromhex(w[1]))
            else: self.pump()
            return []
    try:
        b = Bridge(); result["name"] = b.name; ph = Phone(b); ph.connect()
        def recv():
            end = time.time() + 5
            while time.time() < end:
                m = ph.recv()
                if m is not None: return m
                b.pump()
            raise TimeoutError
        def until(*want):
            while True:
                x = ph.open(recv()); result["states"].append(x.get("status"))
                if x.get("sdk_token"): result["sdk"] = x["sdk_token"]
                if x.get("status") in want: return
        ph.write({"action": "get_device_info"}); result["info"] = recv()
        ph.write(ph.hello()); ready = recv(); result["ready"] = ready; ph.accept_ready(ready)
        ph.write(ph.seal({"action": "pairing_client_finished"})); until("pairing_confirmed")
        ph.write(ph.seal(tokens)); until("auth_ok", "auth_failed")
        for _ in range(12): b.pump()
    except Exception as e: result["error"] = repr(e)
async def main():
    if os.environ.get("ONLY"):  # one group, while something is being made
        await globals()[os.environ["ONLY"]](); print(f"{total} interop checks, {bad} failed"); sys.exit(bad != 0)
    check("TLS: a good certificate is taken", (await tls(GOOD)).startswith("ok TLSv1.2"))
    check("TLS: another name is refused", "refused certificate" in await tls(files("n.pem", cert(["evil.example"], CA))))
    check("TLS: an expired certificate is refused", "refused certificate" in await tls(files("e.pem", cert(HOSTS, CA, (-30, -1)))))
    other = cert(["Other CA"]); check("TLS: an unknown authority is refused", "refused certificate" in await tls(files("o.pem", cert(HOSTS, other))))
    m = Muse(); out, err = await link(m, 2.5); r = {x["id"]: x for x in m.results}
    check("link: opens and registers", "session open" in out and bool(m.registered))
    check("link: link.register is as the SDK's", bool(m.registered) and m.registered["device_family"] == "gadget" and m.registered["node_id"].startswith("gadget-") and set(m.registered["commands_v2"]) == {"rooms.show", "device.guide"} and m.registered["commands_v2"]["rooms.show"]["required"]["room"]["type"] == "string")
    check("link: the control stream goes to the gadget service", (6, "POST", "/api/gadget/control") in m.seen)
    check("link: a command in pieces runs", r.get("a", {}).get("ok") and r["a"]["payload"]["room"] == "x" * 3000)
    check("link: unknown command and missing parameter are errors", r.get("b", {}).get("ok") is False and r.get("c", {}).get("error") == "room is required")
    check("link: device.guide", r.get("d", {}).get("payload") == {"format": "markdown", "guide": "# MuseNX2"})
    check("link: Muse's name", "name Jolly" in out)
    check("log: no secrets", not any(t in err for t in ("ACCESS-1", "REFRESH-1", "VMTOKEN")))
    if bad: print("\n".join(out), err[-1500:])
    m = Muse(); m.drop_after = True; out, _ = await link(m, 7); check("link: comes back after a drop", out.count("session open") == 2 and "session waiting" in out)
    m = Muse(); m.refuse_upgrade = [502]; out, _ = await link(m, 5); check("link: a VM that sleeps is tried again", "session open" in out)
    m = Muse(); m.unpair = True; out, _ = await link(m, 2); check("link: link.unpaired deletes the pairing", "paired 0" in out)
    s, calls = await post_server(lambda line, auth: (200, {"payload": {"access_token": "ACCESS-2", "refresh_token": "R2"}}) if "refresh" in line else (200, {"vm_list": []}))
    async with s: out, _ = await probe("link", TMP / "ca.pem", s.sockets[0].getsockname()[1], 1.5, "old")
    check("token: refreshed as the SDK does", calls and calls[0][0].startswith("POST /device_token/refresh") and calls[0][1] == "Bearer hatch_refresh:REFRESH-1" and json.loads(calls[0][2])["device_id"].startswith("gadget-"))
    check("token: the new pair is kept", "access ACCESS-2" in out)
    for accepted in (True, False):
        s, calls = await post_server(lambda line, auth: (200, {"vm_list": [{"vm_id": "v", "vm_url": "wss://x", "vm_auth_token": "t"}]}) if accepted else (401, {}))
        async with s:
            p = await asyncio.create_subprocess_exec(PROBE, "pair", str(TMP / "ca.pem"), str(s.sockets[0].getsockname()[1]), "9", stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=dict(os.environ, MUSENX2_DATA=str(TMP / "data")))
            port = int((await p.stdout.readline()).split()[1]); result = {"states": []}
            give = {"action": "provision_v2", "access_token": "ACCESS-NEW", "refresh_token": "hatch_refresh:R", "token_type": "device", "ssid": "home", "password": "secret-wifi", "api_url": "https://hatch-api.meta.ai", "api_url_v2": "https://api.muse.ai", "noise_host": "hatch.metaaivm.com", "preferred_vm_id": "v"}
            await asyncio.to_thread(pair_phone, port, give, result)
            o, e = await p.communicate(); o, e = o.decode().splitlines(), e.decode()
        states = result["states"]
        if accepted:
            check("pairing: the name that the app looks for", str(result.get("name")).startswith("MuseGadget-NX2-"))
            check("pairing: device_info and pairing_ready", result.get("info", {}).get("pairing_protocol") == 5 and "device_pub" in result.get("ready", {}))
            check("pairing: the user accepts and the SDK token goes, encrypted", "pairing_confirmed" in states and str(result.get("sdk")).startswith("mgst_"))
            check("pairing: tokens checked and kept", "auth_ok" in states and "access ACCESS-NEW" in o and "vm v" in o and "state paired" in o)
            check("pairing: no secrets in the log", not any(x in e for x in ("ACCESS-NEW", "mgst_", "secret-wifi")))
        else: check("pairing: tokens that Muse refuses are not kept", "auth_failed" in states and "access " in o and "state paired" not in o)
        if bad: print(result.get("error"), states, "\n".join(o), e[-1200:])
    for ours in (CODE, "ZZZZZZZZZZZZZZZZ"):  # what the bridge has; the console has CODE
        s, calls = await post_server(lambda line, auth: (200, {"vm_list": [{"vm_id": "v", "vm_url": "wss://x", "vm_auth_token": "t"}]}))
        async with s:
            p = await asyncio.create_subprocess_exec(PROBE, "pair", str(TMP / "ca.pem"), str(s.sockets[0].getsockname()[1]), "7", CODE, str(FINDS), stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=dict(os.environ, MUSENX2_DATA=str(TMP / "data")))
            port = int((await p.stdout.readline()).split()[1]); result = {"states": []}
            if ours == CODE: await asyncio.to_thread(pair_phone, port, give, result, ours)
            else:
                def intruder():
                    try: bridge_link.find(ours, FINDS, 2); found = True
                    except TimeoutError: found = False
                    kinds = []
                    for hello in (b"MNX2BRIDGE1", b"MNX2BRIDGE2" + bytes(48)):
                        with socket.create_connection(("127.0.0.1", port)) as c:
                            c.settimeout(2); bridge_link.send(c, b"H", hello)
                            try: kinds.append(c.recv(99))
                            except OSError: kinds.append(b"")
                    return found, kinds
                found, kinds = await asyncio.to_thread(intruder)
            o, e = await p.communicate(); o, e = o.decode().splitlines(), e.decode()
        if ours == CODE:
            check("bridge code: found without an address, and it pairs", "state paired" in o and "access ACCESS-NEW" in o)
            check("bridge code: what the bridge says of itself arrives", "bridge test|-40|1|2" in o)
            check("bridge code: it is not in the log", CODE not in e)
        else:
            check("bridge code: a bridge with another code does not see the console", not found)
            check("bridge code: without it nobody gets the name", kinds == [b"", b""] and "refused 2" in o and "state paired" not in o)
        if bad: print(result.get("error"), "\n".join(o), e[-1200:])
    # The console's own radio, over a made-up GATT stack; and the bridges of Android and macOS, with their real link.
    async def paired(kind):
        s, _ = await post_server(lambda line, auth: (200, {"vm_list": [{"vm_id": "v", "vm_url": "wss://x", "vm_auth_token": "t"}]}))
        fake = kind[7:] if kind.startswith("native-") else ""; result = {"states": []}
        async with s:
            p = await asyncio.create_subprocess_exec(PROBE, "pair", str(TMP / "ca.pem"), str(s.sockets[0].getsockname()[1]), "22" if fake else "9", CODE, str(FINDS), *([fake] if fake else []), stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=dict(os.environ, MUSENX2_DATA=str(TMP / "data")))
            port = 0
            while not port:
                w = (await p.stdout.readline()).split()
                if w and w[0] == b"port": port = int(w[1])
            if fake == "good": await asyncio.to_thread(pair_phone, port, give, result)
            elif fake: await asyncio.to_thread(pair_phone, port, give, result, CODE)
            else:
                ours, theirs = socket.socketpair()
                if kind == "android":
                    java = subprocess.Popen(["java", "-cp", str(ROOT / "build/link-probe-java"), "com.amariscalc.musenx2.bridge.LinkProbe", CODE, str(FINDS)], stdin=theirs, stdout=theirs, stderr=subprocess.DEVNULL); theirs.close()
                    await asyncio.to_thread(pair_phone, port, give, result, None, ours); java.kill(); java.wait()
                else:
                    import mac_bridge
                    class Pipe:  # where bless would be
                        def __init__(self, written, gone):
                            self.written = written; theirs.setblocking(True); threading.Thread(target=self.read, daemon=True).start()
                        def read(self):
                            try:
                                while True:
                                    k, d = bridge_link.receive(theirs)
                                    if k == b"W": self.written(d)
                            except (OSError, EOFError): pass
                        async def open(self, name): bridge_link.send(theirs, b"A", name.encode())
                        async def notify(self, d): bridge_link.send(theirs, b"N", d)
                        async def watch(self): await asyncio.sleep(60)
                        async def close(self): theirs.close()
                    task = asyncio.create_task(mac_bridge.bridge(await asyncio.to_thread(bridge_link.find, CODE, FINDS, 6), Pipe)); await asyncio.to_thread(pair_phone, port, give, result, None, ours)
                    result["forgets"] = await task
            o, e = await p.communicate(); o = o.decode().splitlines(); done = "state paired" in o and "access ACCESS-NEW" in o
            if not done: print(kind, result.get("error"), "\n".join(o), e.decode()[-900:])
            return done, o, result
    done, o, r = await paired("native-good"); check("console radio (made-up stack): it pairs with no bridge", done and "native yes" in o)
    check("console radio (made-up stack): all is undone after", any(x.startswith("undone") and "silent" in x and "server3" in x and "closed" in x for x in o))
    for how, why in (("broken", "no server takes"), ("half", "TX has no answer"), ("closed", "open 0x")):
        done, o, r = await paired("native-" + how); check(f"console radio ({how} stack): it says why and a bridge pairs", done and any(x.startswith("native no: ") and why in x for x in o) and r["bridge"].paired)
    if shutil.which("java") and shutil.which("javac"):
        subprocess.run(["javac", "-nowarn", "-d", str(ROOT / "build/link-probe-java"), str(ROOT / "android/bridge/src/com/amariscalc/musenx2/bridge/Link.java"), str(ROOT / "tests/android/com/amariscalc/musenx2/bridge/LinkProbe.java")], check=True, stderr=subprocess.DEVNULL)
        done, o, r = await paired("android"); check("Android bridge's own link: it finds the console and pairs", done and r["bridge"].name.startswith("MuseGadget")); check("Android bridge: it is told that it is over", r["bridge"].paired)
    else: print("no Java here: the Android bridge's link is not checked")
    done, o, r = await paired("mac"); check("macOS bridge's own link: it finds the console and pairs", done and r.get("forgets") is True)
    await voices()
    m = Muse()
    async with serve(m.ws, "127.0.0.1", 0, ssl=GOOD, process_request=m.http, compression=None) as s: out, err = await probe("weather", TMP / "ca.pem", s.sockets[0].getsockname()[1], 6)
    check("weather: a town is found, and its sky comes", value(out, "place") == "1 Madrid, ES" and value(out, "sky") == "snow real 8.5" and value(out, "none") == "0"); asked = [p for p in m.seen if isinstance(p, str) and "forecast" in p]
    check("weather: what goes out is a position to ten kilometres and nothing else", asked == ["/v1/forecast?latitude=40.4&longitude=-3.7&current=temperature_2m,weather_code"] and "Madrid" not in err)
    await way_out()
    await writing(); await sleepers()
    await leaving()
    await application()
    print(f"{total} interop checks, {bad} failed"); sys.exit(bad != 0)
def ph_has(ph): return False
def feed(ph, bridge):
    """Every encrypted status that has come, opened with phone.py's keys."""
    out = []; lines, bridge.out = bridge.out, []
    for l in lines:
        if l.startswith("N "):
            m = ph.rx.feed(bytes.fromhex(l[2:])) if hasattr(ph, "rx") else None
            for x in ([m] if isinstance(m, (dict, bytes)) else m or []):
                x = json.loads(x) if isinstance(x, bytes) else x
                out.append(ph.open(x) if x.get("type") == "pairing_encrypted" or "ciphertext" in x else x)
    return out
asyncio.run(main())
