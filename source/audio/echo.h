// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "audio/pcm_ring.h"

namespace mnx::audio {
// Takes out of the microphone what the speakers play (SpeexDSP), so that the user can talk over Muse. The speaker's side
// comes from the audio thread and the microphone's from another. Everything is 24 kHz, mono. On the way it lowers the
// noise of the room, tells how much what is left is like a voice, and whether somebody speaks over what sounds.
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
    void setQuiet(bool on);                      // takes away the steady noise: fans, hum
    bool quiet() const { return quiet_; }
    float voiceChance() const { return chance_; }  // 0 to 1, of the last frame

    // Somebody has been speaking over the speakers for some 0.2 s. What is left of the echo is not a voice: how much it
    // usually leaves is learned as it sounds, and until there is enough of it nobody is heard.
    bool over() const { return over_ >= kOver; }
    void heardOver() { over_ = 0; }                // it has been attended
    double learned() const { return learned_; }    // seconds of sound from which it has learned
    static constexpr double kOver = .20, kLearn = .8;

private:
    struct Filter;
    std::unique_ptr<Filter> filter_;
    PcmRing reference_{size_t(kRate), 1};
    int64_t position_ = 0;
    float half_ = 0;        // the audio thread's
    bool even_ = false;
    std::vector<int16_t> down_, waiting_;
    double before_ = 0, after_ = 0, removed_ = 0;
    void listen(double far, double left);
    double farRecent_ = 0, leak_ = 0, spike_ = 0, floor_ = -1, over_ = 0, learned_ = 0;
    float chance_ = 0;
    bool quiet_ = false;
};
}  // namespace mnx::audio
