# Rooms and the editor

## The editor

Library › X on a room. A room of MuseNX2's is not changed: a new one leans on it. **Plain Room** is a wall and a floor in the colour that you choose, to begin from nothing.

- **Room**: background, name, colour, character, size, place and ambient sound.
- **Things** (+): twelve kinds that MuseNX2 draws, and your own pictures (PNG or JPEG in `/switch/MuseNX2/props/`). Each has size, turn, opacity, layer (behind or before the character), order, movement, and what it does when it is touched: nothing, on and off, a jump, a spin, a greeting, or beginning a conversation.
- One finger drags; two make it bigger and turn it. L undoes and R does it again, up to 60 steps.
- The draft is kept on the card every two seconds. If MuseNX2 closes, Library › *Go on* brings it back.
- X saves. Y takes the room out as a ZIP in `/switch/MuseNX2/export/`, with its pictures.

## The files

`rooms/NAME/room.ini`, with `loop.mp4`, or `base = ID` (the videos or the scene of another room), or `scene = NAME`. The scenes: `study`, `hearth`, `skyline`, `moon-garden`, `far-orbit`, `rain-shelter`, `blank-hour`, `plain`.
`ambience`: `garden`, `rain`, `night`, `fire`, `city`, `space` or `none`; all are made by the program.

`props.json`, up to 40 things:

```json
{"format": 1, "props": [ {"kind": "lamp", "x": 0.25, "y": 0.6, "size": 0.3, "turn": 0, "alpha": 1, "front": false, "moves": "still", "touch": "switch"},
                         {"kind": "image", "image": "mine.png", "x": 0.7, "y": 0.3, "size": 0.2} ]}
```

`kind`: plant, lamp, clock, picture, candle, cushion, rug, shelf, lights, mobile, vase, table or image. `moves`: still, sway, float, spin, pulse. `touch`: none, switch, jump, spin, talk, wave.
**Use only pictures that are yours or that you may use.**
