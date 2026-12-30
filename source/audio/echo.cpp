// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/echo.h"

#include <algorithm>
#include <cmath>

extern "C" {
#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>
}

namespace mnx::audio {
struct Echo::Filter {
    SpeexEchoState* echo = speex_echo_state_init(kFrame, int(kRate * kTail));
    SpeexPreprocessState* rest = speex_preprocess_state_init(kFrame, kRate);
    Filter() {
        int rate = kRate, off = 0;
        speex_echo_ctl(echo, SPEEX_ECHO_SET_SAMPLING_RATE, &rate);
        speex_preprocess_ctl(rest, SPEEX_PREPROCESS_SET_ECHO_STATE, echo);
        speex_preprocess_ctl(rest, SPEEX_PREPROCESS_SET_DENOISE, &off);  // Muse gets the voice as it is
    }
    ~Filter() {
        speex_preprocess_state_destroy(rest);
        speex_echo_state_destroy(echo);
    }
};

Echo::Echo() : filter_(std::make_unique<Filter>()) {}
Echo::~Echo() = default;

void Echo::reset() {
    filter_ = std::make_unique<Filter>();
    reference_.clear();
    waiting_.clear();
    before_ = after_ = removed_ = 0;
    farRecent_ = leak_ = spike_ = over_ = learned_ = 0;
    floor_ = -1;
    chance_ = 0;
    const bool on = quiet_;
    quiet_ = false;
    setQuiet(on);
}

void Echo::setQuiet(bool on) {
    if (on == quiet_) return;
    quiet_ = on;
    int v = on, most = -14;  // more than this and the voice begins to sound like water
    speex_preprocess_ctl(filter_->rest, SPEEX_PREPROCESS_SET_DENOISE, &v);
    if (on) speex_preprocess_ctl(filter_->rest, SPEEX_PREPROCESS_SET_NOISE_SUPPRESS, &most);
}

// `far` and `left` are the RMS of a frame of the speakers and of what the filter has left of the microphone.
void Echo::listen(double far, double left) {
    constexpr double kStep = double(kFrame) / kRate;
    farRecent_ = std::max(far, farRecent_ * .90);  // the echo of a sound comes after it, and lasts
    if (farRecent_ < 200) {                        // nothing sounds: this is only the room
        floor_ = floor_ < 0 || left < floor_ ? left : floor_ + (left - floor_) * .004;
        over_ = std::max(0., over_ - kStep);
        spike_ = 0;
        return;
    }
    const double ratio = left / farRecent_, quiet = std::max(420., 3 * std::max(0., floor_));
    if (learned_ < kLearn) {
        learned_ += kStep;
        leak_ = std::max(ratio, leak_ * .985);  // the filter gets better during the first moments: the worst is forgotten
        return;
    }
    if (left > quiet && ratio > leak_ * 2.2 + .01) {
        over_ += kStep;
        spike_ = std::max(spike_, ratio);
        return;
    }
    over_ = std::max(0., over_ - 1.5 * kStep);
    if (over_ <= 0 && spike_ > 0) leak_ = std::max(leak_, spike_ * .6), spike_ = 0;  // it was nobody: a knock, or a worse echo
    leak_ = std::max(ratio, leak_ * .9985);
}

void Echo::played(const int16_t* in, size_t frames) {
    down_.clear();
    for (size_t i = 0; i < frames; i++) {  // two samples of 48 kHz make one: the reference needs no better filter
        const float mono = (float(in[i * 2]) + float(in[i * 2 + 1])) / 2;
        if (even_) down_.push_back(int16_t((half_ + mono) / 2));
        half_ = mono;
        even_ = !even_;
    }
    if (reference_.space() < down_.size()) return;  // nobody listens
    reference_.write(down_.data(), down_.size(), position_);
    position_ += int64_t(down_.size());
}

void Echo::clean(const int16_t* samples, size_t count, std::vector<int16_t>& out) {
    waiting_.insert(waiting_.end(), samples, samples + count);
    size_t at = 0;
    int16_t far[kFrame], clean[kFrame];
    // The two clocks are not the same: when the speaker's side gets ahead, what is too old goes. The filter then finds
    // the delay again by itself.
    const size_t most = size_t(kRate * .2);
    if (reference_.available() > most + waiting_.size()) {
        std::vector<int16_t> old(reference_.available() - waiting_.size() - kFrame);
        reference_.read(old.data(), old.size());
    }
    for (; at + kFrame <= waiting_.size(); at += kFrame) {
        const size_t n = reference_.read(far, kFrame);
        std::fill(far + n, far + kFrame, int16_t(0));
        speex_echo_cancellation(filter_->echo, &waiting_[at], far, clean);
        speex_preprocess_run(filter_->rest, clean);
        spx_int32_t percent = 0;
        speex_preprocess_ctl(filter_->rest, SPEEX_PREPROCESS_GET_PROB, &percent);
        chance_ = float(percent) / 100;
        double loud = 0, in = 0, left = 0;
        for (int i = 0; i < kFrame; i++) {
            loud += double(far[i]) * far[i];
            in += double(waiting_[at + size_t(i)]) * waiting_[at + size_t(i)];
            left += double(clean[i]) * clean[i];
        }
        listen(std::sqrt(loud / kFrame), std::sqrt(left / kFrame));
        if (loud / kFrame > 300 * 300) {
            before_ = before_ * .98 + in;
            after_ = after_ * .98 + left;
            removed_ = 10 * std::log10((before_ + 1) / (after_ + 1));
        }
        out.insert(out.end(), clean, clean + kFrame);
    }
    waiting_.erase(waiting_.begin(), waiting_.begin() + long(at));
}
}  // namespace mnx::audio
