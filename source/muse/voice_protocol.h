// MuseNX2 — SPDX-License-Identifier: MIT
// Adapted from Meta's Linux client (muse-gadget-sdk, linux/src/musegadget/voice_call.py and voice_gate.py, Apache-2.0).
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/json.h"

namespace mnx::muse {
// Which of Muse's audio may still sound after the user, or the server, has interrupted it (voice_gate.py). The names of
// the providers' streams decide it: what belongs to the reply that was cut never comes back, and what comes after waits
// until the server says that it answers the new turn.
class ReplyGate {
public:
    enum State { Stale, Waiting, Playing, Continuing };
    enum Verdict { Drop, Hold, Play };
    static constexpr size_t kMost = 128;
    using Names = std::shared_ptr<std::vector<std::string>>;

    void interrupt(const std::string& item = "");
    bool event(const cJSON* e);             // false: more names than a call may have
    Verdict words() const;
    bool audio(const cJSON* e, Verdict& verdict);  // false: as above
    bool holding() const { return fenced && !item.empty() && !blocked && !confirmed; }
    std::pair<bool, bool> takeFlush();      // what sounds, what waits

    std::map<std::string, State> ids;
    std::set<std::string> items;
    std::string item, openResponse;
    bool fenced = false, confirmed = false, blocked = false, fresh = false, wordsFenced = false;
    bool flushPlaying = false, flushWaiting = false;
    Names wordsIds = std::make_shared<std::vector<std::string>>();

private:
    void replace(State a, State b, State to);
    bool has(State a, State b) const;
};

struct VoiceEvent {
    enum class Kind {
        Ready,        // the call has been admitted: the microphone may go
        Audio,        // `pcm`: 24 kHz, mono
        Flush,        // what was going to sound does not
        Started, Done,  // a response; text: its status
        Words, AllWords,  // what Muse says
        Working,      // on: Muse works on what the user said
        UserSpeaks,   // the server has heard the user start
        Suppressed,   // the server left out what the user said
        Held,         // on: the server wants no microphone now
        Advisory,     // an operation failed, and the call goes on
        Stop,         // Muse hangs up, once what waits has sounded
    } kind;
    std::string id, text;
    bool on = false;
    std::vector<int16_t> pcm;
};

// One voice call, with no network, no clock and no sound: lines go in and events come out. A call is admitted once.
class VoiceProtocol {
public:
    static constexpr int kRate = 24000, kFrame = 960;  // 40 ms, the most that one append carries
    static constexpr size_t kMostLine = 1024 * 1024, kMostAudio = size_t(kRate) * 2 * 4, kMostHeld = size_t(kRate) * 2 * 5;

    VoiceProtocol(std::string callId, std::string deviceId, std::string threadId = "");

    std::string path() const { return "/voice/realtime?call_id=" + callId_; }
    std::vector<std::string> opening() const;  // the admission, and the offer to be hung up
    static std::string append(const int16_t* samples, size_t count, int64_t unixMs);
    // The body of POST /voice/end-call. The times are Unix's, in seconds.
    std::string ending(double started, double ended) const;
    static bool ended(const std::string& answer);  // whether Muse acknowledges it

    // Bytes of the answer, cut anywhere. False when the call cannot go on; `error` has why, without the server's words.
    bool feed(const uint8_t* data, size_t size, std::vector<VoiceEvent>& out, std::string& error);
    // The user cuts Muse off. The line to send, or empty.
    std::string interrupt(std::vector<VoiceEvent>& out);

    bool ready() const { return ready_; }
    bool held() const { return held_; }
    bool working() const { return working_; }
    size_t openTurns() const { return active_.size(); }
    const std::string& thread() const { return threadId_; }
    const std::string& call() const { return callId_; }

private:
    using Turns = std::vector<std::pair<std::string, std::string>>;  // submission -> caller item, in order
    struct Waiting {
        bool audio;
        VoiceEvent event;
        ReplyGate::Names providers;
    };
    bool line(const std::string& text, std::vector<VoiceEvent>& out, std::string& error);
    bool handle(const cJSON* e, std::vector<VoiceEvent>& out, std::string& error);
    bool track(const cJSON* e, bool started, bool& tracked, std::string& error);
    void follow(const cJSON* e, bool started, bool newTurn, bool repeat, std::vector<VoiceEvent>& out);
    void response(const cJSON* e, bool created, std::vector<VoiceEvent>& out);
    bool words(VoiceEvent event, std::vector<VoiceEvent>& out, std::string& error);
    bool hold(VoiceEvent event, bool audio, std::string& error);
    void applyFlush(std::vector<VoiceEvent>& out);
    void clearWaiting();
    std::string responseOf(const cJSON* e);

    const std::string callId_, deviceId_;
    std::string threadId_, pending_;
    ReplyGate gate_;
    bool ready_ = false, held_ = false, received_ = false, stopped_ = false;
    std::vector<Waiting> waiting_;
    size_t waitingBytes_ = 0, waitingText_ = 0;
    std::string response_;
    std::map<std::string, std::string> sources_;  // provider -> the response it started in
    Turns active_, settled_;
    std::set<std::string> retired_;
    bool working_ = false, awaitingCaller_ = false, awaitingReply_ = false, replyKept_ = false, unmarked_ = false;
    std::string replyItem_, replyResponse_, open_;
};
// PCM of an event of audio. 1 it has, 0 it is another kind of event, -1 it is not right.
int voicePcm(const cJSON* e, std::vector<int16_t>& out);
}  // namespace mnx::muse
