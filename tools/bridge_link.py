# MuseNX2 — SPDX-License-Identifier: MIT
"""How a bridge finds the console and the two prove that they share a code: source/muse/setup_radio.h says the messages."""
import hashlib, hmac, os, secrets, socket, struct, time
PORT, FIND, LETTERS = 39520, 39521, "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
def new_code(): return "".join(secrets.choice(LETTERS) for _ in range(16))
def show(code): return "-".join(code[i:i + 4] for i in range(0, 16, 4))
def clean(text):
    c = "".join(x for x in text.upper() if x not in "- ")
    if len(c) != 16 or any(x not in LETTERS for x in c): raise ValueError("a code has 16 letters and digits")
    return c
def proof(code, who, a, b): return hmac.new(hashlib.sha256(b"MuseNX2 bridge v2|" + code.encode()).digest(), who + a + b, hashlib.sha256).digest()
def send(s, kind, data=b""): s.sendall(kind + struct.pack("<H", len(data)) + data)
def exactly(s, n):
    b = b""
    while len(b) < n:
        d = s.recv(n - len(b))
        if not d: raise EOFError
        b += d
    return b
def receive(s): kind, n = struct.unpack("<cH", exactly(s, 3)); return kind, exactly(s, n)
def find(code, port=FIND, seconds=None, waiting=lambda: None):
    """Waits for a console that has the code and is pairing. Gives a socket to it, proved both ways."""
    end = None if seconds is None else time.monotonic() + seconds
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as u:
        u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); u.bind(("", port)); u.settimeout(1)
        while end is None or time.monotonic() < end:
            try: m, (host, _) = u.recvfrom(256)
            except TimeoutError: waiting(); continue
            if len(m) != 59 or m[:9] != b"MNX2FIND2" or not hmac.compare_digest(m[27:], proof(code, b"find", m[9:25], m[25:27])): continue
            nc, nb = m[9:25], os.urandom(16)
            try:
                s = socket.create_connection((host, struct.unpack("<H", m[25:27])[0]), 5)
                send(s, b"H", b"MNX2BRIDGE2" + nb + proof(code, b"bridge", nc, nb)); kind, got = receive(s)
                if kind == b"K" and hmac.compare_digest(got, proof(code, b"console", nb, nc)): return s
                s.close()
            except (OSError, EOFError): pass
    raise TimeoutError("no console with this code is pairing")
