// MuseNX2 — SPDX-License-Identifier: MIT (the curtains' formula comes from NUPlay, The Unlicense)
#include "ui/sky.h"

#include <algorithm>
#include <cmath>

namespace mnx::ui {
Sky::Sky(SDL_Renderer* renderer)
    : texture_(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight)),
      light_(size_t(kWidth * kHeight * 3)), pixels_(size_t(kWidth * kHeight)) {
    SDL_SetTextureScaleMode(texture_, SDL_ScaleModeLinear);
}
Sky::~Sky() { SDL_DestroyTexture(texture_); }

void Sky::draw(Canvas& canvas, double time, float light, float veil, Color accent) {
    const float tint[3][3] = {{accent.r * 235, accent.g * 235, accent.b * 235}, {104, 170, 255}, {150, 112, 255}};
    const float H = kHeight;
    auto at = [&](int x, int y) { return &light_[size_t((y * kWidth + x) * 3)]; };
    for (int y = 0; y < kHeight; y++)
        for (int x = 0; x < kWidth; x++) {
            float v = float(y) / H, *p = at(x, y);
            p[0] = 6 + 8 * v;
            p[1] = 9 + 9 * v;
            p[2] = 22 + 18 * v;
        }
    for (int k = 0; k < 3; k++)
        for (int x = 0; x < kWidth; x++) {
            const float n = float(k), u = float(x) / kWidth, p = float(time) * (.55f + .17f * n) + n * 2.1f;
            const float low = H * (.50f - .09f * n + .085f * std::sin(u * 5.2f + p) + .045f * std::sin(u * 11 - p * 1.4f));
            const float ray = .62f + .38f * std::sin(u * (34 + 9 * n) + p * 2.2f + 3 * std::sin(u * 7 + p));
            const float power = light * ray * (.55f + .45f * std::sin(u * 3.1f - p * .7f + n)) * .62f;
            if (power <= 0) continue;
            const float tall = H * (.26f + .07f * std::sin(u * 4 + p));
            const int edge = std::clamp(int(std::ceil(low)), 0, kHeight);
            const float up = std::exp(-1.9f / tall), down = std::exp(-1 / 2.6f);
            float a = power * std::exp(-(low - float(edge - 1)) / tall * 1.9f);
            for (int y = edge - 1; y >= 0; y--, a *= up)
                for (int c = 0; c < 3; c++) at(x, y)[c] += tint[k][c] * a;
            a = power * std::exp((low - float(edge)) / 2.6f);
            for (int y = edge; y < kHeight && a > .002f; y++, a *= down)
                for (int c = 0; c < 3; c++) at(x, y)[c] += tint[k][c] * a;
        }
    const float keep = 1 - clamp01(veil);
    for (size_t i = 0; i < pixels_.size(); i++) {
        const float* p = &light_[i * 3];
        const float dark[3] = {6, 11, 22};
        Uint32 c = 0xff000000u;
        for (int k = 0; k < 3; k++) c |= Uint32(std::min(p[k], 247.f) * keep + dark[k] * (1 - keep)) << (8 * k);
        pixels_[i] = c;
    }
    SDL_UpdateTexture(texture_, nullptr, pixels_.data(), kWidth * 4);
    const float mx = .5f / kWidth, my = .5f / kHeight;
    canvas.image(texture_, {0, 0, 1280, 720}, 0, {mx, my, 1 - 2 * mx, 1 - 2 * my});
}
}  // namespace mnx::ui
