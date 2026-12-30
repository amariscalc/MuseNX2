// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <vector>

namespace mnx::rooms {
// A room is a folder with room.ini and its videos, named as MuseRooms names them: loop (always there), and connect,
// listen, think, speak and sleep if it has them, each also as NAME-night. The folder of a MuseRooms device is a room as it
// is: background.mp4, background-night.mp4 and actions/NAME.mp4.
struct Room {
    std::string id, path;
    std::string titleEs, titleEn, textEs, textEn;
    float r = .25f, g = .84f, b = .78f;        // accent
    std::map<std::string, std::string> clips;  // "loop" -> file
    bool drawnAvatar = false;                  // the video has no avatar: MuseNX2 draws its own
    float avatarX = .5f, avatarY = .6f, avatarSize = .3f;  // in the video, 0 to 1; the size is of its height
    bool fromUser = false;
    std::vector<std::string> actions;  // videos that play once, by name (scene.action)

    // The file for a clip. At night the night one if there is one; empty if the room has none at all.
    std::string clip(const std::string& name, bool night) const;
};

bool isNight(int hour);  // from 18 to 6, as in MuseRooms

bool loadRoom(const std::string& folder, Room& out, std::string& error);

struct Catalog {
    std::vector<Room> rooms;
    std::vector<std::string> problems;  // "folder: why"
    // Adds the rooms of a folder, by name. A room with the id of one already here takes its place.
    void scan(const std::string& folder, bool fromUser);
    int find(const std::string& id) const;
};
}  // namespace mnx::rooms
