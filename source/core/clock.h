// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <SDL2/SDL.h>

namespace mnx {
// Time in seconds that only goes forward. Tests use ManualClock.
class Clock {
public:
    virtual ~Clock() = default;
    virtual double now() const = 0;
};

class SystemClock final : public Clock {
public:
    double now() const override {
        return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
    }
};

class ManualClock final : public Clock {
public:
    double now() const override { return time_; }
    void advance(double seconds) { time_ = time_ + seconds; }

private:
    std::atomic<double> time_{0};
};
}  // namespace mnx
