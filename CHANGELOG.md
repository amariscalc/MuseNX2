# Changelog

All of these versions are previews. 0.6.0, 0.7.0 and 0.7.1 have been run on a Nintendo Switch 2 by their owner; 0.7.2, 0.8.0 and 0.9.0 have not been reported in full, and 0.9.1 has not been run on one yet.

## 0.9.1 — Aurora Living Characters (preview)

In 0.9.0 the character was a doll that was carried about the room. [What was wrong, and what was not](docs/ANIMATION.md#what-was-wrong-in-090).

### Joints
- **Candela 3D has a body**: hips, a back of three, neck, shoulders, elbows, wrists, knees, ankles and toes, and a skin that melts between them. It had 12 bones and none of those.
- **42 movements**, of people (Quaternius and KayKit, CC0) and made here over them: walking, running, turning, sitting down and getting up, lying down and waking, speaking, listening, thinking, waving, pointing, typing, reading, dancing, stretching…
- **ozz-animation** keeps them, reads them and mixes them, by parts of the body and one over another, and takes hands and feet to their place.
- **Any humanoid does them**: a `.vrm`, or a `.glb` with the names of Mixamo, Unreal, Blender and others. Movements as `.vrma` or `.glb` can be brought in.

### In the room
- It is drawn inside it, with its depth and its shadow, and no longer over it.
- Its feet stay where they step. It sits by bending its knees where the seat ends, at the height that the seat has; it types at that of the desk; it reads a book; and it goes and touches with its hand the lamp that a finger touches.
- It walks while it speaks, breathes while it sits, and looks at who talks with its eyes, its head and its back, in that order.

### To see it
- **Aurora Animation Studio** (*Avatars › Animation*): bones over the character, the line of time with each foot's steps, pace, two movements mixed, which node is each bone, and a diagnosis.
- How strong each part of the face is. A model with no skeleton says so.

### Under it
- meshoptimizer makes the shapes for what is far, which were rough. VRM's bones and expressions, nodes with a matrix, and more shapes and pictures are read.

## 0.9.0 — Aurora Interactive World (preview)

### Writing to Muse
- **A chat over the room**, with the requests of the SDK's own Linux client: the console's keyboard, the answer as it is being written, what came before, and side conversations. `−` or ▲ at full screen, or its button in Rooms.
- **From writing to talking and back without losing the thread**: a call begins in the conversation that is open, and what Muse says in it stays written there.
- It waits for a Muse that sleeps, and for the network. What could not go says so and has its button: **nothing is sent twice by itself**.
- What is kept on the card is encrypted, and can be left out, or erased one at a time.

### Rooms in three dimensions
- **Aurora Loft 3D, Rainy Studio 3D and Moonlight Bedroom 3D**, drawn as they go: baked light that follows the hour, lamps that a finger lights, moving shadows, a floor that gives back the room, grains of dust, and a window with its city, its hills and its weather. The camera turns with two fingers or the right stick.
- **The character lives there.** It walks round the furniture, sits, looks out, works, plays, and goes to bed; it leaves it all to listen to you, and then goes back. It goes where a finger says. What it does by itself, what you ask and what Muse asks are three different things, and each says which it is.
- **Aurora Creator**: 23 things and your own `.glb`; three axes, size, groups, arranging, guides, lights, camera, points of interaction, 80 steps back, a draft that keeps itself, ZIP out and in. [The format](docs/WORLDS.md).

### Characters
- **Bring in a `.glb`, `.gltf` or `.vrm` as it is**: it becomes a character, with its movements and its mouth known by their names.
- **The studio**: turn it, come near, size and place, which clip is each movement, which shape each part of the face, colours, and clothes. Candela 3D has 16 clips now.
- Relief and roughness of the models' own pictures.

### Companion
- **The desk**, ▼: today, timers, alarms, notes, work and rest, and four faces for the clock. A good morning and a good night. It opens as it was left. Alarms only sound with MuseNX2 open, and what fell meanwhile is told when it comes back.
- Muse can set a timer or a note, send the character somewhere and light the lamps, by the SDK's commands.

### Interface
- Rooms has a strip with the ones at each side, alive, and buttons for writing and for the creator. The volume of the voice, the room and the ambience, apart.

### Under it
- The test of the pace has two of the new rooms. New tests of the rooms, the ways through them, who lives there, the chat, the desk and the files of all of it, whole and broken.
- The bridges have not changed: those of 0.7.0 go on. Vulkan was looked at again, and [why it waits](docs/PERFORMANCE.md#the-rooms-in-three-dimensions-090).

## 0.8.0 — Aurora Living Companion (preview)

### Muse, without opening the app on the phone
- **It wakes your Muse by itself.** The 502 was Muse's virtual machine asleep. The request that wakes it (`/vm/wake`, the SDK's) was cancelled by the link that had just fallen; now it goes first and is waited for, within the limits of the service. A conversation that finds it asleep waits, and goes on.
- *Muse* shows the phases of the connection and where it stops, and keeps the last steps for the report.
- Your Muse's look asks only for what has changed, can be brought up to date by hand, and each character says whose it is: your account's, brought in, or MuseNX2's.

### A living character
- **3D characters**: glTF 2.0 with skeleton, shapes, materials and light, drawn by the GPU, or by the processor where it cannot. **Candela 3D** is the first. The characters of pictures and videos stay.
- Movements that melt into each other, eyes that go before the head, leaves with their own weight, small gestures that do not repeat, calmer at night, and a mouth with the shape of the sound.

### Rooms
- **Relief**: the three rooms made in 3D move by depth with the look, the finger and a slow breath.
- The ambient sound comes from its place in the room, and Muse's voice from where the character stands.
- Editor: a shelf with every thing drawn, groups, four ways to arrange, and guides that catch.
- **Muse can touch the things of the room** (`room.things`, `room.touch`), through the SDK's commands.

### Companion
- A touch shows quick controls: talk, silence, volume, another room, settings. They leave by themselves. The light goes down at night.

### Sound
- Sensitivity of the microphone, automatic or by hand, with a meter while you speak; which microphone; and which output the console is using.

### Under it
- A profile of performance for the dock. A **test of the pace** of one minute that writes `hardware-test.txt`.
- Muse › X says how to use each kind of bridge, step by step. The bridges have not changed: those of 0.7.0 go on.
- The way out is tested in the middle of a conversation, a video, a reconnection and a wake.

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
