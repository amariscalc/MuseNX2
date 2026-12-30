// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/scene_kit.h"

namespace mnx::ui {
void Stage::update(double time, double hour) {
    const float dt = std::clamp(float(time - last_), 0.f, .1f);
    last_ = time_ = time;
    hour_ = float(hour);
    for (Switch* s : switches_) s->v += ((s->on ? 1.f : 0.f) - s->v) * (1 - std::exp(-dt * s->speed));
    step(dt);
    day_ = daylight();
}

// The scene fills `r` as a video does. With round corners, they are painted with what is around.
void Stage::draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) {
    s_ = std::max(r.w / 1280, r.h / 720);
    r_ = {r.cx() - 640 * s_, r.cy() - 360 * s_, 1280 * s_, 720 * s_};
    seen_ = r;
    c_ = &canvas, a_ = alpha, l_ = light;
    inside();
    paint();
    SDL_RenderSetClipRect(canvas.renderer(), nullptr);
    if (radius > 1) corners(canvas, r, radius);
}

void Stage::corners(Canvas& canvas, const Rect& r, float radius) {
    const Color out{.055f, .085f, .165f, a_};
    for (float w = 1; w < radius * .42f; w += 2) canvas.outline({r.x - w, r.y - w, r.w + 2 * w, r.h + 2 * w}, radius + w * 1.6f, 2.4f, out);
}

void Stage::inside(float x, float y, float w, float h) {
    const float x0 = std::max(seen_.x, X(x)), y0 = std::max(seen_.y, Y(y)), x1 = std::min(seen_.x + seen_.w, X(x + w)), y1 = std::min(seen_.y + seen_.h, Y(y + h)), k = c_->scale();
    const SDL_Rect clip{int(x0 * k), int(y0 * k), std::max(0, int(std::ceil((x1 - x0) * k))), std::max(0, int(std::ceil((y1 - y0) * k)))};
    SDL_RenderSetClipRect(c_->renderer(), &clip);
}

Color Stage::lit(int c, float lamp) const {
    const Color warm = rgb(c), k{warm.r * day_.r, warm.g * day_.g, warm.b * day_.b, 1};
    return mix(k, {std::min(1.f, warm.r * 1.02f), warm.g * .86f, warm.b * .66f, 1}, lamp_ * (.30f + .35f * lamp) * (.25f + .75f * night()));
}

void Stage::box(float x, float y, float w, float h, Color top, Color low, float radius) {
    const Rect b{X(x), Y(y), w * s_, h * s_};
    radius < .5f ? c_->fill(b, C(top), C(low)) : c_->round(b, radius * s_, C(top), C(low));
}

void Stage::line(std::vector<SDL_FPoint> p, float w, Color from, Color to) {
    for (auto& q : p) q = {X(q.x), Y(q.y)};
    c_->stroke(p, w * s_, C(from), C(to));
}

void Stage::hills(std::vector<SDL_FPoint> tops, float low, Color top, Color bottom) {
    for (auto& q : tops) q = {X(q.x), Y(q.y)};
    c_->hills(tops, Y(low), C(top), C(bottom));
}

void Stage::sky(float x, float y, float w, float h, float low) {
    const float n = night(), d = std::min(1.f, dusk());
    box(x, y, w, h, mix(mix(rgb(0x5AB2E8), rgb(0x6A5FA8), d * .8f), rgb(0x0B1230), n), mix(mix(rgb(0xCDEBF5), rgb(0xFFB27A), d), rgb(0x27325E), n));
    if (n > .3f)
        for (int i = 0; i < 42; i++) {
            const float glint = .55f + .45f * std::sin(t() * (1 + chance(i, 3) * 2) + float(i));
            oval(x + chance(i, 1) * w, y + chance(i, 2) * h * low, 1.5f, 1.5f, rgb(0xFFFFFF, glint * (n - .3f) * 1.4f), rgb(0xFFFFFF, 0));
        }
    // The sun and the moon go over as the hours pass.
    constexpr float kPi = 3.14159265f;
    const float sun = (hour_ - 5.5f) / 14, moon = part((hour_ + 24 - 18.5f) / 24) * 24 / 12;
    if (sun > 0 && sun < 1) {
        const float sx = x + w * (.06f + .88f * sun), sy = y + h * (low - .48f * std::sin(sun * kPi));
        shine(sx, sy, 90, 90, rgb(0xFFE2A0, .55f));
        oval(sx, sy, 21, 21, rgb(0xFFF7DC), mix(rgb(0xFFDD88), rgb(0xFF9A5A), d));
    }
    if (moon > 0 && moon < 1) {
        const float mx = x + w * (.08f + .84f * moon), my = y + h * (low - .04f - .42f * std::sin(moon * kPi));
        shine(mx, my, 70, 70, rgb(0xBFD4FF, .35f * n));
        oval(mx, my, 18, 18, rgb(0xFFFDF0, n), rgb(0xDDE6FF, n));
        oval(mx - 5, my + 3, 4, 3, rgb(0xC9D2EA, n * .7f), rgb(0xC9D2EA, 0));
    }
    const Color cloud = mix(mix(rgb(0xFFFFFF, .85f), rgb(0xFFC9A8, .8f), d), rgb(0x46507E, .5f), n);
    for (int i = 0; i < 4; i++) {
        const float cx = x - 80 + part(t() * .0022f * (1 + float(i) * .35f) + chance(i, 5)) * (w + 160), cy = y + 26 + 30 * float(i);
        for (int k = 0; k < 4; k++) {
            const float px = cx + float(k - 1) * 24, fade = std::clamp(std::min(px - x, x + w - px) / 40, 0.f, 1.f);
            if (fade > 0) oval(px, cy + float(k % 2) * 4, 26, 11 + float(k % 3) * 3, cloud.alpha(fade), cloud.alpha(fade * .2f));
        }
    }
}

void Stage::weather(float x, float y, float w, float h, float much, Weather kind) {
    if (much < .02f || kind == Clear) return;
    if (kind == Rain) {
        box(x, y, w, h, rgb(0x2A3850, .34f * much));
        for (int i = 0; i < int(w / 11); i++) {
            const float go = part(t() * (1.5f + chance(i, 52)) + chance(i, 51)), px = x + chance(i, 53) * w - go * 14, py = y + go * (h + 30) - 30, tall = 16 + 14 * chance(i, 54);
            const float a = std::max(y, py), b = std::min(y + h, py + tall);
            if (px > x + 2 && b > a) line({{px, a}, {px - (b - a) * .14f, b}}, 1.4f, rgb(0xCFE4FF, .1f * much), rgb(0xCFE4FF, .55f * much));
        }
    } else {
        box(x, y, w, h, rgb(0xDDE8FF, .10f * much));
        for (int i = 0; i < int(w / 11); i++) {
            const float go = part(t() * (.05f + .06f * chance(i, 62)) + chance(i, 61)), size = 2 + 3 * chance(i, 64);
            const float px = x + chance(i, 63) * w + std::sin(t() * (.6f + chance(i, 65)) + float(i)) * 14, py = y + go * h;
            if (px > x + size && px < x + w - size) oval(px, py, size, size, rgb(0xFFFFFF, .9f * much), rgb(0xFFFFFF, .1f * much));
        }
    }
}

void Stage::clock(float x, float y, float r, Color face, Color ink) {
    ring(x, y, r, r * .12f, ink);
    oval(x, y, r, r, face);
    for (int i = 0; i < 12; i++) {
        const float a = float(i) * .5235988f, q = i % 3 ? .86f : .78f;
        line({{x + std::sin(a) * r * q, y - std::cos(a) * r * q}, {x + std::sin(a) * r * .94f, y - std::cos(a) * r * .94f}}, r * (i % 3 ? .03f : .06f), ink);
    }
    const float h = hour_ / 12 * 6.2831853f, m = part(hour_) * 6.2831853f;
    line({{x, y}, {x + std::sin(h) * r * .5f, y - std::cos(h) * r * .5f}}, r * .09f, ink);
    line({{x, y}, {x + std::sin(m) * r * .74f, y - std::cos(m) * r * .74f}}, r * .06f, ink);
    const float s = std::sin(t() * 3.14159f) * .02f;  // it beats
    oval(x + s, y, r * .08f, r * .08f, ink);
}

void Stage::plant(float x, float y, float size, int leaf, int pot, float wind) {
    for (int i = 0; i < 9; i++) {
        const float lean = (float(i) - 4) * .24f * size + std::sin(t() * .9f + float(i)) * size * .04f * wind, top = size * (1.05f + .55f * chance(i, 42) - std::fabs(float(i) - 4) * .09f);
        const Color c = lit(leaf, .2f);
        line({{x, y}, {x + lean * .5f, y - top * .6f}, {x + lean * 1.25f, y - top}}, size * .11f, mix(c, lit(0x10301E), .25f), mix(c, lit(0xE8FFC8), i % 2 ? .22f : .05f));
    }
    box(x - size * .42f, y - size * .02f, size * .84f, size * .72f, lit(pot, .3f), mix(lit(pot), lit(0x201018), .35f), size * .14f);
    box(x - size * .48f, y - size * .06f, size * .96f, size * .15f, mix(lit(pot, .3f), lit(0xFFFFFF), .12f), size * .05f);
}

void Stage::flame(float x, float y, float size, float much) {
    if (much < .02f) return;
    shine(x, y - size * .5f, size * 3.4f, size * 3, rgb(0xFF9A3C, .34f * much * (.85f + .15f * std::sin(t() * 9) * std::sin(t() * 5.3f))));
    for (int i = 0; i < 9; i++) {
        const float go = part(t() * (.9f + .5f * chance(i, 71)) + chance(i, 72)), side = (chance(i, 73) - .5f) * size * (1.1f - go), r = size * .34f * (1 - go) * (.6f + .6f * chance(i, 74)) * much;
        const Color c = mix(rgb(0xFFF0A8), rgb(0xFF5A28), std::min(1.f, go * 1.5f));
        oval(x + side + std::sin(t() * 6 + float(i)) * size * .05f, y - go * size * 1.25f, r, r * 1.5f, c.alpha(.9f * (1 - go)), c.alpha(0));
    }
}
}  // namespace mnx::ui
