// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mnx::audio {
// The voice of the demonstration: hummed syllables made here, one for each vowel of a text, at 24 kHz. It says no words
// and imitates nobody; it is only so that a mouth can be seen to follow a sound.
inline std::vector<int16_t> babble(const std::string& text, float pitch = 210) {
    constexpr float kRate = 24000, kTau = 6.2831853f;
    struct Vowel {
        char letter;
        float f1, f2;
    };
    static const Vowel vowels[] = {{'a', 750, 1250}, {'e', 450, 1900}, {'i', 290, 2300}, {'o', 480, 850}, {'u', 310, 750}};
    std::vector<int16_t> out;
    float phase = 0;
    int k = 0;
    for (char c : text) {
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        const Vowel* v = nullptr;
        for (const Vowel& w : vowels)
            if (w.letter == c) v = &w;
        const float seconds = v ? .13f : c == ',' || c == '.' ? .22f : c == ' ' ? .03f : 0;
        const size_t n = size_t(seconds * kRate);
        const float hz = pitch * (1 + .12f * std::sin(float(k++) * 1.7f));
        for (size_t i = 0; i < n; i++) {
            float s = 0;
            if (v) {
                phase += hz / kRate;
                if (phase > 1) phase -= 1;
                for (int h = 1; h <= 12; h++) {
                    const float f = hz * float(h), a = (f - v->f1) / 110, b = (f - v->f2) / 160;
                    s += (1 / (1 + a * a) + .4f / (1 + b * b) + .02f) * std::sin(kTau * phase * float(h));
                }
                const float x = float(i) / float(n);
                s *= std::sin(3.14159265f * x) * .28f;
            }
            out.push_back(int16_t(std::fmax(-1.f, std::fmin(1.f, s)) * 32000));
        }
    }
    return out;
}
}  // namespace mnx::audio
