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
| ESP32-S3 | **Yes** | `firmware/esp32s3-bridge`, below. Compiled; not yet tried on a board |
| ESP32-S2 | **No** | The chip has Wi-Fi and no Bluetooth at all |
| Android phone | It could | `BluetoothGattServer` has all that is needed. It must be another phone than the one with the Muse app. Not written |

## Finding each other, with no addresses

Each bridge has a **code** of its own: 16 letters and digits, 80 random bits. Type it once in the console (Muse › *Bridge code*). From then on:

1. While it pairs, the console asks in the local network (UDP 39521) for whoever has the code. The question carries a random number and an HMAC-SHA-256 made with the code.
2. Only a bridge with that code can tell that the question is good. It connects to the console (TCP 39520) and proves the code over both random numbers.
3. The console proves it back. Only then does the bridge get the name to announce.

The code never goes through the network, and a proof cannot be used twice. A bridge without it is turned away and the Muse screen says so. This says **who** is there; what goes through is already encrypted between the phone and the console. The code is kept in the vault. A network that separates its devices ("guest" or "client isolation") does not let them see each other.

### ESP32-S3

Any board with an ESP32-S3 and 4 MB of flash or more; the 16 MB ones are the same. With the release's `bridge-esp32s3` folder and the board plugged by its **native USB** port:

```bash
./flash-bridge.sh        # Linux        (Windows: flash-bridge.bat)
```

It installs esptool in an environment of its own, writes the board and shows what it says: its **code**, and the name and password of its setup Wi-Fi.

1. Join that Wi-Fi (`MuseNX2-Bridge-XXXX`) with a phone and open `http://192.168.4.1`. Choose the console's network, of 2.4 GHz. If the password is wrong it says so, and you try again. Typing them over USB works too.
2. Type the code in the console and press **Pair**. The Muse screen shows the bridge's version, its signal and its memory.

| BOOT button, once it is running | |
| --- | --- |
| Held 2 seconds, and let go | The setup page again |
| Held 8 seconds | Factory reset: the Wi-Fi and the code are deleted, and a new code is made |

- The setup page is served only in the board's own network, closed with a WPA2 password that is random each time and that only the USB port says. It stops once the Wi-Fi works.
- The Wi-Fi password and the code are kept in the board **unencrypted**: whoever has the board in hand can read them. `firmware/esp32s3-bridge/sdkconfig.secure` builds a variant that encrypts them with a key burnt in an eFuse. **That cannot be undone**, which is why it is not the usual one.
- Bluetooth is not used for the setup: the board's only radio service is the one that Muse looks for.
- To build it: ESP-IDF 5.5, `cd firmware/esp32s3-bridge && idf.py -p PORT flash monitor`.

State: compiled with ESP-IDF 5.5.1 in both variants. **Not yet tried on a board.** The same messages are tested between the console's code and `tools/bridge_link.py`.

## The Linux bridge

`tools/ble_bridge.py` lends its radio, once, for pairing. It runs on a Linux with Bluetooth LE and BlueZ (a Raspberry Pi
with Bluetooth, for one), announces the console's name and passes the bytes of the two characteristics over the local
network. It uses Meta's own `musegadget.ble_server`.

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
sudo python3 tools/ble_bridge.py      # it shows its code: type it once in the console
```

With the console's address after it, it goes straight there and uses no code; the console must then have none saved.
