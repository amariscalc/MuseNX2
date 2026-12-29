// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <vector>

#include "ui/canvas.h"

namespace mnx::ui {
// The northern lights of NUPlay Aurora (its sky_draw(), by @amariscalc and @Riky_Xerez, The Unlicense): worked out
// small for each picture and drawn smoothly over the whole screen. Here the tints follow the room that is chosen.
class Sky {
public:
    explicit Sky(SDL_Renderer* renderer);
    ~Sky();
    Sky(const Sky&) = delete;
    Sky& operator=(const Sky&) = delete;
    void draw(Canvas& canvas, double time, float light, float veil, Color accent);

private:
    static constexpr int kWidth = 160, kHeight = 90;
    SDL_Texture* texture_;
    std::vector<float> light_;
    std::vector<Uint32> pixels_;
};
}  // namespace mnx::ui
