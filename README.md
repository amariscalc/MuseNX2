<p align="center"><img src="docs/images/screens.jpg" width="100%" alt="MuseNX2: Winter Lounge, Rainy Attic, Glasshouse, and the lounge at night"></p>

# MuseNX2

**Animated Muse rooms, native on Nintendo Switch 2** · 0.8.0 Aurora Living Companion (**preview**: not yet tried on a console) · [Changelog](CHANGELOG.md) · [@amariscalc](https://github.com/amariscalc)

## Project overview
MuseNX2 brings the idea of [MuseRooms](https://github.com/muserooms/android), an avatar that lives in an animated room, to a native homebrew application built with libounce. It speaks the Wi-Fi protocol of Meta's [Muse Gadget SDK](https://github.com/meta/muse-gadget-sdk).

| State | What |
| --- | --- |
| Verified on a computer | Player, interface, avatar, vault, TLS, link and pairing against Meta's own code. The voice protocol gives the same as Meta's client in thousands of random calls. Whole conversations against a **mock server**, with a made-up microphone |
| Compiled | The application for Switch 2, the Android bridge and the ESP32-S3 bridge |
| Seen on a console, with 0.6.0 (firmware 20.0.0, handheld) | It starts and closes as it should, touch, buttons, sound out, microphone, Wi-Fi, TLS with Muse's servers, the encrypted vault, and the pairing: the session is registered with Muse |
| Seen on a console, with 0.7.0 | Rooms with a video, the original Muse from its account, the frosted glass, the weather, and Muse speaking |
| To be verified on a console | The way out since 0.7.2, the 3D engine and its pace, the relief of the rooms, the pace with video, the hardware decoder, headsets, the console's own Bluetooth |
| To be verified with Muse | Waking it without the phone (0.8.0), and long conversations with interruptions |
| Not possible | Pairing from the same phone that has the Muse app: [why](docs/BLUETOOTH.md) |

## Features
- **Companion**: the character near, at full screen, with no controls over it. You talk and it answers, and it stops if you speak over it. It looks at you, nods, and has a life of its own. `+` at full screen, or as the way it opens.
- **It wakes your Muse** when Meta's servers have put it to sleep, with no need to open the app on the phone, and shows [where a connection stops](docs/BLUETOOTH.md#when-muse-sleeps-080).
- **3D characters**: [glTF models](docs/AVATARS.md#3d-models-080) with skeleton, shapes, light and lips, on the GPU. Candela 3D comes with it.
- **Rooms with relief** that follow the look and the finger, with sound that comes from its place.
- **Pairing without a board**: another Android phone with a small app, a Mac or a Linux lends its Bluetooth once. The console tries its own first, as an experiment, and goes on with a bridge if it cannot.
- **A start that knows how the last one ended**: each delicate step is written down first. What stopped the console is turned off, and after two bad starts it opens in a safe mode.
- Looping H.264 rooms with sound. One grows to full screen, and slides to the next, without reopening its file.
- **Talk to Muse** over any room: open conversation or push-to-talk, cutting in, captions, mute, and a call that comes back if the network drops. The avatar listens, thinks and speaks only when that really happens.
- **Natural interruption**: speak over Muse and it lets you, with the echo of the speaker taken out. Noise reduction when there is noise. A conversation that you left a moment ago goes on.
- **Characters apart from rooms**: any of them in any room, changed without stopping a conversation. Your own Muse's look comes from your account when you pair; the two Candelas and Lumi are MuseNX2's own; and you can [bring in yours](docs/AVATARS.md) as videos, sheets, GIF, PNG or layers with joints.
- They blink, breathe, follow the voice, react to a finger on the head or the body, and sleep when nobody is there.
- **Personality** apart from the look: four profiles, or your own text. Muse reads it in the device's guide, and in the chat if you send it.
- **Library**: all the rooms at a glance; the one you are on comes alive.
- **Characters with an engine**: joints, springs, keyed clips with priorities, bending, particles, depth, lips that read the sound, the room's light on them and their own shadow. All from [a JSON file](docs/AVATARS.md).
- **Three rooms and a character made in 3D**: Winter Lounge, by day and at night, Rainy Attic and Glasshouse, and Candela in wool and felt. The [scripts](tools/render) that model and render them are here.
- **A home that is the room itself**: it fills the screen, with the hour in thin figures and controls of frosted glass that blur what is really behind them.
- **Seven rooms drawn picture by picture**, each with things to touch and its own sound: Valley Study, Hearth Room, Skyline Flat, Moon Garden, Far Orbit, Rain Shelter and Blank Hour. Their clocks, skies and lamps follow the real hour.
- **[Editor](docs/ROOMS.md)**: things and your own pictures, moved, made bigger and turned with the fingers, in layers and in groups, that move and answer a touch, yours or Muse's; a shelf, guides, undo and redo, a draft that keeps itself, [ZIP in and out](docs/PACKAGES.md).
- **Light and weather in the rooms**: night that a lamp breaks, shadows, rain, snow, fog, leaves, fireflies; the sky of your town if you want it.
- **A pace that adapts**: the room is drawn at fewer pixels when that is what is slow, with profiles and a [monitor](docs/PERFORMANCE.md).
- **Profiles**: each person's rooms, characters, personality and settings. The pairing is shared.
- **Demonstration** for who has no account: always labelled, with no network and no microphone.
- Favourites, sound, character, size and place for each room; an immersive mode.
- Rooms' clips by state (`loop`, `connect`, `listen`, `think`, `speak`, `sleep`, each also `-night`), loaded ahead.
- FFmpeg on the CPU, or the console's decoder (experimental), which goes back to FFmpeg at the same picture if it fails. Automatic uses it only after it has passed its test on your console.
- A link to Muse: token refresh, VM choice and wake-up, TLS 1.2, WebSocket, Noise XX, `link.register`, commands and reconnection.
- Commands that Muse can call: rooms, status, and scenes with MuseRooms' names (`display.set_scene`, `scene.add_action`, `scene.action`…), so that your Muse can make its own room, and touch the things of yours.
- Pairing with the Muse app through a [Bluetooth bridge](docs/BLUETOOTH.md) that the console finds by itself, once you have typed its code. An Android phone, a Mac, a Linux or an ESP32-S3, which forgets your Wi-Fi when it ends.
- First-run assistant, avatar and microphone signs, a one-press full test. Spanish and English.

## Screens
Real captures of the program on a computer. The conversation is with a mock server.

| | |
| --- | --- |
| ![Avatars](docs/images/avatars.jpg) The characters | ![Library](docs/images/library.jpg) The library |
| ![Editor](docs/images/editor.jpg) The room editor | ![Conversation](docs/images/talk.jpg) A conversation |
| ![Rooms](docs/images/worlds.jpg) The drawn rooms, at 13:00 and at 22:00 | ![Things](docs/images/things.jpg) Things in the editor |
| ![Companion](docs/images/companion.jpg) Companion | ![Diagnosis](docs/images/diagnosis.jpg) The guided diagnosis |
| ![Light](docs/images/light.jpg) The same things by day and at night | ![Monitor](docs/images/monitor.jpg) The monitor, on a computer that draws with its processor: **not a console's figures** |
| ![Night](docs/images/night.jpg) Immersive, at night, asleep | ![Personality](docs/images/personality.jpg) Personality |
| ![Candela 3D](docs/images/candela-3d.jpg) Candela 3D in the Rainy Attic | ![Quick controls](docs/images/quick.jpg) Companion with its quick controls, in the demonstration |
| ![Shelf](docs/images/shelf.jpg) The editor's shelf | ![Pairing](docs/images/pairing.jpg) The assistant for pairing |

The original Muse is not shown: its look belongs to Meta, and it is only seen on its owner's console.

## Architecture
| Folder | What it does |
| --- | --- |
| `source/media` | Decodes in a thread into a bounded queue. It knows nothing of the screen |
| `source/ui` | Draws, and reads touch and controllers |
| `source/avatar`, `source/audio`, `source/rooms` | States; mixer, jitter buffer, echo, microphone; the rooms' folders |
| `source/network` | TLS, HTTP, WebSocket, waits between tries |
| `source/muse` | Noise, envelope, API, link, voice calls, commands, pairing, vault, over Meta's unchanged `mg_link_setup` |
| `source/model`, `source/ui/model_view` | The 3D engine: the glTF reader, the pose, and drawing it with the GPU or the processor |
| `source/avatar/pack`, `source/avatar/rig`, `source/ui/avatar_view` | Characters: their file, what moves them, and drawing them |
| `source/ui/scene_kit`, `live_scene`, `worlds`, `props_view`, `atmosphere` | The drawn rooms, the things put in a room, and its light and weather |
| `source/platform` | Every call to the console; `host.cpp` is a computer |
| `source/diagnostics` | The report and the full test |
| `firmware/esp32s3-bridge`, `android/bridge` | The Bluetooth bridges |
| `source/core` | How the last start ended, the watchdog, the pace, settings |

[What is Meta's, what is adapted and what is pending](docs/SOURCES.md)

## Build instructions
Linux or WSL2 with Docker, curl and Python 3, and the same `ounce-devkit` image that NUPlay uses:

```bash
git clone --depth 1 https://github.com/ouncebrew/ounce-devkit && docker build -t ounce-devkit ounce-devkit   # once
bash switch2.sh
```

`bash switch2.sh doctor` checks the machine without building, and `clean` starts again. Later builds only do what has changed.

The first run also builds SDL2, a small LGPL FFmpeg and Mbed TLS from pinned, checked sources into `.deps/`. Out come `MuseNX2.nro` and `dist/MuseNX2-0.8.0-SD.zip`.

Tests on a computer (they need the SDL2 and FFmpeg development packages; `interop` also Python's websockets and cryptography):

```bash
make -f Makefile.host test
bash tools/fetch.sh sdk && make -f Makefile.host interop
make -f Makefile.host fuzz          # clang
bash tools/build-android.sh         # the Android bridge; its top says what it needs
```

## Installation
Copy `MuseNX2.nro` to `/switch/MuseNX2/`, or extract the SD package at the root of the card, and open it from hbmenu.
Your own rooms go in `/switch/MuseNX2/rooms/NAME/loop.mp4`, with an optional `room.ini` like those in `assets/rooms`. A MuseRooms folder (`background.mp4`, `background-night.mp4`, `actions/*.mp4`) works as it is.

## Connecting to Muse
1. Create an **SDK token** at [gadgets.muse.ai](https://gadgets.muse.ai/settings/sdk-tokens) (Account > SDK tokens) and read the [Gadget SDK Terms](https://gadgets.muse.ai/sdk-terms).
2. Type it in the **Muse** screen, or leave it in `/switch/MuseNX2/sdk_token.txt`: it is stored encrypted and the file is deleted. **Never commit it.**
3. In the Muse app, turn on **Allow community devices** (Settings > Devices > Developer mode).
4. With the Joy-Con attached, press **Pair**: the console tries with its own Bluetooth. If it cannot, start a [bridge](docs/BLUETOOTH.md) and type its code once in the console. Choose `MuseGadget-NX2-…` in the app and accept on the console.

## Controls
Touch, or: Left/Right choose, A enter, **B back**, L/R sections, + exit. At full screen: Left/Right or a swipe for the next room, Y for the monitor, **+ for Companion**. In Companion any touch out of the character shows the way out for some seconds.

**X talks to Muse**, and hangs up; so does a finger held on the character. In a conversation: speaking over Muse stops it, and so does A (or is held to speak, with push-to-talk), − closes the microphone, and B goes back without hanging up.

## Compatibility
Nintendo Switch 2 with kaiHEN and hbmenu. 0.6.0 has been tried on one, with firmware 20.0.0, and 0.7.0 and 0.7.1 after it; 0.8.0 has not yet.

## Diagnostics
If MuseNX2 closed suddenly, *How it ended the last time* says at which step, and `musenx2.log.previous` and `diagnostics.partial.txt` keep what there was. Settings › *Safe mode* asks for it by hand.

**Diagnostics** says how seven areas are and what to do about each: Bluetooth, Wi-Fi, secure connection, audio, video, card and services. **A** runs the full test (about 30 s; the microphone opens for 2 s and a chime sounds) and saves `diagnostics.txt` and `diagnostics.json`. The log is `musenx2.log`. All are in `/switch/MuseNX2/`, and none has tokens or what was said. The local address and the device's id are hidden unless you allow them, each time, in Settings. ‹ shows every line. › tries to announce over Bluetooth, after asking twice. Each item is Available (it worked here), Not supported, To be verified or Error.

## Known limitations
- Pairing needs another device with Bluetooth, once, unless the console's own turns out to work.
- The vault protects a lost card, not a console that others control: [how, and how to revoke](docs/SECURITY.md).
- The Muse app's voice is the one that sounds: the SDK has no way to choose it from a device.
- Your own Muse is pictures and videos: Meta's API gives no model, no visemes, and no clip of it speaking.
- glTF: one `.glb` file, with no Draco nor sparse data.
- Headsets, USB or Bluetooth, are the console's matter: MuseNX2 shows which output is in use, and cannot change it.
- The console does not let a homebrew listen or talk while it sleeps.
- 60 pictures a second is the aim, and has only been seen on a console in a drawn room of 0.6.0, with no video: [budgets](docs/PERFORMANCE.md).
- Lips follow bands of the sound, not words.
- The echo canceller, the noise reduction and the interruption have only been tried with a made-up room: with a loud speaker they may fail. Settings › Conversation turns them off.
- The weather that is not of your town is made up.
- Meta's protocol has no way to resume a cut call: MuseNX2 calls again in the same thread.
- HTTP redirects are not followed, and only IPv4 is used.

## Roadmap
Trying 0.8.0 on a console, with its [test of the pace](docs/PERFORMANCE.md#the-test-of-the-pace), and a stable release after that.

## Credits
Meta's Muse Gadget SDK, MuseRooms, NUPlay Aurora, ouncebrew, devkitPro, SDL, FFmpeg and Mbed TLS. Independent project, not a product of Meta or Nintendo.

[Review of the code](docs/AUDIT.md)

## Third-party licenses
MuseNX2 is MIT. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for every dependency.
