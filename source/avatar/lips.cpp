// MuseNX2 — SPDX-License-Identifier: MIT
#include "avatar/lips.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace mnx::avatar {
namespace {
constexpr int kSmall = 320, kAll = Lips::kAcross * Lips::kDown;
constexpr float kAround = 1.8f;  // how much more than the mouth is looked at
constexpr float kUnlike = 26;    // greys of difference, on average
}  // namespace

std::string Lips::text() const {
    if (!set()) return "";
    char t[64];
    std::snprintf(t, sizeof t, "%.4f,%.4f,%.4f,", double(x), double(y), double(w));
    std::string s = t;
    for (uint8_t v : look) std::snprintf(t, sizeof t, "%02x", v), s += t;
    return s;
}

Lips Lips::parse(const std::string& s) {
    Lips l;
    int used = 0;
    if (std::sscanf(s.c_str(), "%f,%f,%f,%n", &l.x, &l.y, &l.w, &used) != 3 || !used || !(l.x >= 0 && l.x <= 1 && l.y >= 0 && l.y <= 1 && l.w >= .02f && l.w <= .9f)) return {};
    const std::string hex = s.substr(size_t(used));
    if (hex.empty()) return l;
    if (hex.size() != size_t(kAll) * 2 || hex.find_first_not_of("0123456789abcdef") != std::string::npos) return {};
    for (size_t i = 0; i < size_t(kAll); i++) l.look.push_back(uint8_t(std::strtoul(hex.substr(i * 2, 2).c_str(), nullptr, 16)));
    return l;
}

void Greys::take(const media::VideoFrame& f) {
    const int step = std::max(1, (std::max(f.width, f.height) + kSmall - 1) / kSmall);
    w = f.width / step, h = f.height / step;
    is.resize(size_t(w) * size_t(h));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t* row = f.plane[0] + y * step * f.stride[0];
            int v = row[x * step];
            if (f.format == media::PixelFormat::Rgba) {
                const uint8_t* p = row + x * step * 4;
                v = ((p[0] * 77 + p[1] * 150 + p[2] * 29) >> 8) * p[3] / 255 + 128 * (255 - p[3]) / 255;  // the empty part is grey
            }
            is[size_t(y * w + x)] = uint8_t(v);
        }
}

void Greys::look(Lips& l) const {
    l.look.clear();
    if (is.empty()) return;
    const float step = l.w * kAround * float(w) / Lips::kAcross;
    for (int j = 0; j < Lips::kDown; j++)
        for (int i = 0; i < Lips::kAcross; i++) {
            const int x = std::clamp(int(std::lround(l.x * float(w) + (float(i) - (Lips::kAcross - 1) / 2.f) * step)), 0, w - 1), y = std::clamp(int(std::lround(l.y * float(h) + (float(j) - (Lips::kDown - 1) / 2.f) * step)), 0, h - 1);
            l.look.push_back(is[size_t(y * w + x)]);
        }
}

bool Greys::find(const Lips& l, float& x, float& y) const {
    if (is.empty() || l.look.size() != size_t(kAll)) return false;
    const float step = l.w * kAround * float(w) / Lips::kAcross;
    int dx[Lips::kAcross], dy[Lips::kDown];
    for (int i = 0; i < Lips::kAcross; i++) dx[i] = int(std::lround((float(i) - (Lips::kAcross - 1) / 2.f) * step));
    for (int j = 0; j < Lips::kDown; j++) dy[j] = int(std::lround((float(j) - (Lips::kDown - 1) / 2.f) * step));
    auto unlike = [&](int cx, int cy) {
        int sum = 0;
        for (int j = 0, k = 0; j < Lips::kDown; j++) {
            const uint8_t* row = &is[size_t(std::clamp(cy + dy[j], 0, h - 1) * w)];
            for (int i = 0; i < Lips::kAcross; i++, k++) sum += std::abs(int(row[std::clamp(cx + dx[i], 0, w - 1)]) - int(l.look[size_t(k)]));
        }
        return float(sum) / kAll;
    };
    const bool anywhere = x < 0;
    int bx = int(std::lround((anywhere ? l.x : x) * float(w))), by = int(std::lround((anywhere ? l.y : y) * float(h)));
    float best = unlike(bx, by);
    auto round = [&](int reach, int by_) {
        const int ox = bx, oy = by;
        for (int j = -reach; j <= reach; j += by_)
            for (int i = -reach; i <= reach; i += by_)
                if (ox + i >= 0 && ox + i < w && oy + j >= 0 && oy + j < h)
                    if (const float d = unlike(ox + i, oy + j) + .02f * std::sqrt(float(i * i + j * j)); d < best) best = d, bx = ox + i, by = oy + j;
    };
    if (anywhere) round(std::max(w, h) / 2, 4), round(4, 1);
    else round(8, 2), round(2, 1);
    // A plain place is a little like anything: it has to be more like it than a grey of its own mean would be.
    int mean = 0, contrast = 0;
    for (uint8_t v : l.look) mean += v;
    mean /= kAll;
    for (uint8_t v : l.look) contrast += std::abs(int(v) - mean);
    if (best > std::min(kUnlike, .45f * float(contrast) / kAll + 1)) return false;
    // Between two points of the small picture, by how like the ones at its sides are; or the mouth would tremble.
    auto between = [&](float a, float b, float c) { return a + c - 2 * b > .001f ? std::clamp(.5f * (a - c) / (a + c - 2 * b), -.5f, .5f) : 0.f; };
    const float here = unlike(bx, by);
    x = (float(bx) + between(unlike(bx - 1, by), here, unlike(bx + 1, by))) / float(w);
    y = (float(by) + between(unlike(bx, by - 1), here, unlike(bx, by + 1))) / float(h);
    return true;
}
}  // namespace mnx::avatar
