// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <vector>

#include "rooms/room.h"
#include "rooms/sky.h"
#include "ui/canvas.h"

namespace mnx::ui {
// What a room has in the air, over its picture, its things and its character: the light that its owner has chosen, which
// the lamps in it break, and what falls or floats. A room that asks for nothing is drawn as it always was.
class Atmosphere {
public:
    ~Atmosphere();
    Atmosphere() = default;
    Atmosphere(const Atmosphere&) = delete;
    Atmosphere& operator=(const Atmosphere&) = delete;

    struct Lamp {
        float x, y, radius;  // on the screen, in 1280 x 720
        Color color;         // its a: how bright
    };
    void update(double time, double hour, const rooms::Sky& sky) { time_ = time, hour_ = hour, sky_ = sky; }
    // `all` is the whole room and `seen` what is seen of it. `effects`: how much of what floats, 0 to 1. `outside`: the
    // weather falls here, and not only behind a window.
    void draw(Canvas& canvas, const rooms::Room& room, const Rect& all, const Rect& seen, const std::vector<Lamp>& lamps, bool outside, float effects, float alpha);
    // What the light of a room does to its colours. White: nothing.
    static Color light(const rooms::Room& room, double hour);
    static bool wanted(const rooms::Room& room) { return !room.light.empty() || !room.weather.empty(); }

private:
    void falling(Canvas& canvas, const Rect& r, rooms::Sky::Kind kind, float much, float effects, float alpha);
    void floating(Canvas& canvas, const Rect& r, const std::string& what, float effects, float alpha);
    SDL_Texture* map_ = nullptr;
    bool noMap_ = false;
    double time_ = 0, hour_ = 12;
    rooms::Sky sky_;
};
}  // namespace mnx::ui
