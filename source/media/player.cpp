// MuseNX2 — SPDX-License-Identifier: MIT
#include "media/player.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "platform/platform.h"

namespace mnx::media {
namespace {
constexpr double kSlip = 0.5;          // later than this, the clock waits for the decoder instead of dropping it all
constexpr int64_t kAudioDrift = kAudioRate / 25;  // 40 ms
}  // namespace

Player::Player(std::string path, const Clock& clock, Clip::DecoderFactory hardware, size_t queue, Filter filter)
    : path_(std::move(path)), clock_(clock), hardware_(std::move(hardware)), filter_(std::move(filter)), queue_(std::max<size_t>(queue, 2)),
      ring_(kAudioRate * 2, kAudioChannels) {
    thread_ = SDL_CreateThread(threadEntry, "room", this);
    if (!thread_) setError("no thread for the room");
}

Player::~Player() {
    if (auto tell = std::move(leaving)) tell();
    {
        Lock lock(mutex_);
        stop_ = true;
        // The pictures go first, so that the decoder has them all when its own thread closes it.
        queue_.clear();
        current_ = {};
        hasFrame_ = false;
        changed_.wake();
    }
    if (thread_) SDL_WaitThread(thread_, nullptr);
}

void Player::setError(const std::string& why) {
    logf("%s: %s", path_.c_str(), why.c_str());
    Lock lock(mutex_);
    state_ = State::Failed;
    error_ = why;
}

int Player::threadEntry(void* self) {
    platform::enterWorker();
    static_cast<Player*>(self)->run();
    return 0;
}

void Player::run() {
    Clip clip;
    std::string error;
    {
        Lock lock(mutex_);
        stats_.opens++;
    }
    if (!clip.open(path_, hardware_, error)) return setError(error);
    {
        Lock lock(mutex_);
        info_ = clip.info();
        fallback_ = clip.fallbackReason();
        state_ = State::Ready;
    }
    double loopStart = 0, end = 0;  // where this turn starts on the timeline, and where its pictures end so far
    bool any = false;
    AudioChunk sound;
    for (;;) {
        bool audible, hurry;
        {
            Lock lock(mutex_);
            while (!stop_ && queue_.full()) changed_.wait(mutex_, 200);
            if (stop_) return;
            audible = audible_;
            hurry = hurry_;
        }
        clip.setAudioWanted(audible);
        clip.setHurry(hurry);
        VideoFrame frame;
        const double began = clock_.now();
        switch (clip.next(frame, sound)) {
            case Clip::Item::Video: {
                any = true;
                if (filter_) frame = filter_(frame);
                frame.timeline = loopStart + frame.pts;
                end = std::max(end, frame.pts + frame.duration);
                const double ms = (clock_.now() - began) * 1000;
                Lock lock(mutex_);
                stats_.decoded++;
                stats_.worstMs = std::max(stats_.worstMs, ms);
                stats_.decodeMs += (ms - stats_.decodeMs) * (stats_.decoded == 1 ? 1 : 0.05);
                info_.decoder = clip.info().decoder;
                fallback_ = clip.fallbackReason();
                queue_.push(std::move(frame));
                break;
            }
            case Clip::Item::Audio: {
                // The sound ends with the picture, or it would run over the start of the next turn.
                double most = clip.info().duration > 0 ? clip.info().duration : end;
                int64_t at = int64_t(llround(sound.pts * kAudioRate)), n = int64_t(sound.samples.size() / kAudioChannels);
                n = std::min(n, int64_t(llround(most * kAudioRate)) - at);
                int64_t skip = std::max<int64_t>(0, -at);
                if (n > skip)
                    ring_.write(sound.samples.data() + skip * kAudioChannels, size_t(n - skip),
                                llround(loopStart * kAudioRate) + at + skip);
                break;
            }
            case Clip::Item::End:
                if (!any) return setError("the video has no pictures");
                loopStart += end;
                end = 0;
                any = false;
                if (!clip.rewind()) return setError(clip.error());
                {
                    Lock lock(mutex_);
                    stats_.loops++;
                }
                break;
            case Clip::Item::Error:
                return setError(clip.error());
        }
    }
}

void Player::play() {
    Lock lock(mutex_);
    if (playing_) return;
    playing_ = true;
    since_ = clock_.now();
}

void Player::pause() {
    Lock lock(mutex_);
    if (!playing_) return;
    if (started_) base_ += clock_.now() - since_;
    playing_ = false;
}

double Player::timeline() const {
    Lock lock(mutex_);
    return started_ && playing_ ? base_ + (clock_.now() - since_) : base_;
}

double Player::position() const { return hasFrame_ ? current_.pts : 0; }

bool Player::update() {
    Lock lock(mutex_);
    if (queue_.empty()) return false;
    if (!hasFrame_) {  // the first picture shows at once, and time starts with it
        current_ = queue_.pop();
        started_ = true;
        base_ = current_.timeline;
        since_ = clock_.now();
    } else {
        if (!playing_) return false;
        double now = base_ + (clock_.now() - since_);
        if (queue_.front().timeline > now) return false;
        if (now - queue_.front().timeline > kSlip) {
            base_ = now = queue_.front().timeline;
            since_ = clock_.now();
            stats_.slips++;
        }
        hurry_ = queue_.size() < 2;  // about to run out
        current_ = queue_.pop();
        while (!queue_.empty() && queue_.front().timeline <= now) {
            current_ = queue_.pop();
            stats_.dropped++;
        }
    }
    hasFrame_ = true;
    serial_++;
    stats_.presented++;
    changed_.wake();
    return true;
}

Player::State Player::state() const {
    Lock lock(mutex_);
    return state_;
}
std::string Player::error() const {
    Lock lock(mutex_);
    return error_;
}
std::string Player::fallbackReason() const {
    Lock lock(mutex_);
    return fallback_;
}
ClipInfo Player::info() const {
    Lock lock(mutex_);
    return info_;
}
PlayerStats Player::stats() const {
    Lock lock(mutex_);
    PlayerStats s = stats_;
    s.queued = queue_.size();
    s.bytes = queue_.bytes() + (hasFrame_ ? current_.bytes() : 0);
    return s;
}

void Player::setAudible(bool on) {
    Lock lock(mutex_);
    if (audible_ == on) return;
    audible_ = on;
    ring_.clear();
}

size_t Player::readAudio(int16_t* out, size_t frames, double latency) {
    double at;
    {
        Lock lock(mutex_);
        if (!playing_ || !started_ || !audible_) {
            std::fill(out, out + frames * kAudioChannels, int16_t(0));
            cursor_ = -1;
            return 0;
        }
        at = base_ + (clock_.now() - since_) + latency;
    }
    // The callback's timing shakes by some milliseconds: follow the samples, and go back to the clock only when they
    // have come apart.
    int64_t wanted = llround(at * kAudioRate);
    if (cursor_ < 0 || std::llabs(wanted - cursor_) > kAudioDrift) cursor_ = wanted;
    size_t n = ring_.readAt(cursor_, out, frames);
    cursor_ += int64_t(frames);
    return n;
}
}  // namespace mnx::media
