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

double Backoff::afterLimit(double retryAfter) {
    step();
    return grown(std::clamp(retryAfter, 30., 3600.));
}
}  // namespace mnx::net
