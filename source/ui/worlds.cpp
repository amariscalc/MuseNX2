// MuseNX2 — SPDX-License-Identifier: MIT
// Six rooms of MuseNX2's own, drawn picture by picture. Each has something to touch, follows the clock on the wall, and
// goes on living when nobody does anything.
#include "ui/scene_kit.h"

namespace mnx::ui {
namespace {
constexpr float kPi = 3.14159265f;
bool near(float x, float y, float cx, float cy, float r) { return std::hypot(x - cx, y - cy) < r; }
bool in(float x, float y, float x0, float y0, float w, float h) { return x >= x0 && y >= y0 && x < x0 + w && y < y0 + h; }

// A living room with its fire. Touch: the fire, the lamp, the window (rain, snow or clear), the books, the clock.
class Hearth final : public Stage {
    Switch fire_, light_, rain_, books_, chime_;
    int weather_ = 0, falls_ = 0;
    bool asked_ = false;

public:
    Hearth() { own(fire_).on = true, own(light_), own(rain_).speed = 1.4f, own(books_).speed = 3, own(chime_).speed = 1.2f; }
    bool setSky(const rooms::Sky& s) override {
        falls_ = s.falls() ? s.kind == rooms::Sky::Kind::Snow ? Snow : Rain : falls_;
        rain_.on = s.falls(), weather_ = rain_.on ? falls_ : 0;
        return true;
    }
    Light ambient() const override { return {mix(day_, rgb(0xFFD6A4), (.35f + .55f * night()) * std::max(fire_.v, light_.v)), -.7f}; }
    void step(float) override {
        if (!asked_) light_.on = night() > .4f;
        lamp_ = std::max(light_.v, fire_.v * .75f);
        if (books_.v > .97f) books_.on = false;
        if (chime_.v > .9f) chime_.on = false;
    }
    std::string touch(float u, float v) override {
        const float x = u * 1280, y = v * 720;
        if (in(x, y, 80, 330, 290, 230)) return fire_.on = !fire_.on, "fire";
        if (near(x, y, 1080, 250, 90)) return light_.on = !light_.on, asked_ = true, "lamp";
        if (in(x, y, 480, 90, 330, 250)) {
            weather_ = (weather_ + 1) % 3, rain_.on = weather_ != 0;
            if (weather_) falls_ = weather_;
            return "window";
        }
        if (near(x, y, 225, 190, 60)) return chime_.on = true, "chime";
        if (in(x, y, 860, 90, 150, 380)) return books_.on = true, "books";
        return "";
    }
    void paint() override {
        const float n = night(), d = std::min(1.f, dusk()), f = fire_.v * (.88f + .12f * std::sin(t() * 8) * std::sin(t() * 5.1f));
        box(0, 0, 1280, 520, lit(0x5E7F86, .5f), lit(0x4A666E, .7f));  // wall, with a wainscot
        for (int i = 0; i < 22; i++) box(float(i) * 60, 0, 2, 390, lit(0x6D8E94, .4f).alpha(.45f));
        box(0, 388, 1280, 132, lit(0xEADFCB, .5f), lit(0xD2C3AA, .7f)), box(0, 384, 1280, 9, lit(0xFFF6E4, .5f));
        for (int i = 0; i < 8; i++) c_box(24 + float(i) * 160, 408, 132, 92);
        box(0, 518, 1280, 202, lit(0x9C6B47, .5f), lit(0x6E4630, .5f));  // boards
        for (int i = 1; i < 6; i++) box(0, 518 + float(i * i) * 7, 1280, 2, lit(0x5A3826).alpha(.5f));
        for (int i = 0; i < 16; i++) box(chance(i, 1) * 1280, 520 + float(i % 5 * (i % 5)) * 7, 2, float(i % 5 * 2 + 1) * 7, lit(0x5A3826).alpha(.5f));
        // The window and its curtains.
        box(470, 78, 350, 274, lit(0xF6EEDF, .3f), lit(0xD8CBB4, .3f), 5);
        inside(484, 92, 322, 246);
        sky(484, 92, 322, 246, .7f);
        for (int k = 0; k < 2; k++) {
            std::vector<SDL_FPoint> tops;
            for (int i = 0; i <= 40; i++) tops.push_back({484 + float(i) * 8.1f, 268 + float(k) * 26 - 16 * std::sin(float(i) * .16f + float(k) * 2)});
            const Color c = mix(mix(rgb(k ? 0x4C8A5C : 0x7FB0A0), rgb(0xA0685C), d * .4f), rgb(k ? 0x121E30 : 0x1C2A48), n);
            hills(tops, 340, mix(c, kWhite, falls_ == Snow ? rain_.v * .7f : 0), c);
        }
        weather(484, 92, 322, 246, rain_.v, Weather(falls_));
        inside();
        box(640, 92, 10, 246, lit(0xF6EEDF, .3f)), box(484, 204, 322, 9, lit(0xF6EEDF, .3f)), box(456, 344, 378, 14, lit(0xFFF9EC, .4f), lit(0xCDBFA6, .3f), 4);
        for (float side : {-1.f, 1.f})
            for (int i = 0; i < 5; i++) {
                const float x = 645 + side * (196 - float(i) * 13) + std::sin(t() * .7f + float(i)) * 2;
                box(x - 9, 62, 18, 320, lit(i % 2 ? 0xC9784F : 0xB5653F, .6f), lit(0x8E4A2E, .7f), 7);
            }
        box(430, 56, 430, 10, lit(0x6B4636, .4f), 5);
        // The fireplace: bricks, a shelf, the clock over it, and the fire.
        box(70, 300, 310, 290, lit(0xB4573F, .8f), lit(0x8C3F2E, .9f), 6);
        for (int row = 0; row < 12; row++)
            for (int i = 0; i < 6; i++) {
                const float x = 74 + float(i) * 52 + (row % 2 ? 26.f : 0.f), w = std::min(48.f, 376 - x);
                if (w > 6) box(x, 304 + float(row) * 24, w, 20, lit(chance(row * 7 + i, 5) > .5f ? 0xC4664A : 0xA84E38, .8f), 2);
            }
        box(120, 372, 210, 218, rgb(0x1A0F10), rgb(0x2A1512), 12);
        if (f > .02f) shine(225, 520, 150, 170, rgb(0xFF7A2C, .5f * f));
        for (int i = 0; i < 3; i++) line({{160 + float(i) * 22, 572 - float(i % 2) * 14}, {262 + float(i) * 14, 566 - float(i) * 7}}, 17, rgb(0x5A3524), mix(rgb(0x3A2018), rgb(0xFF6A2A), f * .5f));
        for (float x : {192.f, 228.f, 262.f}) flame(x, 562, x == 228 ? 74.f : 54.f, fire_.v);
        for (int i = 0; i < 7 && f > .3f; i++) {  // sparks
            const float go = part(t() * (.25f + .2f * chance(i, 8)) + chance(i, 9));
            oval(200 + chance(i, 10) * 60 + std::sin(t() * 3 + float(i)) * 10, 540 - go * 150, 2, 2, rgb(0xFFC060, f * (1 - go)), rgb(0xFF8030, 0));
        }
        box(52, 286, 346, 22, lit(0x7A5038, .7f), lit(0x573626, .7f), 5);
        clock(225, 190, 50, lit(0xFFF6E2, .5f), lit(0x503224, .4f));
        if (chime_.v > .02f) ring(225, 190, 58 + 40 * (1 - chime_.v), 3, rgb(0xFFE0A8, chime_.v));
        box(84, 246, 40, 40, lit(0x3E7A86, .5f), lit(0x2C5A66, .5f), 18), line({{104, 250}, {98, 210}}, 3, lit(0x7FA36A)), line({{104, 250}, {116, 204}}, 3, lit(0x7FA36A)), oval(98, 206, 9, 9, lit(0xF2B4A0, .5f)), oval(117, 200, 9, 9, lit(0xF6D9A0, .5f));
        for (int i = 0; i < 2; i++) box(330 + float(i) * 28, 252 - float(i) * 12, 14, 34 + float(i) * 12, lit(0xFFF4DC, .6f), 3), flame(337 + float(i) * 28, 250 - float(i) * 12, 11, std::max(light_.v, n * .8f));
        // The bookcase.
        box(856, 84, 160, 440, lit(0x7A5038, .5f), lit(0x5A3828, .5f), 4);
        const int spines[] = {0xC4553F, 0x3F6F8C, 0xE0A24A, 0x4F7F56, 0x7A5A8E, 0xD9C7A0};
        for (int s = 0; s < 4; s++) {
            box(866, 96 + float(s) * 104, 140, 92, lit(0x3E271C, .4f), lit(0x4A2F22, .4f));
            float x = 870;
            for (int i = 0; x < 988 && i < 9; i++) {
                const float w = 11 + 8 * chance(s * 9 + i, 11), h = 56 + 26 * chance(s * 9 + i, 12), out = s == 1 && i == 3 ? 12 * std::sin(std::min(1.f, books_.v) * kPi) : 0;
                if (s == 2 && i > 3) break;
                box(x, 187 + float(s) * 104 - h - out, w, h, lit(spines[(s * 5 + i * 3) % 6], .5f), mix(lit(spines[(s * 5 + i * 3) % 6], .3f), rgb(0x000000), .2f), 2);
                x += w + 2;
            }
            if (s == 2) plant(966, 363, 26, 0x5E9C62, 0xE8DCC8, .5f);
        }
        // The floor lamp.
        line({{1080, 560}, {1080, 280}}, 6, lit(0x3A2A26)), oval(1080, 566, 44, 9, lit(0x3A2A26));
        if (light_.v > .02f) shine(1080, 260, 320, 300, rgb(0xFFBE70, .42f * light_.v * (.35f + .65f * n)));
        for (int i = 0; i < 26; i++) box(1080 - 42 - float(i) * 1.35f, 196 + float(i) * 3.6f, 84 + float(i) * 2.7f, 4.2f, mix(lit(0xEFE0C4), rgb(0xFFE2A6), light_.v));
        plant(1200, 520, 74, 0x4F8E5C, 0xD9D2C4);
        // A rug, with the light of the fire on it.
        oval(660, 640, 380, 62, lit(0x8E3E3A, .5f)), oval(660, 640, 350, 53, lit(0xE6CFA4, .5f)), oval(660, 640, 326, 47, lit(0x2F5D66, .5f)), oval(660, 640, 200, 27, lit(0xE6CFA4, .4f).alpha(.35f), lit(0xE6CFA4).alpha(0));
        if (f > .02f) shine(300, 640, 420, 110, rgb(0xFF8A3C, .26f * f * (.4f + .6f * n)));
    }

private:
    void c_box(float x, float y, float w, float h) { box(x, y, w, h, lit(0xD8C9AE, .5f), 3), box(x + 4, y + 4, w - 8, h - 8, lit(0xF0E6D4, .5f), lit(0xDDCFB6, .6f), 3); }
};

// A flat over a city of the future. Touch: the lights (three colours), the panel in the air, the city, the door.
class Skyline final : public Stage {
    Switch panel_, door_, pulse_, wet_;
    Weather falls_ = Rain;
    int tone_ = 0;
    float hue_ = 0;
    Color neon() const {
        const Color tones[] = {rgb(0x3CE6FF), rgb(0xFF5AA8), rgb(0x9BFF6A)};
        const int a = int(hue_) % 3;
        return mix(tones[a], tones[(a + 1) % 3], ease(part(hue_)));
    }

public:
    Skyline() { own(panel_).on = true, own(door_).speed = 4, own(pulse_).speed = 2, own(wet_).speed = 1.4f; }
    bool setSky(const rooms::Sky& s) override {
        falls_ = s.kind == rooms::Sky::Kind::Snow ? Snow : Rain;
        return wet_.on = s.falls(), true;
    }
    Color daylight() const override { return mix(mix(rgb(0xF4F8FF), rgb(0xFFC0A0), std::min(1.f, dusk()) * .6f), rgb(0x6470B0), night() * .8f); }
    Light ambient() const override { return {mix(day_, mix(neon(), kWhite, .55f), .25f + .35f * night()), 0}; }
    void step(float dt) override {
        hue_ += (float(tone_) - hue_) * (1 - std::exp(-dt * 4));
        if (pulse_.v > .95f) pulse_.on = false;
    }
    std::string touch(float u, float v) override {
        const float x = u * 1280, y = v * 720;
        if (in(x, y, 1130, 170, 120, 380)) return door_.on = !door_.on, "door";
        if (near(x, y, 235, 330, 120)) return panel_.on = !panel_.on, "panel";
        if (in(x, y, 0, 0, 1280, 60) || in(x, y, 0, 520, 1280, 200)) return tone_++, "lamp";
        if (in(x, y, 370, 70, 740, 400)) return pulse_.on = true, "window";
        return "";
    }
    void paint() override {
        const float n = night();
        const Color glow = neon();
        box(0, 0, 1280, 540, lit(0xC9D2E2), lit(0x9AA6C0));
        // The city, in three depths, with its windows, and traffic in the air.
        inside(0, 60, 1112, 420);
        sky(0, 60, 1112, 420, .7f);
        for (int k = 0; k < 3; k++) {
            const Color c = mix(rgb(k == 0 ? 0x9CB4D0 : k == 1 ? 0x6E86AC : 0x45587E), rgb(k == 0 ? 0x26305A : k == 1 ? 0x182044 : 0x0E142E), n);
            for (int i = 0; i < 16 - k * 3; i++) {
                const float w = 52 + 40 * chance(i, 20 + k) + float(k) * 18, x = float(i) * 1140 / float(15 - k * 3) - 30, h = 110 + 170 * chance(i, 24 + k) - float(k) * 14, y = 484 - h;
                box(x, y, w, h, c, mix(c, rgb(0x000010), .3f), k ? 5 : 2);
                if (chance(i, 28 + k) > .6f) line({{x + w / 2, y}, {x + w / 2, y - 30}}, 2, c), oval(x + w / 2, y - 30, 3, 3, rgb(0xFF5A5A, .5f + .5f * std::sin(t() * 2 + float(i))), rgb(0xFF5A5A, 0));
                const int cols = int(w / 13), rows = int(h / 17);
                for (int q = 0; q < cols * rows; q++) {
                    const float on = chance(q + i * 97, 30 + k);
                    if (on < .52f - .1f * n) continue;
                    const float blink = part(on * 57 + t() * .01f) > .06f ? 1.f : .2f;
                    box(x + 6 + float(q % cols) * 13, y + 8 + float(q / cols) * 17, 6, 8, mix(rgb(0xDCEBFF, .35f), mix(rgb(0xFFDFA0, .85f), glow, on > .9f ? .8f : 0), n).alpha(blink * (.35f + .22f * float(k))));
                }
            }
            for (int i = 0; i < 7; i++) {  // cars, one way and the other
                const float way = (i + k) % 2 ? 1.f : -1.f, go = part(t() * (.02f + .02f * chance(i, 35)) * (1 + float(k) * .6f) + chance(i, 36 + k)), x = way > 0 ? go * 1200 - 40 : 1160 - go * 1200, y = 150 + float(k) * 62 + chance(i, 39) * 60;
                line({{x - way * 34, y}, {x, y}}, 3 + float(k), (way > 0 ? rgb(0xFF7060) : rgb(0xBFE4FF)).alpha(0), way > 0 ? rgb(0xFF7060) : rgb(0xEAF6FF));
            }
        }
        if (pulse_.v > .02f)
            for (int i = 0; i < 24; i++) {  // the city answers with fireworks of light
                const float a = float(i) / 24 * 2 * kPi, q = 30 + 190 * (1 - pulse_.v);
                oval(620 + std::cos(a) * q, 210 + std::sin(a) * q * .8f, 5, 5, glow.alpha(pulse_.v), glow.alpha(0));
            }
        weather(0, 60, 1112, 420, wet_.v, falls_);
        inside();
        for (int i = 0; i < 4; i++) box(float(i) * 370 - 5, 60, 10, 420, lit(0x59657F), lit(0x3E4860));
        box(0, 54, 1280, 12, lit(0x59657F)), box(0, 474, 1280, 16, lit(0x59657F), lit(0x323B52));
        // Its lights run along the ceiling and the floor.
        for (float y : {48.f, 528.f}) shine(640, y, 760, 46, glow.alpha(.34f + .3f * n)), box(0, y, 1280, 5, mix(glow, kWhite, .5f));
        box(0, 490, 1280, 38, lit(0xAEB9CF), lit(0x7C88A4));
        box(0, 533, 1280, 187, mix(lit(0x5A6684), glow, .06f), mix(lit(0x2E3650), glow, .04f));
        for (int i = -6; i <= 6; i++) line({{640 + float(i) * 110, 533}, {640 + float(i) * 230, 720}}, 1.5f, glow.alpha(.16f));
        for (int i = 1; i < 6; i++) box(0, 533 + float(i * i) * 6.6f, 1280, 1.5f, glow.alpha(.16f));
        // The door, that parts in two.
        box(1118, 158, 146, 372, lit(0x4A5570), lit(0x333C54), 18);
        box(1132, 172, 118, 358, rgb(0x0A1020), mix(rgb(0x0A1020), glow, .35f), 8);
        const float half = 59 * (1 - door_.v);
        if (half > 2) box(1132, 172, half, 358, lit(0xD4DCEC), lit(0x9AA6C0)), box(1250 - half, 172, half, 358, lit(0xD4DCEC), lit(0x9AA6C0)), box(1132 + half - 3, 172, 3, 358, glow.alpha(.7f)), box(1250 - half, 172, 3, 358, glow.alpha(.7f));
        // The panel in the air: the real hour, and waves.
        const float p = panel_.v, px = 235, py = 330 + std::sin(t() * .9f) * 6;
        oval(px, 508, 60, 9, lit(0x3E4860)), oval(px, 504, 40, 6, glow.alpha(.6f));
        if (p > .02f) {
            for (int i = 0; i < 12; i++) line({{px - 24 + float(i) * 4, 502}, {px - 100 + float(i) * 18, py + 74}}, 3, glow.alpha(.10f * p), glow.alpha(0));
            const float w = 240 * p;
            box(px - w / 2, py - 80, w, 150, glow.alpha(.16f * p), glow.alpha(.05f * p), 14);
            line({{px - w / 2 + 14, py - 80}, {px + w / 2 - 14, py - 80}}, 2, glow.alpha(p));
            clock(px - 62 * p, py - 6, 44 * p, glow.alpha(.12f * p), mix(glow, kWhite, .5f).alpha(p));
            std::vector<SDL_FPoint> wave;
            for (int i = 0; i <= 30; i++) wave.push_back({px + (4 + float(i) * 3.2f) * p, py - 34 + 12 * std::sin(float(i) * .5f + t() * 3) * std::sin(float(i) * .105f)});
            line(wave, 2.5f, mix(glow, kWhite, .4f).alpha(p));
            for (int i = 0; i < 7; i++) {
                const float h = 8 + 26 * (.5f + .5f * std::sin(t() * (1 + chance(i, 44)) + float(i) * 1.7f));
                box(px + (8 + float(i) * 14) * p, py + 46 - h, 8 * p, h, glow.alpha(.75f * p), 2);
            }
        }
        box(930, 470, 170, 58, lit(0xE6ECF8), lit(0xA6B2CC), 22), box(942, 446, 146, 34, lit(0xF6FAFF), lit(0xC2CCE0), 15);  // a seat that floats
        shine(1015, 540, 110, 16, glow.alpha(.6f));
        plant(1060, 452, 1, 0x3FAE8A, 0xE6ECF8);
    }
};

// A garden at night, always at night. Touch: the pond, the lanterns, the flowers, which open and shine.
class MoonGarden final : public Stage {
    struct Drop {
        float x, y, at;
    };
    std::vector<Drop> drops_;
    Switch lanterns_, flowers_, gate_;

public:
    MoonGarden() { own(lanterns_).on = true, own(flowers_).speed = 1.8f, own(gate_).speed = 2; }
    Color daylight() const override { return rgb(0x7F92D8); }
    Light ambient() const override { return {mix(rgb(0x9AACE8), rgb(0xFFD9A8), lanterns_.v * .45f), .5f}; }
    void step(float dt) override {
        for (Drop& d : drops_) d.at += dt;
        drops_.erase(std::remove_if(drops_.begin(), drops_.end(), [](const Drop& d) { return d.at > 3; }), drops_.end());
    }
    std::string touch(float u, float v) override {
        const float x = u * 1280, y = v * 720;
        if (y > 560 && y < 700 && x > 60 && x < 560) {
            if (drops_.size() < 8) drops_.push_back({x, y, 0});
            return "water";
        }
        if (near(x, y, 180, 430, 60) || near(x, y, 1110, 420, 70) || near(x, y, 760, 180, 60)) return lanterns_.on = !lanterns_.on, "lamp";
        if (in(x, y, 860, 520, 420, 200)) return flowers_.on = !flowers_.on, "flowers";
        if (in(x, y, 560, 290, 130, 190)) return gate_.on = !gate_.on, "door";
        return "";
    }
    void paint() override {
        const float l = lanterns_.v;
        box(0, 0, 1280, 480, rgb(0x0A1038), rgb(0x35407E));
        for (int i = 0; i < 110; i++) oval(chance(i, 1) * 1280, chance(i, 2) * 380, 1.2f + chance(i, 4), 1.2f + chance(i, 4), rgb(0xFFFFFF, .35f + .5f * std::fabs(std::sin(t() * (.3f + chance(i, 3)) + float(i)))), rgb(0xFFFFFF, 0));
        for (int i = 0; i < 3; i++) {  // now and then, a star falls
            const float go = part(t() * .021f + float(i) * .37f) * 14;
            if (go < 1) line({{260 + float(i) * 320 + go * 200, 40 + go * 90}, {200 + float(i) * 320 + go * 200, 14 + go * 90}}, 2.5f, rgb(0xFFFFFF, std::sin(go * kPi)), rgb(0xFFFFFF, 0));
        }
        shine(930, 130, 240, 240, rgb(0xB8CCFF, .45f)), oval(930, 130, 62, 62, rgb(0xFFFEF2), rgb(0xE4ECFF));
        oval(910, 118, 13, 10, rgb(0xD0DAF0, .6f), rgb(0xD0DAF0, 0)), oval(948, 150, 9, 7, rgb(0xD0DAF0, .6f), rgb(0xD0DAF0, 0)), oval(940, 104, 6, 5, rgb(0xD0DAF0, .6f), rgb(0xD0DAF0, 0));
        for (int k = 0; k < 3; k++) {
            std::vector<SDL_FPoint> tops;
            for (int i = 0; i <= 80; i++) tops.push_back({float(i) * 16, 330 + float(k) * 44 - (46 - 12 * float(k)) * std::sin(float(i) * (.09f + .05f * float(k)) + float(k) * 2) - (k == 2 ? 10 * std::fabs(std::sin(float(i) * .9f)) : 0)});
            hills(tops, 500, rgb(k == 0 ? 0x2C3670 : k == 1 ? 0x1F2A58 : 0x152042), rgb(0x101A36));
        }
        // A hedge with an arch, and what is behind.
        box(0, 430, 1280, 90, rgb(0x14283C), rgb(0x0E1E2E));
        for (int i = 0; i < 44; i++) oval(float(i) * 30, 434 + 7 * std::sin(float(i) * 2.1f), 25, 22, rgb(i % 3 ? 0x1B3648 : 0x20405A), rgb(0x14283C));
        box(556, 306, 138, 214, rgb(0x2A2440), rgb(0x1E1A30), 66), box(572, 322, 106, 198, mix(rgb(0x0E1430), rgb(0x8E7BFF), gate_.v * .7f), mix(rgb(0x18204A), rgb(0xFFC9E8), gate_.v), 52);
        if (gate_.v > .02f) shine(625, 420, 150, 170, rgb(0xA890FF, .4f * gate_.v));
        for (int i = 0; i < 5; i++) {
            const float open = gate_.v * 40;
            box(576 + float(i) * 10 - open * (float(i) / 9), 372, 4, 148, rgb(0x4A4066), 2), box(670 - float(i) * 10 + open * (float(i) / 9), 372, 4, 148, rgb(0x4A4066), 2);
        }
        box(0, 508, 1280, 212, rgb(0x1C3A48), rgb(0x0E2230));  // grass, and a path of stones
        for (int i = 0; i < 90; i++) {
            const float x = chance(i, 11) * 1280, y = 516 + 200 * chance(i, 12), h = 10 + (y - 500) * .08f, w = std::sin(t() * .8f + x * .01f) * 3;
            line({{x, y}, {x + w, y - h}}, 2, rgb(0x24505A), rgb(0x3A7A78));
        }
        for (int i = 0; i < 7; i++) oval(632 + std::sin(float(i) * 1.1f) * 22, 526 + float(i * i) * 4.4f, 30 + float(i) * 7, 7 + float(i) * 1.7f, rgb(0x8C94B8), rgb(0x5C6488));
        // The pond gives back the moon, and rings run over it.
        oval(310, 632, 262, 74, rgb(0x54607E)), oval(310, 632, 250, 68, rgb(0x2E4484), rgb(0x131E4C));
        for (int i = 0; i < 9; i++) oval(330 + std::sin(t() * 1.3f + float(i)) * 8, 596 + float(i) * 8, 34 - 2 * std::fabs(float(i) - 4), 2.4f, rgb(0xE8F0FF, .55f - .04f * float(i)), rgb(0xE8F0FF, 0));
        for (int i = 0; i < 3; i++) {  // fish under the water
            const float a = t() * (.16f + .05f * float(i)) + float(i) * 2.1f, x = 310 + std::cos(a) * (130 + 30 * float(i)), y = 636 + std::sin(a) * (26 + 8 * float(i)), dx = -std::sin(a) * 22, dy = std::cos(a) * 6;
            const Color c = rgb(i == 0 ? 0xFF9A5C : i == 1 ? 0xFFE6D0 : 0xFF6E6E, .75f);
            line({{x + dx, y + dy}, {x, y}, {x - dx * .8f, y - dy + 3 * std::sin(t() * 5 + float(i))}}, 9, c, c.alpha(.1f));
        }
        for (const Drop& d : drops_)
            for (int k = 0; k < 3; k++) {
                const float go = d.at - float(k) * .3f;
                if (go > 0 && go < 2) {
                    std::vector<SDL_FPoint> o;
                    for (int i = 0; i <= 32; i++) o.push_back({d.x + std::cos(float(i) * kPi / 16) * go * 70, std::min(698.f, d.y + std::sin(float(i) * kPi / 16) * go * 20)});
                    line(o, 2, rgb(0xDCE8FF, .6f * (1 - go / 2)));
                }
            }
        for (int i = 0; i < 4; i++) {  // lily pads
            const float x = 130 + float(i) * 112 + std::sin(t() * .4f + float(i)) * 4, y = 604 + float(i * 37 % 60);
            oval(x, y, 26, 8, rgb(0x3E8A78), rgb(0x2C6658));
            if (i % 2) for (int q = 0; q < 5; q++) oval(x + std::cos(float(q) * 1.257f) * 7, y - 5 + std::sin(float(q) * 1.257f) * 3, 6, 5, rgb(0xFFD0E6), rgb(0xE88ABF));
        }
        // Lanterns: two of stone and one that hangs.
        for (float x : {180.f, 1110.f}) {
            if (l > .02f) shine(x, 424, 210, 190, rgb(0xFFB45E, .5f * l * (.92f + .08f * std::sin(t() * 7 + x))));
            box(x - 13, 452, 26, 84, rgb(0x6A7294), rgb(0x464E70), 4), box(x - 32, 530, 64, 14, rgb(0x5A6284), 4), box(x - 30, 400, 60, 52, rgb(0x6A7294), rgb(0x4C5476), 6);
            box(x - 18, 408, 36, 36, mix(rgb(0x20264A), rgb(0xFFE9B0), l), mix(rgb(0x20264A), rgb(0xFFA850), l), 4), box(x - 2, 408, 4, 36, rgb(0x5A6284));
            for (int i = 0; i < 9; i++) box(x - 46 + float(i) * 4, 400 - float(i) * 3.4f, 92 - float(i) * 8, 4, rgb(0x7A82A6));
        }
        line({{640, -10}, {760, 96}, {900, 70}, {1300, 10}}, 5, rgb(0x1A1730));
        const float sw = std::sin(t() * .8f) * 5;
        line({{760, 94}, {760 + sw, 142}}, 2, rgb(0x2A2440));
        if (l > .02f) shine(760 + sw, 176, 190, 190, rgb(0xFF8A6A, .42f * l));
        oval(760 + sw, 176, 38, 34, mix(rgb(0x4A2E48), rgb(0xFFE0B8), l), mix(rgb(0x3A2440), rgb(0xFF7E5E), l));
        for (int i = 0; i < 16; i++) oval(840 + float(i) * 28, 74 + 12 * std::sin(float(i) * 1.9f) - float(i) * 2.4f, 16, 9, rgb(i % 2 ? 0x2A3C66 : 0x223258), rgb(0x1A2648));
        // Flowers that open when they are asked.
        for (int i = 0; i < 13; i++) {
            const float x = 880 + float(i) * 31 + 10 * chance(i, 51), y = 640 + 62 * chance(i, 52), h = 56 + 36 * chance(i, 53), w = std::sin(t() * .9f + float(i)) * 5, o = .35f + .65f * flowers_.v, r = 13 * o;
            const Color c = rgb(i % 3 == 0 ? 0x9CC8FF : i % 3 == 1 ? 0xE6B0FF : 0xFFF0C8);
            line({{x, y + 14}, {x + w * .5f, y - h * .5f}, {x + w, y - h}}, 3, rgb(0x2A5E5E), rgb(0x4A9484));
            if (flowers_.v > .02f) shine(x + w, y - h, 46, 46, c.alpha(.45f * flowers_.v));
            for (int q = 0; q < 6; q++) oval(x + w + std::cos(float(q) * 1.047f) * r, y - h + std::sin(float(q) * 1.047f) * r * .8f, 5 + 5 * o, 4 + 5 * o, mix(c, kWhite, .35f), c);
            oval(x + w, y - h, 5, 5, rgb(0xFFE08A));
        }
        for (int i = 0; i < 22; i++) {  // fireflies
            const float a = t() * (.12f + .1f * chance(i, 61)) + float(i) * 1.7f, x = 640 + std::sin(a * 1.3f + float(i)) * 600, y = 470 + std::sin(a * 2.1f) * 130 - 60 * chance(i, 62);
            shine(x, y, 13, 13, rgb(0xD8FF8A, std::max(0.f, std::sin(t() * (1 + chance(i, 63)) + float(i))) * .9f));
        }
    }
};

// A station far from everything. Touch: the great window (another world), the levers, the hatch, the pen that floats.
class FarOrbit final : public Stage {
    Switch hatch_, alert_, push_;
    int world_ = 0;
    float change_ = 1, spin_ = 0;

public:
    bool setSky(const rooms::Sky&) override { return true; }  // there is none out there
    FarOrbit() { own(hatch_).speed = 3, own(alert_).speed = 4, own(push_).speed = 1; }
    Color daylight() const override { return mix(rgb(0xD8E2F4), rgb(0x8A9AC8), night() * .5f); }
    Light ambient() const override { return {mix(day_, tone(), .3f), .2f}; }
    void step(float dt) override {
        change_ = std::min(1.f, change_ + dt * .8f);
        spin_ += dt * (1 + 9 * push_.v);
        if (push_.v > .9f) push_.on = false;
    }
    Color tone() const { return rgb(world_ == 0 ? 0x7AB8FF : world_ == 1 ? 0xFFB07A : 0x9AF0C8); }
    std::string touch(float u, float v) override {
        const float x = u * 1280, y = v * 720;
        if (near(x, y, 600, 270, 235)) return world_ = (world_ + 1) % 3, change_ = 0, "window";
        if (in(x, y, 1010, 150, 220, 400)) return hatch_.on = !hatch_.on, "door";
        if (in(x, y, 40, 330, 270, 200)) return alert_.on = !alert_.on, "panel";
        if (near(x, y, 900, 480, 80)) return push_.on = true, "pen";
        return "";
    }
    void paint() override {
        box(0, 0, 1280, 560, lit(0x8A96B4), lit(0x5A6686));
        for (int i = 0; i < 9; i++) box(float(i) * 160 - 10, 0, 4, 560, lit(0x4A5472)), box(float(i) * 160, 40, 140, 2, lit(0xAAB4CC).alpha(.4f)), oval(float(i) * 160 + 8, 20, 3, 3, lit(0x3E4662)), oval(float(i) * 160 + 134, 20, 3, 3, lit(0x3E4662));
        // Space, through a round window.
        const float cx = 600, cy = 270, R = 226;
        oval(cx, cy, R + 26, R + 26, lit(0xC4CEE2), lit(0x6E7A9A));
        for (int i = 0; i < 12; i++) oval(cx + std::cos(float(i) * .5236f) * (R + 15), cy + std::sin(float(i) * .5236f) * (R + 15), 5, 5, lit(0x4A5472));
        oval(cx, cy, R, R, rgb(0x0A0E2A), rgb(0x03040E));
        for (int i = 0; i < 90; i++) {
            const float a = chance(i, 1) * 2 * kPi + spin_ * .004f, q = R * .97f * std::sqrt(chance(i, 2));
            oval(cx + std::cos(a) * q, cy + std::sin(a) * q, 1.4f, 1.4f, rgb(0xFFFFFF, .4f + .5f * std::fabs(std::sin(t() * .5f + float(i)))), rgb(0xFFFFFF, 0));
        }
        const float o = ease(change_), px = cx + 40 + (1 - o) * 300, py = cy + 34, pr = 128;
        const int light[] = {0x8FD0FF, 0xFFD9A8, 0xC8FFE0}, dark[] = {0x1E4FA0, 0xA8482E, 0x1F7A6A}, belt[] = {0xFFFFFF, 0xC86A40, 0x5AC8A0};
        // A world made of bands that turn, cut by the window's edge.
        for (int k = -31; k <= 31; k++) {
            const float v = float(k) / 32, y = py + v * pr, half = std::sqrt(1 - v * v) * pr, reach = std::sqrt(std::max(0.f, R * R - (y - cy) * (y - cy))) - 2;
            const float a = std::max(px - half, cx - reach), b = std::min(px + half, cx + reach);
            if (b <= a) continue;
            const float wave = .5f + .5f * std::sin(v * 13 + std::sin(v * 5 + spin_ * .1f) * 1.4f);
            const Color c = mix(mix(rgb(light[world_]), rgb(dark[world_]), .25f + .5f * (v * .5f + .5f)), rgb(belt[world_]), wave * .35f);
            line({{a, y}, {b, y}}, pr / 31, mix(c, kWhite, .12f).alpha(o), mix(c, rgb(0x02030C), .78f).alpha(o));
        }
        ring(px, py, pr - 5, 5, rgb(0x070A1E, o)), ring(px, py, pr - 1, 4, tone().alpha(.35f * o));  // the air, and a clean edge
        for (int i = 0; i < 9; i++) {  // storms, or continents, that pass
            const float a = part(chance(i, 21) + spin_ * .006f) * 2 - 1, v = chance(i, 22) * 1.3f - .65f, half = std::sqrt(1 - v * v), x = px + a * half * pr, w = 22 * std::sqrt(std::max(0.f, 1 - a * a));
            if (std::hypot(x - cx, py + v * pr - cy) < R - 30) oval(x, py + v * pr, w, 7, rgb(belt[world_], .55f * o * (1 - std::max(0.f, a))), rgb(belt[world_], 0));
        }
        if (world_ == 1)
            for (float side : {0.f, 1.f}) {
                std::vector<SDL_FPoint> ringed;
                for (int i = 0; i <= 40; i++) {
                    const float a = side * kPi + float(i) / 40 * kPi, x = px + std::cos(a) * pr * 1.65f, y = py + std::sin(a) * 26 - std::cos(a) * 34;
                    if (std::hypot(x - cx, y - cy) < R - 6 && !(side > 0 && std::hypot(x - px, y - py) < pr)) ringed.push_back({x, y});
                    else if (ringed.size() > 1) line(ringed, 9, rgb(0xFFE4C0, .7f * o)), ringed.clear();
                    else ringed.clear();
                }
                if (ringed.size() > 1) line(ringed, 9, rgb(0xFFE4C0, .7f * o));
            }
        const float ma = spin_ * .09f, mx = cx - 60 + std::cos(ma) * 130, my = cy - 70 + std::sin(ma) * 36;
        oval(mx, my, 17, 17, rgb(0xE8ECF6), rgb(0x7A84A0));
        for (int i = 0; i < 2; i++) {  // a ship that goes by
            const float go = part(t() * .028f + float(i) * .5f), x = cx - R + go * 2 * R, y = cy - 120 + float(i) * 200 - go * 40;
            if (std::hypot(x - cx, y - cy) < R - 20) line({{x - 26, y + 4}, {x, y}}, 3, tone().alpha(0), kWhite), oval(x, y, 3, 3, kWhite);
        }
        ring(cx, cy, R - 4, 5, rgb(0x20283E)), line({{cx - 150, cy - 130}, {cx - 90, cy - 176}}, 7, rgb(0xFFFFFF, .22f)), line({{cx - 172, cy - 96}, {cx - 160, cy - 116}}, 7, rgb(0xFFFFFF, .16f));
        // The desk, with what it measures.
        box(30, 330, 290, 186, lit(0x3E4866), lit(0x2A3250), 16), box(46, 346, 258, 104, rgb(0x07101E), rgb(0x0C1A30), 8);
        const Color on = mix(rgb(0x5AE8C0), rgb(0xFF6A6A), alert_.v);
        for (int k = 0; k < 2; k++) {
            std::vector<SDL_FPoint> w;
            for (int i = 0; i <= 60; i++) {
                const float x = float(i) / 60, beat = std::exp(-std::pow((part(x - t() * .25f + float(k) * .3f) - .5f) * 14, 2.f));
                w.push_back({54 + x * 242, 384 + float(k) * 40 - (6 * std::sin(x * 20 + t() * (2 + 4 * alert_.v)) + beat * 24 * (1 + alert_.v * .4f)) * (k ? .6f : 1)});
            }
            line(w, 2.4f, on.alpha(k ? .5f : 1));
        }
        for (int i = 0; i < 12; i++) box(50 + float(i) * 21, 464, 14, 14, mix(lit(0x1E2640), rgb(i % 4 == 0 ? 0xFFC24A : i % 4 == 1 ? 0x5AB8FF : i % 4 == 2 ? 0x5AE8A0 : 0xFF7A8A), std::sin(t() * (1 + chance(i, 31) * 3) + float(i) * 2) > .1f ? .9f : .2f), 3);
        for (int i = 0; i < 4; i++) box(64 + float(i) * 62, 488, 40, 6, rgb(0x161C30), 3), box(64 + float(i) * 62 + (i % 2 ? alert_.v : 1 - alert_.v) * 26, 482, 14, 18, lit(0xD8E0F0), 4);
        clock(172, 220, 54, rgb(0x0C1A30), on);
        // The hatch.
        box(1004, 140, 232, 420, lit(0x4A5472), lit(0x38405C), 40), box(1024, 160, 192, 400, rgb(0x0A1226), mix(rgb(0x0A1226), tone(), .4f), 28);
        for (int i = 0; i < 6 && hatch_.v > .02f; i++) box(1046 + float(i) * 9, 190 + float(i) * 22, 148 - float(i) * 18, 3, tone().alpha(hatch_.v * (.3f + .4f * std::sin(t() * 2 - float(i)))));
        const float up = 400 * (1 - hatch_.v);
        if (up > 6) {
            inside(1024, 160, 192, 400);
            box(1024, 160 - 400 * hatch_.v, 192, 400, lit(0xB4BED4), lit(0x7A86A4), 26);
            const float hy = 330 - 400 * hatch_.v;
            ring(1120, hy, 42, 9, lit(0x4A5472));
            for (int i = 0; i < 3; i++) line({{1120 - std::cos(float(i) * 1.047f) * 42, hy - std::sin(float(i) * 1.047f) * 42}, {1120 + std::cos(float(i) * 1.047f) * 42, hy + std::sin(float(i) * 1.047f) * 42}}, 6, lit(0x4A5472));
            inside();
        }
        for (int i = 0; i < 7; i++) box(1030 + float(i) * 28, 148, 16, 6, i % 2 ? rgb(0xFFC24A) : rgb(0x20263A));
        box(0, 552, 1280, 168, lit(0x505C7C), lit(0x2C3450));
        for (int i = -7; i <= 7; i++) line({{640 + float(i) * 96, 556}, {640 + float(i) * 200, 720}}, 2, lit(0x38405C));
        for (int i = 1; i < 5; i++) box(0, 556 + float(i * i) * 9, 1280, 2, lit(0x38405C));
        box(0, 550, 1280, 6, mix(tone(), kWhite, .3f).alpha(.8f)), shine(640, 556, 700, 40, tone().alpha(.3f));
        // What nobody tied floats.
        const float a = spin_ * .35f, fx = 900 + std::sin(t() * .3f) * 26, fy = 478 + std::sin(t() * .47f) * 24;
        line({{fx - std::cos(a) * 30, fy - std::sin(a) * 30}, {fx + std::cos(a) * 22, fy + std::sin(a) * 22}}, 9, rgb(0xFF8A5A), rgb(0xFF8A5A)), line({{fx + std::cos(a) * 22, fy + std::sin(a) * 22}, {fx + std::cos(a) * 33, fy + std::sin(a) * 33}}, 5, rgb(0xF4E8D0), rgb(0x20263A));
        for (int i = 0; i < 5; i++) oval(860 + std::sin(t() * .2f + float(i) * 1.3f) * 70, 130 + float(i) * 22 + std::cos(t() * .3f + float(i)) * 14, 5 + float(i % 3) * 2, 5 + float(i % 3) * 2, rgb(0xC8E8FF, .25f), rgb(0xFFFFFF, .8f));
    }
};

// A wooden porch in a forest, while it rains. Touch: the lantern, the sky (thunder far away), a bowl that fills, the rain.
class RainShelter final : public Stage {
    Switch light_, bolt_, bowl_, less_;
    float full_ = .4f;

public:
    RainShelter() { own(light_).on = true, own(bolt_).speed = 3.5f, own(bowl_).speed = 2, own(less_).speed = .8f; }
    Color daylight() const override { return mix(mix(rgb(0xBFD2CC), rgb(0xE0B8A0), std::min(1.f, dusk()) * .5f), rgb(0x46587C), night() * .85f); }
    bool setSky(const rooms::Sky& s) override {  // here it always rains: more, or less
        less_.on = !s.falls();
        if (s.kind == rooms::Sky::Kind::Storm) bolt_.on = true;
        return true;
    }
    Light ambient() const override { return {mix(day_, rgb(0xFFDDAE), light_.v * (.3f + .4f * night())), .8f}; }
    void step(float dt) override {
        lamp_ = light_.v;
        if (bolt_.v > .85f) bolt_.on = false;
        if (bowl_.v > .9f) bowl_.on = false;
        full_ = bowl_.on ? std::max(0.f, full_ - dt * 1.2f) : std::min(1.f, full_ + dt * .012f);
    }
    std::string touch(float u, float v) override {
        const float x = u * 1280, y = v * 720;
        if (near(x, y, 1010, 200, 80)) return light_.on = !light_.on, "lamp";
        if (near(x, y, 240, 560, 90)) return bowl_.on = true, "water";
        if (y > 90 && y < 260 && x > 100 && x < 900) return bolt_.on = true, "thunder";
        if (y >= 260 && y < 500 && x > 100 && x < 900) return less_.on = !less_.on, "rain";
        return "";
    }
    void paint() override {
        const float n = night(), wind = std::sin(t() * .5f) * 4, fall = 1 - .75f * less_.v;
        const Color fog = mix(mix(rgb(0xC4D8D4), rgb(0xE8C0A8), std::min(1.f, dusk()) * .5f), rgb(0x24304C), n);
        box(0, 0, 1280, 560, mix(fog, rgb(0x6A8890), .4f * (1 - n)), fog);
        if (bolt_.v > .02f) {
            box(0, 0, 1280, 560, rgb(0xE8F0FF, bolt_.v * .5f));
            line({{520, 40}, {548, 104}, {526, 150}, {566, 214}, {548, 262}}, 4, rgb(0xFFFFFF, bolt_.v), rgb(0xD0E0FF, bolt_.v * .3f));
        }
        for (int k = 0; k < 4; k++) {  // trunks, each row nearer and clearer
            const Color c = mix(fog, mix(rgb(0x1F4A3E), rgb(0x0C1A26), n), .22f + .22f * float(k)), leaf = mix(c, mix(rgb(0x4E9A62), rgb(0x16304A), n), .35f);
            for (int i = 0; i < 9 - k; i++) {
                const float x = (float(i) + .5f * chance(i, 3 + k)) * 1280 / float(8 - k) - 20, w = 14 + float(k) * 11;
                line({{x, 580}, {x + wind * .4f, 260}, {x + wind, -20}}, w, c);
                for (int q = 0; q < 5; q++) oval(x + wind + (float(q) - 2) * (28 + 8 * float(k)), 40 + 26 * chance(q + i * 5, 7 + k) + float(k) * 8, 52 + 10 * float(k), 34 + 6 * float(k), leaf, leaf.alpha(.55f));
            }
            std::vector<SDL_FPoint> bush;
            for (int i = 0; i <= 64; i++) bush.push_back({float(i) * 20, 440 + float(k) * 30 - 15 * std::fabs(std::sin(float(i) * (.7f + .1f * float(k)) + float(k)))});
            hills(bush, 600, leaf, mix(leaf, rgb(0x08141A), .3f));
            weather(0, 0, 1280, 500 + float(k) * 24, .34f * fall, Rain);
        }
        // Fog that crosses.
        for (int i = 0; i < 5; i++) oval(part(t() * .006f * (1 + float(i) * .3f) + chance(i, 9)) * 1800 - 260, 400 + float(i) * 26, 260, 34, fog.alpha(.4f), fog.alpha(0));
        // The porch: roof, posts, rail and floor.
        box(0, 0, 1280, 62, lit(0x6E4A36, .5f), lit(0x4A3024, .4f));
        for (int i = 0; i < 17; i++) box(float(i) * 80, 0, 3, 62, lit(0x3A241A));
        for (int i = 0; i < 26; i++) {  // drops from the edge of the roof
            const float x = 24 + float(i) * 49 + 14 * chance(i, 14), go = part(t() * (.7f + .5f * chance(i, 15)) * (.3f + .7f * fall) + chance(i, 16)), y = 62 + go * go * 500;
            line({{x, y}, {x, y + 9}}, 3, rgb(0xDCECFF, .2f), rgb(0xDCECFF, .8f));
        }
        for (float x : {60.f, 1190.f}) box(x, 50, 34, 540, lit(0x7E563E, .6f), lit(0x5A3A2A, .5f), 4);
        box(0, 470, 1280, 18, lit(0x8A6046, .5f), lit(0x64422F, .4f), 5), box(0, 556, 1280, 12, lit(0x6E4A36, .4f));
        for (int i = 0; i < 27; i++) box(8 + float(i) * 49, 486, 11, 74, lit(0x74503A, .4f), lit(0x54382A, .3f), 3);
        box(0, 566, 1280, 154, lit(0x8E6850, .5f), lit(0x54392C, .4f));
        for (int i = 0; i < 6; i++) box(0, 566 + float(i * i) * 6.4f, 1280, 2, lit(0x3E281E).alpha(.7f));
        oval(520, 600, 420, 12, rgb(0xD8ECFF, .16f), rgb(0xD8ECFF, 0));
        // A bowl under a chain that brings the water down.
        for (int i = 0; i < 20; i++) ring(240, 70 + float(i) * 22, 6, 2.5f, lit(0x4A5A60));
        for (int i = 0; i < 6; i++) oval(240, 70 + part(t() * 1.1f * (.4f + .6f * fall) + float(i) / 6) * 470, 3, 6, rgb(0xDCECFF, .8f), rgb(0xDCECFF, 0));
        box(172, 534, 136, 70, lit(0x53707A, .4f), lit(0x34494F, .3f), 32), oval(240, 540, 66, 13, lit(0x2A3C42)), oval(240, 548 - 8 * full_, 60, 10, mix(rgb(0x8FC4D8), rgb(0x2C4868), n));
        for (int k = 0; k < 2; k++) {
            const float go = part(t() * .9f + float(k) * .5f);
            oval(240, 548 - 8 * full_, 12 + 44 * go, 2 + 7 * go, rgb(0xFFFFFF, 0), rgb(0xFFFFFF, .4f * (1 - go)));
        }
        if (bowl_.v > .02f) for (int i = 0; i < 10; i++) oval(240 + (float(i) - 4.5f) * 16 * bowl_.v * 1.6f, 530 - 60 * std::sin(bowl_.v * kPi) * (1 - .1f * std::fabs(float(i) - 4.5f)), 4, 5, rgb(0xDCECFF, .9f));
        // The lantern, that the wind moves.
        const float sw = std::sin(t() * 1.1f) * 7;
        line({{1010, 56}, {1010 + sw, 150}}, 3, lit(0x30221C));
        if (light_.v > .02f) shine(1010 + sw, 200, 330, 310, rgb(0xFFB45E, .46f * light_.v * (.45f + .55f * n)));
        box(972 + sw, 150, 76, 12, lit(0x3A2A24), 4), box(978 + sw, 162, 64, 78, mix(lit(0x9AA8A8), rgb(0xFFF0C0), light_.v), mix(lit(0x7A8888), rgb(0xFFB45E), light_.v), 8), box(972 + sw, 238, 76, 12, lit(0x3A2A24), 4);
        flame(1010 + sw, 232, 26, light_.v);
        for (float x : {978.f, 1008.f, 1038.f}) box(x + sw, 160, 4, 80, lit(0x3A2A24));
        for (int k = 0; k < 2; k++)  // ferns that hang
            for (int i = 0; i < 9; i++) {
                const float x0 = k ? 760.f : 420.f, a = (float(i) - 4) * .28f, w = std::sin(t() * .9f + float(i) + float(k)) * 5;
                line({{x0, 74}, {x0 + std::sin(a) * 60 + w * .4f, 92 + std::fabs(a) * 6}, {x0 + std::sin(a) * 92 + w, 150 - std::fabs(a) * 20}}, 9, lit(0x3F7A50), lit(0x74B070));
            }
        for (float x : {420.f, 760.f}) box(x - 26, 58, 52, 30, lit(0xB4744E, .3f), lit(0x84502F, .3f), 9);
        plant(1130, 640, 60, 0x4E9A62, 0x5A7480);
        box(330, 628, 88, 14, lit(0x7A4E8A, .4f), 7), box(338, 640, 72, 10, lit(0x5A3868), 5);
    }
};

// Almost nothing: a wall, a line, a great circle that is the hour, and one plant. Touch: anywhere, another colour.
class BlankHour final : public Stage {
    int tone_ = 0;
    float hue_ = 0;
    Switch beat_;
    static Color pick(const int* c, float hue) {
        const int a = int(hue) % 4;
        return mix(rgb(c[a]), rgb(c[(a + 1) % 4]), ease(part(hue)));
    }

public:
    BlankHour() { own(beat_).speed = 3; }
    Light ambient() const override { return {mix(mix(day_, kWhite, .45f), circle(), .12f), .6f}; }
    void step(float dt) override {
        hue_ += (float(tone_) - hue_) * (1 - std::exp(-dt * 2.4f));
        if (beat_.v > .9f) beat_.on = false;
    }
    Color circle() const {
        static const int c[] = {0xF2A37C, 0x7FA6C9, 0xE3C36B, 0x9DB28C};
        return pick(c, hue_);
    }
    std::string touch(float, float) override { return tone_++, beat_.on = true, "lamp"; }
    void paint() override {
        static const int walls[] = {0xF3ECE4, 0xE8EDF1, 0xF1EDE0, 0xEAEDE4};
        const Color wall = pick(walls, hue_), dark{.62f + .38f * day_.r, .62f + .38f * day_.g, .62f + .38f * day_.b, 1};
        auto calm = [&](Color c, float k = 1) { return Color{c.r * dark.r * k, c.g * dark.g * k, c.b * dark.b * k, c.a}; };
        box(0, 0, 1280, 560, calm(wall), calm(wall, .95f)), box(0, 560, 1280, 160, calm(wall, .87f), calm(wall, .80f));
        // The light of a window that is not seen walks along the wall as the day goes.
        const float day = clamp01((hour_ - 6) / 14), x = 120 + 820 * day;
        const float sun = 1 - night();
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < 44; i++) box(x + float(k) * 124 + (160 * day - 80) * float(i) / 44, 120 + float(i) * 10, 104, 10, Color{1, 1, 1, .36f * sun * (1 - float(i) / 60)});
        // The circle goes up by day and down by night; a small one goes round it with the minutes.
        const float up = std::sin(clamp01((hour_ - 5) / 16) * kPi), cy = 420 - 190 * up, r = 128 + 3 * std::sin(t() * .5f) + 10 * std::sin(beat_.v * kPi);
        oval(410, cy, r, r, calm(mix(circle(), kWhite, .10f)), calm(circle()));
        const float m = part(hour_) * 2 * kPi;
        ring(410, cy, r + 34, 1.4f, calm(circle(), .7f).alpha(.45f)), oval(410 + std::sin(m) * (r + 34), cy - std::cos(m) * (r + 34), 7, 7, calm(circle(), .62f));
        box(0, 558, 1280, 3, calm(wall, .70f));
        // One shelf, one vase, one branch.
        box(890, 372, 260, 7, calm(rgb(0x4A423C))), box(930, 322, 38, 50, calm(rgb(0xFFFFFF), .96f), calm(wall, .82f), 14);
        const float w = std::sin(t() * .6f) * 4;
        line({{949, 326}, {960 + w * .4f, 250}, {1000 + w, 178}}, 3, calm(rgb(0x6A5A4C)));
        for (int i = 0; i < 7; i++) oval(958 + float(i) * 7 + w * float(i) / 7 + (i % 2 ? 13.f : -11.f), 268 - float(i) * 14, 13, 7, calm(mix(circle(), rgb(0x6E8A6A), .55f)), calm(rgb(0x6E8A6A)));
        box(1040, 344, 66, 13, calm(circle(), .85f), 2), box(1046, 331, 56, 13, calm(rgb(0x4A5560)), 2), box(1040, 358, 74, 14, calm(rgb(0xD8CEC0)), 2);
        for (int i = 0; i < 14; i++) {  // dust in the light
            const float go = part(t() * .02f * (1 + chance(i, 3)) + chance(i, 4));
            oval(x - 60 + 330 * chance(i, 5) + std::sin(t() * .4f + float(i)) * 12, 540 - go * 400, 2, 2, Color{1, 1, 1, .8f * std::sin(go * kPi) * (1 - night())}, Color{1, 1, 1, 0});
        }
    }
};

// A wall and a floor in the colour that is asked: where to begin a room of one's own.
class Plain final : public Stage {
public:
    Light ambient() const override { return {mix(day_, kWhite, .3f), 0}; }
    std::string touch(float, float) override { return ""; }
    void paint() override {
        auto tone = [&](float white, float dark) { const Color c = mix(accent_, kWhite, white); return Color{c.r * day_.r * dark, c.g * day_.g * dark, c.b * day_.b * dark, 1}; };
        box(0, 0, 1280, 520, tone(.62f, 1), tone(.48f, .96f));
        shine(640, 220, 620, 330, Color{1, 1, 1, .10f * (1 - night())});
        box(0, 508, 1280, 14, tone(.8f, 1), tone(.7f, .9f));
        box(0, 522, 1280, 198, tone(.18f, .74f), tone(.05f, .55f));
        for (int i = 1; i < 6; i++) box(0, 522 + float(i * i) * 7, 1280, 2, tone(0, .45f).alpha(.35f));
    }
};
}  // namespace

std::unique_ptr<LiveScene> makeWorld(const std::string& name) {
    if (name == "hearth") return std::make_unique<Hearth>();
    if (name == "skyline") return std::make_unique<Skyline>();
    if (name == "moon-garden") return std::make_unique<MoonGarden>();
    if (name == "far-orbit") return std::make_unique<FarOrbit>();
    if (name == "rain-shelter") return std::make_unique<RainShelter>();
    if (name == "plain") return std::make_unique<Plain>();
    if (name == "blank-hour") return std::make_unique<BlankHour>();
    return nullptr;
}
}  // namespace mnx::ui
