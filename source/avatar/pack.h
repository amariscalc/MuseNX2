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
    std::string with = "always";  // always, energy, voice, low, mid, high, gaze_x, gaze_y, a state or an expression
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
    float spring = 0, damping = 6, follow = 1, swing = 40;  // spring 0: rigid. Otherwise it comes behind its parent
    float bend = 0, bendHz = .3f;                           // degrees that it curves along its length, and how often
    std::string bendWith = "always";
    float depth = 0;                                        // pixels that it moves as the character looks around
};

enum class Ease { Linear, Smooth, In, Out, Back, Bounce, Hold };
struct Key {
    float at = 0, value = 0;
    Ease ease = Ease::Smooth;  // how it gets here from the one before
};
struct Track {
    int layer = 0;
    Motion::What what = Motion::What::Rotate;
    std::vector<Key> keys;
};
// An animation of the joints, by keys. It adds to the motions, and blends in and out.
struct KeyClip {
    std::string name, with;  // the state or expression that begins it
    float seconds = 1, blend = .18f;
    int priority = 0;
    bool loop = false, hold = false;  // hold: it stays in its last key while its expression lasts
    std::vector<Track> tracks;
};
// Small things that come out of a character.
struct Emitter {
    std::string shape = "spark", with = "happy", file;  // spark, heart, note, bubble, star, leaf, z, or a picture
    float rate = 4, life = 1.4f, size = 18, x = 0, y = 0, spread = 40;
    float speedX = 0, speedY = -60, gravity = 0, turn = 0;
    float r = 1, g = 1, b = 1;
    int layer = -1;  // from where; -1: the canvas
};
struct Shadow {
    enum class Kind { Shape, Oval, None } kind = Kind::Shape;
    float alpha = .34f, wide = .36f;
};

struct Pack {
    std::string id, path, nameEs, nameEn, author, license, textEs, textEn, preview;
    float r = .25f, g = .84f, b = .78f;
    float scale = 1;       // against the size that a room gives
    bool fromUser = false;
    int builtin = -1;      // one of Lumi's looks, which the program draws
    std::map<std::string, Animation> animations;
    std::vector<Layer> layers;
    std::vector<KeyClip> clips;
    std::vector<Emitter> emitters;
    Shadow shadow;
    bool trim = false;     // the empty space around its pictures does not count for its size
    bool presence = false;  // of one piece, with no mouth: the voice moves it more, and a light goes round it
    float bounce = 1;      // how much a video or a picture moves as a whole, 0 to 2
    std::string model;     // a .glb: a character in 3D, whose clips have the names of the states and expressions
    float width = 512, height = 512;  // the layers' canvas; its feet are in the middle of its bottom
    float head = .5f;                 // from its top to here, a touch is on the head

    // The animation for a name, or for the nearest that it has. Empty when it has none.
    std::string nearest(const std::string& name) const;
    bool ready() const { return builtin >= 0 || !model.empty() || !layers.empty() || !animations.empty(); }
};
bool loadPack(const std::string& folder, Pack& out, std::string& error);

struct Cast {
    std::vector<Pack> packs;
    std::vector<std::string> problems;
    void scan(const std::string& folder, bool fromUser);
    int find(const std::string& id) const;
};
}  // namespace mnx::avatar
