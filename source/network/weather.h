// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <atomic>
#include <string>

#include "core/sync.h"
#include "network/tls.h"
#include "rooms/sky.h"

namespace mnx::net {
// The weather of a town, from Open-Meteo (https://open-meteo.com/en/docs), which needs no key and no account. It is off
// until its owner writes a town. What goes out is that name, once, and then its position to a tenth of a degree (some
// ten kilometres): nothing of the console, of Muse or of who uses it.
class Weather {
public:
    explicit Weather(const Trust& trust) : trust_(trust) {}
    ~Weather() { stop(); }

    struct Place {
        std::string name;
        float latitude = 0, longitude = 0;
    };
    void find(const std::string& town, const std::string& language);  // in a thread; found() tells
    bool found(Place& out, bool& ok);                                  // true once, when the search ends
    // From the main loop. It asks every half an hour, and sooner after a failure.
    void update(bool wanted, const Place& place, double now);
    bool has() const;  // there is one that is less than three hours old
    rooms::Sky sky() const;
    std::string state() const;  // for the diagnostics
    bool busy() const { return running_; }
    void stop();

    // With no network, for the tests.
    static bool parsePlace(const std::string& json, Place& out);
    static bool parseSky(const std::string& json, rooms::Sky& out);
    static std::string encoded(const std::string& s);

private:
    static constexpr double kEvery = 1800, kAgain = 300, kOld = 3 * 3600;
    bool begin();
    void run();
    const Trust& trust_;
    SDL_Thread* thread_ = nullptr;
    std::atomic<bool> running_{false}, cancel_{false};
    std::string url_;
    bool searching_ = false;
    mutable Mutex mutex_;
    bool searched_ = false, searchOk_ = false;  // from here, under the mutex
    Place place_;
    rooms::Sky sky_;
    std::string state_ = "off";
    double at_ = -1e9;  // of the last one that came, by monotonic()
    double next_ = 0;   // the main loop's
};
}  // namespace mnx::net
