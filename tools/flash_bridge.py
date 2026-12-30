#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Puts the bridge in an ESP32-S3 and then shows its code and the Wi-Fi of its setup page.

  Linux:    ./flash-bridge.sh            Windows:  flash-bridge.bat

  flash_bridge.py [--port PORT] [--erase] [--no-monitor] [folder]

The folder has bootloader.bin, partition-table.bin and musenx2_bridge.bin; by default, the one of this file. It is the
same for boards of 4, 8 and 16 MB. The board keeps its code and its Wi-Fi unless --erase is given."""
import argparse, pathlib, subprocess, sys, time
PARTS = (("0x0", "bootloader.bin"), ("0x8000", "partition-table.bin"), ("0x10000", "musenx2_bridge.bin"))
def ports():
    from serial.tools import list_ports
    return [p for p in list_ports.comports() if p.vid is not None]
def main():
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0]); a.add_argument("folder", nargs="?", default=str(pathlib.Path(__file__).resolve().parent))
    a.add_argument("--port"); a.add_argument("--erase", action="store_true", help="forget everything the board had"); a.add_argument("--no-monitor", action="store_true"); a.add_argument("--dry-run", action="store_true", help="say what it would do")
    o = a.parse_args(); folder = pathlib.Path(o.folder); missing = [n for _, n in PARTS if not (folder / n).is_file()]
    if missing: sys.exit(f"Falta / missing in {folder}: {', '.join(missing)}")
    port = o.port
    if not port and not o.dry_run:
        found = ports(); own = [p for p in found if p.vid == 0x303A]  # Espressif's own USB
        pick = own if len(own) == 1 else found
        if len(pick) != 1:
            for p in found: print(f"  {p.device}  {p.description}")
            sys.exit("Conecta la placa por su USB nativo, o di cuál con --port. / Plug the board by its native USB, or name it with --port.\nSi no aparece: mantén BOOT, pulsa RESET y suelta. / If it is not there: hold BOOT, press RESET, let go.")
        port = pick[0].device
    tool = [sys.executable, "-m", "esptool", "--chip", "esp32s3", *(["--port", port] if port else [])]
    steps = ([tool + ["erase_flash"]] if o.erase else []) + [tool + ["--baud", "460800", "write_flash", "--flash_size", "detect", *(x for at, n in PARTS for x in (at, str(folder / n)))]]
    for s in steps:
        print(">", " ".join(s[2:]), flush=True)
        if not o.dry_run and subprocess.call(s): sys.exit("No se ha podido escribir. / It could not be written.")
    if o.dry_run or o.no_monitor: return
    import serial
    print("\nLo que dice la placa (Ctrl+C para salir). / What the board says (Ctrl+C to leave).", flush=True); sent = False
    end = time.time() + 20; s = None
    while True:
        try:
            if s is None: s = serial.Serial(port, 115200, timeout=.3)
            d = s.read(512)
            if b"Press Enter" in d and not sent: s.write(b"\n"); sent = True  # a board that was already set up: its code, please
            sys.stdout.write(d.decode("utf-8", "replace")); sys.stdout.flush()
        except serial.SerialException:  # it goes away for a moment when it restarts
            s = None; time.sleep(.5)
            if time.time() > end: sys.exit("La placa ya no está en ese puerto. / The board is no longer in that port.")
        except KeyboardInterrupt: return
if __name__ == "__main__": main()
