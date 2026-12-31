# Third-party licenses

MuseNX2's own code and art are MIT (`LICENSE`). Everything else keeps its license; the texts are in `docs/licenses/`.

| Part | Version | License | How it is used |
| --- | --- | --- | --- |
| [muse-gadget-sdk](https://github.com/meta/muse-gadget-sdk) `xplat/mg_link_setup`, `protocols/mgcommands.h` | `b09e6df` | Apache-2.0 | In `third_party/`, unchanged |
| micro-ecc (inside it) | | BSD-2-Clause | In `third_party/`, unchanged |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | MIT | In `third_party/`, unchanged |
| [SpeexDSP](https://github.com/xiph/speexdsp), echo canceller | `47354aa` | BSD-3-Clause | In `third_party/`, unchanged |
| [ozz-animation](https://github.com/guillaumeblanc/ozz-animation), part | 0.17.0, `744eb9d` | MIT | In `third_party/`; one name changed, as its `README.md` says |
| [meshoptimizer](https://github.com/zeux/meshoptimizer), part | 1.3 | MIT | In `third_party/`, unchanged |
| [cgltf](https://github.com/jkuhlmann/cgltf) | see its `README.md` | MIT | In `third_party/`; only the tests use it |
| [Universal Animation Library](https://quaternius.com/packs/universalanimationlibrary.html), by Quaternius | free pack | CC0 1.0 | Movements in `assets/animations` |
| [KayKit Adventurers](https://github.com/KayKit-Game-Assets/KayKit-Character-Pack-Adventures-1.0), by Kay Lousberg | 1.0 | CC0 1.0 | Movements in `assets/animations`, and a character in a demonstration of the documents |
| [stb_truetype](https://github.com/nothings/stb) | NUPlay's copy | MIT or public domain | In `third_party/`, unchanged |
| [stb_image](https://github.com/nothings/stb) | 2.34 | MIT or public domain | In `third_party/`, unchanged |
| [Figtree](https://github.com/erikdkennedy/figtree) | Fontsource, latin | SIL OFL 1.1 | `assets/fonts` |
| Mozilla's root certificates, by [certifi](https://github.com/certifi/python-certifi) | see `tools/make_ca.py` | MPL-2.0 | `assets/certs/ca.pem` |
| [NUPlay](https://github.com/amariscalc/NUPlay), the northern lights' formula | 0.5.6 | The Unlicense | `source/ui/sky.cpp` |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | 3.6.5 | Apache-2.0 or GPL-2.0-or-later | Linked; built from source |
| [SDL2](https://github.com/libsdl-org/SDL), with devkitPro's patch | 2.28.5 | zlib | Linked; built from source |
| [FFmpeg](https://github.com/FFmpeg/FFmpeg), with devkitPro's patches | 7.1 | LGPL-2.1-or-later (no GPL part is built) | Linked statically; built from source |
| [libounce](https://github.com/ouncebrew/libounce) (libnx, mimalloc) | the image's | ISC, MIT | Linked |
| [OunceVK](https://github.com/ouncebrew/ouncevk) (Mesa) | the image's | See its package | Linked |

The Noise, envelope and link code in `source/muse` was written for MuseNX2 after the SDK's Linux client
(`linux/src/musegadget`, Apache-2.0), which defines the protocol. `tools/ble_bridge.py` loads that client and does not copy it.

FFmpeg is linked statically under the LGPL: whoever passes on the binary must also offer what is needed to link it again
with another FFmpeg. This repository and `switch2.sh` are that.

## Data from a service

The weather of a town, if its owner asks for it, comes from [Open-Meteo.com](https://open-meteo.com/) under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). MuseNX2 turns its weather code into what falls in a room, and names the source where it shows it. Nothing of it is distributed with the program.
