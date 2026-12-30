// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

namespace mnx::rooms {
// A thing that somebody has put in a room with the editor: one that MuseNX2 draws, or a picture of theirs.
struct Prop {
    std::string kind = "plant";  // one of kinds(), or "image"
    std::string file;            // of an image: in the room's folder, or in /props while the room is a draft
    float x = .5f, y = .5f;      // its middle, in the room, 0 to 1
    float size = .2f;            // its height, of the room's
    float turn = 0;              // degrees
    float alpha = 1;
    bool front = false;          // before the character
    int group = 0;               // those of the same number move together; 0: by itself
    std::string moves = "still"; // still, sway, float, spin, pulse
    std::string touch = "none";  // none, switch, jump, spin, talk, wave, weather (the next one), sound (the room's, on and off)
};
constexpr size_t kMostProps = 40;
const std::vector<std::string>& propKinds();
const std::vector<std::string>& propMoves();
const std::vector<std::string>& propTouches();
// props.json. A missing file is no props; what is not right in it is left out.
std::vector<Prop> loadProps(const std::string& folder);
bool saveProps(const std::string& folder, const std::vector<Prop>& props);
}  // namespace mnx::rooms
