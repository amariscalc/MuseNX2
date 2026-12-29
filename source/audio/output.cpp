// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/output.h"

#include <algorithm>
#include <cmath>

#include "media/player.h"

namespace mnx::audio {
namespace {
constexpr int kRate = media::kAudioRate;
constexpr int kBlock = 1024;
constexpr float kRamp = 1.f / (kRate * .25f);
constexpr float kPi = 3.14159265f;
}  // namespace

bool Output::open(std::string& error) {
    if (device_) return true;
    SDL_AudioSpec want{}, have{};
    want.freq = kRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = kBlock;
    want.userdata = this;
    want.callback = [](void* self, Uint8* out, int bytes) {
        static_cast<Output*>(self)->mix(reinterpret_cast<int16_t*>(out), size_t(bytes) / 4);
    };
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);  // SDL converts if the device wants something else
    if (!device_) {
        error = SDL_GetError();
        return false;
    }
    latency_ = 2.0 * have.samples / have.freq;
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void Output::close() {
    if (device_) SDL_CloseAudioDevice(device_);
    device_ = 0;
}

void Output::setRoom(media::Player* player, float gain) {
    Lock lock(mutex_);
    roomTarget_ = std::clamp(gain, 0.f, 1.f);
    if (room_ == player) return;
    if (room_) room_->setAudible(false);
    room_ = player;
    roomGain_ = 0;
    if (room_) room_->setAudible(true);
}

void Output::setVolume(float volume) {
    Lock lock(mutex_);
    volume_ = std::clamp(volume, 0.f, 1.f);
}

float Output::level() const {
    Lock lock(mutex_);
    return level_;
}

uint64_t Output::callbacks() const {
    Lock lock(mutex_);
    return callbacks_;
}

void Output::play(avatar::Cue cue) {
    auto sound = synthesize(cue);
    Lock lock(mutex_);
    cue_ = std::move(sound);
    cueAt_ = 0;
}

std::vector<int16_t> Output::synthesize(avatar::Cue cue) {
    struct Note {
        float hz, at, length;
    };
    std::vector<Note> notes;
    switch (cue) {
        case avatar::Cue::None: break;
        case avatar::Cue::Listen: notes = {{659.3f, 0, .16f}, {987.8f, .07f, .26f}}; break;
        case avatar::Cue::Think: notes = {{523.3f, 0, .30f}, {587.3f, .12f, .34f}}; break;
        case avatar::Cue::Speak: notes = {{784.f, 0, .20f}, {1174.7f, .06f, .24f}}; break;
        case avatar::Cue::Connect: notes = {{392.f, 0, .22f}, {523.3f, .10f, .22f}, {659.3f, .20f, .32f}}; break;
        case avatar::Cue::Lost: notes = {{523.3f, 0, .24f}, {349.2f, .12f, .36f}}; break;
        case avatar::Cue::Error: notes = {{311.1f, 0, .22f}, {293.7f, .16f, .38f}}; break;
    }
    float end = 0;
    for (const Note& n : notes) end = std::max(end, n.at + n.length);
    std::vector<float> sum(size_t(end * kRate));
    for (const Note& n : notes) {
        size_t from = size_t(n.at * kRate), count = std::min(size_t(n.length * kRate), sum.size() - from);
        for (size_t i = 0; i < count; i++) {
            float t = float(i) / kRate, v = t / n.length;
            float shape = std::min(t / .008f, 1.f) * (1 - v) * (1 - v);
            sum[from + i] += shape * (std::sin(2 * kPi * n.hz * t) + .22f * std::sin(4 * kPi * n.hz * t)) * .16f;
        }
    }
    std::vector<int16_t> out(sum.size());
    for (size_t i = 0; i < sum.size(); i++) out[i] = int16_t(std::clamp(sum[i], -1.f, 1.f) * 32767);
    return out;
}

void Output::mix(int16_t* out, size_t frames) {
    Lock lock(mutex_);
    callbacks_++;
    if (room_)
        room_->readAudio(out, frames, latency_);
    else
        std::fill(out, out + frames * 2, int16_t(0));
    double energy = 0;
    // The room steps back while Muse speaks.
    const float target = voice_.speaking() ? roomTarget_ * .25f : roomTarget_;
    for (size_t i = 0; i < frames; i++) {
        roomGain_ += std::clamp(target - roomGain_, -kRamp, kRamp);  // no clicks
        float cue = cueAt_ < cue_.size() ? float(cue_[cueAt_++]) : 0;
        for (int c = 0; c < 2; c++) {
            float v = (float(out[i * 2 + size_t(c)]) * roomGain_ + cue);
            out[i * 2 + size_t(c)] = int16_t(std::clamp(v, -32768.f, 32767.f));
        }
    }
    voice_.mix(out, frames);
    for (size_t i = 0; i < frames * 2; i++) {
        const float v = float(out[i]) * volume_;
        out[i] = int16_t(v);
        energy += double(v) * v;
    }
    level_ = std::min(1.f, float(std::sqrt(energy / double(std::max<size_t>(1, frames * 2))) / 32768 * 4));
}
}  // namespace mnx::audio
