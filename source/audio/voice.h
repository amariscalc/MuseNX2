// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <vector>

#include "audio/pcm_ring.h"
#include "audio/resampler.h"

namespace mnx::audio {
// Both ways of a conversation, at the rate that Muse's realtime voice uses (24 kHz, mono, 16 bits). Up: the microphone
// in blocks of 20 ms. Down: a reply that comes in bursts, smoothed by a short wait and mixed by Output at 48 kHz. The
// call itself (/voice/realtime) is 0.3.0's: until then nobody feeds this but the tests.
class Voice {
public:
    static constexpr int kRate = 24000, kBlock = kRate / 50;  // 20 ms
    static constexpr double kWait = .12;                      // kept before a reply starts to sound

    Voice();
    // Up. False while there is less than a block.
    static bool take(PcmRing& microphone, std::vector<int16_t>& block);
    // Down, from any thread. Returns false when it has more than it can keep.
    bool push(const int16_t* samples, size_t frames);
    void finish();  // no more is coming: what is left sounds even if it is less than the wait
    void clear();
    // Adds 48 kHz stereo to `out`; from the audio thread. Returns the frames that had voice.
    size_t mix(int16_t* out, size_t frames);
    bool speaking() const;
    uint64_t gaps() const;

private:
    mutable Mutex mutex_;
    PcmRing ring_{size_t(48000 * 4), 1};
    Resampler up_;
    std::vector<int16_t> scratch_, block_;
    int64_t position_ = 0;
    uint64_t gaps_ = 0;
    bool sounding_ = false, ended_ = false;
};
}  // namespace mnx::audio
