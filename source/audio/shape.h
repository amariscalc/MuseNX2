// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace mnx::audio {
// The shape of a mouth from the sound that comes out of it, with no words and no models: three bands of the voice. The
// first opens with the jaw, the second goes up as the lips stretch, and the third is the hiss of an s.
struct Mouth {
    enum class Shape { Closed, Small, Aa, Ee, Oo, Ss };
    float level = 0, low = 0, mid = 0, high = 0;  // 0 to 1
    Shape shape() const {
        if (level < .07f) return Shape::Closed;
        const float all = low + mid + high + 1e-6f;
        if (high / all > .52f) return Shape::Ss;
        if (level < .20f) return Shape::Small;
        if (mid / all > .28f) return Shape::Ee;
        if (low / all > .75f) return Shape::Oo;
        return Shape::Aa;
    }
    static const char* name(Shape s) {
        static const char* const names[] = {"closed", "small", "aa", "ee", "oo", "ss"};
        return names[size_t(s)];
    }
};

class MouthReader {
public:
    explicit MouthReader(float rate = 48000) {
        band(0, rate, 430, .8f);
        band(1, rate, 2300, 1.6f);
        band(2, rate, 5600, .9f);
    }
    void clear() { *this = MouthReader(); }
    // Some milliseconds of sound; from the thread that plays it.
    Mouth read(const int16_t* s, size_t n) {
        float sum[4] = {};
        for (size_t i = 0; i < n; i++) {
            const float x = float(s[i]) / 32768;
            sum[3] += x * x;
            for (int k = 0; k < 3; k++) {
                float y = x;
                for (Band* b = &bands_[k * 2]; b != &bands_[k * 2] + 2; b++) {  // twice, or they would hear each other
                    const float in = y;
                    y = b->g * (in - b->x2) - b->a1 * b->y1 - b->a2 * b->y2;
                    b->x2 = b->x1, b->x1 = in, b->y2 = b->y1, b->y1 = y;
                }
                sum[k] += y * y;
            }
        }
        auto rms = [&](int k, float gain) { return n ? std::min(1.f, std::sqrt(sum[k] / float(n)) * gain) : 0; };
        // Speech falls some 6 dB each octave: the upper bands count for more, so that the three can be compared.
        return {rms(3, 5), rms(0, 6), rms(1, 12), rms(2, 22)};
    }

private:
    struct Band {
        float g = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    } bands_[6];
    void band(int k, float rate, float hz, float q) {
        const float w = 6.2831853f * hz / rate, al = std::sin(w) / (2 * q), a0 = 1 + al;
        for (Band* b = &bands_[k * 2]; b != &bands_[k * 2] + 2; b++) b->g = al / a0, b->a1 = -2 * std::cos(w) / a0, b->a2 = (1 - al) / a0;
    }
};
}  // namespace mnx::audio
