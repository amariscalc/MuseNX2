# Bluetooth LE on the console: what libounce allows

Checked in libounce 20261127 (`nx/include/switch/services`), by reading it. What a console answers is in the diagnostics.

| Capability | Where | State |
| --- | --- | --- |
| Central: scan, connect, read, write, get notifications | `btmu.h`, `bt.h`, `btdev.h` | Declared for applications. The full test opens the service and scans for 3 s |
| Peripheral: register a GATT server, advertising data | `btdrv.h` | Declared, a system service |
| Peripheral: add a service, characteristics, descriptors | `btdrv.h` | Documented as *"Broken behaviour due to internal bugs"* |
| Peripheral: send a notification | none | **There is no call for it** |

Muse Link setup needs the gadget to be the **peripheral** and to answer with **notifications**. So a console cannot pair by
itself with what libounce documents, and MuseNX2 does not try: a mistake in `btdrv` can also cut the controllers, which use
the same radio.

## The bridge

`tools/ble_bridge.py` lends its radio, once, for pairing. It runs on a Linux with Bluetooth LE and BlueZ (a Raspberry Pi
with Bluetooth, for one), announces the console's name and passes the bytes of the two characteristics over the local
network, port 39520. It uses Meta's own `musegadget.ble_server`.

- The pairing (P-256, HKDF, AES-256-GCM) runs whole in the console, with Meta's `mg_link_setup`. The SDK token and Muse's
  tokens pass through the bridge encrypted, and this bridge neither reads nor keeps them.
- As the SDK says of community devices, pairing cannot stop an active man in the middle, and a bridge changed on purpose
  would be one. Use your own, in a network you trust.
- Nothing is accepted without pressing A on the console, and the port is only open while the Muse screen is pairing.
- After pairing, MuseNX2 uses Wi-Fi only, and the bridge can go.

Steps, on the Linux machine, with the repository there:

```bash
sudo apt install -y python3-dbus python3-gi bluez git
bash tools/fetch.sh sdk
sudo python3 tools/ble_bridge.py CONSOLE_IP
```
