// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <functional>

namespace mnx::net {
// When to try again. The numbers are those of Meta's Linux client (muse-gadget-sdk, linux/src/musegadget/service.py):
// 2 s that double up to 60 s, at least 15 s after a refused credential, and 1 s when a session that had been healthy
// for 30 s drops. As there, every wait grows by up to a quarter at random, so that devices do not come back in step.
class Backoff {
public:
    static constexpr double kBase = 2, kMost = 60, kAuthFloor = 15, kHealthySession = 30, kHealthyWait = 1;

    // `random` gives 0 to 1.
    explicit Backoff(std::function<double()> random) : random_(std::move(random)) {}

    double afterFailure() { return grown(step()); }
    double afterRefusal();                       // 401 or 403: never faster than the floor
    double afterSession(double secondsItLasted);  // a session that opened and then ended
    double afterLimit(double retryAfterSeconds);  // 429, or 503 with Retry-After
    double whileAsleep();                        // it was asked to wake: soon at first, as it takes some seconds
    void reset() { failures_ = 0, asleep_ = 0; }
    void woke() { asleep_ = 0; }
    int failures() const { return failures_; }

private:
    double step();
    double grown(double wait) { return wait + wait / 4 * random_(); }
    std::function<double()> random_;
    int failures_ = 0, asleep_ = 0;
};
}  // namespace mnx::net
