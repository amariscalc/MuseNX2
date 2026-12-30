// MuseNX2 — SPDX-License-Identifier: MIT
#include "network/reconnect.h"

#include <algorithm>

namespace mnx::net {
double Backoff::step() {
    double wait = kBase;
    for (int i = 0; i < failures_ && wait < kMost; i++) wait *= 2;
    failures_ = std::min(failures_ + 1, 16);
    return std::min(wait, kMost);
}

double Backoff::afterRefusal() { return grown(std::max(step(), kAuthFloor)); }

double Backoff::afterSession(double seconds) {
    if (seconds < kHealthySession) return afterFailure();
    reset();
    return grown(kHealthyWait);
}

double Backoff::whileAsleep() {
    // 3, 3, 4, 5... up to 10 s in the first three minutes. After them it is a failure as any other.
    if (asleep_ >= 24) return afterFailure();
    return grown(std::min(10., 3. + .5 * std::max(0, asleep_++ - 1)));
}

double Backoff::afterLimit(double retryAfter) {
    step();
    return grown(std::clamp(retryAfter, 30., 3600.));
}
}  // namespace mnx::net
