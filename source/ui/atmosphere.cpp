// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/atmosphere.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "ui/figures.h"
#include "ui/scene_kit.h"

namespace mnx::ui {
namespace {
constexpr int kMapW = 256, kMapH = 144;  // light has no edges: this is enough, and the GPU smooths it
constexpr float kPi = 3.14159265f;
float nightAt(double h) { return h < 12 ? 1 - ease(float((h - 5.2) / 2.2)) : ease(float((h - 18.2) / 2.4)); }
float duskAt(double h) { return std::min(1.f, std::max(0.f, 1 - std::fabs(float(h) - 6.6f) / 1.4f) + std::max(0.f, 1 - std::fabs(float(h) - 19.1f) / 1.6f)); }
}  // namespace

Atmosphere::~Atmosphere() {
    if (map_) SDL_DestroyTexture(map_);
}

Color Atmosphere::light(const rooms::Room& room, double hour) {
    Color c = kWhite;
    const std::string& l = room.light;
    if (l.empty()) return Color{1, 1, 1, 1};
    if (l == "clock") c = mix(mix(rgb(0xFFFFFF), rgb(0xFFBE8C), duskAt(hour) * .8f), rgb(0x3F4E8C), nightAt(hour) * .92f);
    else if (l == "warm") c = rgb(0xFFD2A0);
    else if (l == "cool") c = rgb(0xB4D2FF);
    else if (l == "dusk") c = rgb(0xE08A6E);
    else if (l == "night") c = rgb(0x36427A);
    else if (l == "accent") c = mix(Color{room.r, room.g, room.b, 1}, rgb(0x20243C), .35f);
    c = mix(rgb(0xFFFFFF), c, room.lightPower);
    c.a = 1;
    return c;
}

void Atmosphere::draw(Canvas& canvas, const rooms::Room& room, const Rect& all, const Rect& seen, const std::vector<Lamp>& lamps, bool outside, float effects, float alpha) {
    if (alpha <= .01f || !wanted(room)) return;
    SDL_Renderer* renderer = canvas.renderer();
    const float t = float(std::fmod(time_, 3600.));
    // A storm lights everything for an instant, now and then.
    const float turn = part(t / 9.7f), bolt = sky_.kind == rooms::Sky::Kind::Storm && room.weather == "sky" ? std::max(0.f, 1 - turn * 34) + .7f * std::max(0.f, 1 - std::fabs(turn - .045f) * 60) : 0;
    if (!room.light.empty()) {
        Color base = mix(rgb(0xFFFFFF), light(room, hour_), alpha);
        if (bolt > 0) base = mix(base, rgb(0xE6EEFF), bolt * .7f);
        if (!map_ && !noMap_) {
            map_ = SDL_RenderTargetSupported(renderer) ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, kMapW, kMapH) : nullptr;
            noMap_ = !map_;
            if (map_) SDL_SetTextureScaleMode(map_, SDL_ScaleModeLinear), SDL_SetTextureBlendMode(map_, SDL_BLENDMODE_MOD);
        }
        auto byte = [](float v) { return Uint8(clamp01(v) * 255 + .5f); };
        const SDL_FRect to{seen.x * canvas.scale(), seen.y * canvas.scale(), seen.w * canvas.scale(), seen.h * canvas.scale()};
        if (map_ && canvas.into(map_, float(kMapW) / 1280)) {
            // The map holds what is seen: a lamp gives back the light that the hour has taken away.
            SDL_SetRenderDrawColor(renderer, byte(base.r), byte(base.g), byte(base.b), 255);
            SDL_RenderClear(renderer);
            for (const Lamp& l : lamps) {
                const float x = (l.x - seen.x) / seen.w * 1280, y = (l.y - seen.y) / seen.h * 720, r = l.radius / seen.w * 1280;
                canvas.glow(x, y, r, r, l.color.alpha(alpha));
                canvas.glow(x, y, r * .45f, r * .45f, l.color.alpha(.6f * alpha));
            }
            canvas.back();
            SDL_RenderCopyF(renderer, map_, nullptr, &to);
        } else {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_MOD);
            SDL_SetRenderDrawColor(renderer, byte(base.r), byte(base.g), byte(base.b), 255);
            SDL_RenderFillRectF(renderer, &to);
        }
    }
    if (room.weather.empty()) return;
    const float k = canvas.scale();
    const SDL_Rect clip{int(seen.x * k), int(seen.y * k), int(std::ceil(seen.w * k)), int(std::ceil(seen.h * k))};
    SDL_RenderSetClipRect(renderer, &clip);
    if (bolt > 0) canvas.fill(seen, Color{.85f, .9f, 1, .20f * bolt * alpha}, Color{.85f, .9f, 1, .06f * bolt * alpha});
    using K = rooms::Sky::Kind;
    if (room.weather == "sky") {
        if (outside) falling(canvas, all, sky_.kind, sky_.much, effects, alpha);
    } else if (room.weather == "rain" || room.weather == "snow" || room.weather == "fog") {
        if (outside) falling(canvas, all, room.weather == "rain" ? K::Rain : room.weather == "snow" ? K::Snow : K::Fog, .7f, effects, alpha);
    } else floating(canvas, all, room.weather, effects, alpha);
    SDL_RenderSetClipRect(renderer, nullptr);
}

void Atmosphere::falling(Canvas& canvas, const Rect& r, rooms::Sky::Kind kind, float much, float effects, float a) {
    using K = rooms::Sky::Kind;
    const float t = float(std::fmod(time_, 3600.)), s = r.w / 1280;
    const int n = int((kind == K::Snow ? 120 : 150) * much * (.35f + .65f * effects));
    if (kind == K::Clouds) canvas.fill(r, rgb(0x46546E, .16f * much * a), rgb(0x46546E, .05f * much * a));
    if (kind == K::Fog) {
        canvas.fill(r, rgb(0xC8D2E0, .20f * much * a), rgb(0xC8D2E0, .34f * much * a));
        for (int i = 0; i < 7; i++) {
            const float x = r.x + r.w * (part(chance(i, 81) + t * (.004f + .004f * chance(i, 82))) * 1.4f - .2f), y = r.y + r.h * (.45f + .5f * chance(i, 83));
            canvas.ellipse(x, y, 330 * s, 74 * s, rgb(0xE4EAF4, .16f * much * a), rgb(0xE4EAF4, 0));
        }
    }
    if (kind == K::Rain || kind == K::Storm) {
        canvas.fill(r, rgb(0x2A3850, .20f * much * a), rgb(0x2A3850, .10f * much * a));
        for (int i = 0; i < n; i++) {
            const float depth = .55f + .45f * chance(i, 84), go = part(t * (1.5f + 1.1f * depth) + chance(i, 85)), x = r.x + (chance(i, 86) * 1.15f - .02f) * r.w - go * 90 * s, y = r.y + (go * 1.12f - .08f) * r.h, tall = (20 + 22 * depth) * s;
            canvas.stroke({{x, y}, {x - tall * .13f, y + tall}}, (1 + depth) * s, rgb(0xCFE4FF, .04f * a), rgb(0xCFE4FF, .42f * depth * a));
            if (i % 3 == 0) {  // where some of them end
                const float age = part(t * 1.7f + chance(i, 87)), px = r.x + chance(i + int(t * 1.7f + chance(i, 87)) * 31, 88) * r.w, py = r.y + r.h * (.80f + .19f * chance(i, 89));
                canvas.outline({px - 9 * age * s, py - 3 * age * s, 18 * age * s, 6 * age * s}, 3 * age * s, 1.1f * s, rgb(0xDCEBFF, .34f * (1 - age) * a));
            }
        }
    }
    if (kind == K::Snow)
        for (int i = 0; i < n; i++) {
            const float depth = .4f + .6f * chance(i, 91), go = part(t * (.045f + .06f * depth) + chance(i, 92)), size = (1.8f + 3.4f * depth) * s;
            const float x = r.x + chance(i, 93) * r.w + std::sin(t * (.5f + chance(i, 94)) + float(i)) * 22 * s, y = r.y + (go * 1.06f - .03f) * r.h;
            canvas.ellipse(x, y, size, size, rgb(0xFFFFFF, .9f * depth * a), rgb(0xFFFFFF, .05f * a));
        }
}

void Atmosphere::floating(Canvas& canvas, const Rect& r, const std::string& what, float effects, float a) {
    const float t = float(std::fmod(time_, 3600.)), s = r.w / 1280;
    const int n = int((what == "dust" ? 46 : what == "fireflies" ? 26 : 30) * (.4f + .6f * effects));
    for (int i = 0; i < n; i++) {
        const float u = chance(i, 95), v = chance(i, 96), w = chance(i, 97);
        if (what == "fireflies") {
            const float x = r.x + r.w * (u + .05f * std::sin(t * (.2f + .3f * w) + float(i))), y = r.y + r.h * (.35f + .6f * v + .05f * std::sin(t * (.27f + .2f * u) + float(i) * 2)), on = std::pow(.5f + .5f * std::sin(t * (.9f + w) + float(i) * 1.7f), 3.f);
            canvas.glow(x, y, 26 * s, 26 * s, rgb(0xE8FF8A, .75f * on * a)), canvas.ellipse(x, y, 2 * s, 2 * s, rgb(0xFCFFD8, on * a), rgb(0xE8FF8A, .4f * on * a));
        } else if (what == "dust") {
            const float x = r.x + r.w * part(u + t * .003f * (1 + w)), y = r.y + r.h * part(v - t * .004f * (.5f + w)), on = .35f + .65f * std::fabs(std::sin(t * .5f + float(i)));
            canvas.glow(x, y, (4 + 5 * w) * s, (4 + 5 * w) * s, rgb(0xFFF2D0, .42f * on * a));
        } else if (what == "stars") {
            const float go = part(t * (.07f + .05f * w) + u), x = r.x + r.w * v, y = r.y + r.h * (1.02f - go * 1.05f);
            drawBit(canvas, "spark", x + 16 * s * std::sin(go * 9 + float(i)), y, (10 + 12 * w) * s, t * 20, mix(rgb(0xFFF4C0), rgb(0xA8E8FF), u).alpha(std::sin(go * kPi) * a));
        } else {  // leaves and petals
            const bool leaf = what == "leaves";
            const float go = part(t * (.05f + .05f * w) + u), sway = std::sin(t * (.8f + w) + float(i)), x = r.x + r.w * (part(v + go * .22f) * 1.1f - .05f) + 26 * s * sway, y = r.y + r.h * (go * 1.1f - .05f);
            const int tones[] = {0xE08A3C, 0xC85A32, 0xE8B84A, 0xFFC4D6, 0xFFE0EA, 0xF4A0BC};
            const Color c = rgb(tones[(leaf ? 0 : 3) + i % 3], .92f * a);
            if (leaf) {  // it turns as it falls: wide, and then on its edge
                const float an = sway * 1.2f + go * 9, l = (8 + 5 * w) * s, cs = std::cos(an) * l, sn = std::sin(an) * l, flat = .35f + .65f * std::fabs(std::sin(go * 14 + float(i)));
                canvas.stroke({{x - cs * 1.7f, y - sn * 1.7f}, {x - cs * .5f, y - sn * .5f}}, 1.6f * s, mix(c, rgb(0x5A2E18), .5f).alpha(a), c);
                canvas.stroke({{x - cs * .6f, y - sn * .6f}, {x + cs * .6f, y + sn * .6f}}, l * 1.15f * flat, c, mix(c, rgb(0xFFE0A0), .25f));
            }
            else canvas.ellipse(x, y, (5 + 3 * w) * s, (2.4f + 3.4f * std::fabs(sway)) * s, c, c);
        }
    }
}
}  // namespace mnx::ui
