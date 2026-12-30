// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mnx::audio {
// How loud the microphone goes to Muse. Fixed, or by itself: it brings a voice to about -20 dBFS, up to four times louder,
// slowly up and at once down, and never raises the noise of the room when nobody speaks. What would clip is bent instead.
class Gain {
public:
    static constexpr float kGoal = 3200, kMost = 4, kLeast = .5f;
    void setFixed(float times) { fixed_ = times; }  // 0: automatic
    float now() const { return gain_; }
    void run(std::vector<int16_t>& x, bool voice, int rate) {
        if (x.empty()) return;
        double sum = 0;
        for (int16_t s : x) sum += double(s) * s;
        const float rms = float(std::sqrt(sum / double(x.size()))), passed = float(x.size()) / float(rate);
        const float before = gain_;
        if (fixed_ > 0) gain_ = fixed_;
        else if (voice && rms > 60) {
            const float goal = std::clamp(kGoal / rms, kLeast, kMost);
            gain_ += (goal - gain_) * (1 - std::exp(-passed / (goal < gain_ ? .08f : 1.2f)));
        }
        const float n = float(x.size());
        for (size_t i = 0; i < x.size(); i++) {
            const float v = float(x[i]) * (before + (gain_ - before) * float(i) / n), a = std::fabs(v);
            // Straight up to 24000, and from there it comes near the top without getting to it.
            const float b = a < 24000 ? a : 24000 + 8700 * (1 - std::exp(-(a - 24000) / 8700));
            x[i] = int16_t(v < 0 ? -b : b);
        }
    }
    void reset() { gain_ = fixed_ > 0 ? fixed_ : 1; }

private:
    float gain_ = 1, fixed_ = 0;
};
}  // namespace mnx::audio
