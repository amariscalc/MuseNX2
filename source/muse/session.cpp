// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/session.h"

#include <algorithm>

#include "core/log.h"

namespace mnx::muse {
Session::Session(std::unique_ptr<Transport> transport, const Clock& clock, EventBus& bus, std::function<double()> random)
    : transport_(std::move(transport)), clock_(clock), bus_(bus), backoff_(std::move(random)),
      state_(transport_ ? SessionState::Unpaired : SessionState::Unavailable) {}

Session::~Session() { close(); }

const char* Session::name(SessionState state) {
    static const char* const names[] = {"unavailable", "unpaired", "offline", "connecting", "open", "waiting"};
    return names[size_t(state)];
}

void Session::enter(SessionState state) {
    if (state == state_) return;
    logf("session: %s -> %s", name(state_), name(state));
    state_ = state;
    bus_.post({EventType::SessionChanged, int(state), ""});
}

void Session::close() {
    if (transport_ && (state_ == SessionState::Connecting || state_ == SessionState::Open)) transport_->stop();
}

void Session::setPaired(bool paired) {
    if (paired_ == paired) return;
    paired_ = paired;
    backoff_.reset();
    retryNow();
}

void Session::setNetwork(bool up) {
    if (network_ == up) return;
    network_ = up;
    if (up) backoff_.reset();
    retryNow();
}

void Session::suspend() {
    suspended_ = true;
    retryNow();
}

void Session::resume() {
    suspended_ = false;
    retryNow();
}

// Also what applies a change of the conditions.
void Session::retryNow() {
    if (!transport_) return;
    if (!allowed()) {
        close();
        enter(paired_ ? SessionState::Offline : SessionState::Unpaired);
    } else if (state_ != SessionState::Connecting && state_ != SessionState::Open) {
        connect();
    }
}

void Session::connect() {
    std::string error;
    tries_++;
    if (!transport_->start(error)) {
        logf("session: %s does not start: %s", transport_->name(), error.c_str());
        return wait(backoff_.afterFailure());
    }
    enter(SessionState::Connecting);
}

void Session::wait(double seconds) {
    retryAt_ = clock_.now() + seconds;
    enter(SessionState::Waiting);
}

double Session::secondsToRetry() const {
    return state_ == SessionState::Waiting ? std::max(0., retryAt_ - clock_.now()) : 0;
}

void Session::update() {
    if (!transport_) return;
    if (state_ == SessionState::Waiting && clock_.now() >= retryAt_) return connect();
    if (state_ != SessionState::Connecting && state_ != SessionState::Open) return;
    switch (transport_->poll()) {
        case Transport::Status::Connecting:
            return;
        case Transport::Status::Open:
            if (state_ == SessionState::Connecting) {
                openedAt_ = clock_.now();
                backoff_.woke();
                enter(SessionState::Open);
            }
            return;
        case Transport::Status::Down:
            break;
    }
    const bool wasOpen = state_ == SessionState::Open;
    const LinkError why = transport_->lastError();
    transport_->stop();
    if (why == LinkError::Refused)
        wait(backoff_.afterRefusal());
    else if (why == LinkError::Limited)
        wait(backoff_.afterLimit(transport_->retryAfter()));
    else if (why == LinkError::Asleep)
        wait(backoff_.whileAsleep());
    else if (wasOpen)
        wait(backoff_.afterSession(clock_.now() - openedAt_));
    else
        wait(backoff_.afterFailure());
}
}  // namespace mnx::muse
