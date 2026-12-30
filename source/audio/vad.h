// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace mnx::audio {
// Whether somebody talks, for the screen and to know that the microphone hears. It does not decide when a turn ends:
// Muse's server does, as with Meta's client. It follows the noise of the room, and a voice stands out of it.
class Vad {
public:
    static constexpr float kLeast = 300, kOver = 3;  // RMS; and how many times over the noise
    static constexpr double kTail = .35;             // a voice has holes
    static constexpr double kBegin = .04;            // what is shorter is a knock

    bool add(const int16_t* samples, size_t count, int rate) {
        if (!count) return voice_;
        double sum = 0;
        size_t cut = 0;
        for (size_t i = 0; i < count; i++) {
            sum += double(samples[i]) * samples[i];
            cut += std::abs(int(samples[i])) >= 32700;
        }
        rms_ = float(std::sqrt(sum / double(count)));
        const double passed = double(count) / rate;
        // Down at once, up slowly: a voice hardly raises it.
        noise_ = noise_ < 0 || rms_ < noise_ ? rms_ : noise_ + (rms_ - noise_) * float(1 - std::exp(-passed / 6));
        // It takes more to begin than to go on, and one knock is not a voice: it has to last.
        const bool loud = rms_ > std::max(kLeast, noise_ * (voice_ ? kOver * .6f : kOver));
        lasts_ = loud ? lasts_ + passed : 0;
        const bool now = loud && (voice_ || lasts_ >= kBegin);
        tail_ = now ? kTail : std::max(0., tail_ - passed);
        clipped_ = std::max(0., clipped_ - passed);
        if (cut * 100 > count) clipped_ = 1;  // more than 1 % at the top
        return voice_ = tail_ > 0;
    }
    bool voice() const { return voice_; }
    bool clipping() const { return clipped_ > 0; }
    float noise() const { return std::max(0.f, noise_); }
    void reset() { *this = Vad(); }

private:
    float rms_ = 0, noise_ = -1;
    double tail_ = 0, lasts_ = 0, clipped_ = 0;
    bool voice_ = false;
};
}  // namespace mnx::audio
