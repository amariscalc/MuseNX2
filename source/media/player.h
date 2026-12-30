// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "audio/pcm_ring.h"
#include "core/clock.h"
#include "core/sync.h"
#include "media/clip.h"
#include "media/frame.h"

namespace mnx::media {
struct PlayerStats {
    uint64_t decoded = 0, presented = 0, dropped = 0, loops = 0, slips = 0;
    double decodeMs = 0;  // moving average for one picture
    double worstMs = 0;     // the slowest picture
    size_t queued = 0, bytes = 0;  // decoded pictures that wait, and the memory they and the one that shows take
    int opens = 0;        // files opened since it was made: a player that never restarts stays at 1
};

// Plays a clip in an endless loop. A thread decodes ahead into a bounded queue; update() is called by the thread that
// draws and chooses the picture for this moment. Size, place and full screen are the interface's: none of them reaches
// the player, and that is why a room goes on from the same instant when it grows to the whole screen.
class Player {
public:
    enum class State { Loading, Ready, Failed };
    static constexpr size_t kQueue = 5;
    using Filter = std::function<VideoFrame(const VideoFrame&)>;  // for each picture, in the decoder's thread

    Player(std::string path, const Clock& clock, Clip::DecoderFactory hardware = {}, size_t queue = kQueue, Filter filter = {});
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    void play();
    void pause();  // the picture stays, the decoder rests, and play() goes on from here
    bool playing() const { return playing_; }

    // True when current() has changed.
    bool update();
    const VideoFrame* current() const { return hasFrame_ ? &current_ : nullptr; }
    uint64_t serial() const { return serial_; }
    // It is in a texture: its memory goes back to the decoder now, and not with the next picture.
    void uploaded() {
        current_.owner.reset();
        for (int k = 0; k < 3; k++) current_.plane[k] = nullptr, current_.stride[k] = 0;
    }

    double timeline() const;  // seconds played, across loops
    double position() const;  // seconds in the clip of the picture that shows

    State state() const;
    std::string error() const;
    std::string fallbackReason() const;
    ClipInfo info() const;
    PlayerStats stats() const;

    // Only a room that is heard decodes its sound.
    void setAudible(bool on);
    std::function<void()> leaving;  // whoever reads its sound from another thread sets it, to let go before it is gone
    // From the audio thread: 48 kHz stereo that belongs to this moment plus `latency`. Returns the frames that had sound.
    size_t readAudio(int16_t* out, size_t frames, double latency);

private:
    static int threadEntry(void* self);
    void run();
    void setError(const std::string& why);

    const std::string path_;
    const Clock& clock_;
    const Clip::DecoderFactory hardware_;
    const Filter filter_;

    mutable Mutex mutex_;
    Condition changed_;
    SDL_Thread* thread_ = nullptr;
    FrameQueue queue_;            // from here to `audible_`, under mutex_
    State state_ = State::Loading;
    std::string error_, fallback_;
    ClipInfo info_;
    PlayerStats stats_;
    double base_ = 0, since_ = 0;  // timeline: base_ + (now - since_) while it plays
    bool started_ = false, playing_ = false, stop_ = false, hurry_ = false, audible_ = false;

    audio::PcmRing ring_;
    int64_t cursor_ = -1;  // audio thread only

    VideoFrame current_;   // drawing thread only
    bool hasFrame_ = false;
    uint64_t serial_ = 0;
};
}  // namespace mnx::media
