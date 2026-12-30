# Characters

A character is a folder in `/switch/MuseNX2/avatars/`, or a ZIP of it in `/switch/MuseNX2/import/` (Avatars › Bring in a ZIP). No new NRO is needed, and any character goes in any room.

**Use only what is yours or what its license lets you use.** MuseNX2 comes with its own characters only, and does not check what you bring in.

## The short way

A folder with `idle.mp4`, and if you have them `listening`, `thinking`, `speaking`, `sleeping`, `connecting`, `happy`, `surprised`, `sad` and `wave` (MP4, GIF or PNG), is a character. What is missing falls back to `idle`. A video's plain background is taken out from its edges inwards.

`tools/make_avatar.py` makes the ZIP on a computer out of what you have, and keeps the transparency of PNG, GIF, WebP, ProRes or VP9.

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

`layers` in place of `animations` makes a character that blinks, breathes and moves its mouth with the real sound, at the screen's own pace and with no decoder. `assets/avatars/candela` is one, and `tools/make_candela.py` draws it.

Each layer has `name`, `image`, `parent` (it must come before), `x` and `y` (its joint in the canvas), `pivot_x` and `pivot_y` (the same point in the picture), `alpha`, and:

- `eyes`: shows only with `open`, `closed`, `wide`, `up`, `sad` or `happy`. `mouth`: `closed`, `small`, `open`, `wide`, `o`, `happy`, `sad`, `sleep`. `only`: with a state or an expression.
- `motions`: `{"what": "rotate", "amount": 5, "hz": 0.4, "phase": 0, "with": "listening"}`. `what` is x, y, rotate, scale_x, scale_y or alpha; `with` is always, energy, voice, a state or an expression. With no `hz` it holds.

3D models are not supported: SDL's renderer has no depth. Render them to a video or to a sheet.

## Your own Muse

"Original Muse" is the look of **your** Muse. A paired MuseNX2 asks the Gadget API for it (`/api/gadget/identity`), as MuseRooms and the SDK's firmware do: a picture, and videos for idle, waking and working. There are none for listening or speaking, so MuseNX2 moves the whole of it with the voice.
It belongs to Meta. It is not in this repository, it stays on your card, it cannot be taken out as a ZIP, and it goes when you forget the pairing.

## Touch

The head and the body react differently, and many touches in a row differently again. A finger held on the character begins a conversation (Settings can turn it off). After four minutes alone, or two at night, it sleeps; a touch or a button wakes it. Muse can ask for an expression with `avatar.react`.
