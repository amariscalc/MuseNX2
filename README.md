<p align="center"><img src="docs/images/screens.jpg" width="100%" alt="MuseNX2: assistant, rooms, Muse, sliding rooms, avatar, full screen, diagnostics and settings"></p>

# MuseNX2

**Animated Muse rooms, native on Nintendo Switch 2** · 0.2.0 Muse Connectivity · [@amariscalc](https://github.com/amariscalc)

## Project overview
MuseNX2 brings the idea of [MuseRooms](https://github.com/muserooms/android), an avatar that lives in an animated room, to a native homebrew application built with libounce. It speaks the Wi-Fi protocol of Meta's [Muse Gadget SDK](https://github.com/meta/muse-gadget-sdk).

| State | What |
| --- | --- |
| Verified on a computer | Player, interface, settings, avatar, vault, TLS validation, and the link and the pairing against Meta's own Noise and phone test code, with **mock servers** |
| Compiled for Switch 2 | The whole application |
| To be verified on a console | Everything that runs on it, the hardware decoder and the Bluetooth scan among them |
| To be verified with Muse | A real pairing and a real session: they need an SDK token |
| Not there yet | Voice conversations (0.3.0). The audio buffers for them are ready and unused |

## Features
- Looping H.264 rooms with sound. One grows to full screen, and slides to the next, without reopening its file.
- Rooms' clips by state (`loop`, `connect`, `listen`, `think`, `speak`, `sleep`, each also `-night`), loaded ahead.
- FFmpeg on the CPU, or the console's decoder (experimental), which goes back to FFmpeg at the same picture if it fails.
- A link to Muse: token refresh, VM choice and wake-up, TLS 1.2, WebSocket, Noise XX, `link.register`, commands and reconnection.
- Commands that Muse can call: `rooms.list`, `rooms.show`, `rooms.home`, `device.status`, `device.guide`.
- Pairing with the Muse app through a [Bluetooth bridge](docs/BLUETOOTH.md).
- First-run assistant, avatar and microphone signs, a one-press full test. Spanish and English.

## Architecture
| Folder | What it does |
| --- | --- |
| `source/media` | Decodes in a thread into a bounded queue. It knows nothing of the screen |
| `source/ui` | Draws, and reads touch and controllers |
| `source/avatar`, `source/audio`, `source/rooms` | States; mixer, microphone and voice buffers; the rooms' folders |
| `source/network` | TLS, HTTP, WebSocket, waits between tries |
| `source/muse` | Noise, envelope, API, link, commands, pairing, vault, over Meta's unchanged `mg_link_setup` |
| `source/platform` | Every call to the console; `host.cpp` is a computer |
| `source/diagnostics` | The report and the full test |

## Build instructions
Linux or WSL2 with Docker, curl and Python 3, and the same `ounce-devkit` image that NUPlay uses:

```bash
git clone --depth 1 https://github.com/ouncebrew/ounce-devkit && docker build -t ounce-devkit ounce-devkit   # once
bash switch2.sh
```

The first run also builds SDL2, a small LGPL FFmpeg and Mbed TLS from pinned, checked sources into `.deps/`. Out come `MuseNX2.nro` and `dist/MuseNX2-0.2.0-SD.zip`.

Tests on a computer (they need the SDL2 and FFmpeg development packages; `interop` also Python's websockets and cryptography):

```bash
make -f Makefile.host test
bash tools/fetch.sh sdk && make -f Makefile.host interop
```

## Installation
Copy `MuseNX2.nro` to `/switch/MuseNX2/`, or extract the SD package at the root of the card, and open it from hbmenu.
Your own rooms go in `/switch/MuseNX2/rooms/NAME/loop.mp4`, with an optional `room.ini` like those in `assets/rooms`.

## Connecting to Muse
1. Create an **SDK token** at [gadgets.muse.ai](https://gadgets.muse.ai/settings/sdk-tokens) (Account > SDK tokens) and read the [Gadget SDK Terms](https://gadgets.muse.ai/sdk-terms).
2. Type it in the **Muse** screen, or leave it in `/switch/MuseNX2/sdk_token.txt`: it is stored encrypted and the file is deleted. **Never commit it.**
3. In the Muse app, turn on **Allow community devices** (Settings > Devices > Developer mode).
4. Press **Pair** on the console, start the [bridge](docs/BLUETOOTH.md), choose `MuseGadget-NX2-…` in the app and accept on the console.

## Controls
Touch, or: Left/Right choose, A enter, **B back**, L/R sections, + exit. At full screen: Left/Right or a swipe for the next room, Y for the figures.

## Compatibility
Nintendo Switch 2 with kaiHEN and hbmenu. Not yet tried on a console.

## Diagnostics
**Diagnostics > A** runs the full test (about 20 s; the microphone opens for 2 s) and saves `diagnostics.txt`. The log is `musenx2.log`. Both are in `/switch/MuseNX2/`, and neither has tokens; they do have the console's local address. Each item is Available (it worked here), Not supported, To be verified or Error.

## Known limitations
- Pairing needs another machine with Bluetooth, once.
- The vault's key comes from the console's serial number. It stops a copy of the card, not other homebrew on the same console.
- HTTP redirects are not followed, and only IPv4 is used.

## Roadmap
0.3.0 Interactive Avatar (voice) · 0.4.0 Native Rooms Experience · 0.5.0 Aurora Experience

## Credits
Meta's Muse Gadget SDK, MuseRooms, NUPlay Aurora, ouncebrew, devkitPro, SDL, FFmpeg and Mbed TLS. Independent project, not a product of Meta or Nintendo.

## Third-party licenses
MuseNX2 is MIT. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for every dependency.
