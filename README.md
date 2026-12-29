<p align="center"><img src="docs/images/screens.jpg" width="100%" alt="MuseNX2: opening, rooms, full screen, avatar, diagnostics and settings"></p>

# MuseNX2

**Animated Muse rooms, native on Nintendo Switch 2** · 0.1.0 Aurora Animated Foundation · [@amariscalc](https://github.com/amariscalc)

## Project overview
MuseNX2 brings the idea of [MuseRooms](https://github.com/muserooms/android), an avatar that lives in an animated room, to a native homebrew application built with libounce. **This version does not connect to Muse**: it is the foundation (video, interface, avatar and the SDK's pairing core).

| Status | What |
| --- | --- |
| Implemented | Everything under Features |
| Verified by tests on a computer | Avatar states, player, loop, full screen, buffers, settings, events, reconnection (mock transport), pairing core self-test |
| Compiled for Switch 2 | The whole application, with a rebuilt toolchain; `switch2.sh` itself has not been run yet |
| Waiting for a console | Everything that runs on hardware: speed, touch, Joy-Con, sound, microphone, hardware decoder |
| Blocked | Muse sessions: transport (0.2.0), an SDK token and a Bluetooth LE peripheral |

## Features
Looping H.264 rooms; tap one and it grows to full screen without reopening the file; seven avatar states; drawn avatar (Lumi); room clips by state (`loop`, `connect`, `listen`, `think`, `speak`, `sleep`, each also `-night`); sound; microphone test; diagnostics; Spanish and English.

## Architecture
`source/media` decodes in a thread into a bounded queue and knows nothing of the screen. `ui` draws. `avatar` is the state machine. `muse` holds the session and the adapter over Meta's unchanged `mg_link_setup`. `platform` has all the console calls. The hardware decoder is experimental and falls back to FFmpeg.

## Build instructions
Linux or WSL2 with Docker. Once: `git clone https://github.com/ouncebrew/ounce-devkit && docker build -t ounce-devkit ounce-devkit`. Then `bash switch2.sh`. Tests on a computer: `make -f Makefile.host test` (needs SDL2 and FFmpeg development packages).

## Installation
Copy `MuseNX2.nro` to `/switch/MuseNX2/` on the card and open it from hbmenu. Your own rooms: `/switch/MuseNX2/rooms/NAME/loop.mp4` (H.264), with an optional `room.ini` like those in `assets/rooms`.

## Controls
Touch, or Left/Right to choose, A enter, **B back**, L/R sections, + exit.

## Compatibility
Nintendo Switch 2 with kaiHEN and hbmenu. Not yet tried on a console.

## Diagnostics
Each item is Available (it ran here), Not supported, To be verified or Error. − saves `diagnostics.txt`; the log is `musenx2.log`, both in `/switch/MuseNX2/`.

## Known limitations
No link to Muse, no pairing screen, no conversation. State previews are labelled as previews.

## Roadmap
0.2.0 Muse Connectivity · 0.3.0 Interactive Avatar · 0.4.0 Native Rooms Experience · 0.5.0 Aurora Experience

## Credits
Meta's Muse Gadget SDK, MuseRooms, NUPlay Aurora (the sky), ouncebrew, devkitPro, SDL, FFmpeg. Independent project, not a product of Meta or Nintendo.

## Third-party licenses
| Part | License |
| --- | --- |
| MuseNX2 | MIT |
| muse-gadget-sdk (`third_party`) | Apache-2.0; micro-ecc BSD-2-Clause |
| NUPlay sky formula | The Unlicense |
| stb_truetype | MIT or public domain |
| Figtree | SIL OFL 1.1 |
| SDL2 / FFmpeg (linked) | zlib / LGPL-2.1-or-later |
| libounce / OunceVK | ISC / see its package |
