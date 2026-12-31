# What comes from where

| Part | Origin | Kind |
| --- | --- | --- |
| Muse Link setup (`third_party/muse-gadget-sdk`, `mg_link_setup`) | Meta's SDK, commit `b09e6df` | **The SDK, unchanged** |
| Device description, commands, results, `device.guide` (`muse/commands`) | `protocols/`, `linux/link_client.py` | Adapted to C++ |
| Noise XX, frames, envelopes (`muse/noise`, `muse/envelope`, `muse/noise_link`) | `linux/noise/` | Adapted to C++, checked against Meta's code |
| VM list, wake, token refresh (`muse/api`) | `linux/muse_api.py` | Adapted to C++ |
| Waking the VM (`muse/waker`), the look's ETag | `linux/muse_api.py`, `esp32/main/app.c` | MuseNX2's code, with their rules |
| Chat in writing (`muse/chat`, `WifiTransport`) | `linux/link_client.py`, `terminal_chat.py`, `muse_turn.py`; `esp32/components/muse_apps/muse_apps_chat.c` for the history | Adapted to C++. Meta's own examples (`protocols/test-vectors/reply-text-v1.json`) are part of the tests |
| Rooms in three dimensions, their light, their furniture, the clothes | This project, `tools/render/rt_*.py`, with Blender as a tool | MuseNX2's |
| Whoever lives in them (`world/life`, `world/nav`), the creator, the studio, the desk | This project | MuseNX2's. None of it is Muse's doing |
| 3D engine (`model/`, `ui/model_view`), Candela 3D | This project; the formats are Khronos' glTF 2.0 and the VRM Consortium's VRM | MuseNX2's |
| Movement of the joints (`model/animator`) | ozz-animation: keeping, reading and mixing clips, and IK | Used as it is; retargeting and what is done with it, MuseNX2's. [ANIMATION.md](ANIMATION.md) |
| The movements | Quaternius and KayKit, CC0, and this project over them | [Which is whose](ANIMATION.md#the-movements) |
| Voice call and reply gate (`muse/voice_protocol`) | `linux/voice_call.py`, `voice_gate.py` | Adapted to C++, compared event by event with Meta's |
| Voice client: threads, recovery, microphone's gate (`muse/voice_client`) | The rules of `voice_call.py` | MuseNX2's |
| Files from the VM (`WifiTransport::fetch`) | `esp32/.../muse_apps_vm.c` | Adapted to C++ |
| Muse's own look (`muse/avatar_sync`) | The Gadget API, as MuseRooms' `AvatarSync.kt` and the SDK's ESP32 firmware use it | MuseNX2's code. Nothing of Meta's comes with it |
| Sending the personality to the chat (`WifiTransport::chat`) | `send_chat` in `linux/link_client.py` | Adapted to C++ |
| Winter Lounge, Rainy Attic, Glasshouse, Candela in wool | This project, `tools/render`; rendered with [Blender](https://www.blender.org) 5.3 as a module, which is a tool and is not distributed | MuseNX2's |
| Characters' engine, Candela, Lumi, Valley Study, ambient sounds | This project | MuseNX2's |
| Scene commands and folders (`ui/app_scenes`, `rooms/room`) | MuseRooms, `RoomControls.kt` | Same names and limits, code of MuseNX2 |
| `tools/ble_bridge.py` | `linux/ble_server.py` | Uses the SDK, which it downloads |
| `firmware/esp32s3-bridge`, `android/bridge`, `tools/mac_bridge.py`, `muse/native_radio` | The UUIDs of `ble_server.py` | MuseNX2's. No code of the Android gadget libraries is used |
| Echo cancellation (`third_party/speexdsp`) | SpeexDSP `47354aa` | Unchanged |
| Rooms, avatar, icons, interface, sounds | This project | MuseNX2's |

The SDK was looked at again on 2026-12-30: from `b09e6df` to `78ae4c3` nothing changes in the pairing, the link or the voice calls, so the copy here stays.

Open-Meteo's [forecast](https://open-meteo.com/en/docs) and [geocoding](https://open-meteo.com/en/docs/geocoding-api) interfaces, read on 2026-12-30: `source/network/weather`. Its data is CC BY 4.0, and the program names it wherever they are shown. It is for non-commercial use without a key.

Muse's clips: the six names of `esp32/main/avatar_clip_refs.c`. What each one is shown for is MuseNX2's choice.

## Pending, or with a limit of the service

- Nothing here has talked to Muse's real servers: it needs a pairing. The other end of the tests is Meta's own Python code
  or a mock on the same computer, and each test says which.
- A cut call cannot be resumed: the protocol has no such thing. MuseNX2 calls again in the same `thread_id`.
- If a call is lost with no network, its end cannot be told to Muse. Its server ends it by itself.
- The SDK has no way to choose Muse's voice or its personality. The personality is a wish in the device's guide, and Muse decides.
- Video calls, the wake word are in Meta's Linux client and not here.
- `GET /chat/history` is in the SDK's documents with `limit=1`. MuseNX2 asks for the last 20, and for one if that is refused. Of a side chat they do not say how to ask: what is shown is what this console has kept.
