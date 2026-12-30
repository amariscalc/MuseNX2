// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <vector>

#include "audio/pcm_ring.h"
#include "audio/resampler.h"
#include "audio/shape.h"

namespace mnx::audio {
// What Muse says: 24 kHz, mono, that comes in bursts, smoothed by a short wait and mixed by Output at 48 kHz. The wait
// adapts: a reply that breaks makes it longer, and a while without breaks makes it shorter again.
class Voice {
public:
    static constexpr int kRate = 24000, kBlock = kRate / 50;  // 20 ms
    static constexpr double kWait = .12, kLeast = .08, kMostWait = .40, kRoom = 20;

    Voice();
    // One block of a microphone's ring. False while there is less.
    static bool take(PcmRing& microphone, std::vector<int16_t>& block);
    // From any thread. False when it has more than it can keep.
    bool push(const int16_t* samples, size_t frames);
    void setTone(int semitones);  // higher or lower, at the same pace; 0: as it comes
    void finish();  // no more is coming: what is left sounds even if it is less than the wait
    void clear();
    // Adds 48 kHz stereo to `out`; from the audio thread. Returns the frames that had voice.
    size_t mix(int16_t* out, size_t frames);

    bool speaking() const;   // it sounds now
    bool audible() const;    // something that can be heard sounds, or waits to: the microphone would hear it
    double waiting() const;  // seconds that have not sounded yet
    double wait() const;     // seconds that it keeps now before it starts
    float level() const;     // RMS of what sounds now, 0 to 1
    Mouth mouth() const;     // and the mouth that says it
    // The mouth of what is heard in the room now: what was mixed `latency` seconds ago, and not what has just been mixed.
    Mouth mouthHeard(double latency) const;
    uint64_t gaps() const;

private:
    mutable Mutex mutex_;
    PcmRing ring_{size_t(48000 * kRoom), 1};
    Resampler up_;
    std::vector<int16_t> scratch_, block_;
    int64_t position_ = 0, heard_ = 0, loudUntil_ = 0;  // in samples of 48 kHz since clear(): written, sounded, last loud one
    double wait_ = kWait, smooth_ = 0, idle_ = 0;
    float level_ = 0;
    std::vector<float> past_;  // the last ones, to change the tone
    size_t pastAt_ = 0;
    float ratio_ = 1, turn_ = 0;
    MouthReader reader_;
    Mouth mouth_;
    struct Said {
        int64_t at = 0;  // in samples that have gone out since clear(), at its end
        Mouth mouth;
    };
    static constexpr size_t kSaid = 64;  // 10 ms each
    Said said_[kSaid];
    size_t saidAt_ = 0;
    int64_t out_ = 0;       // samples that have gone to the speaker, with voice or without it
    uint64_t mixedAt_ = 0;  // when the last ones went
    uint64_t gaps_ = 0;
    bool sounding_ = false, ended_ = false, dry_ = false;  // dry: it stopped in the middle of a reply
};
}  // namespace mnx::audio
