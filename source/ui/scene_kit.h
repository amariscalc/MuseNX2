// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "ui/figures.h"
#include "ui/live_scene.h"

namespace mnx::ui {
inline Color rgb(int v, float a = 1) { return {float(v >> 16 & 255) / 255, float(v >> 8 & 255) / 255, float(v & 255) / 255, a}; }
inline float part(float v) { return v - std::floor(v); }
inline float chance(int i, int salt) { return part(std::sin(float(i) * 127.1f + float(salt) * 311.7f) * 43758.547f); }

// What MuseNX2's drawn rooms share: a stage of 1280x720 in its own measures, the light of the hour, weather, switches
// that come and go little by little, and things that several have.
class Stage : public LiveScene {
public:
    void update(double time, double hour) final;
    void draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) final;
    Light ambient() const override { return {day_, 0}; }
    void setAccent(Color c) final { accent_ = c; }

protected:
    enum Weather { Clear, Rain, Snow };
    struct Switch {  // a thing that a finger turns on and off, or that is touched and settles
        float v = 0, speed = 5;
        bool on = false;
    };
    virtual void step(float) {}      // dt
    virtual void paint() = 0;
    // The colour of the light: by default, that of the hour.
    virtual Color daylight() const { return mix(mix(rgb(0xFFFFFF), rgb(0xFFC79A), std::min(1.f, dusk()) * .7f), rgb(0x5C68A0), night() * .82f); }

    float X(float x) const { return r_.x + x * s_; }
    float Y(float y) const { return r_.y + y * s_; }
    Color C(Color c) const { return {c.r * l_, c.g * l_, c.b * l_, c.a * a_}; }
    Color lit(int c, float lamp = 0) const;  // a thing's colour in the light that there is; lamp: how near it has one
    void box(float x, float y, float w, float h, Color top, Color low, float radius = 0);
    void box(float x, float y, float w, float h, Color c, float radius = 0) { box(x, y, w, h, c, c, radius); }
    void oval(float x, float y, float rx, float ry, Color in, Color out) { c_->ellipse(X(x), Y(y), rx * s_, ry * s_, C(in), C(out)); }
    void oval(float x, float y, float rx, float ry, Color c) { oval(x, y, rx, ry, c, c); }
    void ring(float x, float y, float r, float width, Color c) { c_->outline({X(x - r), Y(y - r), 2 * r * s_, 2 * r * s_}, r * s_, width * s_, C(c)); }
    void shine(float x, float y, float rx, float ry, Color c) { c_->glow(X(x), Y(y), rx * s_, ry * s_, C(c)); }
    void line(std::vector<SDL_FPoint> p, float w, Color c) { line(std::move(p), w, c, c); }
    void line(std::vector<SDL_FPoint> p, float w, Color from, Color to);
    void hills(std::vector<SDL_FPoint> tops, float low, Color top, Color bottom);  // in the stage's measures
    void inside(float x, float y, float w, float h);  // from here, only what falls there is seen
    void inside() { inside(0, 0, 1280, 720); }

    float night() const { return hour_ < 12 ? 1 - ease((hour_ - 5.2f) / 2.2f) : ease((hour_ - 18.2f) / 2.4f); }
    float dusk() const { return std::max(0.f, 1 - std::fabs(hour_ - 6.6f) / 1.4f) + std::max(0.f, 1 - std::fabs(hour_ - 19.1f) / 1.6f); }
    void sky(float x, float y, float w, float h, float low = .62f);  // with its stars, sun, moon and clouds
    void weather(float x, float y, float w, float h, float much, Weather kind);
    void clock(float x, float y, float r, Color face, Color ink);    // the real hour
    void plant(float x, float y, float size, int leaf, int pot, float wind = 1);
    void flame(float x, float y, float size, float much = 1);

    float t() const { return float(std::fmod(time_, 3600.)); }
    double time_ = 0;
    float hour_ = 12, lamp_ = 0;
    Color day_, accent_{.95f, .64f, .49f, 1};
    std::vector<Switch*> switches_;
    Switch& own(Switch& s) { return switches_.push_back(&s), s; }

private:
    void corners(Canvas& canvas, const Rect& r, float radius);
    Rect r_, seen_;
    float a_ = 1, l_ = 1, s_ = 1;
    double last_ = 0;
    Canvas* c_ = nullptr;
};
std::unique_ptr<LiveScene> makeWorld(const std::string& name);  // the rooms of worlds.cpp
}  // namespace mnx::ui
