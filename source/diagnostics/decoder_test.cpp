// MuseNX2 — SPDX-License-Identifier: MIT
#include "diagnostics/decoder_test.h"

#include "platform/platform.h"

namespace mnx::diag {
void DecoderTest::join() {
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
}

DecoderTest::Result DecoderTest::result() const {
    Lock lock(mutex_);
    return result_;
}

bool DecoderTest::start(const std::string& path, media::Clip::DecoderFactory hardware) {
    if (result().state == State::Running) return false;
    join();
    path_ = path;
    hardware_ = std::move(hardware);
    result_ = {};
    result_.state = State::Running;
    thread_ = SDL_CreateThread([](void* self) {
        platform::enterWorker();
        static_cast<DecoderTest*>(self)->run();
        return 0;
    }, "decoder test", this);
    if (!thread_) result_.state = State::Failed;
    return thread_ != nullptr;
}

void DecoderTest::run() {
    Result r;
    media::Clip clip;
    r.state = State::Failed;
    if (clip.open(path_, hardware_, r.error)) {
        media::VideoFrame frame;
        media::AudioChunk sound;
        const double start = clock_.now();
        while (r.frames < kFrames && clip.fallbackReason().empty()) {
            auto item = clip.next(frame, sound);
            if (item == media::Clip::Item::Video) r.frames++;
            else if (item == media::Clip::Item::Error) break;
            else if (item == media::Clip::Item::End && !clip.rewind()) break;
        }
        r.decoder = clip.info().decoder;
        if (r.frames) r.milliseconds = (clock_.now() - start) * 1000 / r.frames;
        if (!clip.fallbackReason().empty()) r.error = clip.fallbackReason();
        else if (r.frames < kFrames) r.error = clip.error();
        else r.state = State::Passed;
    }
    Lock lock(mutex_);
    result_ = r;
}
}  // namespace mnx::diag
