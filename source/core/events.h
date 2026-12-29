// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "core/sync.h"

namespace mnx {
enum class EventType {
    NetworkUp,
    NetworkDown,
    SessionChanged,   // value: muse::SessionState
    AvatarChanged,    // value: avatar::State
    PairingPrompt,    // a phone asks to pair: value 1 shown, 0 gone
    DecoderFallback,  // text: why the hardware decoder was left
    Error,            // text: what failed
};

struct Event {
    EventType type;
    int value = 0;
    std::string text;
};

// Any thread posts; the main loop dispatches. The queue is bounded: when it is full the oldest event goes, and the
// count of lost ones is kept for the diagnostics.
class EventBus {
public:
    using Handler = std::function<void(const Event&)>;
    explicit EventBus(size_t capacity = 256) : capacity_(capacity) {}

    int subscribe(Handler handler);
    void unsubscribe(int id);
    void post(Event event);
    size_t dispatch();  // events that a handler posts wait for the next call
    size_t dropped() const;

private:
    struct Subscriber {
        int id;
        Handler handler;
    };
    const size_t capacity_;
    mutable Mutex mutex_;
    std::deque<Event> queue_;
    std::vector<Subscriber> subscribers_;  // main thread only
    size_t dropped_ = 0;
    int next_ = 1;
};
}  // namespace mnx
