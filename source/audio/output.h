// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <string>
#include <vector>

#include "audio/echo.h"
#include "audio/voice.h"
#include "avatar/avatar.h"
#include "core/sync.h"

namespace mnx::media {
class Player;
}

namespace mnx::audio {
// The speaker: the sound of one room and the avatar's cues, mixed at 48 kHz stereo.
class Output {
public:
    ~Output() { close(); }
    bool open(std::string& error);
    void close();
    bool isOpen() const { return device_ != 0; }

    // The room that is heard. The player must be taken out (null) before it is destroyed.
    // `gain` may change with the same player: the sound goes on, louder or softer.
    void setRoom(media::Player* player, float gain = 1);
    void setVolume(float volume);  // 0 to 1
    void play(avatar::Cue cue);
    // A soft sound that never repeats, made here: "garden", "rain" or "night"; empty: none. It fades in and out.
    // Where they are, -1 left to 1 right: what sounds in the room, and who speaks in it.
    void setPlace(float ambience, float voice);
    void setAmbience(const std::string& name, float gain, bool night);
    void ring();  // the wind chime of a room

    Voice& voice() { return voice_; }
    const Voice& voice() const { return voice_; }
    void setVoiceVolume(float volume);  // 0 to 1, of Muse alone
    // What the speakers play also goes to `echo`; null: to nobody.
    void setEcho(Echo* echo);
    uint64_t limited() const;  // blocks that the limiter had to turn down
    double latency() const { return latency_; }  // seconds from the mix to the speaker, as SDL's buffers give it
    float level() const;                         // 0 to 1, of what sounds now
    uint64_t callbacks() const;

    // Mixes one block; the device calls it, and so do the tests.
    void mix(int16_t* out, size_t frames);
    static std::vector<int16_t> synthesize(avatar::Cue cue);  // mono, 48 kHz

private:
    SDL_AudioDeviceID device_ = 0;
    mutable Mutex mutex_;
    media::Player* room_ = nullptr;
    std::vector<int16_t> cue_;
    Voice voice_;
    Echo* echo_ = nullptr;
    std::vector<int16_t> speech_;
    std::vector<float> sum_;
    float place_[2] = {0, 0}, placed_[2] = {0, 0};  // of the ambience and the voice: where they go, and where they are
    float voiceVolume_ = 1, limit_ = 1;
    uint64_t limited_ = 0;
    size_t cueAt_ = 0;
    float ambient(size_t channel);
    std::string ambience_;
    float snap_ = 0;
    float ambientTarget_ = 0, ambientGain_ = 0, nightGain_ = 0, wind_[2] = {}, slow_ = 0;
    bool ambientNight_ = false, struck_ = false;
    double ambientAt_ = 0, bellAt_ = -10, bellNext_ = 4;
    float bellHz_ = 880;
    uint32_t seed_ = 1;
    float volume_ = .8f, roomGain_ = 0, roomTarget_ = 1, level_ = 0;
    double latency_ = 0;
    uint64_t callbacks_ = 0;
};
}  // namespace mnx::audio
