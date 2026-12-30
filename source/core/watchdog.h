// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <atomic>
#include <string>

#include "core/log.h"
#include "core/sync.h"

namespace mnx {
// Tells when the main loop stops: the log then says for how long and in the middle of what, also if the console has to be
// turned off. It changes nothing: a stop that ends goes on as if nothing had been.
class Watchdog {
public:
    explicit Watchdog(double seconds = 6) : limit_(Uint64(seconds * 1000)) {
        beat();
        thread_ = SDL_CreateThread([](void* me) { return static_cast<Watchdog*>(me)->run(), 0; }, "watchdog", this);
    }
    ~Watchdog() {
        {
            Lock lock(mutex_);
            stop_ = true;
            changed_.wake();
        }
        if (thread_) SDL_WaitThread(thread_, nullptr);
    }
    void beat() { last_ = SDL_GetTicks64(); }
    void rest(bool on) { rests_ = on; }  // with HOME, or while the console's keyboard is there, nobody expects it
    void doing(const std::string& what) {
        Lock lock(mutex_);
        what_ = what;
    }
    int stops() const { return stops_; }

private:
    void run() {
        bool told = false;
        Lock lock(mutex_);
        while (!stop_) {
            changed_.wait(mutex_, 500);
            const Uint64 now = SDL_GetTicks64(), last = last_;
            const Uint64 quiet = now > last ? now - last : 0;
            if (rests_ || quiet < limit_) {
                if (told) logf("watchdog: it goes on");
                told = false;
            } else if (!told) {
                told = true;
                stops_++;
                logf("watchdog: the main loop has been still for %.0f s, in: %s", double(quiet) / 1000, what_.empty() ? "?" : what_.c_str());
            }
        }
    }
    const Uint64 limit_;
    std::atomic<Uint64> last_{0};
    std::atomic<bool> rests_{false};
    std::atomic<int> stops_{0};
    Mutex mutex_;
    Condition changed_;
    std::string what_;
    bool stop_ = false;
    SDL_Thread* thread_ = nullptr;
};
}  // namespace mnx
