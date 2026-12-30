// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/live_scene.h"

#include <algorithm>
#include <cmath>

#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr float kPi = 3.14159265f;
Color rgb(int v, float a = 1) { return {float(v >> 16 & 255) / 255, float(v >> 8 & 255) / 255, float(v & 255) / 255, a}; }
float part(float v) { return v - std::floor(v); }
float chance(int i, int salt) { return part(std::sin(float(i) * 127.1f + float(salt) * 311.7f) * 43758.547f); }

// A study with tatami, a low desk, a wide window over a valley, and a round door that opens to other places. Everything
// in it is MuseNX2's own.
class Study final : public LiveScene {
    double time_ = 0, last_ = 0;
    float hour_ = 12, lamp_ = 0, door_ = 0, bell_ = 0, book_ = 0;
    bool lampOn_ = false, lampAsked_ = false, doorOpen_ = false;
    int place_ = 0;
    double doorAt_ = -100;
    Rect r_;
    float a_ = 1, l_ = 1, s_ = 1;
    Canvas* c_ = nullptr;

    float X(float x) const { return r_.x + x * s_; }
    float Y(float y) const { return r_.y + y * s_; }
    Color C(Color c) const { return {c.r * l_, c.g * l_, c.b * l_, c.a * a_}; }
    void box(float x, float y, float w, float h, Color top, Color low, float radius = 0) {
        const Rect b{X(x), Y(y), w * s_, h * s_};
        radius < .5f ? c_->fill(b, C(top), C(low)) : c_->round(b, radius * s_, C(top), C(low));
    }
    void oval(float x, float y, float rx, float ry, Color in, Color out) { c_->ellipse(X(x), Y(y), rx * s_, ry * s_, C(in), C(out)); }
    void light(float x, float y, float rx, float ry, Color c) { c_->glow(X(x), Y(y), rx * s_, ry * s_, C(c)); }
    void line(std::vector<SDL_FPoint> p, float w, Color c) {
        for (auto& q : p) q = {X(q.x), Y(q.y)};
        c_->stroke(p, w * s_, C(c), C(c));
    }
    // Night 1, noon 0; and how much of the sunrise or the sunset there is.
    float night() const { return hour_ < 12 ? 1 - ease((hour_ - 5.2f) / 2.2f) : ease((hour_ - 18.2f) / 2.4f); }
    float dusk() const { return std::max(0.f, 1 - std::fabs(hour_ - 6.6f) / 1.4f) + std::max(0.f, 1 - std::fabs(hour_ - 19.1f) / 1.6f); }

    void window(float x, float y, float w, float h) {
        const float n = night(), d = std::min(1.f, dusk()), t = float(std::fmod(time_, 3600.));
        const Color high = mix(mix(rgb(0x5AB2E8), rgb(0x6A5FA8), d * .8f), rgb(0x0B1230), n), low = mix(mix(rgb(0xCDEBF5), rgb(0xFFB27A), d), rgb(0x27325E), n);
        box(x, y, w, h, high, low);
        if (n > .3f)
            for (int i = 0; i < 42; i++) {
                const float glint = .55f + .45f * std::sin(t * (1 + chance(i, 3) * 2) + float(i));
                oval(x + chance(i, 1) * w, y + chance(i, 2) * h * .6f, 1.5f, 1.5f, rgb(0xFFFFFF, glint * (n - .3f) * 1.4f), rgb(0xFFFFFF, 0));
            }
        // The sun and the moon go over the valley as the hours pass.
        const float sun = (hour_ - 5.5f) / 14, moon = part((hour_ + 24 - 18.5f) / 24) * 24 / 12;
        if (sun > 0 && sun < 1) {
            const float sx = x + w * (.06f + .88f * sun), sy = y + h * (.62f - .48f * std::sin(sun * kPi));
            light(sx, sy, 90, 90, rgb(0xFFE2A0, .55f));
            oval(sx, sy, 21, 21, rgb(0xFFF7DC), mix(rgb(0xFFDD88), rgb(0xFF9A5A), d));
        }
        if (moon > 0 && moon < 1) {
            const float mx = x + w * (.08f + .84f * moon), my = y + h * (.58f - .42f * std::sin(moon * kPi));
            light(mx, my, 70, 70, rgb(0xBFD4FF, .35f * n));
            oval(mx, my, 18, 18, rgb(0xFFFDF0, n), rgb(0xDDE6FF, n));
            oval(mx - 5, my + 3, 4, 3, rgb(0xC9D2EA, n * .7f), rgb(0xC9D2EA, 0));
        }
        const Color cloud = mix(mix(rgb(0xFFFFFF, .85f), rgb(0xFFC9A8, .8f), d), rgb(0x46507E, .5f), n);
        for (int i = 0; i < 4; i++) {
            const float cx = x - 80 + part(t * .0022f * (1 + float(i) * .35f) + chance(i, 5)) * (w + 160), cy = y + 26 + 30 * float(i);
            for (int k = 0; k < 4; k++) {
                const float px = cx + float(k - 1) * 24, fade = std::clamp(std::min(px - x, x + w - px) / 40, 0.f, 1.f);
                if (fade > 0) oval(px, cy + float(k % 2) * 4, 26, 11 + float(k % 3) * 3, cloud.alpha(fade), cloud.alpha(fade * .2f));
            }
        }
        // Three lines of mountains, a river, and the lights of a village.
        for (int k = 0; k < 3; k++) {
            const Color day[] = {rgb(0x8FB9CF), rgb(0x5E9C8D), rgb(0x3F7F5C)}, dark[] = {rgb(0x29345F), rgb(0x1B2A4C), rgb(0x122036)};
            const Color c = mix(mix(day[k], rgb(0xB0675F), d * (.45f - .12f * float(k))), dark[k], n);
            std::vector<SDL_FPoint> tops;
            for (int i = 0; i <= 90; i++) {
                const float v = float(i) / 90, top = std::sin(v * (5 + float(k) * 3) + float(k) * 2.1f) * (.09f - .02f * float(k)) + std::sin(v * 17 + float(k)) * .015f;
                const float at = y + h * (.55f + .13f * float(k) - top);
                tops.push_back({X(x + v * w), Y(at)});
            }
            c_->hills(tops, Y(y + h), C(c), C(mix(c, dark[2], .15f)));
        }
        for (int i = 0; i < 9 && n > .4f; i++) oval(x + w * (.12f + .09f * float(i)) + chance(i, 8) * 14, y + h * (.86f + .07f * chance(i, 9)), 2.6f, 2.6f, rgb(0xFFD98A, (n - .4f) * (1.1f + .3f * std::sin(t * 2 + float(i) * 2))), rgb(0xFFB050, 0));
        // A branch in flower crosses a corner; its petals fall with the wind, or fireflies go up at night.
        const float wind = std::sin(t * .8f) * 3;
        line({{x + w, y + 30}, {x + w * .86f, y + 48 + wind * .4f}, {x + w * .72f, y + 40 + wind}}, 7, mix(rgb(0x6B4A43), rgb(0x1A1A2C), n * .7f));
        line({{x + w * .88f, y + 46}, {x + w * .81f, y + 74 + wind}}, 4, mix(rgb(0x6B4A43), rgb(0x1A1A2C), n * .7f));
        const Color flower = mix(rgb(0xFFC2D6), rgb(0x7C6A9C), n * .6f);
        for (int i = 0; i < 24; i++) {
            const float v = float(i) / 24, fx = x + w * (.70f + .29f * v), fy = y + 40 + (i % 3 == 0 ? 26 * chance(i, 6) : -8 + 16 * chance(i, 6)) + wind * (1 - v);
            if (fx < x + w - 6) oval(fx, fy, 9, 8, mix(flower, kWhite, .4f), flower);
        }
        for (int i = 0; i < 12; i++) {
            const float go = part(t * (.045f + .03f * chance(i, 11)) + chance(i, 12));
            const float px = x + w * (.95f - .8f * go * chance(i, 13)) + std::sin(t * 1.5f + float(i)) * 12, py = n > .5f ? y + h * (1 - .7f * go) : y + 40 + (h - 50) * go;
            if (px < x + 6 || px > x + w - 6) continue;
            if (n > .5f) light(px, py, 9, 9, rgb(0xC8FF7A, std::sin(go * kPi) * (.5f + .5f * std::sin(t * 3 + float(i) * 2))));
            else oval(px, py, 4, 2.6f, flower.alpha(std::sin(go * kPi)), flower.alpha(.4f));
        }
    }

    // What is behind the round door, each time another place.
    void beyond(float x, float y, float R) {
        const float t = float(std::fmod(time_, 3600.));
        static const int skies[][2] = {{0x101040, 0x5A2A7A}, {0x0C5A78, 0x79E0D0}, {0xF6A64A, 0xF6E2B0}};
        const float o = door_;
        const Color a = rgb(skies[place_][0], o), b = rgb(skies[place_][1], o);
        oval(x, y, R, R, b, a);
        if (place_ == 0)  // a sky with two worlds
            for (int i = 0; i < 26; i++) {
                const float an = float(i) * 2.4f + t * .12f, q = R * .93f * std::sqrt(chance(i, 21));
                oval(x + std::cos(an) * q, y + std::sin(an) * q, 2.2f, 2.2f, rgb(0xFFFFFF, o * (.5f + .5f * std::sin(t * 2 + float(i)))), rgb(0xFFFFFF, 0));
            }
        if (place_ == 0) oval(x + R * .25f, y - R * .2f, R * .24f, R * .24f, rgb(0xFFE3B8, o), rgb(0xE07A8E, o)), oval(x - R * .38f, y + R * .3f, R * .11f, R * .11f, rgb(0xCFF6FF, o), rgb(0x5AA0D8, o));
        if (place_ == 1)  // the bottom of the sea
            for (int i = 0; i < 12; i++) {
                const float up = part(t * (.10f + .08f * chance(i, 31)) + chance(i, 32)), px = (chance(i, 33) * 2 - 1) * .7f, py = 1 - 2 * up;
                if (px * px + py * py < .8f) oval(x + px * R + std::sin(t * 2 + float(i)) * 4, y + py * R, 5 + 4 * chance(i, 34), 5 + 4 * chance(i, 34), rgb(0xFFFFFF, o * .15f), rgb(0xFFFFFF, o * .7f));
            }
        if (place_ == 2) {  // dunes, and a balloon that crosses
            for (int i = -28; i <= 28; i++) {
                const float px = float(i) / 28.5f, low = std::sqrt(std::max(0.f, 1 - px * px)) * .97f, top = .34f + .10f * std::sin(px * 5 + 1);
                if (low > top) box(x + px * R - R * .019f, y + top * R, R * .038f, (low - top) * R, rgb(0xE08A4A, o), rgb(0xA8553A, o));
            }
            const float bx = std::sin(t * .15f) * .45f, by = -.25f + .05f * std::sin(t);
            oval(x + bx * R, y + by * R, R * .17f, R * .20f, rgb(0xFF7A7A, o), rgb(0xC23A5A, o));
            box(x + bx * R - R * .04f, y + (by + .26f) * R, R * .08f, R * .06f, rgb(0x6A3A2A, o), rgb(0x4A2A20, o), 2);
        }
    }

public:
    void update(double time, double hour) override {
        const float dt = std::clamp(float(time - last_), 0.f, .1f);
        last_ = time_ = time;
        hour_ = float(hour);
        if (!lampAsked_) lampOn_ = night() > .45f;
        if (doorOpen_ && time - doorAt_ > 9) doorOpen_ = false;
        auto to = [&](float& v, float goal, float speed) { v += (goal - v) * (1 - std::exp(-dt * speed)); };
        to(lamp_, lampOn_ ? 1 : 0, 6);
        to(door_, doorOpen_ ? 1 : 0, 3.2f);
        to(bell_, 0, .9f);
        to(book_, 0, 1.2f);
    }

    std::string touch(float u, float v) override {
        const float x = u * 1280, y = v * 720;
        if (std::hypot(x - 1062, y - 372) < 140) {
            if (!doorOpen_ && door_ < .1f) place_ = (place_ + 1) % 3;
            doorOpen_ = !doorOpen_;
            doorAt_ = time_;
            return "door";
        }
        if (std::hypot(x - 905, y - 120) < 72) return lampOn_ = !lampOn_, lampAsked_ = true, "lamp";
        if (std::hypot(x - 250, y - 96) < 60) return bell_ = 1, "chime";
        if (x > 150 && x < 430 && y > 420 && y < 560) return book_ = 1, "desk";
        return "";
    }

    void draw(Canvas& canvas, const Rect& r, float radius, float lightness, float alpha) override {
        // The scene fills `r` as a video does. With round corners it is drawn a little inside, over its own frame.
        s_ = std::max(r.w / 1280, r.h / 720);
        r_ = {r.cx() - 640 * s_, r.cy() - 360 * s_, 1280 * s_, 720 * s_};
        c_ = &canvas, a_ = alpha, l_ = lightness;
        const SDL_Rect clip{int(r.x * canvas.scale()), int(r.y * canvas.scale()), int(std::ceil(r.w * canvas.scale())), int(std::ceil(r.h * canvas.scale()))};
        SDL_RenderSetClipRect(canvas.renderer(), &clip);
        const float n = night(), d = std::min(1.f, dusk()), t = float(std::fmod(time_, 3600.));
        const Color day = mix(mix(rgb(0xFFFFFF), rgb(0xFFC79A), d * .7f), rgb(0x5C68A0), n * .82f);  // the light of the hour
        auto lit = [&](int c, float lamp = 0) {
            Color k = rgb(c);
            k = {k.r * day.r, k.g * day.g, k.b * day.b, 1};
            const Color warm = rgb(c);
            return mix(k, {std::min(1.f, warm.r * 1.02f), warm.g * .86f, warm.b * .66f, 1}, lamp_ * (.30f + .35f * lamp) * (.25f + .75f * n));
        };
        box(0, 0, 1280, 500, lit(0xE9DEC6, .6f), lit(0xD9C8A8, .4f));                      // the wall
        for (int i = 0; i < 6; i++) box(0, 30 + float(i) * 78, 1280, 1.5f, lit(0xCDBB98).alpha(.35f), lit(0xCDBB98).alpha(.35f));
        box(0, 0, 1280, 26, lit(0x7A5440), lit(0x5E3E31));                                // beams
        box(0, 484, 1280, 20, lit(0x7A5440), lit(0x573A2E));
        for (float x : {118.f, 806.f, 1236.f}) box(x, 0, 24, 500, lit(0x8A6048), lit(0x6B4838));
        window(160, 66, 628, 330);
        box(150, 56, 648, 14, lit(0x6B4636), lit(0x5A3A2E)), box(150, 392, 648, 18, lit(0x8A6048), lit(0x5A3A2E));
        for (int i = 0; i < 4; i++) box(156 + float(i) * 212 - (i == 3 ? 8.f : 0.f), 60, 10, 340, lit(0x6B4636), lit(0x5A3A2E));
        box(166, 228, 622, 6, lit(0x6B4636), lit(0x5A3A2E));
        // The paper of two screens lets the light through.
        for (float x : {166.f, 706.f}) {
            const Color paper = mix(rgb(0xFFF9E8, .80f), rgb(0x3C4676, .72f), n * .8f);
            box(x, 70, 82, 322, paper, paper);
            for (int k = 1; k < 5; k++) box(x, 70 + float(k) * 64, 82, 4, lit(0x8A6048), lit(0x6B4636));
            box(x + 39, 70, 4, 322, lit(0x8A6048), lit(0x6B4636));
        }
        // The floor: mats, with the window's light on them.
        box(0, 500, 1280, 220, lit(0xC9C27E, .3f), lit(0x9A9455, .2f));
        for (int k = 0; k < 14; k++) box(0, 508 + float(k * k) * 1.25f, 1280, 1, lit(0x8F8A4C).alpha(.30f), lit(0x8F8A4C).alpha(.30f));
        for (int k = -3; k <= 3; k++) line({{640 + float(k) * 190, 500}, {640 + float(k) * 330, 720}}, 9, lit(0x3E5B4A));
        box(0, 596, 1280, 9, lit(0x3E5B4A), lit(0x3E5B4A));
        light(480, 590, 420, 90, mix(mix(rgb(0xFFF1C0), rgb(0xFF9A60), d), rgb(0x7088D8), n).alpha(.30f - .12f * n));
        // The round door.
        const float dx = 1062, dy = 372, R = 118;
        if (door_ > .02f) light(dx, dy, 210 + 12 * std::sin(t * 3), 210, mix(rgb(0x9C7BFF), rgb(0x6BE0D0), .5f + .5f * std::sin(t * .9f)).alpha(.55f * door_));
        oval(dx, dy, R + 17, R + 17, lit(0x9A6A48), lit(0x5A3A2E));
        oval(dx, dy, R + 2, R + 2, rgb(0x141026), rgb(0x0A0818));
        if (door_ > .02f) beyond(dx, dy, R);
        const float half = R * (1 - door_);  // two leaves that slide into the frame
        if (half > R - 1) oval(dx, dy, R, R, lit(0xB9583F, .5f), lit(0xB2523A, .5f)), box(dx - 1, dy - R, 2, 2 * R, lit(0x7E3426), lit(0x7E3426));
        else for (float side : {-1.f, 1.f})
            for (int k = 0; k < 44; k++) {
                const float v = (float(k) + .5f) / 44 * 2 - 1, reach = std::sqrt(1 - v * v) * R, from = R - half;
                if (reach > from) {
                    const float x0 = side < 0 ? dx - reach : dx + from, wide = reach - from;
                    box(x0, dy + v * R - R / 44 - .3f, wide, R / 22 + .6f, lit(0xB9583F, .5f), lit(0xB2523A, .5f));
                }
            }
        c_->outline({X(dx - R - 9), Y(dy - R - 9), (R + 9) * 2 * s_, (R + 9) * 2 * s_}, (R + 9) * s_, 17 * s_, C(lit(0x7A5440)));
        if (half > 14)
            for (float side : {-1.f, 1.f}) {
                const float hx = dx + side * (R - half + 13);
                oval(hx, dy, 6, 15, lit(0xF1CE84, .6f), lit(0xA97A3C));
                for (int k = 0; k < 3; k++) {  // waves painted on the leaves
                    const float wx = dx + side * (R - half + 44), wy = dy + 34 + float(k) * 17;
                    if (half > 74) line({{wx - 24, wy}, {wx - 12, wy - 7}, {wx, wy}, {wx + 12, wy - 7}, {wx + 24, wy}}, 3, lit(0xF6D9A8, .4f).alpha(.75f));
                }
            }
        // The desk, with what is used.
        oval(300, 600, 215, 22, rgb(0x000000, .32f), rgb(0x000000, 0));
        box(112, 498, 376, 22, lit(0xA8714C, .4f), lit(0x7E5138, .3f), 7);
        box(136, 518, 20, 78, lit(0x7E5138), lit(0x553526)), box(444, 518, 20, 78, lit(0x7E5138), lit(0x553526));
        box(156, 520, 288, 13, lit(0x68422F), lit(0x553526));
        const float page = std::sin(book_ * kPi) * 30;
        box(232, 488, 62, 10, lit(0xFFF8E4), lit(0xE8DCC0), 2), box(296, 488, 62, 10, lit(0xFFF8E4), lit(0xE8DCC0), 2);
        if (book_ > .03f) line({{295, 490}, {295 + 50 * std::cos(book_ * kPi), 486 - page}}, 3, lit(0xFFF8E4));
        const int spines[] = {0x3E6E8E, 0xD9854A, 0x5E8E5A};
        for (int i = 0; i < 3; i++) box(150 + float(i % 2) * 4, 486 - float(i) * 13, 66, 12, lit(spines[i], .3f), lit(spines[i]), 2);
        box(396, 456, 32, 42, lit(0x3F7F8C, .3f), lit(0x2C5A66), 6);  // brushes in a pot
        for (int i = 0; i < 3; i++) line({{405 + float(i) * 7, 460}, {396 + float(i) * 16, 416 + float(i % 2) * 9}}, 3.4f, lit(0xC79A62));
        for (int i = 0; i < 3; i++) {  // the tea's steam
            const float go = part(t * .22f + float(i) / 3);
            oval(372 + std::sin(go * 7 + float(i)) * 7, 474 - go * 62, 6 + go * 9, 7 + go * 9, rgb(0xFFFFFF, .20f * std::sin(go * kPi)), rgb(0xFFFFFF, 0));
        }
        box(360, 480, 24, 18, lit(0xF4EFE4, .3f), lit(0xB9C7C0), 6);
        // A chime at the window, and its strip of paper.
        const float sway = std::sin(t * 1.3f) * 4 + std::sin(t * 9) * 16 * bell_;
        line({{250, 26}, {250 + sway * .3f, 84}}, 2, lit(0x6B4636));
        oval(250 + sway * .3f, 96, 19, 17, rgb(0xDDF6FF, .75f), rgb(0x6FB8D8, .65f));
        line({{250 + sway * .3f, 112}, {250 + sway, 140}}, 1.6f, lit(0x6B4636));
        box(243 + sway, 140, 14, 46, lit(0xE8685A), lit(0xC94A4A), 2);
        // The lamp.
        const float swing = std::sin(t * .7f) * 2;
        line({{905, 26}, {905 + swing, 78}}, 3, lit(0x5A3A2E));
        if (lamp_ > .02f) light(905 + swing, 124, 330, 330, rgb(0xFFB45E, .42f * lamp_ * (.35f + .65f * n)));
        const Color shade = mix(lit(0xF2E6CC), rgb(0xFFE3A8), lamp_), rim = mix(lit(0xC9B48E), rgb(0xFF9E4E), lamp_);
        oval(905 + swing, 124, 56, 48, shade, rim);
        for (int k = -2; k <= 2; k++) line({{905 + swing - 52 * std::sqrt(1 - float(k * k) / 8.5f), 124 + float(k) * 15}, {905 + swing + 52 * std::sqrt(1 - float(k * k) / 8.5f), 124 + float(k) * 15}}, 1.5f, lit(0xA97A4C).alpha(.4f));
        box(883 + swing, 74, 44, 7, lit(0x5A3A2E), lit(0x4A2E25), 3), box(883 + swing, 168, 44, 7, lit(0x5A3A2E), lit(0x4A2E25), 3);
        // A plant that the air moves.
        box(1180, 540, 62, 62, lit(0x4B6E8C, .2f), lit(0x2F4A64), 9);
        for (int i = 0; i < 7; i++) {
            const float lean = (float(i) - 3) * 17 + std::sin(t * .9f + float(i)) * 3;
            line({{1211, 542}, {1211 + lean * .6f, 490 - 8 * chance(i, 41)}, {1211 + lean * 1.5f, 452 - 26 * chance(i, 42)}}, 9, lit(i % 2 ? 0x4F8E5C : 0x3C7450, .2f));
        }
        SDL_RenderSetClipRect(canvas.renderer(), nullptr);
        if (radius > 1) corners(canvas, r, radius);
    }

private:
    // The scene has square corners, and a card has round ones: they are painted with what is around.
    void corners(Canvas& canvas, const Rect& r, float radius) {
        const Color out{.055f, .085f, .165f, a_};
        for (float w = 1; w < radius * .42f; w += 2) canvas.outline({r.x - w, r.y - w, r.w + 2 * w, r.h + 2 * w}, radius + w * 1.6f, 2.4f, out);
    }
};
}  // namespace

std::unique_ptr<LiveScene> LiveScene::make(const std::string& name) { return name == "study" ? std::make_unique<Study>() : nullptr; }
}  // namespace mnx::ui
