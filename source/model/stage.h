// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <memory>

#include "model/gltf.h"

namespace mnx::model {
// The light of the room where a model stands.
struct Light {
    Vec3 from{-.45f, .75f, .9f};                 // where the main one is
    Vec3 key{1.9f, 1.8f, 1.65f}, sky{.52f, .58f, .70f}, floor{.34f, .28f, .24f}, rim{.7f, .8f, 1.f};
};
struct Eye {
    Vec3 at{0, 0, 4}, to;
    float height = 2;  // what fits, from top to bottom, at `to`
    float fov = .42f;
};

// Draws a model into a texture with its transparency, that the rest of MuseNX2 shows as any other picture.
class Stage {
public:
    virtual ~Stage() = default;
    virtual const char* name() const = 0;
    // The texture belongs to the stage, and is good until the next draw. Null when it cannot.
    virtual SDL_Texture* draw(SDL_Renderer* renderer, const Model& model, const Pose& pose, const Light& light, const Eye& eye, int width, int height) = 0;
    double ms() const { return ms_; }  // the last one, of this processor
    // With the GPU when SDL draws with OpenGL ES 2, as on the console; otherwise in the processor, smaller. A context of its
    // own, that shares its textures with SDL's: neither sees the state of the other.
    static std::unique_ptr<Stage> make(SDL_Renderer* renderer, bool gpu = true);

protected:
    double ms_ = 0;
};
}  // namespace mnx::model
