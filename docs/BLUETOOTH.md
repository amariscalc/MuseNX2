# Bluetooth LE on the console: what libounce allows

Checked in libounce 20261127 (`nx/include/switch/services`), by reading it. What a console answers is in the diagnostics.

| Capability | Where | State |
| --- | --- | --- |
| Central: scan, connect, read, write, get notifications | `btmu.h`, `bt.h`, `btdev.h` | Declared for applications. The full test opens the service and scans for 3 s |
| Peripheral: register a GATT server, advertising data | `btdrv.h` | Declared, a system service |
| Peripheral: add a service, characteristics, descriptors | `btdrv.h` | Documented as *"Broken behaviour due to internal bugs"* |
| Peripheral: send a notification | none | **There is no call for it** |

Muse Link setup needs the gadget to be the **peripheral** and to answer with **notifications**. So a console cannot pair by
itself with what libounce documents. `RegisterGattServer` does not even give back the server's number, and only 16-bit UUIDs
can be announced: Muse's has 128.

Where that leaves each part:

| Part | State |
| --- | --- |
| Pairing with the console's own radio | **Confirmed limit** of libounce 20261127, by its own documentation |
| Scanning from the console | Compiled, waits for a console (full test) |
| Announcing from the console | Compiled, waits for a console (Diagnostics, ›). Optional: it announces "MNX2" for 12 s and undoes it. It uses the controllers' radio, and asks twice |
| Pairing through a bridge | Implemented and checked on a computer with Meta's code; waits for a real phone |
| Everything after pairing | Wi-Fi only: the console needs nobody |

The application does not know which radio it has: `source/muse/setup_radio.h` is the interface, and
`makeNativeRadio` the only place to fill if libounce gets a GATT server that notifies.

## What can be the bridge

| Machine | Can it? | |
| --- | --- | --- |
| Raspberry Pi Zero 2 W, or any Linux with Bluetooth LE | **Yes** | `tools/ble_bridge.py`, below |
| ESP32-S3 | **Yes** | `firmware/esp32s3-bridge`. Compiled with ESP-IDF 5.5.1; not yet tried on a board |
| ESP32-S2 | **No** | The chip has Wi-Fi and no Bluetooth at all |
| Android phone | It could | `BluetoothGattServer` has all that is needed. It must be another phone than the one with the Muse app. Not written |

### ESP32-S3

With the binary of a release (`MuseNX2-bridge-esp32s3.bin`), on the board's own USB port (USB-Serial-JTAG):

```bash
pip install esptool pyserial
python3 -m esptool --chip esp32s3 -p PORT write_flash 0x0 MuseNX2-bridge-esp32s3.bin
python3 -m serial.tools.miniterm PORT 115200
```

It asks for the 2.4 GHz Wi-Fi and for the console's address, and keeps them in the board, unencrypted. Enter, as it starts, changes them.
`python3 -m esptool -p PORT erase_flash` removes them. To build it: `cd firmware/esp32s3-bridge && idf.py -p PORT flash monitor`.

## The Linux bridge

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
