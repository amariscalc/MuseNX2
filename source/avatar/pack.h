// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <vector>

#include "media/picture.h"

namespace mnx::avatar {
// A character is a folder with avatar.json (or manifest.json) and its files: docs/AVATARS.md. Nothing in the program
// knows any of them: a new one needs no new NRO. A folder with only videos or pictures named idle, listening, thinking,
// speaking and sleeping is a character too.

// One of its animations: a video, a sheet of pictures, a GIF or loose pictures.
struct Animation {
    enum class Kind { Video, Sheet, Gif, Pictures } kind = Kind::Video;
    std::vector<std::string> files;
    int columns = 1, rows = 1, frames = 1;
    double fps = 12;
    bool loop = true;
    media::Matte matte;
};

// What moves a layer. The amount is multiplied by how much `with` is happening (0 to 1) and by a wave.
struct Motion {
    enum class What { X, Y, Rotate, ScaleX, ScaleY, Alpha } what = What::Y;
    std::string with = "always";  // always, energy, voice, a state or an expression
    float amount = 0, hz = 0, phase = 0;  // hz 0: no wave
};
// A picture of a character made of layers, which hangs from another one.
struct Layer {
    std::string name, file;
    int parent = -1;
    float x = 0, y = 0;            // its joint, in the character's canvas
    float pivotX = 0, pivotY = 0;  // the same point, in the picture
    float alpha = 1;
    std::vector<std::string> eyes, mouth, only;  // shows only with these eyes, mouths or expressions; empty: always
    std::vector<Motion> motions;
};

struct Pack {
    std::string id, path, nameEs, nameEn, author, license, textEs, textEn, preview;
    float r = .25f, g = .84f, b = .78f;
    float scale = 1;       // against the size that a room gives
    bool fromUser = false;
    int builtin = -1;      // one of Lumi's looks, which the program draws
    std::map<std::string, Animation> animations;
    std::vector<Layer> layers;
    float width = 512, height = 512;  // the layers' canvas; its feet are in the middle of its bottom
    float head = .5f;                 // from its top to here, a touch is on the head

    // The animation for a name, or for the nearest that it has. Empty when it has none.
    std::string nearest(const std::string& name) const;
    bool ready() const { return builtin >= 0 || !layers.empty() || !animations.empty(); }
};
bool loadPack(const std::string& folder, Pack& out, std::string& error);

struct Cast {
    std::vector<Pack> packs;
    std::vector<std::string> problems;
    void scan(const std::string& folder, bool fromUser);
    int find(const std::string& id) const;
};
}  // namespace mnx::avatar
