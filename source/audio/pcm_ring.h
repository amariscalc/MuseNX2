// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/sync.h"

namespace mnx::audio {
// Interleaved 16-bit samples between two threads. Each sample has a position on a timeline (in frames), so that the
// reader can ask for "what sounds at T" and a loop, a late decoder or a stalled output never shift sound and picture.
class PcmRing {
public:
    PcmRing(size_t frames, int channels) : channels_(channels), data_(frames * size_t(channels)) {}

    size_t capacity() const { return data_.size() / size_t(channels_); }
    size_t available() const;
    size_t space() const;
    void clear();

    // Appends samples whose first frame is at `position`. A gap up to what fits becomes silence, an overlap is cut.
    // Returns how many of `frames` were taken.
    size_t write(const int16_t* samples, size_t frames, int64_t position);

    // Fills `out` with what sounds from `position`: older samples are dropped, and silence fills what is missing.
    // Returns the frames that came from the ring.
    size_t readAt(int64_t position, int16_t* out, size_t frames);

    // Takes the oldest samples in order, whatever their position (a microphone's reader).
    size_t read(int16_t* out, size_t frames);

private:
    void put(const int16_t* samples, size_t frames);  // null: silence
    void take(int16_t* out, size_t frames);           // null: dropped
    const int channels_;
    mutable Mutex mutex_;
    std::vector<int16_t> data_;
    size_t head_ = 0, count_ = 0;  // in frames
    int64_t first_ = 0;            // the timeline position of the oldest frame
};
}  // namespace mnx::audio
