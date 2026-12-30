// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "audio/pcm_ring.h"

namespace mnx::audio {
// Takes out of the microphone what the speakers play (SpeexDSP), so that the user can talk over Muse. The speaker's side
// comes from the audio thread and the microphone's from another. Everything is 24 kHz, mono.
class Echo {
public:
    static constexpr int kRate = 24000, kFrame = 480;  // 20 ms
    static constexpr double kTail = .30;               // the longest echo, with the delay of the output's buffers

    Echo();
    ~Echo();
    void played(const int16_t* stereo48, size_t frames);  // what goes to the speakers, whole
    // Cleans whole frames; what does not fill one waits for the next call. Appends to `out`.
    void clean(const int16_t* samples, size_t count, std::vector<int16_t>& out);
    void reset();
    double removed() const { return removed_; }  // dB, of the last second or so in which something sounded

private:
    struct Filter;
    std::unique_ptr<Filter> filter_;
    PcmRing reference_{size_t(kRate), 1};
    int64_t position_ = 0;
    float half_ = 0;        // the audio thread's
    bool even_ = false;
    std::vector<int16_t> down_, waiting_;
    double before_ = 0, after_ = 0, removed_ = 0;
};
}  // namespace mnx::audio
