// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <vector>

namespace mnx::avatar {
// How its owner wants a character of three dimensions: which of its movements is which, what its face is moved with, the
// colours of its materials and what it wears. One small file for each, dress/ID.json, apart from the character's own, which
// is not touched; it goes with it when it is taken out.
struct Dress {
    std::map<std::string, std::string> clips;   // "wave" -> the name that the file gives to it; "-": none
    std::map<std::string, std::string> shapes;  // "open" -> one of its morph targets; "-": none
    std::map<std::string, std::string> bones;   // "leftUpperArm" -> the node that it is, where the file does not say; "-": none
    std::map<std::string, float> strength;      // of each part of the face: 1 as it comes
    struct Paint {
        float r = 1, g = 1, b = 1;              // it multiplies the material's
        float rough = -1, metal = -1, glow = 0; // -1: its own
        bool hidden = false;
        bool usual() const { return r == 1 && g == 1 && b == 1 && rough < 0 && metal < 0 && glow == 0 && !hidden; }
    };
    std::map<std::string, Paint> paints;        // by the material's name
    struct Wear {
        std::string what;                       // of assets/wear, or a .glb of its owner's in wear/
        std::string node;                       // where it hangs from; empty: its head, or its body
        float at[3] = {0, 0, 0}, turn[3] = {0, 0, 0}, size = 1;  // from where that kind goes by itself, in parts of its height
        float tint[3] = {1, 1, 1};
    };
    std::vector<Wear> wear;
    float turn = 0, size = 1, up = 0;           // of the whole: degrees, times, and parts of its height
    bool usual() const { return clips.empty() && shapes.empty() && bones.empty() && strength.empty() && paints.empty() && wear.empty() && turn == 0 && size == 1 && up == 0; }
    static bool load(const std::string& path, Dress& out);
    bool save(const std::string& path) const;   // one that is as usual takes the file away
};
constexpr size_t kMostWear = 6;
// What a clip or a shape is usually called in the files that are about: Mixamo, VRM, ARKit, Blender's.
std::string guessClip(const std::string& what, const std::vector<std::string>& names);
std::string guessShape(const std::string& what, const std::vector<std::string>& names);
const std::vector<std::string>& clipNames();    // those that MuseNX2 asks for
const std::vector<std::string>& shapeNames();
}  // namespace mnx::avatar
