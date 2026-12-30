// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "media/frame.h"

namespace mnx::avatar {
// Where a character of one piece has its mouth, as its owner said, and what it looks like there: with that it is found again
// in each picture of its videos, in which the head moves.
struct Lips {
    static constexpr int kAcross = 24, kDown = 16;
    float x = 0, y = 0, w = 0;  // its middle and its width, of the picture's (0 to 1)
    std::vector<uint8_t> look;  // kAcross x kDown greys; empty for a picture that does not move
    bool set() const { return w > 0; }
    std::string text() const;
    static Lips parse(const std::string& text);  // not set when it is not right
};

// The greys of a picture of a video, small.
struct Greys {
    std::vector<uint8_t> is;
    int w = 0, h = 0;
    void take(const media::VideoFrame& frame);
    void look(Lips& lips) const;  // what there is in its place
    // Finds it near (x, y), or, when `x` is negative, anywhere. False when nothing is like it.
    bool find(const Lips& lips, float& x, float& y) const;
};
}  // namespace mnx::avatar
