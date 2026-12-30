# Changelog

None of these versions has been run on a Nintendo Switch 2 yet: all are previews. What was tried, and how, is in each release's `test-results.txt`.

## 0.7.2 (preview)

The way out. On a Switch 2, 0.7.x could stay still after `+`, and hbmenu did not open again until the console was restarted.

- **The console's decoder gets every picture back before it is closed.** The ones that were on their way to the screen were kept, against what libounce asks: with a made-up decoder that counts them (`make -f Makefile.host decoder`), 295 in 60 rooms left; now none.
- **Closing from HOME ends the program as the console expects**, in place of going back to the loader. It asks for the time to do it well (`appletLockExit`).
- **It cannot stay there for ever**: each step of the way out is written in `musenx2.log` before it is taken, and if all of them pass 9 seconds, the program ends as a process and the console takes everything back.
- SDL's audio for the console waited with no limit (`UINT64_MAX`) for a speaker that may have been stopped, and looked at a buffer that does not exist (`tools/patches`). The first build makes SDL, FFmpeg and Mbed TLS again.
- The memory in use comes now from libounce's own allocator. What 0.7.1 did for it had no effect.

## 0.7.1 (preview)

After seeing 0.7.0 on a Switch 2, where videos, the original Muse, the frosted glass and the weather work.

- **Characters with white on them come out whole.** Muse's own look comes on a plain white background, and a white belly that touches the edge of the picture was taken for it. The background is now walked from the top and the sides, by wide paths only, and each picture remembers the last one, so that nothing opens and closes inside the character.
- When much of the character is nearly white, its version on black, which the account offers too, is asked for.
- **A mouth for characters of one piece.** Muse's clips have none that speaks. In *Avatars › Size and place › Mouth when it speaks*, touch where it is: it is found again in each picture, moves with the head and opens with the sound of the voice.
- *Settings › Conversation › Tone of Muse's voice*: from -6 to +8 semitones. It is a change of tone made in the console, and imitates nobody; which voice it is, is still chosen in the Muse app.

## 0.7.0 — Aurora Companion

### Conversation
- **Interrupt Muse by speaking.** The echo canceller learns how much of the speaker is left in the microphone, and whoever speaks over it stops Muse, whose server gets what they had already said. It can be turned off.
- Noise reduction for steady noise (SpeexDSP), automatic, on or off.
- A conversation that ended less than ten minutes ago goes on where it was.
- Leaving Companion no longer ends a conversation that had begun before it.
- With push-to-talk the microphone is closed until the button is held.
- A long reply that arrives all at once after a stop of the network waits, and does not end the call.
- A thread of light at the foot of Companion says who speaks, that Muse is thinking, or that the call is on its way.
- What calls in Companion has to sound like a voice, and not only be loud.

### Characters
- The mouth follows what is heard, and not what has just been mixed; it opens as much with a soft voice, closes between syllables and does not tremble.
- Each state comes in at its own pace; stresses of the voice move the head; the sentences that Muse says may bring a face.
- Your Muse: the three other clips of the SDK (`making_something`, `waiting_for_subagents`, `milestone_level_up`), if yours has them.

### Bluetooth
- The console's own radio is a state machine that tries twice, watches a phone that says nothing or takes nothing, and announces itself again.
- **Automatic**: the console first; a bridge whose code is known, or that shows up later, takes over while no phone is there. A console that could not is remembered until the next version or firmware.
- The full test tries to make a server without announcing it, and says at which step it stopped.
- The report no longer says that libounce cannot notify.

### Mended with the first report from a real console (0.6.0, firmware 20.0.0)
- **No video opened on the console.** FFmpeg took `sdmc:/` and `romfs:/` for protocols, so neither the original Muse's clips nor the rooms with a video were seen. The file is now read by MuseNX2 itself, and a test opens one under a folder called `sdmc:`. That it is seen on the console is still to be confirmed there.
- The memory in use was always the whole of it, as the heap takes it all at the start; so the clips of the states were never kept ready.
- To hang up before Muse answers is no longer an error, and the report says how far the call had come.

### Look
- The room fills the home screen, with the hour in thin figures, and a card of **frosted glass** that blurs what is really behind it. The panels of the other sections are of the same glass. With the saving profile it is a plain dark pane.
- **Winter Lounge** (day and night), **Rainy Attic** and **Glasshouse**: rooms modelled and rendered in 3D (Blender), with snow, rain or pollen composed behind or before the window, in loops with no cut, 1080p30.
- **Candela in wool**: a character with joints whose 29 layers are rendered in 3D, strand by strand. It is who stands in until your Muse arrives; the drawn Candela and Lumi are still there.
- The scripts that make all of it are in `tools/render`.

### Picture
- Rooms at a lower resolution when the screen's pace is lost, only if it helps, with letters and controls always sharp. Profiles: automatic, quality and saving.
- The hardware decoder lends its pictures to the texture without copying them; textures of video no longer keep a second copy in memory.
- Glows are one picture and strokes go in one call: making a drawn room's shapes takes 4.5 times less processor on a computer.
- PNG, JPEG and GIF are read in a thread, and go to the GPU a few megabytes at a time.
- A monitor: pace, slowest hundredth, resolution, draws, memory, delays, and a graph of the last two seconds.

### Rooms
- Light (of the hour, warm, cool, dusk, night, the room's colour) that lamps and candles break; shadows; a fixed time; rain, snow, fog, leaves, petals, fireflies, motes and sparks.
- The weather outside: made up, or that of your town (Open-Meteo, off until you write one).
- Six more things: a window with the real sky, a lantern, a neon sign, an aquarium, a radio and a fountain. A touch may change the weather or the sound.
- The library shows the chosen room alive, with its character. [Packages](docs/PACKAGES.md) have a label.

### Interface
- Settings in four groups; a mark that glides between options; sections that come from their side; lists that go on when a finger leaves them with speed; a finger from the left edge goes back; the cross repeats when it is held.
- The opening is a second shorter, and its mark flies to its corner.

### Diagnosis
- A summary with seven areas, each with what to do. New: speed and room of the card, the console's own Bluetooth server, whether the microphone hears the speaker, and the time that it takes to open.
- A watchdog writes in the log that the program has stopped and in the middle of what.

## 0.6.0 — Native Connectivity & Stability
Companion; the console's own radio as an experiment; Android and macOS bridges; a board that forgets the Wi-Fi; safe start; two serious faults corrected ([review](docs/AUDIT.md)).

## 0.5.0 — Aurora Experience
Characters with keys, springs, particles and light; seven drawn rooms; the editor with things and undo; bridges found by a code; profiles; demonstration.

## 0.4.0
Characters apart from rooms, library, editor, personality, your own Muse's look.

## 0.3.0
Voice conversations, scenes made by Muse, the ESP32-S3 bridge.

## 0.2.0
The link to Muse, encrypted vault, pairing through a bridge, one script to build.

## 0.1.0
Animated rooms, avatar and interface.
