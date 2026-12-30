// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/figures.h"

#include <algorithm>
#include <cmath>

namespace mnx::ui {
namespace {
constexpr float kPi = 3.14159265f;
}

void drawMark(Canvas& c, float x, float y, float size, float progress, float alpha) {
    // Two walls and a valley, in a square of side 1. tools/make_icon.py draws the same shape.
    const float px[] = {.14f, .14f, .20f, .50f, .80f, .86f, .86f}, py[] = {.86f, .30f, .20f, .56f, .20f, .30f, .86f};
    std::vector<SDL_FPoint> points;
    for (int i = 0; i < 7; i++) points.push_back({x + px[i] * size, y + py[i] * size});
    const float light = ease((progress - .7f) / .3f) * alpha;
    c.glow(x + size * .5f, y + size * .80f, size * .42f, size * .42f, kMint.alpha(.55f * light));
    c.stroke(points, size * .125f, kMint.alpha(alpha), kViolet.alpha(alpha), ease(progress / .8f));
    c.ellipse(x + size * .5f, y + size * .80f, size * .075f, size * .075f, kWhite.alpha(light), kWhite.alpha(light));
}

void drawLumi(Canvas& c, float x, float y, float size, const avatar::Look& look, avatar::State state, double time, float alpha, int style) {
    const float t = float(std::fmod(time, 3600.));
    const Color tone{look.r, look.g, look.b, alpha};
    const float hop = std::sin(t * (1.4f + look.energy * 1.6f)) * size * (.015f + .03f * look.energy);
    const float talk = look.voice * (.6f + .4f * std::sin(t * 17));
    const float squash = 1 + .03f * std::sin(t * (2 + look.energy * 3)) + .05f * talk;
    const float w = size * .42f / squash, h = size * .40f * squash;
    y += hop;

    c.ellipse(x, y + size * .52f - hop, size * .34f, size * .05f, Color{0, 0, 0, .38f * alpha}, Color{0, 0, 0, 0});
    c.glow(x, y, size * (.95f + .15f * talk), size * (.90f + .15f * talk), tone.alpha(.30f + .25f * look.energy));

    // Ears: two small flames, which rise when it listens.
    const float up = state == avatar::State::Listening ? .12f : state == avatar::State::Disconnected ? -.10f : 0.f;
    if (style == 1) {  // Sol: rays all round
        for (int i = 0; i < 11; i++) {
            const float a = -kPi * (.02f + .96f * float(i) / 10), out = 1.28f + up * .8f + .05f * std::sin(t * 2.6f + float(i));
            c.stroke({{x + std::cos(a) * w * 1.04f, y + std::sin(a) * h * 1.04f}, {x + std::cos(a) * w * out, y + std::sin(a) * h * out}}, size * .045f, mix(tone, kWhite.alpha(alpha), .35f), tone);
        }
    } else if (style == 2) {  // Nube: a cloud
        for (int i = 0; i < 5; i++) {
            const float a = -kPi * (.10f + .80f * float(i) / 4), puff = w * (.42f + .03f * std::sin(t * 1.7f + float(i) * 1.3f));
            const Color cloud = mix(kWhite.alpha(alpha), tone, .30f);
            c.ellipse(x + std::cos(a) * w * .78f, y + std::sin(a) * h * (.80f + up), puff, puff * .92f, mix(kWhite.alpha(alpha), tone, .10f), cloud);
        }
    } else if (style == 3) {  // Gota: an antenna with a light
        const float sway = std::sin(t * 2.1f) * size * .03f, top = y - h * (1.42f + up);
        c.stroke({{x, y - h * .92f}, {x + sway * .5f, y - h * 1.16f}, {x + sway, top}}, size * .035f, tone, mix(tone, kWhite.alpha(alpha), .3f));
        c.glow(x + sway, top, size * .13f, size * .13f, tone.alpha(.5f + .4f * talk));
        c.ellipse(x + sway, top, size * .045f, size * .045f, kWhite.alpha(alpha), tone);
    }
    else for (float side : {-1.f, 1.f}) {
        const float sway = std::sin(t * 2.3f + side) * size * .015f;
        c.stroke({{x + side * w * .52f, y - h * .70f}, {x + side * w * .74f + sway, y - h * (1.18f + up)}}, size * .10f,
                 mix(tone, kWhite.alpha(alpha), .25f), tone);
    }
    const Color skin = mix(kWhite.alpha(alpha), tone, .16f), shade = mix(kWhite.alpha(alpha), tone, .52f);
    c.ellipse(x, y, w, h, skin, shade);
    c.ellipse(x - w * .30f, y - h * .42f, w * .34f, h * .22f, Color{1, 1, 1, .55f * alpha}, Color{1, 1, 1, 0});

    // Face. It looks up when it thinks, and aside from time to time.
    const Color ink{.07f, .10f, .20f, alpha};
    const float gx = state == avatar::State::Thinking ? .10f * std::sin(t * .9f) : .05f * std::sin(t * .37f) * std::sin(t * .9f);
    const float gy = state == avatar::State::Thinking ? -.12f : 0.f;
    const float blinkAt = std::fmod(t, 4.3f), blink = blinkAt < .16f ? std::fabs(blinkAt - .08f) / .08f : 1;
    const float open = clamp01(look.openness) * blink;
    for (float side : {-1.f, 1.f}) {
        const float ex = x + (side * .36f + gx) * w, ey = y + (-.06f + gy) * h;
        if (open < .18f) {
            c.stroke({{ex - w * .11f, ey}, {ex, ey + h * .05f}, {ex + w * .11f, ey}}, size * .022f, ink, ink);
        } else {
            c.ellipse(ex, ey, w * .115f, h * .185f * open, ink, ink);
            c.ellipse(ex + w * .035f, ey - h * .07f * open, w * .035f, w * .035f, kWhite.alpha(alpha), kWhite.alpha(alpha));
        }
        c.ellipse(x + side * w * .58f + gx * w, y + h * .24f, w * .13f, h * .08f, Color{1, .48f, .60f, .42f * alpha}, Color{1, .48f, .60f, 0});
    }
    const float mx = x + gx * w, my = y + h * (.26f + gy * .5f);
    if (state == avatar::State::Speaking || talk > .06f) {
        const float gape = state == avatar::State::Speaking ? .05f + .16f * talk : .03f + .06f * talk;
        c.ellipse(mx, my + h * .03f, w * .13f, h * gape, ink, ink);
    } else if (state == avatar::State::Error) {
        c.stroke({{mx - w * .12f, my + h * .06f}, {mx, my}, {mx + w * .12f, my + h * .06f}}, size * .02f, ink, ink);
    } else if (state == avatar::State::Disconnected) {
        c.ellipse(mx, my + h * .02f, w * .05f, h * .04f, ink, ink);
    } else {
        c.stroke({{mx - w * .13f, my}, {mx - w * .05f, my + h * .06f}, {mx + w * .05f, my + h * .06f}, {mx + w * .13f, my}},
                 size * .02f, ink, ink);
    }

    if (state == avatar::State::Thinking || state == avatar::State::Connecting) {
        for (int i = 0; i < 3; i++) {
            const float a = t * (state == avatar::State::Thinking ? 1.6f : 3.2f) + float(i) * 2 * kPi / 3;
            const float depth = .6f + .4f * std::sin(a);
            const float r = size * .026f * (.7f + .5f * depth);
            c.ellipse(x + std::cos(a) * w * 1.35f, y - h * .1f + std::sin(a) * h * .30f, r, r, kWhite.alpha(alpha * depth), tone.alpha(depth));
        }
    }
    if (state == avatar::State::Disconnected)
        for (int i = 0; i < 3; i++) {
            const float v = std::fmod(t * .35f + float(i) / 3, 1.f);
            c.text(x + w * (.85f + .5f * v), y - h * (.7f + .9f * v), "z", Font::Bold, size * (.07f + .06f * v),
                   kMuted.alpha(alpha * std::sin(v * kPi)), Align::Center);
        }
}

void drawIcon(Canvas& canvas, int which, float x, float y, float r, Color c) {
    const float w = r * .24f;
    auto line = [&](std::vector<SDL_FPoint> p) {
        for (auto& q : p) q = {x + q.x * r, y + q.y * r};
        canvas.stroke(p, w, c, c);
    };
    auto dot = [&](float u, float v, float q) { canvas.ellipse(x + u * r, y + v * r, q * r, q * r, c, c); };
    auto circle = [&](float u, float v, float q) { canvas.outline({x + (u - q) * r, y + (v - q) * r, 2 * q * r, 2 * q * r}, q * r, w, c); };
    switch (which) {
        case 0: line({{-.85f, .85f}, {-.85f, -.15f}, {0, -.9f}, {.85f, -.15f}, {.85f, .85f}, {-.85f, .85f}}), dot(0, .28f, .24f); break;             // a roof and its light
        case 1: for (float u : {-.5f, .5f}) for (float v : {-.5f, .5f}) canvas.outline({x + (u - .32f) * r, y + (v - .32f) * r, .64f * r, .64f * r}, .16f * r, w, c); break;
        case 2: circle(0, 0, .82f), dot(-.3f, -.12f, .13f), dot(.3f, -.12f, .13f), line({{-.32f, .28f}, {0, .45f}, {.32f, .28f}}); break;           // a face
        case 3: for (int k = 0; k < 5; k++) { const float h = k == 2 ? .85f : k % 2 ? .55f : .25f; line({{-.8f + .4f * float(k), -h}, {-.8f + .4f * float(k), h}}); } break;  // a voice
        case 4: line({{-.95f, .1f}, {-.45f, .1f}, {-.15f, -.75f}, {.2f, .75f}, {.45f, .1f}, {.95f, .1f}}); break;                                       // a pulse
        default: for (int k = 0; k < 3; k++) { const float v = -.6f + .6f * float(k), u = k == 1 ? .35f : -.35f; line({{-.9f, v}, {.9f, v}}), dot(u, v, .24f); } break;  // three sliders
    }
}

void drawBit(Canvas& canvas, const std::string& shape, float x, float y, float size, float degrees, Color c) {
    const float r = degrees * 3.14159265f / 180, cs = std::cos(r), sn = std::sin(r), s = size / 2;
    auto at = [&](float u, float v) { return SDL_FPoint{x + (cs * u - sn * v) * s, y + (sn * u + cs * v) * s}; };
    if (shape == "heart") {
        const SDL_FPoint a = at(-.42f, -.25f), b = at(.42f, -.25f);
        canvas.ellipse(a.x, a.y, s * .52f, s * .52f, c, c);
        canvas.ellipse(b.x, b.y, s * .52f, s * .52f, c, c);
        for (float k = 0; k < 1; k += .2f) canvas.stroke({at(-.72f + .72f * k, .08f + .1f * k), at(0, .85f - .35f * k), at(.72f - .72f * k, .08f + .1f * k)}, s * .34f, c, c);
    } else if (shape == "note") {
        const SDL_FPoint a = at(-.35f, .6f);
        canvas.ellipse(a.x, a.y, s * .42f, s * .32f, c, c);
        canvas.stroke({at(.02f, .55f), at(.02f, -.9f), at(.55f, -.55f)}, s * .18f, c, c);
    } else if (shape == "bubble") {
        canvas.ellipse(x, y, s, s, c.alpha(.08f), c.alpha(.55f));
        canvas.ellipse(x - s * .35f, y - s * .38f, s * .2f, s * .16f, Color{1, 1, 1, c.a}, Color{1, 1, 1, 0});
    } else if (shape == "leaf") {
        canvas.stroke({at(-.8f, 0), at(0, -.22f), at(.8f, 0)}, s * .55f, c, c.alpha(.7f));
    } else if (shape == "z") {
        canvas.stroke({at(-.5f, -.6f), at(.5f, -.6f), at(-.5f, .6f), at(.5f, .6f)}, s * .24f, c, c);
    } else {
        const int points = shape == "star" ? 5 : 4;
        canvas.glow(x, y, s * 1.6f, s * 1.6f, c.alpha(.45f));
        for (int i = 0; i < points; i++) {
            const float an = float(i) / float(points) * 6.2831853f - 1.5708f;
            canvas.stroke({{x, y}, at(std::cos(an), std::sin(an))}, s * .34f, c, c.alpha(.2f));
        }
    }
}

void drawIndicator(Canvas& c, float x, float y, float radius, const avatar::Look& look, avatar::State state, double time, float alpha) {
    const float t = float(std::fmod(time, 3600.));
    const Color tone{look.r, look.g, look.b, alpha};
    if (state == avatar::State::Thinking || state == avatar::State::Connecting) {
        for (int i = 0; i < 3; i++) {
            const float v = .5f + .5f * std::sin(t * 5 - float(i) * .9f), r = radius * (.32f + .16f * v);
            c.ellipse(x + float(i - 1) * radius * .95f, y, r, r, tone.alpha(.5f + .5f * v), tone.alpha(.5f + .5f * v));
        }
        return;
    }
    if (state == avatar::State::Listening || state == avatar::State::Speaking) {
        for (int i = 0; i < 5; i++) {
            const float own = .5f + .5f * std::sin(t * (6 + float(i)) + float(i) * 1.7f);
            const float h = radius * (.45f + 1.4f * std::max(look.voice, .18f) * own);
            c.round({x + float(i - 2) * radius * .48f - radius * .13f, y - h, radius * .26f, h * 2}, radius * .13f, tone, tone);
        }
        return;
    }
    const float beat = state == avatar::State::Idle ? .5f + .5f * std::sin(t * 2) : 0;
    c.glow(x, y, radius * 2, radius * 2, tone.alpha(.25f + .25f * beat));
    c.ellipse(x, y, radius * .5f, radius * .5f, tone, tone);
}
}  // namespace mnx::ui
