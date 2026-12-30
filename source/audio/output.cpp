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
    if (room_) room_->setAudible(false), room_->leaving = nullptr;
    room_ = player;
    roomGain_ = 0;
    // The sound's thread reads it with this mutex: once this returns, it no longer does.
    if (room_) room_->setAudible(true), room_->leaving = [this] { setRoom(nullptr); };
}

void Output::setVolume(float volume) {
    Lock lock(mutex_);
    volume_ = std::clamp(volume, 0.f, 1.f);
}

void Output::setVoiceVolume(float volume) {
    Lock lock(mutex_);
    voiceVolume_ = std::clamp(volume, 0.f, 1.f);
}

void Output::setEcho(Echo* echo) {
    Lock lock(mutex_);
    echo_ = echo;
}

uint64_t Output::limited() const {
    Lock lock(mutex_);
    return limited_;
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

void Output::setPlace(float ambience, float voice) {
    Lock lock(mutex_);
    place_[0] = std::clamp(ambience, -1.f, 1.f), place_[1] = std::clamp(voice, -1.f, 1.f);
}

void Output::setAmbience(const std::string& name, float gain, bool night) {
    Lock lock(mutex_);
    ambientTarget_ = name.empty() ? 0 : std::clamp(gain, 0.f, 1.f);
    if (!name.empty()) ambience_ = name;
    ambientNight_ = night;
}

void Output::ring() {
    Lock lock(mutex_);
    struck_ = true;
}

// Wind is noise that a slow wave opens and closes; the chime, three partials that die; and a cricket, a high note in bursts.
float Output::ambient(size_t channel) {
    if (!channel) {
        ambientAt_ += 1. / kRate;
        nightGain_ += ((ambientNight_ ? 1.f : 0.f) - nightGain_) * (1.f / kRate);
        if (struck_ || (ambience_ == "garden" && ambientAt_ > bellNext_)) {
            static const float notes[] = {1046.5f, 1174.7f, 1318.5f, 1568.f, 1760.f};
            seed_ = seed_ * 1664525u + 1013904223u;
            bellHz_ = notes[(seed_ >> 16) % 5];
            bellAt_ = ambientAt_;
            bellNext_ = ambientAt_ + 5 + (seed_ >> 18) % 9;
            struck_ = false;
        }
        slow_ = .55f + .45f * float(std::sin(ambientAt_ * .43) * std::sin(ambientAt_ * .19 + 1));
    }
    seed_ = seed_ * 1664525u + 1013904223u;
    const float noise = float(int32_t(seed_)) / 2147483648.f, t = float(ambientAt_ - bellAt_);
    const bool rain = ambience_ == "rain", night = ambience_ == "night" || ambience_ == "garden";
    if (ambience_ == "space" || ambience_ == "city") {
        // The hum of a ship, or a city far below: low notes that beat against each other under a breath of noise.
        const double a = ambientAt_ * 2 * double(kPi), low = ambience_ == "space" ? 55 : 41;
        wind_[channel] += (noise - wind_[channel]) * (.006f + .006f * slow_);
        float v = .030f * float(std::sin(a * low) + .6 * std::sin(a * (low * 1.5 + .3 * double(channel)))) * (.7f + .3f * slow_) + wind_[channel] * (ambience_ == "city" ? .42f : .22f);
        if (t < 3.5f) v += std::sin(2 * kPi * bellHz_ * .5f * t) * std::exp(-t * 2.2f) * std::min(1.f, t * 60) * .03f;
        return v * 32767;
    }
    if (ambience_ == "fire") {  // a low roar, and wood that snaps now and then
        wind_[channel] += (noise - wind_[channel]) * (.012f + .012f * slow_);
        if ((seed_ >> 8) % 11000 == 0) snap_ = .25f + float(seed_ >> 24) / 512;
        snap_ *= .9965f;
        float v = wind_[channel] * .26f + noise * snap_ * snap_ * .16f;
        if (t < 3.5f) v += std::sin(2 * kPi * bellHz_ * t) * std::exp(-t * 1.9f) * std::min(1.f, t * 300) * .03f;
        return v * 32767;
    }
    wind_[channel] += (noise - wind_[channel]) * (rain ? .35f : .018f + .02f * slow_);
    float v = wind_[channel] * (rain ? .05f : .20f * slow_);
    if (t < 3.5f) v += (std::sin(2 * kPi * bellHz_ * t) + .4f * std::sin(2 * kPi * bellHz_ * 2.76f * t) * std::exp(-t * 3)) * std::exp(-t * 1.7f) * std::min(1.f, t * 300) * .035f;
    if (nightGain_ > .01f && night) {
        const float c = float(std::fmod(ambientAt_ + double(channel) * .37, 1.9));
        if (c < .5f) v += nightGain_ * .012f * std::sin(2 * kPi * (4300 + 90 * float(channel)) * c) * std::max(0.f, std::sin(2 * kPi * 22 * c)) * std::sin(kPi * c / .5f);
    }
    return v * 32767;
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
    speech_.assign(frames * 2, 0);
    const bool speech = voice_.mix(speech_.data(), frames) > 0;
    // The sum may be more than fits. A limiter turns the whole down for a moment, and nothing is cut flat.
    float top = 0;
    sum_.resize(frames * 2);
    for (size_t i = 0; i < frames; i++) {
        roomGain_ += std::clamp(target - roomGain_, -kRamp, kRamp);  // no clicks
        ambientGain_ += std::clamp((voice_.speaking() ? .3f : 1) * ambientTarget_ - ambientGain_, -kRamp * .5f, kRamp * .5f);
        const float cue = cueAt_ < cue_.size() ? float(cue_[cueAt_++]) : 0;
        for (int k = 0; k < 2; k++) placed_[k] += std::clamp(place_[k] - placed_[k], -kRamp, kRamp);
        for (size_t c = i * 2; c < i * 2 + 2; c++) {
            // The far ear hears it lower, and never not at all.
            const float side = c & 1 ? -1.f : 1.f, there = 1 - .65f * std::max(0.f, placed_[0] * side), says = 1 - .55f * std::max(0.f, placed_[1] * side);
            sum_[c] = float(out[c]) * roomGain_ + cue + (ambientGain_ > .001f ? ambient(c & 1) * ambientGain_ * there : 0) + (speech ? float(speech_[c]) * voiceVolume_ * says : 0);
            top = std::max(top, std::fabs(sum_[c]));
        }
    }
    const float from = limit_, goal = top > 32000 ? 32000 / top : 1;
    limit_ = goal < from ? goal : std::min(goal, from + float(frames) / (kRate * .3f));  // down at once, up slowly
    limited_ += goal < 1;
    for (size_t i = 0; i < frames; i++) {
        const float gain = limit_ < from ? limit_ : from + (limit_ - from) * float(i) / float(frames);
        for (size_t c = i * 2; c < i * 2 + 2; c++) {
            const float v = std::clamp(sum_[c] * gain, -32768.f, 32767.f) * volume_;
            out[c] = int16_t(v);
            energy += double(v) * v;
        }
    }
    if (echo_) echo_->played(out, frames);
    level_ = std::min(1.f, float(std::sqrt(energy / double(std::max<size_t>(1, frames * 2))) / 32768 * 4));
}
}  // namespace mnx::audio
