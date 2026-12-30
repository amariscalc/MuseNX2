// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/waker.h"

#include <algorithm>

#include "core/log.h"
#include "network/tls.h"

namespace mnx::muse {
const char* Waker::name(Answer a) {
    static const char* const names[] = {"asked", "asked a moment ago", "the API limits it", "the API refused it", "the API has no wake for it", "no answer"};
    return names[size_t(a)];
}

Waker::Answer Waker::unreachable(const net::Trust& trust, Vault& vault, const Vm& vm, const std::atomic<bool>* cancel) {
    const std::string id = vm.session();
    {
        Lock lock(mutex_);
        const double now = net::monotonic();
        if (asleepAt_ < 0) asleepAt_ = now, asks_ = 0;
        if (busy_ || now < std::max(floor_, holds_[id].until)) return Answer::Held;
        busy_ = true;
        floor_ = now + grown(kEvery);
        if (askedAt_ < 0) askedAt_ = now;
        asks_++;
    }
    Api api(trust, cancel);
    double after = -1;
    Secrets s = vault.get();
    int status = api.wake(apiRoot(s.apiUrl), s.access, id, after);
    if (status == 401 || status == 403) {
        // The token may only be old: fetch_vms is who judges it. With a new one, it is asked once more.
        std::vector<Vm> vms;
        const std::string used = s.access;
        if (api.fetchVms(apiRoot(s.apiUrl), used, vms) == 401 && api.refresh(vault, vault.nodeId(), used) == Api::Refresh::Ok) {
            s = vault.get();
            status = api.wake(apiRoot(s.apiUrl), s.access, id, after);
        }
    }
    Lock lock(mutex_);
    const double now = net::monotonic();
    Hold& hold = holds_[id];
    busy_ = false;
    http_ = status;
    hold.until = -1e9;
    if (status == 429 || (status == 503 && after >= 0)) {
        const double wait = after >= 0 ? std::clamp(after, kEvery, kMost) : (hold.limited = std::min(kMost, (hold.limited > 0 ? hold.limited : kEvery) * 2));
        hold.until = now + grown(wait);
        return Answer::Limited;
    }
    if ((status >= 200 && status < 300) || status == 401 || status == 403 || status == 404) hold.limited = 0;
    canWake_ = !(status == 401 || status == 403 || status == 404);
    if (canWake_) return status >= 200 && status < 300 ? Answer::Asked : Answer::Silent;
    hold.until = now + grown(kRefused);
    logf("muse: %s (HTTP %d); opening the Muse app wakes it", name(status == 404 ? Answer::Missing : Answer::Refused), status);
    return status == 404 ? Answer::Missing : Answer::Refused;
}

void Waker::reached() {
    Lock lock(mutex_);
    if (asleepAt_ >= 0 && askedAt_ >= 0) {
        took_ = net::monotonic() - askedAt_;
        woken_++;
        logf("muse: it is awake, %.0f s after it was asked", took_);
    }
    asleepAt_ = askedAt_ = -1;
    asks_ = 0;
}

void Waker::forget() {
    Lock lock(mutex_);
    holds_.clear();
    floor_ = -1e9, asleepAt_ = askedAt_ = -1, asks_ = http_ = 0, canWake_ = true;
}

Waker::View Waker::view() const {
    Lock lock(mutex_);
    View v;
    const double now = net::monotonic();
    v.asleep = asleepAt_ >= 0;
    v.since = v.asleep ? now - asleepAt_ : 0;
    double until = floor_;
    for (const auto& [id, h] : holds_) until = std::max(until, h.until);
    v.next = std::max(0., until - now);
    v.canWake = canWake_, v.asks = asks_, v.http = http_, v.woken = woken_, v.took = took_;
    return v;
}
}  // namespace mnx::muse
