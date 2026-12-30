// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/props_view.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "core/zip.h"
#include "media/picture.h"
#include "ui/scene_kit.h"

namespace mnx::ui {
namespace {
// Draws in a square of side 2 with its middle at 0, turned and grown as a whole.
struct Pen {
    Canvas& canvas;
    float x, y, s, cs, sn, alpha;
    Color light;
    SDL_FPoint at(float u, float v) const { return {x + (cs * u - sn * v) * s, y + (sn * u + cs * v) * s}; }
    Color c(int k, float a = 1) const { Color q = rgb(k); return {q.r * light.r, q.g * light.g, q.b * light.b, a * alpha}; }
    Color own(int k, float a = 1) const { return rgb(k, a * alpha); }  // with a light of its own
    void oval(float u, float v, float rx, float ry, Color in, Color out) const {
        const SDL_FPoint p = at(u, v);
        const bool tilted = std::fabs(sn) > .05f && std::fabs(rx - ry) > .01f;
        if (!tilted) return canvas.ellipse(p.x, p.y, rx * s, ry * s, in, out);
        const float r = std::min(rx, ry), l = std::max(rx, ry) - r;
        canvas.stroke(rx > ry ? std::vector<SDL_FPoint>{at(u - l, v), at(u + l, v)} : std::vector<SDL_FPoint>{at(u, v - l), at(u, v + l)}, 2 * r * s, in, in);
    }
    void glow(float u, float v, float r, Color q) const { const SDL_FPoint p = at(u, v); canvas.glow(p.x, p.y, r * s, r * s, q); }
    void line(std::vector<SDL_FPoint> p, float w, Color a, Color b) const {
        for (auto& q : p) q = at(q.x, q.y);
        canvas.stroke(p, w * s, a, b);
    }
    void line(std::vector<SDL_FPoint> p, float w, Color a) const { line(std::move(p), w, a, a); }
    // A plate: as many bands as its height needs, so that it turns with the rest and its corners are square.
    void plate(float u, float v, float w, float h, Color top, Color low) const { plate4(at(u, v), at(u + w, v), at(u + w, v + h), at(u, v + h), top, low); }
    void plate4(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c2, SDL_FPoint d, Color top, Color low) const {
        const float k = canvas.scale();
        auto one = [&](SDL_FPoint p, Color q) { return SDL_Vertex{{p.x * k, p.y * k}, {Uint8(clamp01(q.r) * 255), Uint8(clamp01(q.g) * 255), Uint8(clamp01(q.b) * 255), Uint8(clamp01(q.a) * 255)}, {}}; };
        const SDL_Vertex v[] = {one(a, top), one(b, top), one(c2, low), one(d, low)};
        const int i[] = {0, 1, 2, 0, 2, 3};
        SDL_SetRenderDrawBlendMode(canvas.renderer(), SDL_BLENDMODE_BLEND);
        SDL_RenderGeometry(canvas.renderer(), nullptr, v, 4, i, 6);
    }
};

void drawKind(const Pen& p, const std::string& kind, float t, double hour, float on, const rooms::Sky& sky) {
    if (kind == "plant") {
        for (int i = 0; i < 9; i++) {
            const float lean = (float(i) - 4) * .2f + std::sin(t * .9f + float(i)) * .04f, top = 1.0f + .5f * chance(i, 42) - std::fabs(float(i) - 4) * .08f;
            p.line({{0, .35f}, {lean * .5f, .35f - top * .55f}, {lean * 1.2f, .35f - top * .9f}}, .1f, p.c(0x2F6B48), p.c(i % 2 ? 0x8FCB7E : 0x5FA567));
        }
        p.plate(-.36f, .34f, .72f, .62f, p.c(0xE08A62), p.c(0xA85A3E)), p.plate(-.42f, .30f, .84f, .13f, p.c(0xF0A078), p.c(0xC87450));
    } else if (kind == "lamp") {
        p.line({{0, .88f}, {0, -.3f}}, .06f, p.c(0x3A2E30)), p.oval(0, .92f, .34f, .07f, p.c(0x4A3C3E), p.c(0x33282A));
        if (on > .02f) p.glow(0, -.45f, 1.9f, p.own(0xFFBE70, .38f * on));
        p.plate4(p.at(-.24f, -.95f), p.at(.24f, -.95f), p.at(.46f, -.25f), p.at(-.46f, -.25f), mix(p.c(0xF2E6CE), p.own(0xFFF0C4), on), mix(p.c(0xD8C8A8), p.own(0xFFC472), on));
    } else if (kind == "clock") {
        p.oval(0, 0, .98f, .98f, p.c(0x5A4238), p.c(0x3E2C26)), p.oval(0, 0, .85f, .85f, p.c(0xFFFAEC), p.c(0xEFE4CC));
        for (int i = 0; i < 12; i++) {
            const float a = float(i) * .5235988f, q = i % 3 ? .72f : .64f;
            p.line({{std::sin(a) * q, -std::cos(a) * q}, {std::sin(a) * .78f, -std::cos(a) * .78f}}, i % 3 ? .03f : .06f, p.c(0x3E2C26));
        }
        const float h = float(hour) / 12 * 6.2831853f, m = part(float(hour)) * 6.2831853f;
        p.line({{0, 0}, {std::sin(h) * .42f, -std::cos(h) * .42f}}, .09f, p.c(0x3E2C26)), p.line({{0, 0}, {std::sin(m) * .64f, -std::cos(m) * .64f}}, .055f, p.c(0xC4553F)), p.oval(0, 0, .07f, .07f, p.c(0x3E2C26), p.c(0x3E2C26));
    } else if (kind == "picture") {
        p.plate(-.98f, -.72f, 1.96f, 1.44f, p.c(0xA87850), p.c(0x7A5236)), p.plate(-.86f, -.6f, 1.72f, 1.2f, p.c(0x7CC4E0), p.c(0xFFE2B4));
        p.oval(.4f, -.18f, .17f, .17f, p.c(0xFFF6D0), p.c(0xFFD27A));
        p.plate4(p.at(-.86f, .3f), p.at(-.2f, -.1f), p.at(.5f, .6f), p.at(-.86f, .6f), p.c(0x5E8FA0), p.c(0x3F7080));
        p.plate4(p.at(-.2f, .42f), p.at(.86f, .08f), p.at(.86f, .6f), p.at(-.2f, .6f), p.c(0x4E9A6E), p.c(0x2F6B50));
    } else if (kind == "candle") {
        p.oval(0, .9f, .5f, .09f, p.c(0xB88A5A), p.c(0x8A6038)), p.plate(-.22f, -.1f, .44f, .98f, p.c(0xFFF4DE), p.c(0xE6D0AC)), p.line({{0, -.1f}, {0, -.24f}}, .04f, p.c(0x30221C));
        if (on > .02f) {
            const float w = std::sin(t * 7) * .02f + std::sin(t * 11) * .015f;
            p.glow(0, -.45f, 1.3f, p.own(0xFFA850, .45f * on * (.9f + .1f * std::sin(t * 9)))), p.oval(w, -.42f, .12f * on, .24f * on, p.own(0xFFF6C8), p.own(0xFF8A3C, .5f));
        }
    } else if (kind == "cushion") {
        p.line({{-.55f, .1f}, {.55f, .1f}}, .84f, p.c(0xC46A8A), p.c(0xA84E72)), p.line({{-.6f, -.02f}, {.6f, -.02f}}, .56f, p.c(0xE08CAA), p.c(0xC87094)), p.oval(0, -.02f, .07f, .07f, p.c(0xFFE0A8), p.c(0xE0B060));
        for (int i = -1; i < 2; i += 2) p.line({{float(i) * .12f, -.02f}, {float(i) * .5f, -.04f}}, .025f, p.c(0xA84E72, .6f));
    } else if (kind == "rug") {
        const int c[] = {0x3E6E7E, 0xF0DCB4, 0xC8644A, 0xF0DCB4, 0x3E6E7E};
        for (int i = 0; i < 5; i++) { const float k = 1 - float(i) * .19f; p.oval(0, 0, 1.9f * k, .5f * k, p.c(c[i]), p.c(c[i])); }
    } else if (kind == "shelf") {
        const int c[] = {0xC4553F, 0x3F6F8C, 0xE0A24A, 0x4F7F56, 0x7A5A8E};
        p.plate(-1.5f, .5f, 3, .14f, p.c(0xA87850), p.c(0x7A5236));
        for (int i = 0; i < 7; i++) { const float h = .7f + .35f * chance(i, 5); p.plate(-1.35f + float(i) * .22f, .5f - h, .19f, h, p.c(c[i % 5]), p.c(c[(i + 1) % 5])); }
        p.oval(.85f, .22f, .28f, .28f, p.c(0xF4EDE0), p.c(0xC8BCA8)), p.line({{.85f, 0}, {.8f, -.5f}}, .06f, p.c(0x5FA567)), p.line({{.88f, 0}, {1.05f, -.42f}}, .06f, p.c(0x5FA567));
    } else if (kind == "lights") {
        std::vector<SDL_FPoint> w;
        for (int i = 0; i <= 24; i++) w.push_back({-3 + float(i) * .25f, -.6f + .9f * (1 - std::pow(float(i) / 12 - 1, 2.f))});
        p.line(w, .05f, p.c(0x2E2A3A));
        for (int i = 1; i < 24; i += 2) {
            const int c[] = {0xFFD27A, 0xFF8A9A, 0x8AD8FF, 0xA8F0A0};
            const float b = on * (.6f + .4f * std::sin(t * 2 + float(i)));
            p.glow(w[size_t(i)].x, w[size_t(i)].y + .2f, .55f, p.own(c[i / 2 % 4], .7f * b)), p.oval(w[size_t(i)].x, w[size_t(i)].y + .2f, .12f, .15f, mix(p.c(0x6A6478), p.own(0xFFFFFF), b), mix(p.c(0x565068), p.own(c[i / 2 % 4]), b));
        }
    } else if (kind == "mobile") {
        p.line({{0, -1}, {0, -.55f}}, .03f, p.c(0x6A5A4C)), p.line({{-.8f, -.5f}, {0, -.58f}, {.8f, -.5f}}, .05f, p.c(0x8A6A4C));
        const int c[] = {0xF2A37C, 0x7FC6C9, 0xE3C36B, 0xA89CE0};
        for (int i = 0; i < 4; i++) {
            const float u = -.75f + .5f * float(i), low = .1f + .42f * chance(i, 9), sw = std::sin(t * 1.1f + float(i)) * .08f;
            p.line({{u, -.52f}, {u + sw, low}}, .02f, p.c(0x6A5A4C)), p.oval(u + sw, low + .16f, .18f, .18f, p.c(0xFFFFFF, .9f), p.c(c[i]));
        }
    } else if (kind == "vase") {
        const float w = std::sin(t * .8f) * .04f;
        for (int i = -1; i < 2; i++) {
            const float u = float(i) * .34f + w, v = -.72f + .12f * std::fabs(float(i));
            p.line({{0, .1f}, {u * .6f, -.3f}, {u, v}}, .05f, p.c(0x5FA567));
            for (int q = 0; q < 6; q++) p.oval(u + std::cos(float(q) * 1.047f) * .13f, v + std::sin(float(q) * 1.047f) * .13f, .1f, .1f, p.c(i ? 0xFFD0DC : 0xFFF0C4), p.c(i ? 0xF08CA8 : 0xF4C25A));
            p.oval(u, v, .08f, .08f, p.c(0xC47A3C), p.c(0xA85E2C));
        }
        p.oval(0, .52f, .36f, .4f, p.c(0x8AB8D8), p.c(0x4A7AA8)), p.plate(-.15f, .04f, .3f, .2f, p.c(0x8AB8D8), p.c(0x6A9AC4));
    } else if (kind == "table") {
        p.plate(-1.5f, -.35f, 3, .24f, p.c(0xC08A5E), p.c(0x966440));
        for (float u : {-1.3f, 1.14f}) p.plate(u, -.11f, .16f, 1.05f, p.c(0x966440), p.c(0x6A4530));
    } else if (kind == "window") {
        using K = rooms::Sky::Kind;
        const float h = float(hour), n = h < 12 ? 1 - ease((h - 5.2f) / 2.2f) : ease((h - 18.2f) / 2.4f), d = std::min(1.f, std::max(0.f, 1 - std::fabs(h - 6.6f) / 1.4f) + std::max(0.f, 1 - std::fabs(h - 19.1f) / 1.6f));
        const float grey = sky.kind == K::Clear ? 0 : .35f + .4f * sky.much;
        p.plate(-.86f, -1, 1.72f, 2, p.c(0xF4EADB), p.c(0xCDBFA8));
        const Color high = mix(mix(p.own(0x5AB2E8), p.own(0x6A5FA8), d * .8f), p.own(0x0B1230), n), low = mix(mix(p.own(0xCDEBF5), p.own(0xFFB27A), d), p.own(0x27325E), n), dull = mix(p.own(0xA8B4C2), p.own(0x1C2438), n);
        p.plate(-.76f, -.9f, 1.52f, 1.8f, mix(high, dull, grey), mix(low, dull, grey));
        if (n > .4f && grey < .3f)
            for (int i = 0; i < 12; i++) p.oval(-.7f + 1.4f * chance(i, 21), -.85f + 1.1f * chance(i, 22), .016f, .016f, p.own(0xFFFFFF, (n - .4f) * 1.5f * (.5f + .5f * std::sin(t * 2 + float(i)))), p.own(0xFFFFFF, 0));
        if (grey < .5f) n > .5f ? p.oval(.36f, -.5f, .13f, .13f, p.own(0xFFFDF0), p.own(0xDDE6FF)) : p.oval(.36f, -.45f + .5f * d, .15f, .15f, p.own(0xFFF7DC), p.own(0xFFDD88));
        p.plate4(p.at(-.76f, .5f), p.at(-.1f, .22f), p.at(.76f, .55f), p.at(.76f, .9f), mix(p.own(0x7FB0A0), p.own(0x1C2A48), n), mix(p.own(0x4C8A5C), p.own(0x121E30), n));
        p.plate4(p.at(-.76f, .5f), p.at(.0f, .6f), p.at(.76f, .9f), p.at(-.76f, .9f), mix(p.own(0x5E9C6C), p.own(0x16243A), n), mix(p.own(0x3F7F5C), p.own(0x0E1828), n));
        if (sky.falls())
            for (int i = 0; i < int(26 * sky.much); i++) {
                const bool snow = sky.kind == K::Snow;
                const float go = part(t * (snow ? .12f : 1.6f) * (.7f + .6f * chance(i, 23)) + chance(i, 24)), u = -.74f + 1.46f * chance(i, 25), v = -.9f + 1.62f * go;
                snow ? p.oval(u + .03f * std::sin(t + float(i)), v, .026f, .026f, p.own(0xFFFFFF, .9f), p.own(0xFFFFFF, .2f)) : p.line({{u, v}, {u - .02f, v + .16f}}, .014f, p.own(0xDCEBFF, .1f), p.own(0xDCEBFF, .7f));
            }
        if (sky.kind == K::Fog) p.plate(-.76f, -.9f, 1.52f, 1.8f, p.own(0xD8E0EA, .2f), p.own(0xD8E0EA, .75f));
        p.plate(-.04f, -.9f, .08f, 1.8f, p.c(0xF4EADB), p.c(0xCDBFA8)), p.plate(-.76f, -.06f, 1.52f, .08f, p.c(0xF4EADB), p.c(0xDCCFB8));
        p.plate(-.96f, .94f, 1.92f, .12f, p.c(0xE8DCC8), p.c(0xB8AA92));
    } else if (kind == "lantern") {
        const float w = std::sin(t * .8f) * .03f;
        p.line({{0, -1}, {w, -.62f}}, .03f, p.c(0x4A3A34));
        if (on > .02f) p.glow(w, .1f, 1.8f, p.own(0xFFB060, .42f * on));
        p.oval(w, .1f, .56f, .70f, mix(p.c(0xE8604A), p.own(0xFFD890), .75f * on), mix(p.c(0xB03A30), p.own(0xF07038), on));
        for (int i = -2; i < 3; i++) { const float v = .1f + float(i) * .24f, k = .56f * std::sqrt(std::max(0.f, 1 - std::pow((v - .1f) / .7f, 2.f))); p.line({{w - k, v}, {w + k, v}}, .018f, p.c(0x8A2E28, .55f)); }
        p.plate(w - .22f, -.66f, .44f, .1f, p.c(0x3A2A28), p.c(0x2A1E1C)), p.plate(w - .22f, .74f, .44f, .1f, p.c(0x3A2A28), p.c(0x2A1E1C)), p.line({{w, .84f}, {w * 2, 1}}, .05f, p.c(0xE0A24A));
    } else if (kind == "neon") {
        const float beat = on * (.90f + .10f * std::sin(t * 23) * std::sin(t * 1.7f));
        const std::vector<SDL_FPoint> house{{-.7f, .7f}, {-.7f, -.15f}, {0, -.72f}, {.7f, -.15f}, {.7f, .7f}};
        std::vector<SDL_FPoint> heart;
        for (int i = 0; i <= 20; i++) { const float a = float(i) * .314159f, q = std::sin(a); heart.push_back({.021f * 16 * q * q * q, .16f - .021f * (13 * std::cos(a) - 5 * std::cos(2 * a) - 2 * std::cos(3 * a) - std::cos(4 * a))}); }
        for (const auto& [q, c] : {std::pair{&house, 0x46E0D0}, {&heart, 0xFF6FA8}}) {
            if (beat > .02f)
                for (size_t i = 0; i < q->size(); i += q->size() > 9 ? 4 : 1) p.glow((*q)[i].x, (*q)[i].y, .62f, p.own(c, .30f * beat));
            p.line(*q, .13f, mix(p.c(0x4A4658), p.own(c), beat)), p.line(*q, .05f, mix(p.c(0x6A6478), p.own(0xFFFFFF), beat));
        }
    } else if (kind == "aquarium") {
        if (on > .02f) p.glow(0, .1f, 2.1f, p.own(0x60D8FF, .22f * on));
        p.plate(-1.35f, .76f, 2.7f, .24f, p.c(0x5A4638), p.c(0x3E3028));
        p.plate(-1.25f, -.62f, 2.5f, 1.4f, mix(p.c(0x5AA8C8, .85f), p.own(0x7CE4FF, .85f), on * .7f), mix(p.c(0x2A6A94, .9f), p.own(0x2A86C0, .9f), on * .7f));
        p.plate(-1.25f, .62f, 2.5f, .16f, p.c(0xE8D2A0), p.c(0xC8A870));
        for (int i = 0; i < 5; i++) { const float u = -1 + .5f * float(i) + .1f * chance(i, 31), w = .06f * std::sin(t * 1.2f + float(i)); p.line({{u, .64f}, {u + w, .30f}, {u - w, -.02f + .3f * chance(i, 32)}}, .07f, p.c(0x2F7A52), p.c(0x7AD08A)); }
        const int fish[] = {0xFF9A4A, 0xFFD85A, 0xF06A8A};
        for (int i = 0; i < 3; i++) {
            const float a = t * (.32f + .12f * float(i)) + float(i) * 2.1f, u = std::sin(a) * .95f, v = -.25f + .28f * float(i) + .08f * std::sin(a * 2.3f), way = std::cos(a) > 0 ? 1.f : -1.f;
            p.oval(u, v, .15f, .085f, mix(p.c(fish[i]), p.own(fish[i]), on * .6f), p.c(fish[i]));
            p.line({{u - way * .13f, v}, {u - way * .25f, v - .08f}}, .05f, p.c(fish[i])), p.line({{u - way * .13f, v}, {u - way * .25f, v + .08f}}, .05f, p.c(fish[i])), p.oval(u + way * .08f, v - .02f, .018f, .018f, p.c(0x201820), p.c(0x201820));
        }
        for (int i = 0; i < 7; i++) { const float go = part(t * .25f + chance(i, 33)); p.oval(.9f + .08f * std::sin(go * 9 + float(i)), .58f - go * 1.16f, .03f, .03f, p.own(0xFFFFFF, .5f), p.own(0xFFFFFF, .15f)); }
        p.plate(-1.3f, -.72f, 2.6f, .12f, p.c(0x5A4638), p.c(0x4A3A30));
    } else if (kind == "radio") {
        p.line({{.7f, -.5f}, {1.1f, -1}}, .04f, p.c(0xB8B8C0));
        p.plate(-1.2f, -.5f, 2.4f, 1.3f, p.c(0xD8704A), p.c(0xA84E34)), p.plate(-1.05f, -.36f, 1.25f, 1.0f, p.c(0xF0DCB4), p.c(0xD8BE90));
        for (int i = 0; i < 6; i++) p.line({{-.98f, -.24f + float(i) * .15f}, {.12f, -.24f + float(i) * .15f}}, .03f, p.c(0xA8804E));
        p.oval(.72f, .3f, .27f, .27f, p.c(0xFFF4DC), p.c(0xD8C6A0)), p.line({{.72f, .3f}, {.72f + .2f * std::sin(t * .2f), .3f - .2f * std::cos(t * .2f)}}, .05f, p.c(0xA84E34));
        p.plate(.36f, -.34f, .72f, .26f, mix(p.c(0x4A3A2E), p.own(0xFFD890), on), mix(p.c(0x3A2C22), p.own(0xFFB050), on));
        if (on > .3f)
            for (int i = 0; i < 2; i++) { const float go = part(t * .35f + .5f * float(i)); const SDL_FPoint q = p.at(-.9f + .5f * float(i) + .12f * std::sin(go * 8), -.6f - go * .7f); drawBit(p.canvas, "note", q.x, q.y, .34f * p.s, 12 * std::sin(go * 7), p.own(0xFFE2A8, std::sin(go * 3.14159f) * on)); }
    } else if (kind == "fountain") {
        p.oval(0, .78f, 1.2f, .22f, p.c(0xB8BEC8), p.c(0x8A92A0)), p.oval(0, .72f, 1.04f, .16f, p.c(0x8AD0E8), p.c(0x4A94B8));
        p.plate(-.12f, -.1f, .24f, .84f, p.c(0xC8CED8), p.c(0x969EAC)), p.oval(0, -.1f, .56f, .12f, p.c(0xC8CED8), p.c(0x9AA2B0)), p.oval(0, -.13f, .46f, .08f, p.c(0x9ADCF0), p.c(0x5AA4C8));
        for (int i = 0; i < int(26 * on); i++) {
            const float go = part(t * .9f + chance(i, 35)), side = i % 2 ? 1.f : -1.f, u = side * go * (.35f + .5f * chance(i, 36)), v = -.2f - 1.5f * go * (.75f - go) - .1f * (1 - go) + go * go * .72f;
            p.oval(u, std::min(v, .72f), .03f, .045f, p.own(0xE8FAFF, .85f), p.own(0x8AD0F0, .3f));
        }
    }
}
}  // namespace

PropsView::~PropsView() {
    for (auto& [f, p] : pictures_)
        if (p.texture) SDL_DestroyTexture(p.texture);
}

PropsView::Picture& PropsView::picture(SDL_Renderer* renderer, const std::string& file) {
    auto [i, fresh] = pictures_.try_emplace(file);
    Picture& q = i->second;
    if (fresh)
        for (const std::string& f : folders_)
            if (isFile(f + "/" + file)) {
                q.coming = media::PictureLoader::want(f + "/" + file);
                break;
            }
    if (!q.coming || !q.coming->done) return q;
    if (q.coming->pictures.empty()) {
        logf("room: %s: %s", file.c_str(), q.coming->error.c_str());
        q.coming = nullptr;
        return q;
    }
    const media::Picture& p = q.coming->pictures[0];
    if (!media::PictureLoader::may(p.rgba.size())) return q;
    q.texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.width, p.height);
    if (q.texture) {
        SDL_UpdateTexture(q.texture, nullptr, p.rgba.data(), p.width * 4);
        SDL_SetTextureScaleMode(q.texture, SDL_ScaleModeLinear);
        q.w = p.width, q.h = p.height;
        Canvas::count(p.rgba.size());
        bytes_ += p.rgba.size();
    }
    q.coming = nullptr;
    return q;
}

void PropsView::update(double time, double hour, const rooms::Sky& sky) {
    sky_ = sky;
    const float dt = std::clamp(float(time - last_), 0.f, .1f);
    last_ = time_ = time, hour_ = hour;
    for (Feel& f : feels_) {
        f.glow += ((f.on ? 1.f : 0.f) - f.glow) * (1 - std::exp(-dt * 6));
        f.jump = std::max(0.f, f.jump - dt * 1.8f), f.spin = std::max(0.f, f.spin - dt * 1.1f);
    }
}

namespace {
struct Lit {  // the things that give light: how far, where in their own measures, and which colour
    const char* kind;
    float v, far;
    int color;
    float bright;
};
constexpr Lit kLit[] = {{"lamp", -.45f, 3.4f, 0xFFC27A, .95f}, {"candle", -.42f, 2.6f, 0xFFA850, .75f}, {"lights", .1f, 3.2f, 0xFFD8A0, .6f}, {"lantern", .1f, 3.4f, 0xFF9E5C, .9f}, {"neon", 0, 3.6f, 0x8FD8E8, .8f}, {"aquarium", .1f, 3, 0x78D4FF, .65f}, {"radio", -.2f, 1.2f, 0xFFC880, .35f}};
constexpr const char* kStanding[] = {"plant", "lamp", "candle", "cushion", "vase", "table", "aquarium", "radio", "fountain", "image"};
}  // namespace

std::vector<Atmosphere::Lamp> PropsView::lamps(const Rect& r) const {
    std::vector<Atmosphere::Lamp> out;
    const float t = float(std::fmod(time_, 3600.));
    for (size_t i = 0; i < props_.size(); i++) {
        const rooms::Prop& p = props_[i];
        const float h = p.size * r.h, on = feels_[i].glow * p.alpha;
        for (const Lit& l : kLit)
            if (p.kind == l.kind && on > .02f) out.push_back({r.x + p.x * r.w, r.y + p.y * r.h + l.v * h / 2, l.far * h * .75f, rgb(l.color, l.bright * on * (p.kind == "candle" ? .9f + .1f * std::sin(t * 9 + float(i)) : 1))});
        if (p.kind == "window") {  // what comes in, by day
            const float hour = float(hour_), day = hour < 12 ? ease((hour - 5.2f) / 2.2f) : 1 - ease((hour - 18.2f) / 2.4f);
            if (day > .05f) out.push_back({r.x + p.x * r.w, r.y + p.y * r.h, h * 1.9f, rgb(0xDCEBFF, .7f * day * p.alpha * (sky_.kind == rooms::Sky::Kind::Clear ? 1 : .6f))});
        }
    }
    return out;
}

bool PropsView::window() const {
    return std::any_of(props_.begin(), props_.end(), [](const rooms::Prop& p) { return p.kind == "window"; });
}

void PropsView::draw(Canvas& canvas, const Rect& r, bool front, Color light, float alpha, bool shadows, float side) {
    const float t = float(std::fmod(time_, 3600.));
    for (size_t i = 0; i < props_.size(); i++) {
        const rooms::Prop& p = props_[i];
        if (p.front != front) continue;
        const Feel& f = feels_[i];
        float x = r.x + p.x * r.w, y = r.y + p.y * r.h, h = p.size * r.h, turn = p.turn, k = float(i);
        if (p.moves == "sway") turn += 4 * std::sin(t * 1.2f + k);
        if (p.moves == "float") y += h * .07f * std::sin(t * 1.1f + k), x += h * .03f * std::sin(t * .7f + k);
        if (p.moves == "spin") turn += t * 40;
        if (p.moves == "pulse") h *= 1 + .05f * std::sin(t * 2.4f + k);
        y -= h * .35f * std::fabs(std::sin(f.jump * 6.2831853f)) * f.jump, turn += 360 * ease(f.spin);
        const float a = turn * 3.14159265f / 180, cs = std::cos(a), sn = std::sin(a);
        if (shadows && std::any_of(std::begin(kStanding), std::end(kStanding), [&](const char* k) { return p.kind == k; })) {
            const float ground = r.y + p.y * r.h + p.size * r.h * .47f, up = std::max(0.f, (r.y + p.y * r.h - y) / std::max(1.f, h)), w = h / 2 * wide(int(i)), dark = .42f * alpha * p.alpha * (1 - std::min(.6f, up));
            canvas.ellipse(x - side * h * .16f, ground, w * 1.25f, h * .070f, Color{0, 0, 0, dark}, Color{0, 0, 0, 0});
            canvas.ellipse(x - side * h * .42f, ground - h * .012f, w * 1.5f, h * .050f, Color{0, 0, 0, dark * .45f}, Color{0, 0, 0, 0});
        }
        if (p.kind != "image") {
            drawKind({canvas, x, y, h / 2, cs, sn, alpha * p.alpha, light}, p.kind, t + k, hour_, f.glow, sky_);
            continue;
        }
        const Picture& q = picture(canvas.renderer(), p.file);
        if (q.coming) continue;  // on its way
        if (!q.texture) {
            canvas.outline({x - h / 2, y - h / 2, h, h}, 6, 2, Color{1, .5f, .5f, .7f * alpha});
            continue;
        }
        const float s = h / float(q.h), w = float(q.w) * s, dim = .45f + .55f * f.glow;
        canvas.sprite(q.texture, {cs * s, sn * s, -sn * s, cs * s, x - (cs * w - sn * h) / 2, y - (sn * w + cs * h) / 2}, {0, 0, q.w, q.h}, Color{light.r * dim, light.g * dim, light.b * dim, alpha * p.alpha});
    }
}

float PropsView::wide(int i) const {
    const rooms::Prop& p = props_[size_t(i)];
    if (auto q = pictures_.find(p.file); p.kind == "image" && q != pictures_.end() && q->second.h) return float(q->second.w) / float(q->second.h);
    return p.kind == "rug" ? 1.9f : p.kind == "shelf" || p.kind == "table" || p.kind == "aquarium" ? 1.4f : p.kind == "radio" || p.kind == "fountain" ? 1.2f : p.kind == "lights" ? 3 : 1;
}

bool PropsView::over(int i, float u, float v) const {
    if (i < 0 || i >= int(props_.size())) return false;
    const rooms::Prop& p = props_[size_t(i)];
    const float a = -p.turn * 3.14159265f / 180, dx = (u - p.x) * 16 / 9, dy = v - p.y, x = std::cos(a) * dx - std::sin(a) * dy, y = std::sin(a) * dx + std::cos(a) * dy;
    return std::fabs(x) < std::max(.025f, p.size / 2 * wide(i)) && std::fabs(y) < std::max(.025f, p.size / 2 * (p.kind == "rug" ? .5f : 1));
}

int PropsView::hit(float u, float v) const {
    for (const bool front : {true, false})
        for (size_t i = props_.size(); i-- > 0;)
            if (props_[i].front == front && over(int(i), u, v)) return int(i);
    return -1;
}

std::string PropsView::touch(int i) {
    if (i < 0 || i >= int(props_.size())) return "";
    const std::string& what = props_[size_t(i)].touch;
    Feel& f = feels_[size_t(i)];
    if (what == "none") return "";
    if (what == "switch") f.on = !f.on;
    else if (what == "spin") f.spin = 1;
    else f.jump = 1;
    return what;
}
}  // namespace mnx::ui
