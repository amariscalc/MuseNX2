// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <atomic>
#include <chrono>

#include "core/guard.h"
#include "core/log.h"
#include "platform/platform.h"

namespace mnx {
// The way out. Each step is written before it is taken, so that the next start knows which one did not end; and if all of
// them together take too long, the program ends as a process, which gives the console back everything that it held. To go
// back to hbmenu with something still stuck would leave it, and whatever is opened later, waiting for ever.
class Closing {
public:
    Closing(Guard& guard, double seconds) : guard_(guard), limit_(seconds) {}
    ~Closing() { done(); }
    void begin() {
        if (thread_) return;
        began_ = Time::now();
        thread_ = SDL_CreateThread([](void* me) { return static_cast<Closing*>(me)->run(), 0; }, "closing", this);
    }
    void step(const char* what) {
        what_ = what;
        logf("closing: %s", what);
        guard_.step(std::string("closing: ") + what);
    }
    void done() {
        done_ = true;
        if (thread_) SDL_WaitThread(thread_, nullptr);
        thread_ = nullptr;
    }

private:
    using Time = std::chrono::steady_clock;  // SDL's own begins again when SDL is closed
    void run() {
        while (!done_ && std::chrono::duration<double>(Time::now() - began_).count() < limit_) SDL_Delay(20);
        if (done_) return;
        logf("closing: it has been %.0f s in \"%s\", and the program ends by force", limit_, what_.load());
        platform::abandon();
    }
    Guard& guard_;
    const double limit_;
    Time::time_point began_;
    std::atomic<const char*> what_{"?"};
    std::atomic<bool> done_{false};
    SDL_Thread* thread_ = nullptr;
};
}  // namespace mnx
