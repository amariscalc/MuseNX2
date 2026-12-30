// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <functional>
#include <string>

#include "core/clock.h"
#include "diagnostics/decoder_test.h"
#include "diagnostics/report.h"
#include "network/tls.h"

namespace mnx::diag {
// The slow checks, one after another in a thread: names, TLS with Muse's servers (no credential is sent), that a wrong
// name is refused, Bluetooth and both decoders. One run tells all that this machine can tell.
class Checkup {
public:
    Checkup(const Clock& clock, const net::Trust& trust) : clock_(clock), trust_(trust), decoder_(clock) {}
    ~Checkup() { stop(); }
    bool start(const std::string& video);
    // Before each delicate step, with its name, and "" when it is over. From the thread.
    std::function<void(const std::string&)> mark;
    std::string partial;  // a file where each result goes as soon as it is known: it is there if the console stops
    // Tries whether the console's own radio can make a server; empty: it is not asked. From the thread.
    std::function<bool(std::string& detail)> radio;
    std::string scratch;  // a file of some megabytes that is written, read and deleted; empty: the card is not measured
    void stop();
    bool running() const { return running_; }
    float progress() const { return float(done_) / kSteps; }
    // Moves what has been found to the report. From the thread that starts it.
    void collect(Report& report);
    static constexpr int kSteps = 8;

private:
    void run();
    void card();
    void add(const std::string& id, Status status, const std::string& detail);
    const Clock& clock_;
    const net::Trust& trust_;
    DecoderTest decoder_;
    std::string video_;
    SDL_Thread* thread_ = nullptr;
    Mutex mutex_;
    Report found_;
    std::atomic<bool> running_{false}, stop_{false};
    std::atomic<int> done_{0};
};
}  // namespace mnx::diag
