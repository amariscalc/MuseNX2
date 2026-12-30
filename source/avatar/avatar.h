// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <functional>
#include <string>
#include <vector>

#include "core/clock.h"

namespace mnx::avatar {
enum class State { Idle, Listening, Thinking, Speaking, Connecting, Disconnected, Error };
constexpr int kStates = 7;

// What can happen to the avatar. Triggers come from the session and the microphone; the state is only a consequence.
enum class Trigger { ConnectStarted, Connected, LinkLost, UserSpeaks, UserDone, ReplyStarts, ReplyDone, Failed, Reset };

enum class Cue { None, Listen, Think, Speak, Connect, Lost, Error };

// All that a state decides: the room's video, how the drawn avatar moves, its colour and its sound.
struct Behaviour {
    const char* id;      // stable name, for logs and settings
    const char* clip;    // the name MuseRooms gives this state's video ("loop", "listen"...)
    float r, g, b;       // colour of the light and the indicator
    float energy;        // how much it moves, 0 to 1
    float openness;      // eyes, 0 closed to 1 open
    bool followsVoice;   // its mouth follows the sound level
    Cue cue;             // sound when it is entered
    double limit;        // seconds it may last; 0: no limit
    State after;         // where it goes when the limit ends
};

// A mixture of two behaviours, while one becomes the other.
struct Look {
    float r = 0, g = 0, b = 0, energy = 0, openness = 1, voice = 0;
    float low = 0, mid = 0, high = 0;  // the voice, by bands: audio::Mouth
};

class Machine {
public:
    explicit Machine(const Clock& clock);

    State state() const { return state_; }
    // False when the trigger means nothing in this state: nothing changes.
    bool apply(Trigger trigger);
    // What a voice conversation is doing now, frame by frame: Listening, Thinking or Speaking. It has its own ends, so no
    // limit runs, and no sound marks each turn. A preview goes on.
    void converse(State state);
    void update();               // ends the states that have a limit
    void setLevel(float level, float low = 0, float mid = 0, float high = 0);  // 0 to 1: the sound that is heard or said now
    Look look() const;
    double secondsInState() const { return clock_.now() - entered_; }

    // Shows a state without anything having happened: the Avatar screen's preview, and it is labelled there as such.
    // Any trigger ends it.
    void preview(State state);
    void endPreview();
    bool previewing() const { return previewing_; }
    bool quiet() const { return quiet_; }  // the change that is being told has no sound

    using Listener = std::function<void(State from, State to)>;
    void onChange(Listener listener) { listeners_.push_back(std::move(listener)); }

    const Behaviour& behaviour(State state) const { return behaviours_[size_t(state)]; }
    // The way in for later behaviours (Muse's own, once there are): replace a state's, the rest does not change.
    void setBehaviour(State state, const Behaviour& behaviour) { behaviours_[size_t(state)] = behaviour; }

    static const char* name(State state);
    static bool next(State from, Trigger trigger, State& to);

private:
    void enter(State to);
    const Clock& clock_;
    std::array<Behaviour, kStates> behaviours_;
    std::vector<Listener> listeners_;
    State state_ = State::Idle, beforePreview_ = State::Idle;
    Look from_;
    double entered_ = 0;
    float level_ = 0, bands_[3] = {};
    bool previewing_ = false, quiet_ = false;
};
}  // namespace mnx::avatar
