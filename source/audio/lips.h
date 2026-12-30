// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>

#include "audio/shape.h"

namespace mnx::audio {
// From the sound's shape at each instant to a mouth that can be looked at: a soft voice opens it as much as a loud one,
// the lips do not tremble, and between two vowels they close when the sound does (an m, a b, a p).
class Lips {
public:
    Mouth follow(const Mouth& m, float dt) {
        if (m.level <= 0 && level_ < .01f) return *this = Lips(), Mouth{};
        const float loudest = std::max({m.level, loud_ * std::exp(-dt / 2.5f), .10f});
        loud_ = loudest;
        const float gain = std::min(4.5f, .85f / loudest);
        average_ += (m.level - average_) * (1 - std::exp(-dt / .12f));
        // A hole of some 50 ms inside a word: the lips meet, sooner than the usual fall would let them.
        const bool meets = average_ > .10f && m.level < average_ * .34f;
        auto to = [&](float& v, float goal, float up, float down) { v += (goal - v) * (1 - std::exp(-dt * (goal > v ? up : meets ? 60 : down))); };
        to(level_, std::min(1.f, m.level * gain), 42, 20), to(low_, std::min(1.f, m.low * gain), 36, 20), to(mid_, std::min(1.f, m.mid * gain), 36, 20), to(high_, std::min(1.f, m.high * gain), 48, 30);
        return {level_, low_, mid_, high_};
    }

private:
    float loud_ = .10f, average_ = 0, level_ = 0, low_ = 0, mid_ = 0, high_ = 0;
};
}  // namespace mnx::audio
