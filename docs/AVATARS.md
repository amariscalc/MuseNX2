# Characters

A character is a folder in `/switch/MuseNX2/avatars/`, or a ZIP of it in `/switch/MuseNX2/import/` (Avatars › Bring in a ZIP). No new NRO is needed, and any character goes in any room.

**Use only what is yours or what its license lets you use.** MuseNX2 comes with its own characters only, and does not check what you bring in.

## The short way

A folder with `idle.mp4`, and if you have them `listening`, `thinking`, `speaking`, `sleeping`, `connecting`, `happy`, `surprised`, `sad` and `wave` (MP4, GIF or PNG), is a character. What is missing falls back to `idle`. A video's plain background is taken out from its edges inwards.

`tools/make_avatar.py` makes the ZIP on a computer out of what you have, and keeps the transparency of PNG, GIF, WebP, ProRes or VP9.

A video with nothing to say has no mouth that moves. *Avatars › Size and place › Mouth when it speaks* puts one: touch the place, or move it with the D-pad. MuseNX2 keeps what the picture has there, looks for it in every picture of the video, and draws an open mouth over it with the shape and the loudness of the voice. A character with `speaking`, or with layers, keeps its own.

## `avatar.json`

```json
{ "format": 1, "name": {"es": "Mi amigo", "en": "My friend"}, "author": "me", "license": "CC BY 4.0",
  "accent": "#FFAA5C", "scale": 1.0, "head": 0.5, "preview": "preview.png", "matte": "none",
  "animations": {
    "idle":     {"video": "idle.mp4", "matte": "#00ff00"},
    "speaking": {"sheet": "talk.png", "columns": 8, "rows": 2, "frames": 14, "fps": 12},
    "happy":    {"files": ["h1.png", "h2.png"], "fps": 10, "loop": false},
    "wave":     "wave.gif" } }
```

| `matte` | What it takes out |
| --- | --- |
| `none` | Nothing: PNG and GIF have their own transparency |
| `white`, `black` | The plain colour of the edges, from outside inwards. The same colour inside the character stays |
| `#rrggbb` | That colour, everywhere: a green screen |
| `beside` | The right half of the picture is the transparency of the left half |

Limits: 40 animations, 2048 pixels of side, GIF up to 240 pictures and 1024x1024. Files must be in the folder itself. Videos of 512 to 720 pixels high are enough.

## Layers with joints

`candela-plush` is made with `tools/render/plush.py` (each part apart, in 3D) and `plush_pack.py`, which cuts them out and gives them the joints of `candela`.

`layers` in place of `animations` makes a character that blinks, breathes and moves its mouth with the real sound, at the screen's own pace and with no decoder. `assets/avatars/candela` is one, and `tools/make_candela.py` draws it.

Each layer has `name`, `image`, `parent` (it must come before), `x` and `y` (its joint in the canvas), `pivot_x` and `pivot_y` (the same point in the picture), `alpha`, and:

- `eyes`: shows only with `open`, `closed`, `wide`, `up`, `sad` or `happy`. `mouth`: `closed`, `small`, `open`, `wide`, `o`, `happy`, `sad`, `sleep`. `only`: with a state or an expression.
- `motions`: `{"what": "rotate", "amount": 5, "hz": 0.4, "phase": 0, "with": "listening"}`. `what` is x, y, rotate, scale_x, scale_y or alpha; `with` is always, energy, voice, a state or an expression. With no `hz` it holds.

- `depth`: pixels that it moves as the character looks around, so that the near and the far part. Negative goes the other way.
- `spring`: `{"stiffness": 95, "damping": 5, "follow": 1.2, "limit": 38}`. It hangs from its parent and arrives late: ears, hair, straps.
- `bend`: `{"amount": 9, "hz": 0.4, "with": "always"}`. It curves along its height, from its pivot, up to those degrees.

`with` also takes `low`, `mid` and `high` (three bands of Muse's voice) and `gaze_x`, `gaze_y` (-1 to 1). Eyes, mouths and expressions pass from one to the next in some hundredths of a second.

**Lips.** With mouths named `aa`, `ee`, `oo` and `ss`, the shape comes from the sound itself. It is a reading of three bands, not of words: `e` and `i` give the same mouth, and so do `o` and `u`. Without them, `small`, `open` and `wide` follow the loudness.

## `clips`: movements by keys

```json
"clips": { "hello": { "with": "wave", "seconds": 1.6, "priority": 1, "blend": 0.18, "loop": false, "hold": false,
  "tracks": [ {"layer": "body", "what": "rotate", "keys": [[0, 0], [0.3, -7, "back"], [1.6, 0]]} ] } }
```

A clip begins with the state or expression in `with` (its own name, if there is none) and adds to the motions. Keys are `[seconds, value, ease]`: `linear`, `smooth`, `in`, `out`, `back`, `bounce` or `hold`. Where two clips move the same thing, the higher `priority` wins as far as it has blended in. `hold` keeps the last key while the expression lasts.

## For any character, also of video

```json
"particles": [ {"shape": "heart", "with": "happy", "rate": 3, "life": 1.3, "size": 30, "x": 300, "y": 200, "spread": 90,
                "speed_y": -90, "gravity": 0, "color": "#FF8A7A", "layer": "body"} ],
"shadow": {"kind": "shape", "alpha": 0.34, "wide": 0.36}, "bounce": 1, "trim": true
```

- `particles`: `spark`, `heart`, `note`, `bubble`, `star`, `leaf`, `z`, or an `image` of the folder. With a `layer`, they come out of it. 96 at once.
- `shadow`: `shape` lays the character's own outline on the floor, away from the room's light (pictures and videos with transparency), `oval` or `none`.
- `bounce`: how much a video or a picture moves as a whole with the voice and the touches, 0 to 2. `trim`: the empty space around its pictures does not count for its size.
- The room's light tints it by itself. Movement and shadow can also be changed in Avatars › Size and place.

## 3D models

`"model": "file.glb"` in place of `animations` or `layers`. `assets/avatars/candela-3d` is one, and `tools/render/candela_glb.py` makes it. The reader is MuseNX2's own (`source/model`), and takes **glTF 2.0 in one piece (.glb)**:

| | |
| --- | --- |
| Read | Meshes, up to 200,000 vertices and 64 materials; base colour, its picture (PNG or JPEG), metal, roughness, glow, both sides; skins of up to 256 joints, four for each vertex; shapes (morph targets); clips with `STEP`, `LINEAR` and `CUBICSPLINE` |
| Refused, with its reason in the log and in Diagnostics | Draco, sparse accessors, files of more than 48 MB, and any extension that the file says it needs, except `unlit` and `emissive_strength` |
| Read, since 0.9.1 | The bones and the expressions of a VRM, nodes with a matrix, up to 96 shapes and 32 pictures |
| Read, since 0.9.0 | Pictures of normals, and of roughness and metal; `KHR_materials_emissive_strength` |
| Not read | Pictures of shade; cameras and lights of the file: the light is the room's |

**The short way**: leave a `.glb`, a `.vrm` or a `.gltf` with its files in `/switch/MuseNX2/import/`, and choose *Avatars › Bring in*. It becomes a character. It is read whole before, and one that does not fit in 128 MB of pictures is refused, with its reason in the log.

**The studio**, *Avatars › 3D style*, for any character of three dimensions. It turns with a finger and comes near with two:

| | |
| --- | --- |
| Measures | Size, height and turn; triangles, joints and memory |
| Movements | Which movement is each thing: those of [the library](ANIMATION.md), yours, or the clips of the file |
| Face | Which morph target opens the mouth, rounds it, blinks… ARKit's and VRM's are known by themselves. And how strong each one is |
| Colours | A tone for each material, or hidden |
| Clothes | Hat, woolly hat, scarf, glasses, bow, headphones, crown, flowers, or a `.glb` of yours in `/switch/MuseNX2/wear/`: made for somebody one metre tall, with the feet at 0. Each with its place, size, tilt and colour |

It is kept apart, in `dress/ID.json`, or in the character's folder if you brought it in, so that it goes with it when it is taken out. The character's own files are not touched. Your original Muse is pictures of Meta's, and has no such page.

**With a skeleton** it does everything that [ANIMATION.md](ANIMATION.md) tells, with no clip of its own.

**Without one**, or if its bones are not understood, it is moved whole, and it says so. Then these clips of its file are used, by their names: `idle`, `listening`, `thinking`, `speaking`, `sleeping`, `happy`, `surprised`, `sad`, `wave`, `walk`, `sit`, `lie`, `work`, `play`, `look` and `stretch`.

What else it looks for by its name; all of it is optional:

- **Shapes**: `blink`, `happy`, `wide`, `sad` for the eyes; `open`, `round`, `mouth-wide`, `smile`, `mouth-sad` for the mouth, which three bands of the voice drive. Meta's protocol gives no visemes.
- **Nodes**: `eyes` go before the head, and those that begin with `leaf`, `ear`, `tail` or `hair` hang from a spring.

It is drawn with OpenGL ES 2 in a context of its own that shares with SDL's, half as large again as it is seen so that its edges are smooth, and then it is one more picture for the interface. Where that cannot be, the processor draws it, and Diagnostics › *3D engine* says which.

## Your own Muse

"Original Muse" is the look of **your** Muse. A paired MuseNX2 asks the Gadget API for it (`/api/gadget/identity`), as MuseRooms and the SDK's firmware do: a picture, and videos for idle, waking and working. There are none for listening or speaking, so MuseNX2 moves the whole of it: a spring follows the voice, it leans to where it looks, takes the room's light and throws its own shadow. The first time that it arrives, it becomes the usual character.
It belongs to Meta. It is not in this repository, it stays on your card, it cannot be taken out as a ZIP, and it goes when you forget the pairing.

## Touch

The head and the body react differently, and many touches in a row differently again. A finger held on the character begins a conversation (Settings can turn it off). After four minutes alone, or two at night, it sleeps; a touch or a button wakes it. Muse can ask for an expression with `avatar.react`.

## What every character gets from the voice (0.7.0)

- The mouth is that of the sound that is heard in the room, some hundredths after it was mixed. The level is measured against the loudest of the last seconds, so a soft voice opens it too; a hole of a twentieth of a second closes it.
- A mouth shows for three pictures at least. `closed` does not wait.
- Stresses give a small nod. Sentences with clear words in Spanish or English (a greeting, an apology, a laugh, a surprise) bring `wave`, `sad`, `happy` or `surprised` for a second and a half: it looks at words, and does not understand them.
- Two more names for videos: `making` (thinking for more than 6 seconds) and `waiting` (more than 18). `milestone` is used in place of `happy` if there is one.
