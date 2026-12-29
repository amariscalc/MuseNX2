// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/events.h"

#include <utility>

namespace mnx {
int EventBus::subscribe(Handler handler) {
    subscribers_.push_back({next_, std::move(handler)});
    return next_++;
}

void EventBus::unsubscribe(int id) {
    for (size_t i = 0; i < subscribers_.size(); i++)
        if (subscribers_[i].id == id) {
            subscribers_.erase(subscribers_.begin() + long(i));
            return;
        }
}

void EventBus::post(Event event) {
    Lock lock(mutex_);
    if (queue_.size() >= capacity_) {
        queue_.pop_front();
        dropped_++;
    }
    queue_.push_back(std::move(event));
}

size_t EventBus::dispatch() {
    std::deque<Event> batch;
    {
        Lock lock(mutex_);
        batch.swap(queue_);
    }
    for (const Event& event : batch) {
        auto current = subscribers_;  // a handler may subscribe or leave
        for (auto& s : current) s.handler(event);
    }
    return batch.size();
}

size_t EventBus::dropped() const {
    Lock lock(mutex_);
    return dropped_;
}
}  // namespace mnx
