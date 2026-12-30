// MuseNX2 — SPDX-License-Identifier: MIT
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
#undef STB_TRUETYPE_IMPLEMENTATION
#include "ui/canvas.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"

namespace mnx::ui {
namespace {
constexpr int kAtlas = 1024;
constexpr float kPi = 3.14159265f;

SDL_Color pack(Color c) {
    auto b = [](float v) { return Uint8(clamp01(v) * 255 + .5f); };
    return {b(c.r), b(c.g), b(c.b), b(c.a)};
}

uint32_t nextCode(const std::string& s, size_t& i) {
    auto byte = [&](size_t k) { return k < s.size() ? uint8_t(s[k]) : 0u; };
    uint32_t c = byte(i++);
    int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (!more) return c < 0x80 ? c : 0xfffd;
    c &= 0x3fu >> more;
    while (more--) {
        if ((byte(i) & 0xc0) != 0x80) return 0xfffd;
        c = c << 6 | (byte(i++) & 0x3f);
    }
    return c;
}
// The points of a circle, worked out once.
constexpr int kTurn = 72;
struct Circle {
    float c[kTurn], s[kTurn];
    Circle() {
        for (int k = 0; k < kTurn; k++) c[k] = std::cos(2 * kPi * float(k) / kTurn), s[k] = std::sin(2 * kPi * float(k) / kTurn);
    }
};
const Circle& circle() {
    static const Circle one;
    return one;
}
}  // namespace
size_t Canvas::uploaded_ = 0;
void Canvas::count(size_t bytes) { uploaded_ += bytes; }

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float ease(float v) {
    v = clamp01(v);
    return v * v * (3 - 2 * v);
}
Rect mix(const Rect& a, const Rect& b, float v) {
    return {a.x + (b.x - a.x) * v, a.y + (b.y - a.y) * v, a.w + (b.w - a.w) * v, a.h + (b.h - a.h) * v};
}
Color mix(const Color& a, const Color& b, float v) {
    return {a.r + (b.r - a.r) * v, a.g + (b.g - a.g) * v, a.b + (b.b - a.b) * v, a.a + (b.a - a.a) * v};
}

Canvas::Canvas(SDL_Renderer* renderer) : renderer_(renderer) {
    atlas_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, kAtlas, kAtlas);
    std::vector<Uint32> clear(size_t(kAtlas) * kAtlas, 0x00ffffffu);
    SDL_UpdateTexture(atlas_, nullptr, clear.data(), kAtlas * 4);
    SDL_SetTextureScaleMode(atlas_, SDL_ScaleModeLinear);
    // A light that fades to its edge: every glow is this picture, so they all go to the GPU together.
    constexpr int kGlow = 128;
    std::vector<Uint32> light(size_t(kGlow) * kGlow);
    for (int y = 0; y < kGlow; y++)
        for (int x = 0; x < kGlow; x++) {
            const float t = std::min(1.f, std::hypot(float(x) + .5f - kGlow / 2, float(y) + .5f - kGlow / 2) / (kGlow / 2 - 1));
            light[size_t(y * kGlow + x)] = 0x00ffffffu | Uint32((1 - t) * (1 - t) * (1 + .6f * t) * 255 + .5f) << 24;
        }
    glow_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, kGlow, kGlow);
    if (glow_) SDL_UpdateTexture(glow_, nullptr, light.data(), kGlow * 4), SDL_SetTextureScaleMode(glow_, SDL_ScaleModeLinear);
    begin();
}

Canvas::~Canvas() {
    for (SDL_Texture* t : {atlas_, glow_, scene_, frost_, half_[0], half_[1], half_[2], half_[3]})
        if (t) SDL_DestroyTexture(t);
}

bool Canvas::loadFont(Font font, const std::string& path) {
    Face& face = faces_[size_t(font)];
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::rewind(f);
    face.data.resize(size > 0 ? size_t(size) : 0);
    bool read = size > 0 && std::fread(face.data.data(), 1, face.data.size(), f) == face.data.size();
    std::fclose(f);
    face.ok = read && stbtt_InitFont(&face.info, face.data.data(), stbtt_GetFontOffsetForIndex(face.data.data(), 0));
    return face.ok;
}

void Canvas::begin() {
    int w = 1920, h = 1080;
    SDL_GetRendererOutputSize(renderer_, &w, &h);
    scale_ = float(w) / 1280;
}

void Canvas::end() {
    while (!places_.empty()) back();
    counts_.uploaded = uploaded_;
    shown_ = counts_;
    counts_ = {};
    uploaded_ = 0;
    SDL_RenderPresent(renderer_);
}

bool Canvas::into(SDL_Texture* target, float scale) {
    SDL_Texture* before = SDL_GetRenderTarget(renderer_);
    if (!target || SDL_SetRenderTarget(renderer_, target) != 0) return false;
    places_.push_back({before, scale_});
    scale_ = scale;
    return true;
}

void Canvas::back() {
    if (places_.empty()) return;
    SDL_SetRenderTarget(renderer_, places_.back().target);
    scale_ = places_.back().scale;
    places_.pop_back();
}

void Canvas::shift(float x) {
    if (std::fabs(x) < .25f) return void(SDL_RenderSetViewport(renderer_, nullptr));
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(renderer_, &w, &h);
    const SDL_Rect to{int(x * scale_), 0, w + int(std::fabs(x) * scale_) + 1, h};
    SDL_RenderSetViewport(renderer_, &to);
}

void Canvas::beginScene(float quality, bool frost) {
    quality_ = 1;
    inScene_ = false, frostWanted_ = frost;
    if (!frost) frostReady_ = false;
    if ((quality > .99f && !frost) || noScenes_ || !places_.empty()) return;
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(renderer_, &w, &h);
    if (!scene_ || sceneW_ != w || sceneH_ != h) {  // as big as the screen: another quality uses less of it, and makes nothing
        if (scene_) SDL_DestroyTexture(scene_);
        scene_ = SDL_RenderTargetSupported(renderer_) ? SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h) : nullptr;
        if (!scene_) {
            noScenes_ = true;
            return logf("canvas: no pictures to draw in: %s", SDL_GetError());
        }
        SDL_SetTextureScaleMode(scene_, SDL_ScaleModeLinear);
        SDL_SetTextureBlendMode(scene_, SDL_BLENDMODE_NONE), frostReady_ = false;
        sceneW_ = w, sceneH_ = h;
    }
    if (!into(scene_, scale_ * quality)) return;
    quality_ = quality, inScene_ = true;
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
}

void Canvas::endScene() {
    if (!inScene_) return;
    inScene_ = false;
    back();
    const SDL_Rect from{0, 0, int(std::ceil(float(sceneW_) * quality_)), int(std::ceil(float(sceneH_) * quality_))};
    SDL_RenderCopy(renderer_, scene_, &from, nullptr);
    counts_.draws++, counts_.triangles += 2;
    if (frostWanted_) blur();
    quality_ = 1;
}

// Down to a sixteenth, each time half of it, and up again with four looks at each step: a wide, smooth blur out of a few
// small copies.
void Canvas::blur() {
    constexpr int kW = 640, kH = 360;
    if (!frost_) {
        auto make = [&](int w, int h) {
            SDL_Texture* t = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
            if (t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear), SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
            return t;
        };
        for (int k = 0; k < 4; k++) half_[k] = make(kW >> k, kH >> k);
        frost_ = make(kW >> 1, kH >> 1);
        if (!frost_ || !half_[3]) return;
    }
    const SDL_Rect all{0, 0, int(std::ceil(float(sceneW_) * quality_)), int(std::ceil(float(sceneH_) * quality_))};
    SDL_Texture* from = scene_;
    const SDL_Rect* part = &all;
    for (int k = 0; k < 4; k++) {
        if (!into(half_[k], 1)) return;
        SDL_RenderCopy(renderer_, from, part, nullptr);
        back();
        from = half_[k], part = nullptr;
    }
    auto up = [&](SDL_Texture* source, SDL_Texture* target, int w, int h, float reach) {
        if (!into(target, 1)) return;
        const float off[][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (int i = 0; i < 4; i++) {
            const SDL_FRect to{off[i][0] * reach - reach, off[i][1] * reach - reach, float(w) + 2 * reach, float(h) + 2 * reach};
            SDL_SetTextureBlendMode(source, i ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            SDL_SetTextureAlphaMod(source, Uint8(255 / (i + 1)));  // the average of the four
            SDL_RenderCopyF(renderer_, source, nullptr, &to);
        }
        SDL_SetTextureAlphaMod(source, 255), SDL_SetTextureBlendMode(source, SDL_BLENDMODE_NONE);
        back();
    };
    up(half_[3], half_[2], kW >> 2, kH >> 2, 1.6f), up(half_[2], half_[1], kW >> 1, kH >> 1, 1.8f), up(half_[1], frost_, kW >> 1, kH >> 1, 2.2f);
    counts_.draws += 16;
    frostReady_ = true;
}

void Canvas::frosted(float light, float alpha) {
    if (frostReady_) image(frost_, {0, 0, 1280, 720}, 0, {0, 0, 1, 1}, alpha, light);
}

void Canvas::glass(const Rect& r, float radius, float alpha, Color tint) {
    if (alpha <= .01f) return;
    if (!frostReady_) {
        const Color dark{.055f, .085f, .155f, .82f * alpha};
        round(r, radius, dark, dark);
    } else {
        int left = 0;
        if (SDL_Rect v; places_.empty()) SDL_RenderGetViewport(renderer_, &v), left = v.x;  // a screen that comes from its side
        const float x = (r.x + float(left) / scale_) / 1280;
        image(frost_, r, radius, {clamp01(x), clamp01(r.y / 720), std::min(r.w / 1280, 1 - clamp01(x)), std::min(r.h / 720, 1 - clamp01(r.y / 720))}, alpha, .92f);
        round(r, radius, tint.alpha(alpha * .86f), tint.alpha(alpha * 1.14f));
    }
    // Light from above: a line that is brighter at the top, and a breath of it inside.
    outline({r.x + .6f, r.y + .6f, r.w - 1.2f, r.h - 1.2f}, std::max(0.f, radius - .6f), 1.3f, Color{1, 1, 1, .20f * alpha});
    if (r.h > 60) round({r.x + 1, r.y + 1, r.w - 2, std::min(r.h * .5f, 110.f)}, std::max(0.f, radius - 1), Color{1, 1, 1, .055f * alpha}, Color{1, 1, 1, 0});
}

void Canvas::draw(SDL_Texture* texture, const std::vector<SDL_Vertex>& v, const std::vector<int>& i, SDL_BlendMode mode) {
    if (i.empty()) return;
    counts_.draws++, counts_.triangles += int(i.size() / 3);
    if (texture) SDL_SetTextureBlendMode(texture, mode);
    else SDL_SetRenderDrawBlendMode(renderer_, mode);
    SDL_RenderGeometry(renderer_, texture, v.data(), int(v.size()), i.data(), int(i.size()));
}

void Canvas::fill(const Rect& r, Color top, Color bottom) {
    const float s = scale_;
    const SDL_Color a = pack(top), b = pack(bottom);
    v_.assign({{{r.x * s, r.y * s}, a, {}}, {{(r.x + r.w) * s, r.y * s}, a, {}}, {{(r.x + r.w) * s, (r.y + r.h) * s}, b, {}}, {{r.x * s, (r.y + r.h) * s}, b, {}}});
    i_.assign({0, 1, 2, 0, 2, 3});
    draw(nullptr, v_, i_, SDL_BLENDMODE_BLEND);
}

// The outline of a round rectangle in pixels, clockwise.
std::vector<SDL_FPoint> Canvas::corners(const Rect& r, float radius) const {
    const float s = scale_, x = r.x * s, y = r.y * s, w = r.w * s, h = r.h * s;
    const float q = std::clamp(radius * s, 0.f, std::min(w, h) / 2);
    const int n = q < .5f ? 0 : q < 12 ? 3 : q < 24 ? 6 : q < 48 ? 9 : 18;
    const Circle& o = circle();
    std::vector<SDL_FPoint> out;
    out.reserve(size_t(n + 1) * 4);
    const float cx[] = {x + w - q, x + w - q, x + q, x + q}, cy[] = {y + q, y + h - q, y + h - q, y + q};
    for (int c = 0; c < 4; c++)
        for (int k = 0; k <= n; k++) {
            const int a = (c * 18 + 54 + (n ? k * 18 / n : 0)) % kTurn;  // degrees by five, from the top
            out.push_back({cx[c] + q * o.c[a], cy[c] + q * o.s[a]});
        }
    return out;
}

void Canvas::relief(SDL_Texture* texture, const Rect& r, const Rect& source, const Relief& d, float cx, float cy, float alpha, float light) {
    constexpr int kA = Relief::kAcross, kD = Relief::kDown;
    if (!texture || alpha <= 0) return;
    if (d.near.size() != size_t((kA + 1) * (kD + 1))) return image(texture, r, 0, source, alpha, light);
    if (SDL_RendererInfo info; alpha >= 1 && !SDL_GetRendererInfo(renderer_, &info) && (info.flags & SDL_RENDERER_SOFTWARE)) image(texture, r, 0, source, 1, light);  // SDL's own leaves seams between triangles
    const SDL_Color c = pack({light, light, light, alpha});
    std::vector<SDL_Vertex> v;
    std::vector<int> i;
    v.reserve(d.near.size()), i.reserve(size_t(kA * kD * 6));
    constexpr float kMore = 1.028f;  // a little bigger than its place, so that its edges are never seen
    for (int y = 0; y <= kD; y++)
        for (int x = 0; x <= kA; x++) {
            const float u = float(x) / kA, w = float(y) / kD, k = d.near[size_t(y * (kA + 1) + x)] - d.still;
            v.push_back({{(r.x + r.w * (.5f + (u - .5f) * kMore) - cx * k * r.w * .030f) * scale_, (r.y + r.h * (.5f + (w - .5f) * kMore) - cy * k * r.h * .026f) * scale_}, c, {source.x + source.w * u, source.y + source.h * w}});
            if (x < kA && y < kD) {
                const int a = y * (kA + 1) + x, b = a + kA + 1;
                i.insert(i.end(), {a, a + 1, b + 1, a, b + 1, b});
            }
        }
    draw(texture, v, i, SDL_BLENDMODE_BLEND);
}

void Canvas::image(SDL_Texture* texture, const Rect& r, float radius, const Rect& source, float alpha, float light) {
    if (!texture && alpha <= 0) return;
    const float s = scale_, x = r.x * s, y = r.y * s, w = r.w * s, h = r.h * s;
    if (w < 2 || h < 2) return;
    if (radius * s < .5f) {  // with no corners it is a plain copy (SDL's software renderer loses half of such a fan)
        int tw = 0, th = 0;
        SDL_QueryTexture(texture, nullptr, nullptr, &tw, &th);
        const SDL_Rect from{int(source.x * float(tw)), int(source.y * float(th)), int(std::ceil(source.w * float(tw))), int(std::ceil(source.h * float(th)))};
        const SDL_FRect to{x, y, w, h};
        const SDL_Color c = pack({light, light, light, alpha});
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureColorMod(texture, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(texture, c.a);
        SDL_RenderCopyF(renderer_, texture, &from, &to);
        counts_.draws++, counts_.triangles += 2;
        SDL_SetTextureColorMod(texture, 255, 255, 255);
        SDL_SetTextureAlphaMod(texture, 255);
        return;
    }
    const auto edge = corners(r, radius);
    const size_t n = edge.size();
    const SDL_Color in = pack({light, light, light, alpha}), out = pack({light, light, light, 0});
    auto vertex = [&](float px, float py, SDL_Color c) {
        float u = source.x + source.w * clamp01((px - x) / w), v = source.y + source.h * clamp01((py - y) / h);
        return SDL_Vertex{{px, py}, c, {u, v}};
    };
    std::vector<SDL_Vertex> v{vertex(x + w / 2, y + h / 2, in)};
    std::vector<int> i;
    const bool soft = radius * s >= .5f;
    for (size_t k = 0; k < n; k++) {  // half a pixel inside and half outside
        const SDL_FPoint p = edge[k];
        const float dx = p.x - (x + w / 2), dy = p.y - (y + h / 2), d = std::max(1.f, std::sqrt(dx * dx + dy * dy));
        const float inset = soft ? .7f : 0;
        v.push_back(vertex(p.x - dx / d * inset, p.y - dy / d * inset, in));
        v.push_back(vertex(p.x + dx / d * inset, p.y + dy / d * inset, out));
    }
    for (size_t k = 0; k < n; k++) {
        const int a = int(1 + 2 * k), b = int(1 + 2 * ((k + 1) % n));
        i.insert(i.end(), {0, a, b});
        if (soft) i.insert(i.end(), {a, a + 1, b + 1, a, b + 1, b});
    }
    draw(texture, v, i, SDL_BLENDMODE_BLEND);
}

void Canvas::round(const Rect& r, float radius, Color top, Color bottom) {
    const float s = scale_, x = r.x * s, y = r.y * s, w = r.w * s, h = r.h * s;
    if (w <= 0 || h <= 0) return;
    const auto edge = corners(r, radius);
    const size_t n = edge.size();
    auto color = [&](float py) { return mix(top, bottom, clamp01((py - y) / h)); };
    std::vector<SDL_Vertex> v{{{x + w / 2, y + h / 2}, pack(color(y + h / 2)), {}}};
    std::vector<int> i;
    for (const SDL_FPoint& p : edge) {
        const float dx = p.x - (x + w / 2), dy = p.y - (y + h / 2), d = std::max(1.f, std::sqrt(dx * dx + dy * dy));
        const Color c = color(p.y);
        v.push_back({{p.x - dx / d * .7f, p.y - dy / d * .7f}, pack(c), {}});
        v.push_back({{p.x + dx / d * .7f, p.y + dy / d * .7f}, pack(c.alpha(0)), {}});
    }
    for (size_t k = 0; k < n; k++) {
        const int a = int(1 + 2 * k), b = int(1 + 2 * ((k + 1) % n));
        i.insert(i.end(), {0, a, b, a, a + 1, b + 1, a, b + 1, b});
    }
    draw(nullptr, v, i, SDL_BLENDMODE_BLEND);
}

void Canvas::outline(const Rect& r, float radius, float width, Color color) {
    const auto in = corners(r, radius);
    const auto out = corners({r.x - width, r.y - width, r.w + 2 * width, r.h + 2 * width}, radius + width);
    if (in.size() != out.size()) return;
    std::vector<SDL_Vertex> v;
    std::vector<int> i;
    const int n = int(in.size());
    for (int k = 0; k < n; k++) {
        const SDL_FPoint a = in[size_t(k)], b = out[size_t(k)];
        const float dx = b.x - a.x, dy = b.y - a.y, d = std::max(.01f, std::sqrt(dx * dx + dy * dy)), e = std::min(.7f, d / 2);
        const SDL_Color full = pack(color), none = pack(color.alpha(0));
        const float ux = dx / d * e, uy = dy / d * e;
        v.push_back({{a.x - ux, a.y - uy}, none, {}});
        v.push_back({{a.x + ux, a.y + uy}, full, {}});
        v.push_back({{b.x - ux, b.y - uy}, full, {}});
        v.push_back({{b.x + ux, b.y + uy}, none, {}});
        const int p = k * 4, q = (k + 1) % n * 4;
        for (int t = 0; t < 3; t++) i.insert(i.end(), {p + t, p + t + 1, q + t + 1, p + t, q + t + 1, q + t});
    }
    draw(nullptr, v, i, SDL_BLENDMODE_BLEND);
}

void Canvas::addEllipse(float cx, float cy, float rx, float ry, Color inside, Color edge) {
    const float s = scale_, big = std::max(rx, ry) * s;
    if (rx <= 0 || ry <= 0) return;
    const int each = big < 3 ? 9 : big < 9 ? 6 : big < 40 ? 3 : big < 90 ? 2 : 1, n = kTurn / each, base = int(v_.size());
    const Circle& o = circle();
    const SDL_Color out = pack(edge), none = pack(edge.alpha(0));
    v_.push_back({{cx * s, cy * s}, pack(inside), {}});
    for (int k = 0; k < n; k++) {
        const float c = o.c[k * each], d = o.s[k * each];
        v_.push_back({{cx * s + c * (rx * s - .7f), cy * s + d * (ry * s - .7f)}, out, {}});
        v_.push_back({{cx * s + c * (rx * s + .7f), cy * s + d * (ry * s + .7f)}, none, {}});
        const int p = base + 1 + 2 * k, q = base + 1 + 2 * ((k + 1) % n);
        for (int j : {base, p, q, p, p + 1, q + 1, p, q + 1, q}) i_.push_back(j);
    }
}

void Canvas::ellipse(float cx, float cy, float rx, float ry, Color inside, Color edge) {
    v_.clear(), i_.clear();
    addEllipse(cx, cy, rx, ry, inside, edge);
    draw(nullptr, v_, i_, SDL_BLENDMODE_BLEND);
}

void Canvas::glow(float cx, float cy, float rx, float ry, Color color) {
    if (color.a <= .002f || !glow_) return;
    const float s = scale_, x0 = (cx - rx) * s, y0 = (cy - ry) * s, x1 = (cx + rx) * s, y1 = (cy + ry) * s;
    const SDL_Color c = pack(color);
    v_.assign({{{x0, y0}, c, {0, 0}}, {{x1, y0}, c, {1, 0}}, {{x1, y1}, c, {1, 1}}, {{x0, y1}, c, {0, 1}}});
    i_.assign({0, 1, 2, 0, 2, 3});
    draw(glow_, v_, i_, SDL_BLENDMODE_ADD);
}

void Canvas::stroke(const std::vector<SDL_FPoint>& p, float width, Color from, Color to, float progress) {
    float total = 0;
    for (size_t k = 1; k < p.size(); k++) total += std::hypot(p[k].x - p[k - 1].x, p[k].y - p[k - 1].y);
    if (total <= 0 || progress <= 0) return;
    float left = total * clamp01(progress), done = 0;
    const float s = scale_, half = width / 2, soft = .7f / s, off[] = {-half - soft, -half + soft, half - soft, half + soft};
    const bool ends = width * s > 2.2f;  // of a hair, nobody sees whether they are round
    v_.clear(), i_.clear();              // all of it in one go: with see-through colours its joints do not add up more than before
    for (size_t k = 1; k < p.size() && left > 0; k++) {
        const float dx = p[k].x - p[k - 1].x, dy = p[k].y - p[k - 1].y, d = std::hypot(dx, dy);
        if (d <= 0) continue;
        const float part = std::min(1.f, left / d), nx = -dy / d, ny = dx / d;
        const SDL_FPoint a = p[k - 1], b = {a.x + dx * part, a.y + dy * part};
        const Color ca = mix(from, to, done / total), cb = mix(from, to, (done + d * part) / total);
        const SDL_Color full[] = {pack(ca), pack(cb)}, none[] = {pack(ca.alpha(0)), pack(cb.alpha(0))};
        const int base = int(v_.size());
        for (int t = 0; t < 4; t++) {
            const bool out = t == 0 || t == 3;
            v_.push_back({{(a.x + nx * off[t]) * s, (a.y + ny * off[t]) * s}, out ? none[0] : full[0], {}});
            v_.push_back({{(b.x + nx * off[t]) * s, (b.y + ny * off[t]) * s}, out ? none[1] : full[1], {}});
        }
        for (int j : {0, 1, 3, 0, 3, 2, 2, 3, 5, 2, 5, 4, 4, 5, 7, 4, 7, 6}) i_.push_back(base + j);
        if (ends) {
            if (k == 1) addEllipse(a.x, a.y, half, half, ca, ca);
            addEllipse(b.x, b.y, half, half, cb, cb);
        }
        left -= d;
        done += d;
    }
    draw(nullptr, v_, i_, SDL_BLENDMODE_BLEND);
}

const Canvas::Glyph* Canvas::glyph(Font font, int pixels, uint32_t code) {
    Face& face = faces_[size_t(font)];
    if (!face.ok) return nullptr;
    const uint32_t key = uint32_t(pixels) << 21 | code;
    auto it = face.glyphs.find(key);
    if (it != face.glyphs.end()) return &it->second;
    const float scale = stbtt_ScaleForMappingEmToPixels(&face.info, float(pixels));
    int advance, bearing, x0, y0, x1, y1;
    const int index = stbtt_FindGlyphIndex(&face.info, int(code));
    stbtt_GetGlyphHMetrics(&face.info, index, &advance, &bearing);
    stbtt_GetGlyphBitmapBox(&face.info, index, scale, scale, &x0, &y0, &x1, &y1);
    const int w = x1 - x0, h = y1 - y0;
    if (penX_ + w + 1 > kAtlas) {
        penX_ = 1;
        penY_ += row_ + 1;
        row_ = 0;
    }
    if (penY_ + h + 1 > kAtlas) {  // full: start again; what is in use comes back in this same picture
        SDL_RenderFlush(renderer_);
        for (Face& f : faces_) f.glyphs.clear();
        penX_ = penY_ = 1;
        row_ = 0;
    }
    if (w > 0 && h > 0) {
        std::vector<unsigned char> gray(size_t(w) * size_t(h));
        std::vector<Uint32> rgba(gray.size());
        stbtt_MakeGlyphBitmap(&face.info, gray.data(), w, h, w, scale, scale, index);
        for (size_t k = 0; k < gray.size(); k++) rgba[k] = 0x00ffffffu | Uint32(gray[k]) << 24;
        SDL_Rect r{penX_, penY_, w, h};
        SDL_UpdateTexture(atlas_, &r, rgba.data(), w * 4);
    }
    const float t = kAtlas;
    Glyph g{float(penX_) / t, float(penY_) / t, float(penX_ + w) / t, float(penY_ + h) / t,
            float(x0),        float(y0),        float(w),             float(h),
            float(advance) * scale};
    penX_ += w + 1;
    row_ = std::max(row_, h);
    return &(face.glyphs[key] = g);
}

void Canvas::mouth(const Affine& m, float x, float y, float w, float open, float wide, Color tint) {
    if (open < .03f || tint.a <= 0) return;
    constexpr int kParts = 24;
    const float half = w / 2 * wide, tall = w * (.07f + .43f * open), a = tint.a * clamp01(open * 9);
    auto at = [&](float px, float py) { return SDL_FPoint{m.a * px + m.c * py + m.e, m.b * px + m.d * py + m.f}; };
    auto lit = [&](float r, float g, float b, float k) { return pack({clamp01(r * tint.r), clamp01(g * tint.g), clamp01(b * tint.b), k}); };
    std::vector<SDL_FPoint> edge;
    std::vector<SDL_Vertex> v;
    std::vector<int> i;
    auto between = [&](const std::vector<SDL_FPoint>& up, const std::vector<SDL_FPoint>& low, SDL_Color c, SDL_Color d) {
        v.clear(), i.clear();
        for (size_t k = 0; k < up.size(); k++) {
            v.push_back({{up[k].x * scale_, up[k].y * scale_}, c, {0, 0}}), v.push_back({{low[k].x * scale_, low[k].y * scale_}, d, {0, 0}});
            if (const int n = int(v.size()); n > 2) i.insert(i.end(), {n - 4, n - 3, n - 1, n - 4, n - 1, n - 2});
        }
        draw(nullptr, v, i, SDL_BLENDMODE_BLEND);
    };
    auto top = [&](float t) { return y - w * .10f * t * t; };                                          // its corners are a little higher
    auto low = [&](float t) { return top(t) + tall * std::pow(std::max(0.f, 1 - t * t), .55f); };
    std::vector<SDL_FPoint> up, down, tongue, under;
    for (int k = 0; k <= kParts; k++) {
        const float t = 2.f * float(k) / kParts - 1, u = t * .66f;
        up.push_back(at(x + half * t, top(t))), down.push_back(at(x + half * t, low(t)));
        under.push_back(at(x + half * u, low(u) - tall * .02f)), tongue.push_back(at(x + half * u, std::max(top(u), low(u) - tall * .42f * std::pow(std::max(0.f, 1 - t * t), .5f))));
    }
    between(up, down, lit(.20f, .04f, .07f, a), lit(.42f, .09f, .13f, a));
    if (open > .15f) between(tongue, under, lit(.88f, .42f, .42f, a), lit(.74f, .28f, .31f, a));
    edge = up;
    edge.insert(edge.end(), down.rbegin(), down.rend());
    const Color rim{.13f * tint.r, .05f * tint.g, .06f * tint.b, a * .9f};
    stroke(edge, std::max(1.2f, w * .035f * std::sqrt(std::fabs(m.a * m.d - m.b * m.c))), rim, rim);
}

void Canvas::hills(const std::vector<SDL_FPoint>& tops, float low, Color top, Color bottom) {
    std::vector<SDL_Vertex> v;
    std::vector<int> i;
    const SDL_Color a = pack(top), b = pack(bottom), none = pack(top.alpha(0));
    for (const SDL_FPoint& p : tops) {  // its edge fades in one pixel
        const float x = p.x * scale_, y = p.y * scale_;
        v.push_back({{x, y - .6f}, none, {0, 0}}), v.push_back({{x, y + .6f}, a, {0, 0}}), v.push_back({{x, low * scale_}, b, {0, 0}});
        if (const int n = int(v.size()); n > 3)
            for (int k : {0, 1}) i.insert(i.end(), {n - 6 + k, n - 5 + k, n - 2 + k, n - 6 + k, n - 2 + k, n - 3 + k});
    }
    draw(nullptr, v, i, SDL_BLENDMODE_BLEND);
}

void Canvas::sprite(SDL_Texture* texture, const Affine& m, const SDL_Rect& s, Color tint, float bend, float from) {
    if (!texture || tint.a <= 0) return;
    int tw = 0, th = 0;
    SDL_QueryTexture(texture, nullptr, nullptr, &tw, &th);
    const SDL_Color c = pack({clamp01(tint.r), clamp01(tint.g), clamp01(tint.b), clamp01(tint.a)});
    const float w = float(s.w), h = float(s.h);
    auto at = [&](float x, float y, float u, float v) {
        return SDL_Vertex{{(m.a * x + m.c * y + m.e) * scale_, (m.b * x + m.d * y + m.f) * scale_}, c, {(float(s.x) + u) / float(tw), (float(s.y) + v) / float(th)}};
    };
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    if (std::fabs(bend) < .05f) {
        const SDL_Vertex v[] = {at(0, 0, 0, 0), at(w, 0, w, 0), at(w, h, w, h), at(0, h, 0, h)};
        const int i[] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer_, texture, v, 4, i, 6);
        counts_.draws++, counts_.triangles += 2;
        return;
    }
    // Strips along an arc: straight before `from`, and then each one a little more turned than the last.
    constexpr int kStrips = 12;
    const float side = from < h / 2 ? 1.f : -1.f, start = std::clamp(from, 0.f, h), reach = side > 0 ? h - start : start, step = reach / kStrips;
    SDL_Vertex v[(kStrips + 2) * 2];
    int i[(kStrips + 1) * 6], n = 0, k = 0;
    float x = w / 2, y = start, turn = 0;
    auto row = [&](float v0) {
        const float cs = std::cos(turn), sn = std::sin(turn);
        v[n++] = at(x - cs * w / 2, y - sn * w / 2, 0, v0);
        v[n++] = at(x + cs * w / 2, y + sn * w / 2, w, v0);
    };
    const float back = side > 0 ? 0 : h;
    y = back, row(back);
    y = start, row(start);
    for (int j = 1; j <= kStrips; j++) {
        turn = bend * 3.14159265f / 180 * (float(j) - .5f) / kStrips * side;
        x -= std::sin(turn) * step * side, y += std::cos(turn) * step * side;
        row(start + side * step * float(j));
    }
    for (int j = 0; j + 3 < n; j += 2)
        for (int q : {j, j + 1, j + 3, j, j + 3, j + 2}) i[k++] = q;
    SDL_RenderGeometry(renderer_, texture, v, n, i, k);
    counts_.draws++, counts_.triangles += k / 3;
}

float Canvas::textWidth(const std::string& text, Font font, float size) {
    const int pixels = std::max(1, int(size * scale_ + .5f));
    float x = 0;
    for (size_t i = 0; i < text.size();)
        if (const Glyph* g = glyph(font, pixels, nextCode(text, i))) x += g->advance;
    return x / scale_;
}

void Canvas::text(float x, float y, const std::string& text, Font font, float size, Color color, Align align, float width) {
    if (color.a <= 0 || text.empty()) return;
    std::string shown = text;
    float full = textWidth(text, font, size);
    if (width > 0 && full > width) {
        const float dots = textWidth("…", font, size);
        while (!shown.empty() && textWidth(shown, font, size) + dots > width) {
            shown.pop_back();
            while (!shown.empty() && (uint8_t(shown.back()) & 0xc0) == 0x80) shown.pop_back();
            if (!shown.empty() && uint8_t(shown.back()) >= 0xc0) shown.pop_back();
        }
        shown += "…";
        full = textWidth(shown, font, size);
    }
    const int pixels = std::max(1, int(size * scale_ + .5f));
    float px = std::round((x - (align == Align::Center ? full / 2 : align == Align::Right ? full : 0)) * scale_);
    const float base = std::round(y * scale_ + float(pixels) * .35f);
    const SDL_Color c = pack(color);
    vertices_.clear();
    indices_.clear();
    for (size_t i = 0; i < shown.size();) {
        const Glyph* g = glyph(font, pixels, nextCode(shown, i));
        if (!g) continue;
        if (g->w > 0) {
            const float a = std::round(px + g->x), b = base + g->y;
            const int k = int(vertices_.size());
            vertices_.push_back({{a, b}, c, {g->u0, g->v0}});
            vertices_.push_back({{a + g->w, b}, c, {g->u1, g->v0}});
            vertices_.push_back({{a + g->w, b + g->h}, c, {g->u1, g->v1}});
            vertices_.push_back({{a, b + g->h}, c, {g->u0, g->v1}});
            for (int d : {0, 1, 2, 0, 2, 3}) indices_.push_back(k + d);
        }
        px += g->advance;
    }
    draw(atlas_, vertices_, indices_, SDL_BLENDMODE_BLEND);
}

bool VideoTexture::upload(SDL_Renderer* renderer, const media::VideoFrame& f) {
    if (!texture_ || width_ != f.width || height_ != f.height || format_ != f.format) {
        release();
        texture_ = SDL_CreateTexture(renderer, f.format == media::PixelFormat::Rgba ? SDL_PIXELFORMAT_RGBA32 : f.format == media::PixelFormat::Nv12 ? SDL_PIXELFORMAT_NV12 : SDL_PIXELFORMAT_IYUV,
                                     SDL_TEXTUREACCESS_STATIC, f.width, f.height);  // a streaming one keeps a copy of its own in memory
        if (!texture_) {
            logf("video texture %dx%d: %s", f.width, f.height, SDL_GetError());
            return false;
        }
        SDL_SetTextureScaleMode(texture_, SDL_ScaleModeLinear);
        width_ = f.width;
        height_ = f.height;
        format_ = f.format;
        created_++;
    }
    Canvas::count(f.bytes());
    if (f.format == media::PixelFormat::Rgba) return SDL_UpdateTexture(texture_, nullptr, f.plane[0], f.stride[0]) == 0;
    if (f.format == media::PixelFormat::Nv12)
        return SDL_UpdateNVTexture(texture_, nullptr, f.plane[0], f.stride[0], f.plane[1], f.stride[1]) == 0;
    return SDL_UpdateYUVTexture(texture_, nullptr, f.plane[0], f.stride[0], f.plane[1], f.stride[1], f.plane[2], f.stride[2]) == 0;
}

void VideoTexture::release() {
    if (texture_) SDL_DestroyTexture(texture_);
    texture_ = nullptr;
}
}  // namespace mnx::ui
