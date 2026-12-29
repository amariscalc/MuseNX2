// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>

#include "core/clock.h"
#include "core/events.h"
#include "muse/transport.h"
#include "network/reconnect.h"

namespace mnx::muse {
enum class SessionState {
    Unavailable,  // this build has no transport to Muse
    Unpaired,     // no credentials
    Offline,      // no network
    Connecting,
    Open,
    Waiting,      // until the next try
};

// Keeps the link to Muse open for as long as there are credentials and a network.
class Session {
public:
    Session(std::unique_ptr<Transport> transport, const Clock& clock, EventBus& bus, std::function<double()> random);
    ~Session();

    void setPaired(bool paired);
    void setNetwork(bool up);
    void suspend();     // the console sleeps or the application leaves the screen
    void resume();
    void retryNow();
    void update();

    SessionState state() const { return state_; }
    double secondsToRetry() const;
    int tries() const { return tries_; }
    Transport* transport() const { return transport_.get(); }
    static const char* name(SessionState state);

private:
    void enter(SessionState state);
    void connect();
    void close();
    void wait(double seconds);
    bool allowed() const { return paired_ && network_ && !suspended_; }

    std::unique_ptr<Transport> transport_;
    const Clock& clock_;
    EventBus& bus_;
    net::Backoff backoff_;
    SessionState state_;
    double openedAt_ = 0, retryAt_ = 0;
    int tries_ = 0;
    bool paired_ = false, network_ = false, suspended_ = false;
};
}  // namespace mnx::muse
