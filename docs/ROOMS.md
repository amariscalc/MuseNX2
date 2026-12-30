# Rooms and the editor

## The editor

Library › X on a room. A room of MuseNX2's is not changed: a new one leans on it. **Plain Room** is a wall and a floor in the colour that you choose, to begin from nothing.

- **Room**: background, name, colour, character, size, place, ambient sound, light and how much of it, time of the day, what is in the air, and shadows.
- **Things** (+): eighteen kinds that MuseNX2 draws, and your own pictures (PNG or JPEG in `/switch/MuseNX2/props/`). Each has size, turn, opacity, layer (behind or before the character), order, movement, and what it does when it is touched: nothing, on and off, a jump, a spin, a greeting, beginning a conversation, the next weather, or the room's sound on and off.
- One finger drags; two make it bigger and turn it. L undoes and R does it again, up to 60 steps.
- The draft is kept on the card every two seconds. If MuseNX2 closes, Library › *Go on* brings it back.
- X saves. Y takes the room out as a ZIP in `/switch/MuseNX2/export/`, with its pictures.

## The files

The rooms made in 3D come from `tools/render`: `kit.py` has the materials and the furniture, `winter.py`, `attic.py` and `garden.py` render what is inside with the window empty, and `room_film.py` puts the outside, what falls and the loop. With `pip install bpy` (Python 3.13), about four minutes a picture on two cores.

`rooms/NAME/room.ini`, with `loop.mp4`, or `base = ID` (the videos or the scene of another room), or `scene = NAME`. The scenes: `study`, `hearth`, `skyline`, `moon-garden`, `far-orbit`, `rain-shelter`, `blank-hour`, `plain`.
`ambience`: `garden`, `rain`, `night`, `fire`, `city`, `space` or `none`; all are made by the program.

From 0.7.0, all optional; without them a room is as it always was:

| `room.ini` | Values |
| --- | --- |
| `light` | `clock` (follows the hour), `warm`, `cool`, `dusk`, `night`, `accent` (the room's colour). It covers everything, and the lamps, candles, lanterns, neon signs, aquariums and windows of the room break it |
| `light_power` | 0 to 1; 0.7 |
| `hours` | `day`, `dusk` or `night`: it is always that time |
| `weather` | `sky` (what there is outside), `rain`, `snow`, `fog`, `leaves`, `petals`, `fireflies`, `dust`, `stars`. In a room with a *window*, or with one in its drawing, rain and snow fall behind it |
| `shadows` | `1`: its things throw one on the floor |

`sky` is made up, and changes every two hours, unless Settings › General › *Your town's weather* is on.

`props.json`, up to 40 things:

```json
{"format": 1, "props": [ {"kind": "lamp", "x": 0.25, "y": 0.6, "size": 0.3, "turn": 0, "alpha": 1, "front": false, "moves": "still", "touch": "switch"},
                         {"kind": "image", "image": "mine.png", "x": 0.7, "y": 0.3, "size": 0.2} ]}
```

`kind`: plant, lamp, clock, picture, candle, cushion, rug, shelf, lights, mobile, vase, table, window, lantern, neon, aquarium, radio, fountain or image. `moves`: still, sway, float, spin, pulse. `touch`: none, switch, jump, spin, talk, wave, weather, sound.
To share a room: [PACKAGES.md](PACKAGES.md).

**Use only pictures that are yours or that you may use.**
