// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <vector>

#include "rooms/props.h"

namespace mnx::rooms {
// A room is a folder with room.ini and its videos, named as MuseRooms names them: loop (always there), and connect,
// listen, think, speak and sleep if it has them, each also as NAME-night. The folder of a MuseRooms device is a room as it
// is: background.mp4, background-night.mp4 and actions/NAME.mp4.
struct Room {
    std::string id, path;
    std::string titleEs, titleEn, textEs, textEn;
    float r = .25f, g = .84f, b = .78f;        // accent
    std::map<std::string, std::string> clips;  // "loop" -> file
    std::string scene;                         // drawn by the program (ui/live_scene) in place of a video
    std::string world;                         // the folder with the world.json of a room in three dimensions (scene is then "world")
    std::string base;                          // the id of the room whose videos or scene it uses, when it has none
    float ambienceX = .5f;  // from where it sounds, 0 left to 1 right
    std::string ambience;                      // a soft sound made by the program: garden, rain, night, or none
    std::string light;                         // "": as it is; clock, warm, cool, dusk, night, accent
    float lightPower = .7f;                    // how much of it, 0 to 1
    std::string hours;                         // "": the clock's; day, dusk or night: always that time
    std::string weather;                       // "": none; sky (what there is outside), rain, snow, fog, leaves, petals, fireflies, dust, stars
    bool shadows = false;                      // its things throw one on the floor
    double hour(double now) const { return hours == "day" ? 13 : hours == "dusk" ? 19.2 : hours == "night" ? 22.5 : now; }
    static const std::vector<std::string>& lights();
    static const std::vector<std::string>& weathers();
    bool drawnAvatar = false;                  // the video has no avatar: MuseNX2 draws its own
    float avatarX = .5f, avatarY = .6f, avatarSize = .3f;  // in the video, 0 to 1; the size is of its height
    bool fromUser = false;
    std::vector<Prop> props;           // what its owner has put in it
    std::vector<std::string> actions;  // videos that play once, by name (scene.action)

    // The file for a clip. At night the night one if there is one; empty if the room has none at all.
    std::string clip(const std::string& name, bool night) const;
};

// Writes a room of the user's, made with the editor: room.ini and props.json.
bool saveRoom(const std::string& folder, const Room& room);
bool isNight(int hour);  // from 18 to 6, as in MuseRooms

bool loadRoom(const std::string& folder, Room& out, std::string& error);

struct Catalog {
    std::vector<Room> rooms;
    std::vector<std::string> problems;  // "folder: why"
    // Adds the rooms of a folder, by name. A room with the id of one already here takes its place.
    void scan(const std::string& folder, bool fromUser);
    int find(const std::string& id) const;
    // Gives to the rooms that lean on another one what it has. Those whose base is not here go to the problems.
    void settle();
};
}  // namespace mnx::rooms
