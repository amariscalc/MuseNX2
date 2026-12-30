// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <atomic>
#include <deque>
#include <string>
#include <vector>

#include "audio/voice.h"
#include "core/sync.h"
#include "muse/noise_link.h"
#include "muse/vault.h"
#include "muse/voice_protocol.h"
#include "muse/waker.h"

namespace mnx::muse {
// A conversation with Muse by voice: its own connection to the VM (as Meta's client does it, apart from the control
// link), the microphone up and Muse's voice down. A thread does the network; the main loop gives the sound and takes
// the news. When the network cuts it, it calls again in the same thread of conversation, a few times.
class VoiceClient {
public:
    enum class State { Off, Connecting, Live, Ending };
    enum class End { None, User, Muse, Idle, Limit, Unpaired, Refused, Unreachable, Lost, Asleep };
    struct Options {
        bool halfDuplex = true;                         // the microphone rests while Muse sounds, or it would hear itself
        double idle = 45, longest = 900;                // seconds with nothing said, and in all
        double outputLatency = .05, inputLatency = .03;  // of the devices
        double ready = 35, endCall = 5;
        double offline = 60;                            // seconds that it waits for a network that went away
        std::string thread;                             // goes on with this conversation, if Muse still has it
        double steady = 20;                             // a call that lasted this long was a good one: its tries begin again
        double asleep = 100;                            // seconds that it waits for a Muse that is being woken
        int tries = 3;                                  // calls again, one after another, before it gives up
    };
    struct Info {
        State state = State::Off;
        End end = End::None;
        std::string step;             // for the screen and the log; never a secret, nor what is said
        bool gated = false, held = false, working = false;
        bool waking = false;          // its Muse was suspended, and it is being waited for
        int calls = 0, again = 0, advisories = 0;
        uint64_t sent = 0, quiet = 0, dropped = 0, received = 0;  // blocks of 40 ms up (quiet: of silence); samples down
        double readySeconds = 0;      // from the start to a call that is admitted
        double replyMs = -1;          // from the last word sent to the first sound that came
        double liveSeconds = 0;
        std::string threadId;
        bool acknowledged = false;    // Muse answered that the last call has ended
    };

    VoiceClient(Vault& vault, const net::Trust& trust, audio::Voice& voice);
    ~VoiceClient();
    void setWaker(Waker* waker) { waker_ = waker ? waker : &own_; }  // before it starts

    bool start(const Options& options);  // false while there is another
    void hangUp();                       // says goodbye to Muse in the background; State::Off tells when it is done
    void interrupt();                    // cuts Muse off
    // The user speaks over Muse: it is cut off, and what they had already said goes first.
    void interrupt(const int16_t* said, size_t count);
    void setOnline(bool online) { online_ = online; }  // whether there is a network: with none, it waits to call again
    void setSilent(bool silent) { silent_ = silent; }  // sends silence and not the microphone: muted, or push-to-talk
    void hear(const int16_t* samples, size_t count);   // 24 kHz, mono
    bool next(VoiceEvent& event);        // what happened, without the sound; from the main loop
    Info info() const;
    bool active() const { return running_; }
    static const char* endName(End end);

private:
    Waker own_;
    Waker* waker_ = &own_;
    Waker::Answer woke_ = Waker::Answer::Asked;
    enum class Outcome { Over, Again, Asleep };
    void run();
    Outcome call(const std::string& thread, std::string& next);
    bool admit(Vm& vm, Outcome& outcome);
    Outcome over(End why, const std::string& step);
    void step(const std::string& what);
    void goodbye(const VoiceProtocol& protocol, double started, int64_t stream);
    bool wait(double seconds);
    template <class F>
    void note(F f) {
        Lock lock(mutex_);
        f(info_);
    }

    Vault& vault_;
    const net::Trust& trust_;
    audio::Voice& voice_;
    Options options_;
    SDL_Thread* thread_ = nullptr;
    std::atomic<bool> running_{false}, hang_{false}, silent_{false}, interrupt_{false}, online_{true};
    mutable Mutex mutex_;
    std::vector<int16_t> mic_, said_;  // under mutex_
    std::deque<VoiceEvent> news_;    // under mutex_
    Info info_;                      // under mutex_
    NoiseLink link_;                 // the thread's, with all below
    double began_ = 0, activity_ = 0;
};
}  // namespace mnx::muse
