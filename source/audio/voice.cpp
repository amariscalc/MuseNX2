// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/voice.h"

#include <algorithm>

namespace mnx::audio {
Voice::Voice() { up_.open(kRate, 1, 48000, 1); }

bool Voice::take(PcmRing& microphone, std::vector<int16_t>& block) {
    if (microphone.available() < size_t(kBlock)) return false;
    block.resize(size_t(kBlock));
    return microphone.read(block.data(), size_t(kBlock)) == size_t(kBlock);
}

bool Voice::push(const int16_t* samples, size_t frames) {
    Lock lock(mutex_);
    if (ring_.space() < frames * 2 + 256) return false;
    ended_ = false;
    scratch_.clear();
    if (!up_.convert(samples, int(frames), scratch_)) return false;
    if (!ring_.available()) position_ = 0;
    ring_.write(scratch_.data(), scratch_.size(), position_);
    position_ += int64_t(scratch_.size());
    return true;
}

void Voice::finish() {
    Lock lock(mutex_);
    ended_ = true;
}

void Voice::clear() {
    Lock lock(mutex_);
    ring_.clear();
    position_ = 0;
    sounding_ = ended_ = false;
}

size_t Voice::mix(int16_t* out, size_t frames) {
    Lock lock(mutex_);
    const size_t ready = ring_.available();
    if (!sounding_) {
        if (!ready || (!ended_ && ready < size_t(48000 * kWait))) return 0;
        sounding_ = true;
    }
    block_.resize(frames);
    const size_t n = ring_.read(block_.data(), frames);
    if (n < frames) {
        sounding_ = false;  // wait again, rather than one click for each block that comes late
        if (!ended_) gaps_++;
    }
    for (size_t i = 0; i < n; i++)
        for (size_t c = 0; c < 2; c++) out[i * 2 + c] = int16_t(std::clamp(int(out[i * 2 + c]) + block_[i], -32768, 32767));
    return n;
}

bool Voice::speaking() const {
    Lock lock(mutex_);
    return sounding_;
}
uint64_t Voice::gaps() const {
    Lock lock(mutex_);
    return gaps_;
}
}  // namespace mnx::audio
