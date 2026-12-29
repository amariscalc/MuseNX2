// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/pcm_ring.h"

#include <algorithm>
#include <cstring>

namespace mnx::audio {
size_t PcmRing::available() const {
    Lock lock(mutex_);
    return count_;
}

size_t PcmRing::space() const {
    Lock lock(mutex_);
    return capacity() - count_;
}

void PcmRing::clear() {
    Lock lock(mutex_);
    head_ = count_ = 0;
    first_ = 0;
}

void PcmRing::put(const int16_t* samples, size_t frames) {
    const size_t ch = size_t(channels_);
    while (frames) {
        size_t at = (head_ + count_) % capacity(), n = std::min(frames, capacity() - at);
        if (samples) {
            std::memcpy(&data_[at * ch], samples, n * ch * sizeof(int16_t));
            samples += n * ch;
        } else {
            std::memset(&data_[at * ch], 0, n * ch * sizeof(int16_t));
        }
        count_ += n;
        frames -= n;
    }
}

void PcmRing::take(int16_t* out, size_t frames) {
    const size_t ch = size_t(channels_);
    while (frames) {
        size_t n = std::min(frames, capacity() - head_);
        if (out) {
            std::memcpy(out, &data_[head_ * ch], n * ch * sizeof(int16_t));
            out += n * ch;
        }
        head_ = (head_ + n) % capacity();
        count_ -= n;
        first_ += int64_t(n);
        frames -= n;
    }
}

size_t PcmRing::write(const int16_t* samples, size_t frames, int64_t position) {
    Lock lock(mutex_);
    if (!count_) first_ = position;
    int64_t gap = position - (first_ + int64_t(count_));
    size_t skip = 0;
    if (gap > 0) {
        size_t room = capacity() - count_;
        if (uint64_t(gap) > room) return 0;
        put(nullptr, size_t(gap));
    } else if (gap < 0) {
        skip = size_t(std::min<int64_t>(-gap, int64_t(frames)));
    }
    size_t n = std::min(frames - skip, capacity() - count_);
    put(samples + skip * size_t(channels_), n);
    return skip + n;
}

size_t PcmRing::readAt(int64_t position, int16_t* out, size_t frames) {
    Lock lock(mutex_);
    std::memset(out, 0, frames * size_t(channels_) * sizeof(int16_t));
    if (count_ && position > first_) take(nullptr, std::min(count_, size_t(position - first_)));
    if (!count_ || first_ >= position + int64_t(frames)) return 0;
    size_t lead = first_ > position ? size_t(first_ - position) : 0, n = std::min(count_, frames - lead);
    take(out + lead * size_t(channels_), n);
    return n;
}

size_t PcmRing::read(int16_t* out, size_t frames) {
    Lock lock(mutex_);
    size_t n = std::min(frames, count_);
    take(out, n);
    return n;
}
}  // namespace mnx::audio
