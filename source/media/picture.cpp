// MuseNX2 — SPDX-License-Identifier: MIT
#include "media/picture.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "core/zip.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 2048
#include "stb_image.h"

namespace mnx::media {
namespace {
constexpr size_t kMostFile = 24u << 20;
uint8_t byte(int v) { return uint8_t(std::clamp(v, 0, 255)); }
}  // namespace

bool loadPicture(const std::string& path, Picture& out, std::string& error) {
    std::vector<uint8_t> file;
    if (!readFile(path, file, kMostFile)) return error = "it cannot be read", false;
    int n;
    stbi_uc* p = stbi_load_from_memory(file.data(), int(file.size()), &out.width, &out.height, &n, 4);
    if (!p) return error = std::string("not a PNG, JPEG or GIF: ") + stbi_failure_reason(), false;
    out.rgba.assign(p, p + size_t(out.width) * size_t(out.height) * 4);
    stbi_image_free(p);
    return true;
}

bool loadGif(const std::string& path, std::vector<Picture>& out, std::string& error) {
    std::vector<uint8_t> file;
    if (!readFile(path, file, kMostFile)) return error = "it cannot be read", false;
    // The size first: all its pictures come at once.
    int w, h, n, count = 0, *delays = nullptr;
    if (!stbi_info_from_memory(file.data(), int(file.size()), &w, &h, &n) || size_t(w) * size_t(h) > 1024 * 1024) return error = "not a GIF, or over 1024x1024", false;
    size_t blocks = 0;
    for (size_t i = 0; i + 2 < file.size(); i++) blocks += file[i] == 0x21 && file[i + 1] == 0xF9 && file[i + 2] == 4;
    if (blocks > 240 || blocks * size_t(w) * size_t(h) * 4 > 256u << 20) return error = "the GIF has too many pictures", false;
    stbi_uc* p = stbi_load_gif_from_memory(file.data(), int(file.size()), &delays, &w, &h, &count, &n, 4);
    if (!p) return error = "the GIF is damaged", false;
    const size_t one = size_t(w) * size_t(h) * 4;
    for (int i = 0; i < count; i++) out.push_back({w, h, std::vector<uint8_t>(p + one * size_t(i), p + one * size_t(i + 1)), delays && delays[i] > 10 ? delays[i] / 1000. : .1});
    stbi_image_free(p);
    stbi_image_free(delays);
    return !out.empty();
}

bool Matte::parse(const std::string& s, Matte& out) {
    unsigned r, g, b;
    out = Matte();
    if (s.empty() || s == "none") return true;
    if (s == "border" || s == "white" || s == "black") return out.kind = Kind::Border, true;
    if (s == "beside") return out.kind = Kind::Beside, true;
    if (s.size() != 7 || std::sscanf(s.c_str(), "#%2x%2x%2x", &r, &g, &b) != 3) return false;
    out = {Kind::Colour, uint8_t(r), uint8_t(g), uint8_t(b)};
    return true;
}

bool cutOut(const Matte& m, std::vector<uint8_t>& px, int& width, int height) {
    const int w = width, h = height;
    if (m.kind == Matte::Kind::None || w < 8 || h < 8) return true;
    if (m.kind == Matte::Kind::Beside) {
        const int half = w / 2;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < half; x++) {
                const uint8_t* s = &px[size_t(y * w + x) * 4];
                const uint8_t a = px[size_t(y * w + x + half) * 4 + 1];
                uint8_t* d = &px[size_t(y * half + x) * 4];
                d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = a < 10 ? 0 : a > 245 ? 255 : a;
            }
        px.resize(size_t(half) * size_t(h) * 4);
        width = half;
        return true;
    }
    if (m.kind == Matte::Kind::Colour) {
        // By how much the key's strongest channel stands over the others, as with a green screen.
        const int key[3] = {m.r, m.g, m.b}, top = int(std::max_element(key, key + 3) - key);
        for (size_t i = 0; i < px.size(); i += 4) {
            const int away = std::abs(px[i] - m.r) + std::abs(px[i + 1] - m.g) + std::abs(px[i + 2] - m.b);
            const int a = std::clamp((away - 90) * 255 / 90, 0, 255);
            px[i + 3] = uint8_t(std::min<int>(px[i + 3], a));
            if (a > 0) {  // the key's light on the character's edges
                const int other = std::max(px[i + size_t((top + 1) % 3)], px[i + size_t((top + 2) % 3)]);
                if (px[i + size_t(top)] > other && away < 260) px[i + size_t(top)] = uint8_t(other);
            }
        }
        return true;
    }
    // Border. Its colour is the edges' median; when many of them are something else, there is no plain background.
    std::vector<uint8_t> edge[3];
    auto edges = [&](auto f) {
        for (int x = 0; x < w; x += 2) f(x, 0), f(x, h - 1);
        for (int y = 0; y < h; y += 2) f(0, y), f(w - 1, y);
    };
    edges([&](int x, int y) {
        for (int c = 0; c < 3; c++) edge[c].push_back(px[size_t(y * w + x) * 4 + size_t(c)]);
    });
    int key[3];
    for (int c = 0; c < 3; c++) {
        std::nth_element(edge[c].begin(), edge[c].begin() + long(edge[c].size() / 2), edge[c].end());
        key[c] = edge[c][edge[c].size() / 2];
    }
    auto away = [&](int i) { return std::max({std::abs(px[size_t(i) * 4] - key[0]), std::abs(px[size_t(i) * 4 + 1] - key[1]), std::abs(px[size_t(i) * 4 + 2] - key[2])}); };
    constexpr int kSame = 16, kSoft = 52;
    size_t same = 0, all = 0;
    edges([&](int x, int y) { all++, same += away(y * w + x) <= kSame; });
    if (same * 10 < all * 6) return false;
    // A character may touch the bottom, so the walk begins at each edge point that is background.
    std::vector<uint8_t> seen(size_t(w) * size_t(h));
    std::vector<int> stack;
    stack.reserve(size_t(w + h) * 4);
    auto reach = [&](int i) {
        if (seen[size_t(i)]) return;
        const int d = away(i);
        if (d <= kSame) seen[size_t(i)] = 1, px[size_t(i) * 4 + 3] = 0, stack.push_back(i);
        else if (d < kSoft) {  // the softened edge: part of the background's colour is taken out of it
            seen[size_t(i)] = 2;
            const int a = (d - kSame) * 255 / (kSoft - kSame);
            for (int c = 0; c < 3; c++) {
                uint8_t& v = px[size_t(i) * 4 + size_t(c)];
                v = byte(key[c] + (int(v) - key[c]) * 255 / std::max(a, 48));
            }
            px[size_t(i) * 4 + 3] = uint8_t(a);
        }
    };
    edges([&](int x, int y) { reach(y * w + x); });
    while (!stack.empty()) {
        const int i = stack.back(), x = i % w, y = i / w;
        stack.pop_back();
        if (x) reach(i - 1);
        if (x < w - 1) reach(i + 1);
        if (y) reach(i - w);
        if (y < h - 1) reach(i + w);
    }
    return true;
}

VideoFrame cutOut(const Matte& m, const VideoFrame& f) {
    auto px = std::make_shared<std::vector<uint8_t>>(size_t(f.width) * size_t(f.height) * 4);
    const bool nv = f.format == PixelFormat::Nv12;
    for (int y = 0; y < f.height; y++) {
        const uint8_t *l = f.plane[0] + y * f.stride[0], *u = f.plane[1] + y / 2 * f.stride[1], *v = nv ? u + 1 : f.plane[2] + y / 2 * f.stride[2];
        uint8_t* d = px->data() + size_t(y) * size_t(f.width) * 4;
        for (int x = 0; x < f.width; x++, d += 4) {  // BT.601, of 16 to 235, as SDL draws it
            const int c = nv ? x & ~1 : x / 2, Y = 298 * (l[x] - 16) + 128, U = u[c] - 128, V = v[c] - 128;
            d[0] = byte((Y + 409 * V) >> 8), d[1] = byte((Y - 100 * U - 208 * V) >> 8), d[2] = byte((Y + 516 * U) >> 8), d[3] = 255;
        }
    }
    VideoFrame out = f;
    cutOut(m, *px, out.width, f.height);
    out.format = PixelFormat::Rgba;
    out.plane[0] = px->data(), out.plane[1] = out.plane[2] = nullptr;
    out.stride[0] = out.width * 4, out.stride[1] = out.stride[2] = 0;
    out.owner = px;
    return out;
}
}  // namespace mnx::media
