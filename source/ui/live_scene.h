// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "rooms/sky.h"
#include "ui/canvas.h"

namespace mnx::ui {
// A room that is drawn and not played: it follows the clock on the wall, moves at the screen's own pace, takes no
// decoder, and answers a finger. `scene = study` in room.ini asks for one.
class LiveScene {
public:
    virtual ~LiveScene() = default;
    // The place where it is seen, 16:9 in a room's own measures (1280x720). `time` in seconds, `hour` with its minutes.
    virtual void update(double time, double hour) = 0;
    virtual void draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) = 0;
    // The light that whoever stands there gets: its colour, and the side it comes from, -1 left to 1 right.
    struct Light {
        Color tint;
        float side = 0;
    };
    virtual Light ambient() const { return {}; }
    // The weather outside: rooms::Sky. True when it has a window, or is out of doors, and shows it by itself.
    virtual bool setSky(const rooms::Sky&) { return false; }
    virtual void setAccent(Color) {}  // the room's own colour, for the scenes that are painted with it
    // A finger at (u, v), 0 to 1. The name of what it touched, or empty.
    virtual std::string touch(float u, float v) = 0;
    static std::unique_ptr<LiveScene> make(const std::string& name);  // null: there is none with that name
    static const std::vector<std::string>& names();
};
}  // namespace mnx::ui
