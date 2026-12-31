# Characters whose joints move (0.9.1)

## What was wrong in 0.9.0

It was looked at before anything was changed, with [`tools/audit_rig.py`](../tools/audit_rig.py), which reads a `.glb` by itself.

| Question | 0.9.0 |
| --- | --- |
| Were the joints updated in each picture? | Yes |
| Were there real clips? | Yes, 16, made by formulas |
| Did the matrices get to the card, and bend the skin there? | Yes |
| Were turns interpolated, and clips mixed? | Yes, all of it at once: never one half of the body by itself |
| **Could the character bend?** | **No.** Candela 3D had 12 bones and among them no knee, elbow, back nor neck. Each leg was one piece, and so was each arm. All of its 22,095 points followed one bone only |
| Did it walk? | Its two feet turned 33° as a compass, and the whole of it was carried along |
| Did it sit? | It was moved down 40 cm with its legs lifted, and a bow in the air took it to the seat |
| And models brought in? | Those with no clip called `walk` were rocked from side to side and carried |
| In the room | It was a flat picture put over the room, with what was nearer drawn again over it: legs could not hang before a seat |

So: the reader, the skin on the card, the mix of clips and the morph targets of the face **worked, and stay**. Walking, sitting, lying and working **were approximations**, and are gone for whoever has a skeleton.

## How it goes now

```
a movement ─► taken to this body ─► kept small ─► read ─► mixed bone by bone ─► + breath ─► pelvis, feet, gaze, hands ─► the card bends the skin
 .vrma .glb      retargeting          └────────────── ozz-animation ──────────────┘            ozz-animation's IK
```

| Piece | Where | By whom |
| --- | --- | --- |
| Which node is each bone | `model/humanoid` | This project. By the file if it is a VRM (0 or 1); by the names of Mixamo, Unreal, Blender and others if not; or by its owner |
| Retargeting | `model/animator` | This project. What each bone turns from the T pose, seen from the front, is the same for all bodies; the hips go in legs, and not in metres |
| Keeping, reading and mixing clips; layers by parts of the body; what is added; IK of two bones | `third_party/ozz-animation` | [ozz-animation](https://github.com/guillaumeblanc/ozz-animation), MIT |
| What to do and when | `model/actor` | This project |
| Where in the room | `world/life` | This project |
| Fewer triangles for what is far, and their order | `third_party/meshoptimizer` | [meshoptimizer](https://github.com/zeux/meshoptimizer), MIT |

- **Its steps go with its legs.** A turn of the walk takes it as far as those legs go, and a foot that is on the floor is held where it stepped until it leaves it. When it stops with its feet behind, it takes a small step to put them under it. To turn in its place it steps too.
- **It sits by bending.** It goes to the front of the seat, turns its back to it and sits down: its pelvis goes to the height that the seat has in the room, as near its edge as its thighs ask for, and its feet stay on the floor or hang if it is too high. The height of seats, beds and desks is measured on the room's own triangles.
- **Several things at once.** It walks with its legs and speaks with its arms; it breathes over whatever it does; its head goes to who speaks, with some of its neck and its back, and its eyes before.
- **Its hands** go to the height of the desk, to the lamp that a finger touches, and round its own head, which is bigger than that of those for whom the movements were made.

## The movements

`assets/animations/library.vrma`, 42 of them in 1 MB, in the format of [VRM Animation](https://github.com/vrm-c/vrm-specification) 1.0. `tools/render/anims.py` makes it.

| From | |
| --- | --- |
| Quaternius, [Universal Animation Library](https://quaternius.com/packs/universalanimationlibrary.html), CC0 | `walk` `stroll` `run` `sprint` `speaking` `dance` `sit_down` `sit` `sit_talk` `stand_up` `use` `pick_up` `push`, and the rest on which many of the next ones stand |
| KayKit, [Adventurers](https://github.com/KayKit-Game-Assets/KayKit-Character-Pack-Adventures-1.0), CC0 | `happy` `lie` `floor_lie_down` `floor_get_up` `floor_sit_down` `floor_sit` `floor_stand_up` |
| MuseNX2, over those | `idle` `listening` `thinking` `wave` `point` `type` `sit_type` `read` `sit_read` `stretch` `surprised` `sad` `look` `play` `turn_left` `turn_right` `lie_down` `wake_up` `sleep` `sleeping` `sit_sleep` `breathe` |

**Yours**: leave a `.vrma`, or a `.glb` with a skeleton and clips and nobody in it, in `/switch/MuseNX2/import/`, and *Avatars › Bring in*. Every character with a skeleton can do them. *Avatars › 3D style › Movements* chooses which one is each thing.

## Aurora Animation Studio

*Avatars › Animation*, for characters of three dimensions.

- **Movement**: any of them, playing or still, at a tenth of its pace or twice; the line of time, that a finger moves, with the moments in which each foot is on the floor; a second one mixed in; the bones over the character, orange for its left and blue for its right, and a ring on each foot, green when it is on the floor.
- **Bones**: which node is each one, to put right what was not understood.
- **Diagnosis**: what it lacks, how much of its skin melts between bones, how many movements it knows, and what it costs.

A model with no skeleton says so there and when it is brought in: it can be moved whole, and nothing else is claimed.

## What VRM is read, and what is not

| Read | Not read |
| --- | --- |
| The human bones of VRM 0 and 1; expressions made of morph targets; VRM Animation: bones and hips | Springs of hair and cloth (`VRMC_springBone`), twist constraints, MToon's drawn look, expressions that change a texture; expressions and gaze inside a `.vrma` |

## What it costs

Each picture, on the computer of the tests: 0.03 ms to work out all the joints of Candela 3D with one movement; some 30 ms once, in a thread apart, to take 42 movements to a body. On a Switch 2 it has not been measured: *Diagnosis* shows it there. The skin is bent by the card when the model has up to as many joints as fit in its shader (at least 34, and usually 160); more than that, by the processor.

The performance profile *Saving* works out 32 poses a second, and a character that is seen small, 24.

## What has been tested, and how

`make -f Makefile.host test`. In a computer, and **not on a console**:

- the knee of Candela 3D opens and closes 74° as it walks, and 63° as it sits down; its arms swing 34°;
- how far each turn of `walk`, `stroll`, `run` and `sprint` takes it is what the toes on the floor do under the body, within 5%;
- the same movement gives five skeletons the same shape, with less than 4° between them: names of Mixamo, Unreal and Blender, arms in A, joints turned anyhow, centimetres, and looking the other way;
- waving over a walk moves the hand and leaves the legs within 4 mm;
- seven minutes of life in each of the three rooms: a foot on the floor goes 2.2 cm at most from where it stepped, no joint jumps, and the pelvis is within 1.2 cm of the seat;
- the same files read by [cgltf](https://github.com/jkuhlmann/cgltf) say the same.
