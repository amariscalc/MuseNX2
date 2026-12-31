# Budgets and measures

**Only this one figure comes from a Switch 2**: 0.6.0, handheld, two minutes in *firefly-garden*, a drawn room, with no video playing: 60 pictures a second at 1920x1080, 1.2 ms to draw, worst picture 51 ms, 0.4 % over their time. The aim is 60 everywhere; with video, or with the frosted glass of 0.7.0, it is not known until somebody runs Diagnostics on a console.

| Budget | Limit | Where it is seen |
| --- | --- | --- |
| Time for each picture (thinking and drawing, without the wait for the screen) | 14 ms of 16.7 | Diagnostics › *Time for each picture* |
| Rooms and characters in memory | 320 MB | Diagnostics › *Pictures in memory* |
| Decoded pictures waiting, for each video | 4 to 5 | `FrameQueue`: it cannot grow |
| Characters kept | 20 s after they are last seen | `App::updateCast` |
| Videos open for a character | 5 | `AvatarView::update` |
| Particles for a character | 96 | `AvatarView::updateBits` |
| Things in a room | 40 | `rooms::kMostProps` |

What gives way when it is short: fewer videos at once below 45 pictures a second (three, two, one); the videos of the states open only when needed with less than 400 MB free; while the character sleeps it draws 30 times a second (Settings › *Saving at rest*); what is out of sight neither decodes nor draws.

`build/host/link-probe scenes assets/certs/ca.pem 0 FOLDER 13 22` draws every scene and says how long each took **on a computer, with SDL's software renderer**, which is of use only to compare scenes with each other: *rain-shelter* costs the most. `link-probe soak assets/certs/ca.pem 0 600` goes at random through everything and prints the memory.

## What the GPU does, and what may be used

| Way | With libounce and ounce-devkit | Here |
| --- | --- | --- |
| **OpenGL ES through SDL2** | OunceVK gives EGL and OpenGL ES; SDL2 draws over them | In use. SDL joins the shapes that follow each other with the same texture, so the drawing is made to have few changes: every glow is one 128 x 128 picture, and a stroke is one call |
| Vulkan | OunceVK too | Not used: it would mean another renderer for the same pictures. What is slow has to be measured on a console first |
| **Hardware video decoder** | `switch2/video/decoder.h`: H.264 up to 60 pictures a second, 248 million pixels a second among all, up to 8 pictures of its own | Written, automatic once its test passes on that console |
| Decoder's memory straight as a texture | `VideoFrame` gives pointers, and neither header says how to give that memory to OpenGL | Not possible with what is documented. One copy is left, the one to the texture |

Copies of a decoded picture, from the decoder to the screen:

| | 0.6.0 | 0.7.0 |
| --- | --- | --- |
| Hardware decoder | Decoder → queue → SDL's own copy (kept) → texture | Decoder → texture. Up to 5 of its 8 pictures are lent to the queue; the last ones of each turn are copied, as the decoder is emptied before it begins again |
| FFmpeg | Its picture, lent to the queue → texture, and another kept by SDL | The same, without SDL's copy, and it goes back to FFmpeg as soon as it is in the texture |

Both follow from the interfaces and compile; **neither has been measured on a console**.

## Resolution that follows the pace

`source/core/pace.h` looks at windows of 45 pictures. With more than a fifth of them late, twice in a row, the room at full screen is drawn at 85 %, 72 % and 60 % of each side, and SDL enlarges it; letters and controls are drawn after, at the screen's size. If it does not get at least 7 % faster it was not a matter of pixels: it goes back to all of them and does not insist for a minute. It goes up again after 6 calm seconds, and waits longer each time that this was too soon.

| Profile | Room | What floats | Videos at once | Pictures a second |
| --- | --- | --- | --- | --- |
| Automatic | 60 to 100 % | whole, or 60 % | up to 3 | the screen's |
| Quality | always 100 % | whole | up to 3 | the screen's |
| Saving | always 72 % | 40 % | 1 | 30, and all while a finger is down |

## The processor's part, on a computer

The time to make the shapes of each drawn room, with `-O2` and a screen of 2 x 1 pixels so that painting does not count. It only serves to compare one version with the other.

| | 0.6.0 | 0.7.0 |
| --- | --- | --- |
| study | 1.60 ms | 0.34 ms |
| hearth | 1.20 ms | 0.40 ms |
| skyline | 1.50 ms | 0.58 ms |
| moon-garden | 3.76 ms | 1.02 ms |
| far-orbit | 2.39 ms | 0.54 ms |
| rain-shelter | 5.97 ms | 0.69 ms |

The pictures of both versions differ by less than 0.6 levels of 255 on average.

## The joints (0.9.1)

What moving a character costs, and what is done to make it less: [ANIMATION.md](ANIMATION.md#what-it-costs).

## The 3D engine (0.8.0)

deko3D, the first Switch's graphics library, is not in ounce-devkit: there is no such thing for Switch 2 to build on. What there is, is OunceVK, with Vulkan, EGL and OpenGL ES. As SDL already draws with OpenGL ES on the console, the engine uses the same with a context of its own that shares its textures: one GPU, one interface, and what was there goes on as it was. Vulkan would be a second renderer for everything, and nothing measured asks for it yet.

- The body is sent to the GPU once and bent there, by the matrices of its joints; the face, small and with shapes, is bent by the processor. If the driver offers few uniforms for the joints of a model, the processor bends all of it.
- Candela 3D: 40,592 triangles, 12 joints, 11 clips, 3.4 MB. It is drawn at up to 1280 pixels of height.
- Relief of a room with `depth.png`: the picture on a net of 48 x 27, one draw.

## The rooms in three dimensions (0.9.0)

`source/model/scene.cpp`. What each picture is made of:

1. The shadow of what may be moved, 1024 x 1024. What does not move has its own baked.
2. The room under the floor, at two fifths of the size: what the waxed floor gives back. Not in *Saving*.
3. The room, its things and the window. The light is that of two baked pictures, mixed by the hour, and six lamps for what moves. What is seen small is drawn with fewer triangles, made when it is read.
4. The grains in the air, 700 for each kind: four numbers each, and the GPU works out the rest.
5. The glow of what is bright, smooth edges, and a little of dark in the corners.
6. Once more, only the part where the character stands and only what is nearer than it: so any character, also one of pictures, goes behind the sofa.

| | Triangles | On the card | Pictures of light |
| --- | --- | --- | --- |
| Aurora Loft 3D | 17,432 | 2.0 MB | 2 of 1024 x 1024 |
| Rainy Studio 3D | 24,332 | 2.7 MB | 2 of 1024 x 1024 |
| Moonlight Bedroom 3D | 10,736 | 1.5 MB | 2 of 1024 x 1024 |

The whole room follows the [resolution that follows the pace](#resolution-that-follows-the-pace). **Its pace on a Switch 2 is not known**: the test of the pace has two of these rooms, and that is what will tell. If the console could not draw one, its still pictures take its place, and the log says why.

**Vulkan** was looked at again. OunceVK gives it, and ounce-devkit links with it, but SDL draws the interface with OpenGL ES, and neither SDL's renderer nor libounce documents how a picture goes from one to the other without a copy through the processor. A second backend would be a second renderer for the interface too. With no figure from a console that says that OpenGL ES is what is slow, it is not worth what it risks; it stays out of 0.9.0.

## The test of the pace

Settings › Advanced › *Test of the pace*. It goes by itself through eight fixed situations, 7 seconds each after 2.5 to settle, and writes `/switch/MuseNX2/hardware-test.txt`: pictures a second, the slowest hundredth, thinking, drawing, the worst one, the 3D engine and the memory. Nothing in it is private. **It is the way to know this on a console**: run it once handheld and once in the dock, and send the file.

On a computer, `link-probe bench assets/certs/ca.pem 0 0` does the same; with no GPU (llvmpipe) those figures say nothing of a console.

| Profile | |
| --- | --- |
| Settings › *Performance profile* | Handheld |
| Settings › *Performance in the dock* | In the dock; by default, the same |

## The monitor

Y at full screen, or Settings › Picture: only the pace, or everything (pace, slowest hundredth, thinking and drawing, the room's resolution, draws and triangles, megabytes to the GPU, decoder, memory, delays of the speaker, the microphone and Muse), with a bar for each of the last 120 pictures. It is what to send from a console.
