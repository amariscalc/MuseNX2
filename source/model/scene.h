// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <memory>
#include <string>
#include <vector>

#include "model/gltf.h"

namespace mnx::model {
// The camera of a room: with a shift, what is in the middle goes to a side without turning the room.
struct Camera {
    Vec3 at{0, 1.4f, 5.7f}, look{0, 1, 0};
    float fov = .47f;       // from top to bottom, radians
    float shift = 0;        // of half a screen, to the right
    Mat4 matrix(float aspect) const;
    // Where a point of the room is on the screen, 0 to 1 from the top left, and how far. False: behind.
    bool project(Vec3 p, float aspect, float& u, float& v, float& far) const;
    // The point of the plane y = height under a point of the screen.
    bool ground(float u, float v, float aspect, float height, Vec3& out) const;
    void ray(float u, float v, float aspect, Vec3& from, Vec3& way) const;
};

// All that a picture of a room needs. The light of the room itself is baked, that of its window apart from that of its
// lamps, and here they are mixed as the hour says; what may be moved is lit as it goes, and throws its shadow.
struct Shot {
    static constexpr int kLamps = 6, kBlobs = 10;
    const Model* base = nullptr;
    const media::Picture *day = nullptr, *lamps = nullptr;
    float scale = 6;                                      // of the baked light
    Vec3 dayTint{1, 1, 1}, lampTint{1, 1, 1}, ambient;    // what each one gives now
    Vec3 sunWay{-.4f, .6f, -1};                           // towards it
    struct Lamp {
        Vec3 at, color;                                   // color: with what it gives now
        float size = 1;
    };
    std::vector<Lamp> bulbs;
    struct Thing {
        const Model* model = nullptr;
        Mat4 at;
        float on = 1;                                     // what glows in it
        Vec3 day{1, 1, 1}, lamp{1, 1, 1};                 // the light that there is where it stands
        Vec3 tint{1, 1, 1};
        bool chosen = false;
    };
    std::vector<Thing> things;
    struct Body {                                         // whoever lives there, as its joints are now
        const Model* model = nullptr;
        const Pose* pose = nullptr;
        Mat4 at;
        Vec3 day{1, 1, 1}, lamp{1, 1, 1};
    } body;
    struct Blob {                                         // what stands on the floor darkens it there
        Vec3 at;
        float radius = .3f, power = .5f;
    };
    std::vector<Blob> blobs;
    float window[5] = {0, 0, 0, 0, 0};                    // x0, y0, x1, y1 and its z; nothing if it is of no size
    int view = 0;                                         // what there is outside: 0 a city, 1 hills, 2 the sea, 3 the sky
    float hour = 12, rain = 0, snow = 0, fog = 0, flash = 0, glass = .1f, time = 0;
    float dust = .5f, fireflies = 0;
    float mirror = 1, bloom = 1;                          // 0: without them
    bool shadows = true;
    Camera camera;
    float exposure = 1;
};

// Draws a room with OpenGL ES 2, in a context that shares its textures with SDL's. As with a character (stage.h), what
// comes back is one more picture for the interface.
class Scene {
public:
    static std::unique_ptr<Scene> make(SDL_Renderer* renderer, std::string& why);  // null: only where SDL draws with OpenGL ES 2
    virtual ~Scene() = default;
    virtual SDL_Texture* draw(const Shot& shot, int width, int height) = 0;
    // Only what is nearer than `far`, with the rest transparent (its colours already multiplied): it goes over whoever stands there.
    virtual SDL_Texture* front(const Shot& shot, float far, int width, int height, const SDL_Rect& part) = 0;
    double ms() const { return ms_; }
    size_t triangles() const { return triangles_; }
    int calls() const { return calls_; }
    static SDL_BlendMode over();  // the blend for front()

protected:
    double ms_ = 0;
    size_t triangles_ = 0;
    int calls_ = 0;
};
}  // namespace mnx::model
