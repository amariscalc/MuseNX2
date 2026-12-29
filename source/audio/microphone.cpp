// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/microphone.h"

#include <algorithm>
#include <cmath>

namespace mnx::audio {
Microphone::Microphone(std::unique_ptr<CaptureDevice> device, const Clock& clock)
    : device_(std::move(device)), clock_(clock) {}

Microphone::State Microphone::start() {
    if (state_ == State::Recording) return state_;
    error_.clear();
    if (!device_) return state_ = State::NoDevice;
    switch (device_->open(error_)) {
        case CaptureDevice::Open::Ok: break;
        case CaptureDevice::Open::NoDevice: return state_ = State::NoDevice;
        case CaptureDevice::Open::Failed: return state_ = State::Failed;
    }
    if (!resampler_.open(device_->rate(), device_->channels(), kRate, 1)) {
        error_ = "resampler";
        device_->close();
        return state_ = State::Failed;
    }
    ring_.clear();
    level_ = peak_ = 0;
    frames_ = 0;
    position_ = 0;
    firstBlock_ = -1;
    block_ = 0;
    started_ = lastUpdate_ = clock_.now();
    return state_ = State::Recording;
}

void Microphone::stop() {
    if (state_ == State::Recording) device_->close();
    state_ = State::Closed;
    level_ = peak_ = 0;
}

void Microphone::update() {
    if (state_ != State::Recording) return;
    raw_.clear();
    const double now = clock_.now(), passed = now - lastUpdate_;
    lastUpdate_ = now;
    if (!device_->read(raw_)) {
        error_ = "read";
        device_->close();
        state_ = State::Failed;
        level_ = peak_ = 0;
        return;
    }
    level_ *= float(std::exp(-passed * 6));
    peak_ *= float(std::exp(-passed * 2));
    if (raw_.empty()) return;
    const size_t frames = raw_.size() / size_t(device_->channels());
    if (firstBlock_ < 0) firstBlock_ = now - started_;
    block_ = double(frames) / device_->rate();
    frames_ += frames;
    double sum = 0;
    int top = 0;
    for (int16_t s : raw_) {
        sum += double(s) * s;
        top = std::max(top, std::abs(int(s)));
    }
    level_ = std::max(level_, float(std::sqrt(sum / double(raw_.size())) / 32768));
    peak_ = std::max(peak_, float(top) / 32768);

    converted_.clear();
    if (!resampler_.convert(raw_.data(), int(frames), converted_)) return;
    const size_t n = converted_.size();
    if (n > ring_.space()) {  // nobody reads: the oldest goes
        std::vector<int16_t> old(std::min(n - ring_.space(), ring_.available()));
        ring_.read(old.data(), old.size());
    }
    ring_.write(converted_.data(), n, position_);
    position_ += int64_t(n);
}
}  // namespace mnx::audio
