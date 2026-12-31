// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

#include "model/scene.h"

namespace mnx::world {
using model::Vec3;
// A room in three dimensions, as it is in its folder: world.json, beside room.ini. Metres; y goes up, and z towards who looks.
// docs/WORLDS.md tells the format. What is not understood is left out, so that a later version's file opens too.
struct Spot {                  // where whoever lives there does something
    std::string id, what;      // what: sit, sleep, look, play, work, stand
    Vec3 at;
    float turn = 0;            // radians; 0 looks at whoever is before the screen
    float fromX = 0, fromZ = 0;
    float hands = 0;           // how high is what is worked on there: a desk; 0: nothing
    bool hasFrom = false;      // where one stands before it: a sofa is not walked over
    int thing = -1;            // of a thing that may be moved, which has it
};
struct Block {                 // nobody walks there: a rectangle on the floor
    float x = 0, z = 0, w = 0, d = 0, turn = 0;
};
struct Thing {                 // from the library, put by its owner
    std::string kind;
    Vec3 at;
    float turn[3] = {0, 0, 0};  // degrees: round the vertical, then forwards, then sideways
    float size = 1;
    bool on = true;            // what it gives of light, if it does
    float tint[3] = {1, 1, 1};
    int group = 0;
    std::string touch;         // empty: its kind's own; none, switch, spin, jump, go
};
struct World {
    std::string folder;        // of its base, light and stills
    std::string base, day, lamps;
    float scale = 6;
    float floor[4] = {-2.7f, -2, 2.7f, 2};     // x0, z0, x1, z1
    model::Camera camera;
    float window[5] = {0, 0, 0, 0, 0};
    std::string view = "city", weather;
    float glass = .1f;
    Vec3 sunWay{-.4f, .6f, -1};
    std::vector<model::Shot::Lamp> bulbs;
    std::vector<Spot> spots;
    std::vector<Block> blocks;
    float start[2] = {0, .7f};
    // What its owner changes.
    std::vector<Thing> things;
    float dayPower = 1, lampPower = 1;          // 0 to 2
    float lampTint[3] = {1, 1, 1};
    int lampsWhen = 0;                          // 0 as the hour says, 1 always lit, 2 always out
};
constexpr size_t kMostThings = 40;
bool loadWorld(const std::string& folder, World& out, std::string& error);
// Only what its owner changes, for a room of theirs that leans on another one.
bool saveChanges(const std::string& folder, const World& world);
bool loadChanges(const std::string& folder, World& world);

// The library: assets/things3d/library.json, and the .glb that its owner leaves in things3d/.
struct Kind {
    std::string id, es, en, file, touch;       // touch: switch, spin, jump, go or none
    float height = .5f;
    float w = .4f, d = .4f;                    // of the floor that it takes; 0: it is walked over, as a rug
    bool lamp = false;
    float bulb[3] = {0, 1, 0};                 // where its light is
    float color[3] = {1, .58f, .28f}, power = 1;
    std::string spot;                          // sit, sleep: it can be used so
    float seat = .45f;
    float place[3] = {0, 0, 0};                // of what is worn: where it goes by itself
    bool hangs = false;                        // on a wall or from above: it begins high
    bool mine = false;                         // its owner's
};
std::vector<Kind> loadLibrary(const std::string& assets, const std::string& mine);
const Kind* find(const std::vector<Kind>& all, const std::string& id);
bool validId(const std::string& id);
}  // namespace mnx::world
