// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/voice.h"

#include <SDL2/SDL_timer.h>

#include <algorithm>
#include <cmath>

namespace mnx::audio {
namespace {
constexpr double kOut = 48000, kCalm = 10, kLate = .5;
constexpr float kLoud = 300.f / 32768;  // what Meta's client takes as audible
}  // namespace

Voice::Voice() { up_.open(kRate, 1, int(kOut), 1); }

bool Voice::take(PcmRing& microphone, std::vector<int16_t>& block) {
    if (microphone.available() < size_t(kBlock)) return false;
    block.resize(size_t(kBlock));
    return microphone.read(block.data(), size_t(kBlock)) == size_t(kBlock);
}

bool Voice::push(const int16_t* samples, size_t frames) {
    Lock lock(mutex_);
    if (ring_.space() < frames * 2 + 256) return false;
    // It ran dry in the middle of a reply and the rest came soon after: the network was late, and the wait was short.
    if (dry_ && idle_ < kLate) {
        gaps_++;
        wait_ = std::min(kMostWait, wait_ + .04);
        smooth_ = 0;
    }
    if (dry_) idle_ = 0;
    dry_ = ended_ = false;
    scratch_.clear();
    if (!up_.convert(samples, int(frames), scratch_)) return false;
    ring_.write(scratch_.data(), scratch_.size(), position_);
    position_ += int64_t(scratch_.size());
    double sum = 0;
    for (size_t i = 0; i < frames; i++) sum += double(samples[i]) * samples[i];
    if (frames && std::sqrt(sum / double(frames)) / 32768 >= double(kLoud)) loudUntil_ = position_;
    return true;
}

void Voice::setTone(int semitones) {
    Lock lock(mutex_);
    ratio_ = std::pow(2.f, float(std::clamp(semitones, -12, 12)) / 12);
    past_.assign(ratio_ == 1 ? 0 : 4096, 0.f);
    pastAt_ = 0, turn_ = 0;
}

void Voice::finish() {
    Lock lock(mutex_);
    ended_ = true;
}

void Voice::clear() {
    Lock lock(mutex_);
    ring_.clear();
    up_.open(kRate, 1, int(kOut), 1);  // nothing of the reply that was cut stays in the filter
    position_ = heard_ = loudUntil_ = 0;
    idle_ = 0;
    level_ = 0;
    mouth_ = {};
    reader_.clear();
    for (Said& s : said_) s = {};
    sounding_ = ended_ = dry_ = false;
}

size_t Voice::mix(int16_t* out, size_t frames) {
    Lock lock(mutex_);
    out_ += int64_t(frames);
    mixedAt_ = SDL_GetPerformanceCounter();
    const size_t ready = ring_.available();
    if (!sounding_) {
        level_ = 0;
        mouth_ = {};
        if (!ready) {
            if (dry_) idle_ += double(frames) / kOut;
            return 0;
        }
        // A short word whose end nobody announces sounds too, a little later.
        if (!ended_ && ready < size_t(kOut * wait_) && (idle_ += double(frames) / kOut) < wait_ * 2) return 0;
        idle_ = 0;
        dry_ = false;
        sounding_ = true;
    }
    block_.resize(frames);
    const size_t n = ring_.read(block_.data(), frames);
    heard_ += int64_t(n);
    if (n < frames) {
        sounding_ = false;  // wait again, rather than one click for each block that comes late
        dry_ = !ended_;
        idle_ = double(frames - n) / kOut;
    } else if ((smooth_ += double(n) / kOut) > kCalm) {
        smooth_ = 0;
        wait_ = std::max(kLeast, wait_ - .01);
    }
    // Another tone: two heads read what has just passed, faster or slower than it came, and each one jumps back to the
    // beginning while only the other is heard.
    if (!past_.empty() && n) {
        constexpr float kSpan = 1680;  // 35 ms
        const size_t mask = past_.size() - 1;
        for (size_t i = 0; i < n; i++) {
            past_[pastAt_ & mask] = float(block_[i]);
            float all = 0;
            for (int k = 0; k < 2; k++) {
                const float p = turn_ + float(k) * .5f, part = p - std::floor(p), back = part * kSpan + 1, f = back - std::floor(back), s = std::sin(part * 3.14159265f);
                const size_t b = pastAt_ - size_t(back);
                all += (past_[b & mask] * (1 - f) + past_[(b - 1) & mask] * f) * s * s;
            }
            block_[i] = int16_t(std::clamp(all, -32768.f, 32767.f));
            turn_ += (1 - ratio_) / kSpan;
            turn_ -= std::floor(turn_);
            pastAt_++;
        }
    }
    double sum = 0;
    for (size_t i = 0; i < n; i++) {
        sum += double(block_[i]) * block_[i];
        for (size_t c = 0; c < 2; c++) out[i * 2 + c] = int16_t(std::clamp(int(out[i * 2 + c]) + block_[i], -32768, 32767));
    }
    for (size_t at = 0; at < n; at += 480) {
        const size_t part = std::min<size_t>(480, n - at);
        mouth_ = reader_.read(&block_[at], part);
        said_[saidAt_++ % kSaid] = {out_ - int64_t(frames) + int64_t(at + part), mouth_};
    }
    if (!n) mouth_ = {};
    level_ = n ? float(std::sqrt(sum / double(n)) / 32768) : 0;
    return n;
}

bool Voice::speaking() const { Lock lock(mutex_); return sounding_; }
bool Voice::audible() const { Lock lock(mutex_); return heard_ < loudUntil_; }
double Voice::waiting() const { Lock lock(mutex_); return double(ring_.available()) / kOut; }
double Voice::wait() const { Lock lock(mutex_); return wait_; }
Mouth Voice::mouthHeard(double latency) const {
    Lock lock(mutex_);
    const double since = double(SDL_GetPerformanceCounter() - mixedAt_) / double(SDL_GetPerformanceFrequency());
    const int64_t now = out_ - int64_t((latency - std::min(since, .1)) * kOut);
    const Said* best = nullptr;
    for (const Said& s : said_)
        if (s.at && s.at <= now + 480 && s.at > now - 960 && (!best || s.at > best->at)) best = &s;
    return best ? best->mouth : Mouth{};
}
Mouth Voice::mouth() const { Lock lock(mutex_); return mouth_; }
float Voice::level() const { Lock lock(mutex_); return level_; }
uint64_t Voice::gaps() const { Lock lock(mutex_); return gaps_; }
}  // namespace mnx::audio
