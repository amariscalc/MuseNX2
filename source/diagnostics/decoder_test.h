// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>

#include "core/clock.h"
#include "core/sync.h"
#include "media/clip.h"

namespace mnx::diag {
// Decodes a real room as fast as it can, in its own thread, with one decoder and no other in its place: it answers
// whether that decoder works on this machine and how fast.
class DecoderTest {
public:
    enum class State { Idle, Running, Passed, Failed };
    struct Result {
        State state = State::Idle;
        int frames = 0;
        double milliseconds = 0;  // for one picture
        std::string error, decoder;
    };
    static constexpr int kFrames = 90;

    explicit DecoderTest(const Clock& clock) : clock_(clock) {}
    ~DecoderTest() { join(); }
    bool start(const std::string& path, media::Clip::DecoderFactory hardware);  // empty: the software one
    Result result() const;

private:
    void join();
    void run();
    const Clock& clock_;
    mutable Mutex mutex_;
    Result result_;
    std::string path_;
    media::Clip::DecoderFactory hardware_;
    SDL_Thread* thread_ = nullptr;
};
}  // namespace mnx::diag
