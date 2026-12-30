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

void drawKind(const Pen& p, const std::string& kind, float t, double hour, float on) {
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
    }
}
}  // namespace

PropsView::~PropsView() {
    for (auto& [f, p] : pictures_)
        if (p.texture) SDL_DestroyTexture(p.texture);
}

PropsView::Picture& PropsView::picture(SDL_Renderer* renderer, const std::string& file) {
    auto [i, fresh] = pictures_.try_emplace(file);
    if (!fresh) return i->second;
    for (const std::string& f : folders_) {
        media::Picture p;
        std::string error;
        if (!isFile(f + "/" + file)) continue;
        if (!media::loadPicture(f + "/" + file, p, error)) {
            logf("room: %s: %s", file.c_str(), error.c_str());
            break;
        }
        Picture& q = i->second;
        q.texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.width, p.height);
        if (!q.texture) break;
        SDL_UpdateTexture(q.texture, nullptr, p.rgba.data(), p.width * 4);
        SDL_SetTextureScaleMode(q.texture, SDL_ScaleModeLinear);
        q.w = p.width, q.h = p.height;
        bytes_ += p.rgba.size();
        break;
    }
    return i->second;
}

void PropsView::update(double time, double hour) {
    const float dt = std::clamp(float(time - last_), 0.f, .1f);
    last_ = time_ = time, hour_ = hour;
    for (Feel& f : feels_) {
        f.glow += ((f.on ? 1.f : 0.f) - f.glow) * (1 - std::exp(-dt * 6));
        f.jump = std::max(0.f, f.jump - dt * 1.8f), f.spin = std::max(0.f, f.spin - dt * 1.1f);
    }
}

void PropsView::draw(Canvas& canvas, const Rect& r, bool front, Color light, float alpha) {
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
        if (p.kind != "image") {
            drawKind({canvas, x, y, h / 2, cs, sn, alpha * p.alpha, light}, p.kind, t + k, hour_, f.glow);
            continue;
        }
        const Picture& q = picture(canvas.renderer(), p.file);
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
    return p.kind == "rug" ? 1.9f : p.kind == "shelf" || p.kind == "table" ? 1.5f : p.kind == "lights" ? 3 : 1;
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
