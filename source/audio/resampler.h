// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <vector>

struct SwrContext;

namespace mnx::audio {
// Streaming conversion of interleaved 16-bit PCM (rate and channels), over libswresample.
class Resampler {
public:
    Resampler() = default;
    ~Resampler();
    Resampler(const Resampler&) = delete;
    Resampler& operator=(const Resampler&) = delete;

    bool open(int inRate, int inChannels, int outRate, int outChannels);
    bool ready() const { return swr_ != nullptr; }
    // Appends to `out`. False on an error.
    bool convert(const int16_t* in, int frames, std::vector<int16_t>& out);
    bool flush(std::vector<int16_t>& out) { return convert(nullptr, 0, out); }

private:
    SwrContext* swr_ = nullptr;
    int outChannels_ = 0;
};
}  // namespace mnx::audio
