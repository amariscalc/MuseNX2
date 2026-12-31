# Rooms in three dimensions

A room whose folder has `world.json` is drawn as it goes, with OpenGL ES 2, and whoever lives in it moves about. The ones of videos, of drawings and of the editor go on as they were: [ROOMS.md](ROOMS.md).

| Comes with MuseNX2 | |
| --- | --- |
| Aurora Loft 3D | Brick, a sofa, records to play and a city behind the glass |
| Rainy Studio 3D | A desk with its screen, a neon heart, and the rain on the window |
| Moonlight Bedroom 3D | A bed under small stars, a telescope, and the moon over the hills |

All three are made by [`tools/render/rt_rooms.py`](../tools/render/rt_rooms.py), their furniture by `rt_things.py` and the clothes by `rt_wear.py`, with Blender as a module: `pip install bpy opencv-python-headless numpy`, and some seven minutes for each room on two cores.

## In the room

| | Touch | Controllers |
| --- | --- | --- |
| Send the character somewhere | A finger on the floor, the sofa or the bed | |
| Lamps, things, the weather | A finger on a lamp, on a thing, on the window | |
| Turn the camera, and near or far | Two fingers | Right stick |

## Who lives there

With *Settings › Picture › The character moves about the room* it walks, sits, looks out of the window, works, plays and sleeps. What it chooses depends on the hour, it does not do the same thing twice in a row, and it goes round what stands on the floor. When you talk or write to it, or touch it, it leaves what it was doing and comes; four seconds after you end, it goes back to it. With nobody there for a while it goes to bed.

**This is MuseNX2's, and not Muse's.** Muse does not know what the character does unless it asks (`avatar.places`, which says whether it goes by itself, because its owner asked, or because Muse did), and may send it somewhere with `avatar.go`. What Muse asks for goes before its own ideas, and what you do before both.

**With a skeleton** ([how](ANIMATION.md)) it is drawn inside the room, with its depth and its shadow. It walks with its legs and turns by steps, sits where the seat ends, lies down in the bed and gets up from it, types at the height of the desk, reads a book and dances. A lamp or a thing that a finger touches, it goes and touches with its hand.

Characters of pictures, and your own Muse, walk in small hops: they have no legs to move. A model with no skeleton is moved whole.

## Aurora Creator

The cube under the room's name in Rooms, or Library › X. The room fills the screen and is seen as it will be.

- **Things**: 23 of the library, and your own `.glb` in `/switch/MuseNX2/things3d/` (60,000 vertices each). They are dragged over the floor, on which squares of half a metre and a line show what they catch on; those that hang go along the wall. Two fingers change their size and turn them; the panel turns them in the three axes, raises them, dyes them, groups them, and says what they do when they are touched.
- **Arrange**: in a row, at the same distance, facing the same way, or against the wall.
- **Interaction points**: a place where the character stands, looks, sits, sleeps, works or plays. They are only seen here.
- **Light**: how much comes from the window and the lamps, the colour of these, and when they are lit; and the room at other hours and with other weather, to look.
- **Camera**: where it is, where it looks and its angle.
- 80 steps back and forth. *Save* makes a room of yours that leans on the one that you began from, which does not change. What you do is kept every few seconds, and comes back if the console goes off in the middle. *Take out as ZIP*, in a room of yours that has just been opened here, leaves it in `/switch/MuseNX2/export/`.

## The files

`room.ini` is that of any room. `world.json`, in metres, with *y* up and *z* towards whoever looks:

```json
{ "format": 1, "base": "room.glb", "light": {"day": "day.jpg", "lamps": "lamps.jpg", "scale": 6},
  "floor": [-2.75, -2.05, 2.75, 1.75], "start": [0.55, 0.75],
  "camera": {"at": [0, 1.42, 5.7], "look": [0, 1.02, -0.4], "fov": 27},
  "window": [-2.55, 0.62, 1.0, 2.42, -2.36], "view": "city", "glass": 0.1, "sun": [-0.42, 0.62, -1],
  "lamps": [ {"at": [0.62, 1.55, -1.98], "color": [1, 0.58, 0.28], "size": 1} ],
  "spots": [ {"id": "sofa", "do": "sit", "at": [-1.25, 0.5, -1.42], "turn": 0, "from": [-1.95, -0.95]} ],
  "blocks": [ [-1.25, -1.62, 2.2, 0.9, 0] ] }
```

| | |
| --- | --- |
| `base` | A `.glb` ([what is read](AVATARS.md#3d-models)). Its second coordinates (`TEXCOORD_1`) are its place in the pictures of light |
| `light` | The light that arrives, without the colour of the things: that of the window and that of the lamps apart. Each value is the root of the light over `scale`. The hour, the weather and the switch mix them. Without them, the room is lit as what is moved |
| `floor` | Where one walks: x0, z0, x1, z1 |
| `window` | x0, y0, x1, y1 and its z. What is behind is made by the GPU: `city`, `hills`, `sea` or `sky`, with its hour, stars, moon, clouds, rain, snow, fog and storm |
| `lamps` | Up to 6. Touching one lights them all, or puts them out |
| `spots` | `do`: `sit`, `sleep`, `look`, `play`, `work`, `read`, `dance` or `stand`. `turn` in degrees, 0 looks at the screen. `from`: where one stands before it. `hands`: how high its hands go; without it, that of the desk that is there. The height of a seat is measured on the room |
| `blocks` | What is not walked over: x, z, width, depth, turn in radians |
| `things` | As in `changes.json` |
| `still-day.jpg`, `still-night.jpg` | What is shown in small, and whole where the room cannot be drawn |

A material whose glTF `extras` have `"mirror": 0.35` gives back that much of the room, as a waxed floor.

`changes.json` is what its owner has changed, beside the `room.ini` whose `base` names the room:

```json
{ "format": 1, "camera": {}, "light": {"window": 1, "lamps": 1, "when": 0, "tint": [1, 1, 1]},
  "things": [ {"kind": "lantern", "at": [1.2, 0, -0.5], "turn": [45, 0, 0], "size": 1, "group": 0, "tint": [1, 1, 1], "touch": "switch", "on": true} ] }
```

**For later versions**: what is not understood is left out, and the rest opens. A file with `format` 2 or more is not opened by this one, and the log says so. No name may go out of the room's folder. Limits: 200,000 vertices and 48 MB for a room, 40 things.
