// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include "avatar/avatar.h"
#include "ui/canvas.h"

namespace mnx::ui {
constexpr Color kWhite{.965f, .973f, .984f, 1};
constexpr Color kMuted{.70f, .75f, .82f, 1};
constexpr Color kMint{.25f, .84f, .78f, 1};
constexpr Color kCyan{.41f, .89f, 1, 1};
constexpr Color kViolet{.59f, .44f, 1, 1};
constexpr Color kPanel{.055f, .085f, .155f, .80f};

// MuseNX2's mark: an M that is also the roof and the walls of a room, with a light inside. `progress` draws it.
void drawMark(Canvas& canvas, float x, float y, float size, float progress = 1, float alpha = 1);

// Lumi, the avatar of MuseNX2's own rooms. `size` is its height. It comes in several ways, which the user chooses.
constexpr int kStyles = 4;
void drawLumi(Canvas& canvas, float x, float y, float size, const avatar::Look& look, avatar::State state, double time,
              float alpha = 1, int style = 0);

// A small thing in the air: spark, heart, note, bubble, star, leaf or z.
void drawBit(Canvas& canvas, const std::string& shape, float x, float y, float size, float degrees, Color color);

// MuseNX2's own icons for its sections: rooms, library, avatars, Muse, diagnostics and settings.
void drawIcon(Canvas& canvas, int which, float x, float y, float r, Color color);

// The small sign of a state: a dot and its rings, which move as the state does.
void drawIndicator(Canvas& canvas, float x, float y, float radius, const avatar::Look& look, avatar::State state,
                   double time, float alpha = 1);
}  // namespace mnx::ui
