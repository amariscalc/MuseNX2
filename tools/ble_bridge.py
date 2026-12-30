#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""The Bluetooth radio that MuseNX2 lacks, for pairing it with the Muse app.

  sudo python3 tools/ble_bridge.py                     (Linux with BlueZ: a Raspberry Pi, for one)

The first time it makes a code and shows it: type it once in MuseNX2, Muse > Bridge code. From then on they find each
other by themselves. With the console's address (ble_bridge.py CONSOLE_IP) it goes straight there and uses no code.

It announces Muse's setup service with the console's name and passes the bytes of its two characteristics over the local
network. The pairing itself runs in the console, and the tokens travel encrypted between it and the phone: this
program neither reads nor keeps them. Use it in a network you trust. It is needed once, not to use MuseNX2 afterwards.

The Bluetooth part is Meta's: musegadget.ble_server from https://github.com/meta/muse-gadget-sdk (Apache-2.0), whose
checkout goes in MUSE_SDK or beside this repository. It needs python3-dbus and python3-gi."""
import argparse, logging, os, pathlib, queue, socket, struct, sys, threading
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bridge_link
PORT, HELLO = 39520, b"MNX2BRIDGE1"
def own_code(given):
    """The code of this machine: kept for its owner only."""
    f = pathlib.Path(os.environ.get("XDG_CONFIG_HOME") or pathlib.Path.home() / ".config") / "musenx2-bridge"
    if given: code = bridge_link.clean(given)
    elif f.is_file(): return bridge_link.clean(f.read_text())
    else: code = bridge_link.new_code()
    f.parent.mkdir(parents=True, exist_ok=True); fd = os.open(f, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as w: w.write(code + "\n")
    return code

def main():
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    a.add_argument("console", nargs="?"); a.add_argument("--code", help="the bridge's code, if you have one already"); a.add_argument("--port", type=int, default=PORT); a.add_argument("--verbose", action="store_true")
    o = a.parse_args(); here = pathlib.Path(__file__).resolve().parent.parent
    logging.basicConfig(level=logging.INFO if o.verbose else logging.WARNING)
    for p in (os.environ.get("MUSE_SDK"), here / ".deps/muse-gadget-sdk", here.parent / "muse-gadget-sdk"):
        if p and (pathlib.Path(p) / "linux/src/musegadget").is_dir(): sys.path.insert(0, str(pathlib.Path(p) / "linux/src")); break
    else: sys.exit("Falta muse-gadget-sdk: git clone --depth 1 https://github.com/meta/muse-gadget-sdk .deps/muse-gadget-sdk")
    try: from musegadget.ble_server import BleServer
    except ImportError as e: sys.exit(f"Falta una dependencia ({e}): sudo apt install python3-dbus python3-gi bluez")
    try:
        if o.console: s = socket.create_connection((o.console, o.port), 10)
        else:
            code = own_code(o.code); print(f"Código del puente: {bridge_link.show(code)}\nEscríbelo una vez en MuseNX2 (Muse > Código del puente) y pulsa Emparejar. Buscando la consola…"); s = bridge_link.find(code)
    except OSError as e: sys.exit(f"No se llega a {o.console}:{o.port} ({e}). Abre en MuseNX2: Muse > Emparejar")
    s.settimeout(None); lock = threading.Lock()
    def put(kind, data=b""):
        with lock: s.sendall(kind + struct.pack("<H", len(data)) + data)
    def exactly(n):
        b = b""
        while len(b) < n:
            d = s.recv(n - len(b))
            if not d: raise EOFError
            b += d
        return b
    def message(): kind, n = struct.unpack("<cH", exactly(3)); return kind, exactly(n)
    if o.console: put(b"H", HELLO)
    kind, name = message()
    if kind != b"A": sys.exit("La consola no ha respondido como se esperaba")
    here = {"phone": False}
    def written(data):
        if not here["phone"]: here["phone"] = True; put(b"C", struct.pack("<H", ble.mtu())); print("Teléfono conectado")
        else: put(b"M", struct.pack("<H", ble.mtu()))
        put(b"W", data)
    def gone():
        if here["phone"]: here["phone"] = False; put(b"D"); print("Teléfono desconectado")
    ble = BleServer(name.decode(), written, gone); ble.open(); out = queue.Queue()
    def send():
        while True: ble.send_packets([out.get()])
    def listen():
        try:
            while True:
                kind, data = message()
                if kind == b"N": out.put(data)
                if kind == b"X": ble.disconnect(.3)
        except (EOFError, OSError): print("La consola ha cerrado el emparejamiento"); ble.stop()
    for f in (send, listen): threading.Thread(target=f, daemon=True).start()
    print(f"Anunciando «{name.decode()}». En la app Muse: Settings > Devices (activa antes Allow community devices).")
    ble.run()
if __name__ == "__main__": main()
