# Pairing: who can lend the Bluetooth

Muse Link setup is the only way that Meta's SDK documents to pair a gadget (read again on 2026-12-30, up to commit `78ae4c3`): a Bluetooth LE **peripheral** that announces itself as `MuseGadget…`, takes writes in one characteristic and answers with **notifications** in another. There is no pairing by QR, by Wi-Fi, by USB or by a code typed in the app. It is needed **once**: after it, everything goes over Wi-Fi.

| Who announces | Needs | State |
| --- | --- | --- |
| **The console itself** | Nothing | Written, **experimental**: tried first when you press *Pair*. Tested against a made-up stack; only a console can say whether it works |
| **Another Android phone or tablet** | `MuseNX2-Bridge-0.7.0.apk`, Android 8 or later | Compiled and signed. Its link is tested against the console's code; its Bluetooth, on no phone |
| **A Mac** | `tools/mac_bridge.py` | Its link is tested; its Bluetooth, on no Mac |
| A Linux with Bluetooth LE (a Raspberry Pi Zero 2 W, for one) | `tools/ble_bridge.py` | Its link is tested; not tried with a real phone |
| An ESP32-S3 | `firmware/esp32s3-bridge` | Compiled; on no board |
| A Windows PC | | **No**: Windows only announces the computer's own name, and the Muse app lists gadgets by theirs |
| An ESP32-S2 | | **No**: it has no Bluetooth |

In the console, Muse › **X** turns the second card through these ways with the steps of each one, until it is paired.

**After pairing no board and no bridge is needed**, neither to talk nor to come back after a sleep: see *When Muse sleeps*.

## When Muse sleeps (0.8.0)

Your Muse lives in a virtual machine of Meta's that is put to sleep when nobody uses it. Then its servers answer 502, 503 or 504, and up to 0.7.2 only opening the Muse app on the phone woke it. The SDK has the call that does it (`POST /vm/wake`, `muse_api.wake_vm`), and MuseNX2 made it, but it took the link down in the same breath and the request was cut before it left. Now it is sent first, and waited for:

- one at most every 30 seconds; after a 401, 403 or 404, ten minutes; after a 429, what the server says, or longer each time;
- then the link tries again, every 3 to 10 seconds during the first three minutes. A call that finds it asleep waits, and goes on in the same conversation;
- *Muse* shows the six phases of the link with where it stops, and the reports carry the last steps, with no address nor token.

It has been tested against a mock server that sleeps, **not against Meta's**. If the machine takes longer to wake than it should, or its owner's account does not let a gadget wake it, the phases say so.

## The same phone that has the Muse app: no

The app looks for the gadget with the phone's radio, and that radio does not receive what it is sending: a phone does not see itself in a scan. Android gives an application no way to put a GATT server of its own in the results of another one's scan, and neither does iOS. So the bridge has to be another device. It is a limit of the radio, and not something that is left to write. If one day the SDK documents another way to pair, `source/muse/setup_radio.h` is where it goes.

## The console's own radio

**A correction.** Up to 0.5.0 this document said that libounce has no call to notify. It has: `btLeSendIndication` in `bt.h`, whose `noconfirm` makes it a notification. The rest is there too: `RegisterGattServer`, the calls that add services and characteristics, their events (with what the phone writes), and announcing the adapter's name.

What still stands in doubt, in libounce's own words: adding services, characteristics and descriptors, and enabling a service, have *"broken behaviour due to internal bugs"*, and the number of the server in the registration's event is *"junk"*. Also, only UUIDs of 16 bits can be announced, and Muse's has 128: the app finds gadgets by name, so it may be enough.

`source/muse/native_radio.cpp` tries it step by step:

1. Muse › *Pair*. (Settings › Advanced › *The console's Bluetooth* chooses: automatic, always first, or always a bridge.)
2. It registers a server, looks for its number (the event of the service says it; if not, it tries 1 to 8), and adds the two characteristics and the descriptor. Each step has a second or so to be answered.
3. If one fails it undoes all, waits a moment and begins again, once. If it fails again it says at which step and **goes on with a bridge** in the same screen.
4. Each step is written on the card before it is taken. If the console stopped there, the next start says at which one, and from then on a bridge is used.

```
Off → Register → Service → RX → TX → Descriptor → Ready ⇄ a phone
          ↑                                  |
          └──── a rest, once ────────────────┘   → a bridge
```

With the server up it watches: a phone that connects and says nothing for 25 seconds, or takes no notification for 6, is let go; and an announcement that falls is made again, up to six times.

### Which one is used

| Setting | What happens |
| --- | --- |
| **Automatic** | The console first. If a bridge's code is saved, that bridge takes over as soon as it is there and no phone has come yet; without a code, a bridge is looked for after 45 seconds with nobody finding the console. If the console could not, that is remembered for this version and this firmware, and the next time goes straight to a bridge |
| **Always first** | The console; a bridge only when it cannot |
| **No: a bridge** | Never the console's radio |

A server that is made and announced is not yet one that a phone can see: no call of libounce tells that. That is why Automatic goes on looking for a bridge.

**To try it without a phone**: Diagnostics › A. It makes the server, announces nothing, changes no name, takes it back, and writes the result as *Bluetooth LE: own server*.

Nothing of it stays: the server is taken back, the announcing stops, and the adapter's name returns (also at the next start, if the console stopped in between). It uses the radio of the controllers, so they may be cut while it lasts: have the console in your hands, with the Joy-Con attached.

## Finding each other, with no addresses

Each bridge has a **code** of its own: 16 letters and digits, 80 random bits. Type it once in the console (Muse › *Bridge code*). From then on:

1. While it pairs, the console asks in the local network (UDP 39521) for whoever has the code. The question carries a random number and an HMAC-SHA-256 made with the code.
2. Only a bridge with that code can tell that the question is good. It connects to the console (TCP 39520) and proves the code over both random numbers.
3. The console proves it back. Only then does the bridge get the name to announce.

The code never goes through the network, and a proof cannot be used twice. A bridge without it is turned away and the Muse screen says so. This says **who** is there; what goes through is already encrypted between the phone and the console. The code is kept in the vault. A network that separates its devices ("guest" or "client isolation") does not let them see each other.

### Another Android phone

1. Copy `MuseNX2-Bridge-0.7.0.apk` to a phone or tablet that is **not** the one with the Muse app, and install it (Android asks to allow it from the files application).
2. Open it: it shows its code. Type it in the console, Muse › *Bridge code*.
3. Touch **Start** in the app and choose **Pair** on the console. In the Muse app of the other phone: Settings › Devices.
4. When it says that it is paired, remove it if you like.

It asks for "nearby devices" and nothing else: no location, no account, no internet server. While it works it changes the phone's Bluetooth name, and puts it back when it ends. It neither reads nor keeps what goes through, which is encrypted between the phone and the console. To build your own: `bash tools/build-android.sh`. The release's is signed with a key of its own build, so an update may ask you to remove the old one first.

### A Mac

`tools/mac_bridge.py` says at its top how. macOS asks for Bluetooth for the terminal.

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
| Held 8 seconds | Factory reset: everything is erased, and a new code is made |

- The setup page is served only in the board's own network, closed with a WPA2 password that is random each time and that only the USB port says. It stops once the Wi-Fi works.
- **The board forgets the Wi-Fi.** It is kept only in memory: it is never written in the flash, and it goes when the console says that it is paired, when the board is unplugged, or after half an hour. The board then sleeps until RESET. Mark *Remember this network* in the page if you want it to stay (then it is in the flash, unencrypted).
- What 0.5.0 had written there is also deleted after the first pairing: the whole settings partition is erased, and only the code goes back.
- **Nothing irreversible.** No eFuse is burnt and no encryption or secure boot is turned on. The variant of 0.5.0 that did so, `sdkconfig.secure`, has been removed.
- Bluetooth is not used for the setup: the board's only radio service is the one that Muse looks for.
- To build it: ESP-IDF 5.5, `cd firmware/esp32s3-bridge && idf.py -p PORT flash monitor`.

State: compiled with ESP-IDF 5.5.1. **Not yet tried on a board.** The same messages are tested between the console's code and `tools/bridge_link.py`.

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
