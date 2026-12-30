# Packages: rooms and characters in and out

A package is a plain **ZIP**. One holds one room or one character, with its files at the top or inside a single folder.

- **In**: leave the ZIP files in `/switch/MuseNX2/import/` and choose Library › *Bring in a ZIP* (or the same in Avatars). Each one that comes in is renamed to `.zip.done`; if one does not, `musenx2.log` says why. What was there is never replaced: a repeated name gets a number.
- **Out**: Avatars › *Take out*, or Y in the room editor. They go to `/switch/MuseNX2/export/`. Your Muse's own look is Meta's, and is not taken out.

## How MuseNX2 knows what it is

| It has | It is | Its format |
| --- | --- | --- |
| `avatar.json` or `manifest.json` | A character | [AVATARS.md](AVATARS.md) |
| `room.ini`, `world.json`, `loop.mp4` or `background.mp4` | A room, also one of MuseRooms | [ROOMS.md](ROOMS.md) |

## `musenx2.json`

A label that MuseNX2 writes in what it takes out. It is optional: a ZIP without it comes in all the same.

```json
{"package": 1, "type": "room", "id": "my-room-1", "made_with": "MuseNX2 0.9.0", "needs": ["room:1-aurora-loft"], "title": "My room"}
```

| Field | What it is |
| --- | --- |
| `package` | The number of this format. One with a higher number than the program knows is refused, and the log says that it needs a later version |
| `type` | `room` or `avatar`. For people: the files decide |
| `needs` | What it leans on and does not carry: `room:ID`, the room whose video or scene it uses. The ones that come with MuseNX2 are always there |

Nothing of the console, of its owner or of Muse goes in a package.

## Limits

A ZIP is read as something that anybody may have made. Paths that climb or are absolute, links, encrypted entries, and sizes or sums that do not agree are refused, and nothing is left half done. The limits are in `source/core/zip.h` (`ZipLimits`). **Share only what is yours or what you may share.**
