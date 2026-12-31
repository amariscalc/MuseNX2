<p align="center"><img src="docs/images/banner.jpg" width="100%" alt="MuseNX2: a loft at night, and Candela in the armchair"></p>

<p align="center">
  <a href="LICENSE"><img alt="Licence: MIT" src="https://img.shields.io/github/license/amariscalc/MuseNX2?color=46e2c8"></a>
  <img alt="Last commit" src="https://img.shields.io/github/last-commit/amariscalc/MuseNX2?color=9670ff">
  <img alt="Size of the code" src="https://img.shields.io/github/languages/code-size/amariscalc/MuseNX2?color=ffa862">
  <img alt="Main language" src="https://img.shields.io/github/languages/top/amariscalc/MuseNX2?color=5b8cff">
</p>

<h3 align="center">A native home for your Muse on Nintendo Switch 2</h3>

<p align="center">
  <a href="#install">Install</a> ·
  <a href="#connect-your-muse">Connect your Muse</a> ·
  <a href="#rooms-in-three-dimensions">3D rooms</a> ·
  <a href="#aurora-creator">Creator</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#build">Build</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

MuseNX2 is a homebrew application where a character lives in a room, day and night, and where you talk and write to **your own Muse**. It is written in C++ for the console, draws with its GPU, and speaks the Wi-Fi protocol of Meta's [Muse Gadget SDK](https://github.com/meta/muse-gadget-sdk). It grew out of the idea of [MuseRooms](https://github.com/muserooms/android).

> [!IMPORTANT]
> **0.9.1, Aurora Living Characters, is a preview.** Earlier versions have run on a Switch 2; this one has only been run on a computer. [What has been verified, and where](#state-of-things).

![It walks to the sofa with its own legs, sits down and gets up](docs/images/demo-life.gif)

<sub>Every picture here is a real capture of the program **running on a computer**, not on a console. Conversations are with a mock server, and Companion is in its labelled demonstration.</sub>

## Highlights

| | |
| --- | --- |
| 🏠 **Rooms you can walk into** | Three rooms drawn in real time, with light that follows the hour, and fourteen more of video and drawings |
| 🚶 **Somebody lives there** | With knees, elbows and a back. It walks, sits, reads, types, dances and sleeps; it comes when you call, and goes back to what it was doing |
| 💬 **Talk or write** | An open conversation or a chat, over any room, in the same thread |
| 🛋️ **Aurora Creator** | Furnish a room with your fingers, light it, and share it as a ZIP |
| 🧸 **Your own characters** | A `.glb`, `.gltf` or `.vrm` left on the card becomes a character, and knows 42 movements at once |
| 🌙 **Companion** | The character near, a clock, timers, notes and focus, for the console that stays on the desk |

![Rooms](docs/images/home.jpg)

## Characters that move for real

| Its skeleton, as it moves | It speaks and gestures |
| --- | --- |
| ![The bones over the character: it walks, speaks, sits down, gets up, waves and dances](docs/images/demo-skeleton.gif) | ![It turns to you and speaks with its hands](docs/images/demo-talk.gif) |
| **It goes to bed, and gets up** | **Somebody else's model, just brought in** |
| ![It sits on the bed, lies down, wakes and gets up](docs/images/demo-bed.gif) | ![A KayKit character walks to the sofa and sits down](docs/images/demo-guest.gif) |

- **Joints, and not a picture that is carried.** Each limb bends by itself, and the skin melts between the bones.
- **Its feet stay where they step**, its pelvis goes to the height of each seat, its hands to that of the desk, and to the lamp that you touch.
- **Several things at once**: it speaks while it walks, breathes while it sits, and looks at you with its eyes, its head and its back.
- **42 movements** of people and of our own, that any humanoid can do: a `.vrm`, or a model with the names of Mixamo, Unreal or Blender. Yours come in as `.vrma` or `.glb`.
- **[Aurora Animation Studio](docs/ANIMATION.md#aurora-animation-studio)** shows the bones, the steps, two movements mixed, and what is wrong with a model.

| | |
| --- | --- |
| ![Animation studio](docs/images/motion.jpg) | ![Reading](docs/images/reading.jpg) |

[How it works, what 0.9.0 did not do, and what has been measured](docs/ANIMATION.md)

## Rooms in three dimensions

| Aurora Loft 3D | Rainy Studio 3D | Moonlight Bedroom 3D |
| --- | --- | --- |
| ![Loft](docs/images/room-loft.jpg) | ![Studio](docs/images/room-studio.jpg) | ![Bedroom](docs/images/room-bedroom.jpg) |

![The same room through the day](docs/images/demo-day.gif)

Send the character somewhere with a finger on the floor, the sofa or the bed. Touch a lamp to light it, a thing to use it, the window to change the weather. Two fingers or the right stick turn the camera. The rooms, their furniture and their light are made by [scripts that are here](tools/render), and [their format is open](docs/WORLDS.md).

What the character does by itself is MuseNX2's, and not Muse's. Muse can ask where it is and send it somewhere, and the program always knows which of the two it was.

**The other fourteen**: Winter Lounge, Rainy Attic and Glasshouse, filmed in 3D and with relief; and rooms drawn picture by picture, each with its own things to touch.

| | |
| --- | --- |
| ![Rooms of video and drawings](docs/images/rooms-2d.jpg) | ![The library](docs/images/library.jpg) |

### The engine

OpenGL ES 2, in a context that shares its textures with the interface: baked light in two layers mixed by the hour, moving shadows, a planar reflection on the floor, bloom, smoothed edges, particles worked out by the GPU, materials with relief and roughness, fewer triangles for what is far, and a resolution that follows the pace. Skeletons bent by the card, with movements mixed by [ozz-animation](https://github.com/guillaumeblanc/ozz-animation), and morph targets for the faces. Where the GPU cannot, there is a still picture of the room and a character drawn by the processor. [How, what it costs, and why not Vulkan yet](docs/PERFORMANCE.md).

## Characters

| | |
| --- | --- |
| ![Characters](docs/images/avatars.jpg) The characters | ![The studio](docs/images/studio.jpg) The studio: clothes |
| ![A model brought in](docs/images/import.jpg) A `.glb` just brought in from the card | ![Personality](docs/images/personality.jpg) Personality, apart from the look |

- **Your original Muse** comes from your account when you pair, with its official look. It is not shown here: it is Meta's, and yours.
- **Candela 3D**, with a whole skeleton, Candela in wool, Candela in felt, and four Lumis are MuseNX2's own.
- **Yours**: leave a model in `/switch/MuseNX2/import/` and choose *Avatars › Bring in*. It is checked first: its bones and its mouth are known by their names, and a model with no skeleton says that it will only move whole. The studio sets its size, movements, face, colours and clothes. Videos, GIF, PNG and layered characters work too. [Guide](docs/AVATARS.md).
- Any character in any room. They blink, breathe, follow your voice, move their lips with Muse's, and answer a touch.

## Talking and writing

| Writing | Talking |
| --- | --- |
| ![Chat](docs/images/chat.jpg) | ![Conversation](docs/images/talk.jpg) In Spanish, in the Valley Study |

- **Voice**: open conversation or push-to-talk, captions, speaking over Muse to stop it, echo and noise taken out, and a call that comes back if the network drops.
- **Chat**: the console's keyboard, the answer as it is written, history, and side conversations. A call that begins in a conversation stays in it. Nothing is ever sent twice by itself.
- **It wakes your Muse** when Meta's servers have put it to sleep, without the phone.
- **Personality**: four profiles or your own text, apart from the look.
- **Muse has hands**: with the SDK's commands it can change the room, light the lamps, make a scene, send the character somewhere, and set a timer or a note.

## Aurora Creator

![Aurora Creator](docs/images/demo-creator.gif)

| | |
| --- | --- |
| ![Things](docs/images/creator-shelf.jpg) | ![Light](docs/images/creator-light.jpg) |

Twenty-three things and your own `.glb` models; three axes, size, groups, arranging, guides; the light, its colour and its hours; the camera; and points where the character sits, sleeps, works or plays. Everything is seen as it will be. It keeps your draft, undoes 80 steps, and the room goes out as a ZIP. Rooms of video and drawings have [their own editor](docs/ROOMS.md):

![The editor of the other rooms](docs/images/editor.jpg)

## Companion

| | |
| --- | --- |
| ![Companion](docs/images/companion.jpg) | ![The desk](docs/images/desk.jpg) |

`+` at full screen, or as the way it opens. The desk (▼) has the calendar, timers, alarms, notes, time of work and rest, and four clocks. It says good morning and good night, turns its light down late, and opens as you left it. Alarms sound while MuseNX2 is open: no homebrew can wake a console that sleeps.

![Night](docs/images/night.jpg)

## Install

1. A Nintendo Switch 2 that already runs homebrew, with hbmenu.
2. Extract `MuseNX2-0.9.1-SD.zip` at the root of the card, or copy `MuseNX2.nro` to `/switch/MuseNX2/`.
3. Open it from hbmenu. An assistant asks for the language and the rest.

Updating keeps the pairing, the rooms and the settings: only the `.nro` is replaced. There is no release yet; until one is tried on a console, [build it](#build).

![Introduction](docs/images/intro.jpg)

## Connect your Muse

1. Create an **SDK token** at [gadgets.muse.ai](https://gadgets.muse.ai/settings/sdk-tokens) and read the [Gadget SDK Terms](https://gadgets.muse.ai/sdk-terms).
2. Type it in the **Muse** section, or leave it in `/switch/MuseNX2/sdk_token.txt`: it is stored encrypted and the file is deleted. **Never share or commit it.**
3. In the Muse app, turn on **Allow community devices** (Settings › Devices › Developer mode).
4. Choose **Pair**. The console tries its own Bluetooth, as an experiment. If it cannot, another device lends its own, **once**:

| Bridge | State |
| --- | --- |
| Android 8 or later, not the phone with the Muse app | Compiled; its Bluetooth has not been tried by us |
| macOS, `tools/mac_bridge.py` | Its link is tested; its Bluetooth has not been |
| Linux, `tools/ble_bridge.py` | Its link is tested; its Bluetooth has not been |
| ESP32-S3, `firmware/esp32s3-bridge` | Compiled; tried on no board |

Afterwards neither the bridge nor the phone is needed. [Everything about pairing](docs/BLUETOOTH.md) · [How secrets are kept, and how to revoke them](docs/SECURITY.md)

![Pairing](docs/images/pairing.jpg)

**No account?** The demonstration, always labelled, uses neither the network nor the microphone.

## Controls

Everything can be touched.

| | Rooms | Full screen | Creator |
| --- | --- | --- | --- |
| **A** | Enter | Touch the character | Add |
| **B** | Back | Back | Leave |
| **X** | Talk, hang up | Talk, hang up | Save |
| **Y** | Favourite | Monitor | The next thing |
| **−** | Sound | Chat (in a call: microphone) | Take away |
| **+** | Exit | Companion | Things, light, camera |
| **◀ ▶** | Another room | Another room | Change |
| **▲ ▼** | Another room | Chat, desk | Choose a row |
| **L R** | Sections | | Undo, redo |
| **Right stick** | | Camera | Camera |

## Settings and diagnosis

| | |
| --- | --- |
| ![Settings](docs/images/settings.jpg) | ![Diagnosis](docs/images/diagnosis.jpg) |

Voice, room and ambience each have their volume. There are profiles for the hand and the dock, profiles for each person, and Spanish and English. **Diagnosis** says how seven areas are and what to do about each; its full test writes `diagnostics.txt`, with no tokens and nothing of what was said. If the program ever closed suddenly, it says at which step. **The test of the pace** measures your console and writes `hardware-test.txt`; Y shows the monitor:

![Monitor](docs/images/monitor.jpg)

<sub>The figures are those of a computer that draws with its processor. They say nothing of a console.</sub>

## State of things

| | |
| --- | --- |
| **Seen on a Switch 2** (0.6.0 and 0.7.x) | Starting, touch, controllers, sound, microphone, Wi-Fi, TLS with Muse's servers, the vault, pairing, rooms of video, the original Muse, and Muse speaking |
| **Verified on a computer** | All of 0.9.1: tests of its parts, of how much each joint turns and of how little a foot slides, whole conversations and chats against a **mock server** with the SDK's own examples, broken files of every kind, and memory and thread checkers |
| **Not verified yet** | On a console: the way out of the program since 0.7.2, everything in three dimensions, with its skeletons, and its pace, the decoder, headsets, the console's Bluetooth. With the real Muse: the chat, and waking it |

### Compatibility

Nintendo Switch 2 with hbmenu; firmware 20.0.0 is the one that has been seen. Handheld and docked, Joy-Con and touch. It is not for the first Switch.

### Known limitations

- The pace on a console is not known for the 3D rooms. Sixty pictures a second is the aim, not a promise.
- Muse answers with its own voice: the SDK has no way to choose it from a device. Your original Muse is pictures and videos, as Meta gives no model of it.
- Lips follow the bands of the sound, not the words: Meta gives no visemes.
- Pairing needs a second device with Bluetooth unless the console's own turns out to work, and it cannot be the phone with the Muse app.
- Side chats show what this console has kept; the main one also what came before.
- Models: no Draco, no sparse data. A model with no skeleton is moved whole. The springs of a VRM's hair and its drawn look are not read.
- Headsets are chosen by the console, not by the program.
- Echo and noise were only tried in a made-up room. Both can be turned off.
- The console does not let a homebrew listen, talk or ring while it sleeps.

### Roadmap to 1.0.0

1. 0.9.1 on a console: the way out, the pace of the 3D rooms and of the skeletons, the chat with the real Muse.
2. What that says: budgets for each profile, and the decoder by default if it holds.
3. The console's own Bluetooth, or its end as an experiment.
4. A first release, signed off on hardware.

## Build

Linux or WSL2 with Docker, curl and Python 3, and the `ounce-devkit` image:

```bash
git clone --depth 1 https://github.com/ouncebrew/ounce-devkit && docker build -t ounce-devkit ounce-devkit   # once
bash switch2.sh            # MuseNX2.nro and dist/MuseNX2-0.9.1-SD.zip
bash switch2.sh doctor     # checks the machine, and builds nothing
```

The first run also builds SDL2, a small LGPL FFmpeg and Mbed TLS from pinned, checked sources. On a computer, with the development packages of SDL2 and FFmpeg:

```bash
make -f Makefile.host test
bash tools/fetch.sh sdk && make -f Makefile.host interop   # Python: websockets, cryptography
make -f Makefile.host fuzz                                 # clang
bash tools/build-android.sh                                # the Android bridge
```

## Architecture

```mermaid
flowchart LR
    You(["You"]) --> UI
    subgraph Console["MuseNX2, on the console"]
        UI["ui<br>screens, creator, companion"] --> World["world<br>rooms, paths, who lives there"]
        UI --> Avatar["avatar<br>characters, clothes, lips"]
        World --> Model["model<br>glTF, VRM, joints<br>and the 3D engine"]
        Avatar --> Model
        UI --> Media["media · audio<br>video, voice, echo"]
        UI --> Link["muse<br>link, voice, chat, vault"]
        Link --> Net["network<br>TLS, HTTP, WebSocket"]
    end
    Net <--> Muse(["Your Muse"])
```

| Folder | |
| --- | --- |
| `source/muse` | Noise, envelope, API, voice, chat, commands, pairing and vault, over Meta's unchanged `mg_link_setup` |
| `source/world`, `source/model` | Rooms in three dimensions, the joints of who lives there, and what draws them |
| `source/ui`, `source/avatar`, `source/rooms` | Screens, characters, and rooms of video and drawings |
| `source/audio`, `source/media`, `source/network` | Sound, video, and the network |
| `source/platform` | Every call to the console; `host.cpp` is a computer |
| `android/bridge`, `firmware/esp32s3-bridge`, `tools` | Bridges, builds, and what makes the art |

**Documents**: [Animation](docs/ANIMATION.md) · [3D rooms](docs/WORLDS.md) · [Characters](docs/AVATARS.md) · [Other rooms](docs/ROOMS.md) · [Packages](docs/PACKAGES.md) · [Pairing](docs/BLUETOOTH.md) · [Security](docs/SECURITY.md) · [Performance](docs/PERFORMANCE.md) · [Where each part comes from](docs/SOURCES.md) · [Review of the code](docs/AUDIT.md)

## Credits and licences

Made by [@amariscalc](https://github.com/amariscalc). With thanks to Meta's Muse Gadget SDK, MuseRooms, NUPlay Aurora, ouncebrew, devkitPro, SDL, FFmpeg, Mbed TLS, ozz-animation, meshoptimizer and Blender; and to Quaternius and Kay Lousberg, who gave their movements to everybody.

MuseNX2 is [MIT](LICENSE), its art included. [Every dependency and its licence](THIRD_PARTY_LICENSES.md). An independent project: not a product of Meta or Nintendo, nor endorsed by them.
