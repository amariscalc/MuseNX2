// MuseNX2 — SPDX-License-Identifier: MIT
#include "avatar/avatar.h"

#include <algorithm>

namespace mnx::avatar {
namespace {
// How long each state takes to come in: attention is quick, and calm and parting are slow.
constexpr double kBlend[kStates] = {.80, .32, .60, .26, .50, 1.6, .40};

// The clips' names are MuseRooms' (its docs/rooms.md): loop, connect, listen, think, speak and sleep.
const std::array<Behaviour, kStates> kDefaults = {{
    {"idle", "loop", .25f, .84f, .78f, .25f, 1.f, false, Cue::None, 0, State::Idle},
    {"listening", "listen", .41f, .89f, 1.f, .45f, 1.f, true, Cue::Listen, 0, State::Idle},
    {"thinking", "think", .66f, .50f, 1.f, .60f, .55f, false, Cue::Think, 90, State::Error},
    {"speaking", "speak", .38f, 1.f, .68f, .80f, 1.f, true, Cue::Speak, 0, State::Idle},
    {"connecting", "connect", .38f, .62f, 1.f, .50f, .8f, false, Cue::Connect, 45, State::Error},
    {"disconnected", "sleep", .45f, .52f, .64f, .08f, 0.f, false, Cue::Lost, 0, State::Idle},
    {"error", "sleep", 1.f, .42f, .47f, .15f, .35f, false, Cue::Error, 8, State::Disconnected},
}};

float mix(float a, float b, float v) { return a + (b - a) * v; }
}  // namespace

Machine::Machine(const Clock& clock) : clock_(clock), behaviours_(kDefaults), entered_(clock.now()) {
    const Behaviour& b = behaviours_[0];
    from_ = {b.r, b.g, b.b, b.energy, b.openness, 0};
}

const char* Machine::name(State state) { return kDefaults[size_t(state)].id; }

bool Machine::next(State from, Trigger trigger, State& to) {
    const bool online = from == State::Idle || from == State::Listening || from == State::Thinking || from == State::Speaking;
    switch (trigger) {
        case Trigger::ConnectStarted:
            to = State::Connecting;
            return !online || from == State::Idle;
        case Trigger::Connected:
            to = State::Idle;
            return from == State::Connecting;
        case Trigger::LinkLost:
            to = State::Disconnected;
            return from != State::Disconnected;
        case Trigger::UserSpeaks:  // also over a reply: the user may interrupt it
            to = State::Listening;
            return online && from != State::Listening;
        case Trigger::UserDone:
            to = State::Thinking;
            return from == State::Listening;
        case Trigger::ReplyStarts:
            to = State::Speaking;
            return online && from != State::Speaking;
        case Trigger::ReplyDone:
            to = State::Idle;
            return from == State::Speaking || from == State::Thinking;
        case Trigger::Failed:
            to = State::Error;
            return from != State::Error;
        case Trigger::Reset:
            to = State::Idle;
            return from != State::Idle;
    }
    return false;
}

void Machine::enter(State to) {
    if (to == state_) return;
    from_ = look();
    const State old = state_;
    state_ = to;
    entered_ = clock_.now();
    for (auto& listener : listeners_) listener(old, to);
}

void Machine::converse(State state) {
    if (previewing_) {
        beforePreview_ = state;
        return;
    }
    quiet_ = true;
    enter(state);
    quiet_ = false;
    if (behaviours_[size_t(state)].limit > 0) entered_ = std::max(entered_, clock_.now() - 1);
}

bool Machine::apply(Trigger trigger) {
    const State real = previewing_ ? beforePreview_ : state_;
    State to;
    if (!next(real, trigger, to)) return false;
    previewing_ = false;
    enter(to);
    return true;
}

void Machine::update() {
    const Behaviour& b = behaviour(state_);
    if (!previewing_ && b.limit > 0 && secondsInState() >= b.limit) enter(b.after);
}

void Machine::setLevel(float level, float low, float mid, float high) {
    level_ = std::clamp(level, 0.f, 1.f);
    bands_[0] = low, bands_[1] = mid, bands_[2] = high;
}

void Machine::preview(State state) {
    if (!previewing_) beforePreview_ = state_;
    previewing_ = true;
    enter(state);
}

void Machine::endPreview() {
    if (!previewing_) return;
    previewing_ = false;
    enter(beforePreview_);
}

Look Machine::look() const {
    const Behaviour& b = behaviour(state_);
    float v = float(std::clamp(secondsInState() / kBlend[size_t(state_)], 0., 1.));
    v = v * v * (3 - 2 * v);
    return {mix(from_.r, b.r, v),           mix(from_.g, b.g, v),
            mix(from_.b, b.b, v),           mix(from_.energy, b.energy, v),
            mix(from_.openness, b.openness, v), mix(from_.voice, b.followsVoice ? level_ : 0.f, v),
            mix(from_.low, b.followsVoice ? bands_[0] : 0.f, v), mix(from_.mid, b.followsVoice ? bands_[1] : 0.f, v), mix(from_.high, b.followsVoice ? bands_[2] : 0.f, v)};
}
}  // namespace mnx::avatar
