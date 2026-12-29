#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""MuseNX2's link and pairing against Meta's own code: python3 tests/interop.py build/host/link-probe
The other end of the Noise session is musegadget.noise from muse-gadget-sdk (MUSE_SDK, its checkout), and the phone is
xplat/mg_link_setup/tests/phone.py. The servers are local MOCKS of api.muse.ai and hatch.metaaivm.com with certificates of
a throwaway authority: nothing here talks to Muse. Needs websockets and cryptography."""
import asyncio, datetime, json, os, pathlib, socket, ssl, struct, subprocess, sys, tempfile, threading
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
HOSTS = ["api.muse.ai", "hatch.metaaivm.com"]; GOOD = files("good.pem", cert(HOSTS, CA))
class Muse:
    """The mock: HTTP and WebSocket on one port."""
    def __init__(self): self.seen, self.refuse_upgrade, self.results, self.registered, self.drop_after = [], [], [], None, False
    async def http(self, conn, req):
        self.seen.append(req.path); auth = req.headers.get("Authorization", "")
        def answer(status, body): d = json.dumps(body).encode(); return Response(status, "x", Headers({"Content-Length": str(len(d)), "Connection": "close"}), d)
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
                if f.value.path == "/api/gadget/control": stream = f.stream_id; await out(env.ServiceFrame.response(stream, env.ApplicationResponse(200)))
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
                        await ws.ping()
                    elif m.get("method") == "link.result":
                        self.results.append(m)
                        if len(self.results) == 4 and self.drop_after: self.drop_after = False; await ws.close(); return
                        if len(self.results) == 4 and self.unpair: await out(env.ServiceFrame.body_chunk(stream, env.BodyChunk(msg({"event": "link.unpaired"}))))
    unpair = False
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
def pair_phone(port, tokens, result):
    """The phone of the SDK's tests, over a bridge like tools/ble_bridge.py with no radio."""
    import time
    from phone import Phone
    class Bridge:
        def __init__(self):
            self.s = socket.create_connection(("127.0.0.1", port)); self.s.settimeout(.05); self.b = b""; self.notes = []; self.name = None; self.put(b"H", b"MNX2BRIDGE1")
            while not self.name: self.pump()
        def put(self, t, d): self.s.sendall(t + struct.pack("<H", len(d)) + d)
        def pump(self):
            try: self.b += self.s.recv(4096)
            except TimeoutError: pass
            while len(self.b) >= 3 and len(self.b) >= 3 + struct.unpack_from("<H", self.b, 1)[0]:
                n = struct.unpack_from("<H", self.b, 1)[0]; t, d, self.b = self.b[:1], self.b[3:3 + n], self.b[3 + n:]
                if t == b"A": self.name = d.decode()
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
    except Exception as e: result["error"] = repr(e)
async def main():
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
