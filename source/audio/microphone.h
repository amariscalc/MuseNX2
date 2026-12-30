// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "audio/pcm_ring.h"
#include "audio/resampler.h"
#include "core/clock.h"

namespace mnx::audio {
// A source of microphone blocks: audin on the console, SDL on a computer, a made-up one in the tests.
class CaptureDevice {
public:
    virtual ~CaptureDevice() = default;
    enum class Open { Ok, NoDevice, Failed };
    virtual Open open(std::string& error) = 0;
    virtual void close() = 0;
    virtual int rate() const = 0;
    virtual int channels() const = 0;
    virtual std::string name() const = 0;
    virtual std::vector<std::string> names() { return {}; }  // the ones that there are, without opening any
    virtual void choose(const std::string& name) { (void)name; }  // for the next open(); empty: whatever the console gives
    // Appends what has been recorded since the last call, without waiting. False when the device has failed.
    virtual bool read(std::vector<int16_t>& out) = 0;
};
std::unique_ptr<CaptureDevice> makeCaptureDevice();

// Measures the microphone, and keeps its sound at Muse's rate (24 kHz, mono) for whoever sends it. The sound stays in
// memory for half a second at most and goes nowhere in this version.
class Microphone {
public:
    static constexpr int kRate = 24000;
    enum class State { Closed, Recording, NoDevice, Failed };

    Microphone(std::unique_ptr<CaptureDevice> device, const Clock& clock);
    ~Microphone() { stop(); }

    State start();
    std::vector<std::string> names() const { return device_ ? device_->names() : std::vector<std::string>(); }
    void choose(const std::string& name) { if (device_) device_->choose(name); }
    void stop();
    void update();  // from the main loop

    State state() const { return state_; }
    const std::string& error() const { return error_; }
    std::string deviceName() const { return device_ ? device_->name() : ""; }
    float level() const { return level_; }  // RMS, 0 to 1, with a slow fall
    float peak() const { return peak_; }
    double firstBlockSeconds() const { return firstBlock_; }  // from start() to the first sound; <0: none yet
    double blockSeconds() const { return block_; }            // how much sound comes at once: the least delay it adds
    uint64_t frames() const { return frames_; }
    PcmRing& pcm() { return ring_; }

private:
    std::unique_ptr<CaptureDevice> device_;
    const Clock& clock_;
    Resampler resampler_;
    PcmRing ring_{size_t(kRate / 2), 1};
    std::vector<int16_t> raw_, converted_;
    State state_ = State::Closed;
    std::string error_;
    float level_ = 0, peak_ = 0;
    double started_ = 0, firstBlock_ = -1, block_ = 0, lastUpdate_ = 0;
    uint64_t frames_ = 0;
    int64_t position_ = 0;
};
}  // namespace mnx::audio
