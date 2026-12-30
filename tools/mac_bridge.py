#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Lends a Mac's Bluetooth to the console, once, to pair it with Muse. The Mac and the console, in the same Wi-Fi.

  python3 -m venv ~/musenx2 && ~/musenx2/bin/pip install bless==0.3.0
  ~/musenx2/bin/python tools/mac_bridge.py

It shows a code: type it once in MuseNX2, Muse > Bridge code, and choose Pair. macOS asks for Bluetooth for the terminal.
Windows cannot do this: it only announces the computer's own name, and the Muse app looks for MuseGadget."""
import argparse, asyncio, struct, sys, pathlib, threading
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bridge_link
from ble_bridge import own_code
SERVICE, RX, TX = "7fdd3d1c-38ea-46cf-8b46-314ecf5f240c", "4d593029-28a2-4a6e-a1f0-3c2d5e8f9b01", "d75dc4ca-7b2b-4e9c-8f0a-1d2e3f4a5b6c"
MTU = 185  # what an iPhone and a Mac agree on; macOS does not say it to a program that announces
class Mac:
    def __init__(self, written, gone): self.written, self.gone, self.server, self.here = written, gone, None, False
    async def open(self, name):
        from bless import BlessServer, GATTAttributePermissions as May, GATTCharacteristicProperties as Is
        self.server = BlessServer(name=name); self.server.read_request_func = lambda c, **_: bytearray()
        self.server.write_request_func = lambda c, value, **_: self.written(bytes(value)) if str(c.uuid).lower() == RX else None
        await self.server.add_new_service(SERVICE)
        await self.server.add_new_characteristic(SERVICE, RX, Is.write | Is.write_without_response, None, May.writeable)
        await self.server.add_new_characteristic(SERVICE, TX, Is.read | Is.notify, None, May.readable)
        await self.server.start(); print(f"Anunciando {name}. En la app Muse: Ajustes > Dispositivos. / Announcing it.")
    async def notify(self, data):
        self.server.get_characteristic(TX).value = bytearray(data)
        for _ in range(100):  # macOS has a short queue
            if self.server.update_value(SERVICE, TX) is not False: return
            await asyncio.sleep(.02)
    async def watch(self):
        while True:
            await asyncio.sleep(.3)
            if not self.server: continue
            now = await self.server.is_connected()
            if self.here and not now: self.gone()
            self.here = now
    async def close(self):
        if self.server: await self.server.stop()
async def bridge(s, radio_kind=Mac):
    """Between the console, whose link is already proved, and a radio. True: it was paired."""
    loop, inbox, lock, phone, paired = asyncio.get_running_loop(), asyncio.Queue(), threading.Lock(), [False], False
    def put(kind, data=b""):
        with lock: bridge_link.send(s, kind, data)
    def written(data):
        if not phone[0]: phone[0] = True; put(b"C", struct.pack("<H", MTU))
        put(b"W", data)
    def gone():
        if phone[0]: phone[0] = False; put(b"D")
    def listen():
        try:
            while True: loop.call_soon_threadsafe(inbox.put_nowait, bridge_link.receive(s))
        except (OSError, EOFError): loop.call_soon_threadsafe(inbox.put_nowait, (b"", b""))
    s.settimeout(None); radio = radio_kind(written, gone); put(b"S", b"mac|0|0|0|brief")
    threading.Thread(target=listen, daemon=True).start(); watch = asyncio.create_task(radio.watch())
    try:
        while True:
            kind, data = await inbox.get()
            if kind == b"A": await radio.open(data.decode())
            elif kind == b"N": await radio.notify(data)
            elif kind == b"P": paired = True; print("Emparejada. / Paired.")
            elif kind == b"": return paired
    finally: watch.cancel(); await radio.close(); s.close()
def main():
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0]); a.add_argument("--code"); o = a.parse_args()
    if sys.platform != "darwin": sys.exit("Este es para macOS. En Linux: tools/ble_bridge.py. / This one is for macOS.")
    code = own_code(o.code); print(f"Código del puente / Bridge code: {bridge_link.show(code)}\nBuscando la consola… / Looking for the console…")
    asyncio.run(bridge(bridge_link.find(code)))
if __name__ == "__main__": main()
