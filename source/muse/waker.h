// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <string>

#include "core/sync.h"
#include "muse/api.h"

namespace mnx::muse {
// The computer where a Muse lives is suspended after a while with nobody, and then the edge answers 502, 503 or 504. The
// Muse app wakes it before it connects; a device that is alone has to ask for it (POST /vm/wake). When, is what Meta's own
// clients do (linux/src/musegadget/service.py, esp32/main/app.c): every 30 s at most; ten minutes after a refusal or when
// there is no wake for it; and what the API says, or twice as long each time, after a limit.
// The session and the voice share one, so that they do not ask twice.
class Waker {
public:
    enum class Answer { Asked, Held, Limited, Refused, Missing, Silent };
    static constexpr double kEvery = 30, kRefused = 600, kMost = 3600;

    explicit Waker(std::function<double()> random = nullptr) : random_(std::move(random)) {}
    // The edge could not reach `vm`. It blocks, in the thread of whoever connects.
    Answer unreachable(const net::Trust& trust, Vault& vault, const Vm& vm, const std::atomic<bool>* cancel);
    void reached();  // it answered: it is up
    void forget();   // another pairing: its limits were not this one's

    struct View {
        bool asleep = false, canWake = true;  // canWake: the API takes the request; without it, only the Muse app does
        double since = 0, next = 0;           // seconds asleep, and until it may be asked again
        int asks = 0, http = 0, woken = 0;    // of this sleep; the last answer; the times that it came back after asking
        double took = 0;                      // seconds from asking to its answer, the last time
    };
    View view() const;
    static const char* name(Answer a);

private:
    struct Hold {
        double until = -1e9, limited = 0;
    };
    double grown(double seconds) const { return seconds + seconds / 4 * (random_ ? random_() : 0); }
    mutable Mutex mutex_;
    std::function<double()> random_;
    std::map<std::string, Hold> holds_;
    double floor_ = -1e9, asleepAt_ = -1, askedAt_ = -1, took_ = 0;
    int asks_ = 0, http_ = 0, woken_ = 0;
    bool busy_ = false, canWake_ = true;
};
}  // namespace mnx::muse
