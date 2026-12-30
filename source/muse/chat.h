// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "core/sync.h"
#include "core/json.h"

namespace mnx::muse {
// Muse's chat in writing, as the SDK's clients read it (terminal_chat.py, muse_turn.py and muse_apps_chat.c): POST
// /chat/stream to say something, POST /chat/subscribe for its events, GET /chat/history for what was there. This holds what
// has been said, and knows nothing of the network: WifiTransport moves the bytes. Any thread may use it.
//
// Muse's main chat has no id. A side chat has one made here, that the first message creates; it is also the thread_id of a
// voice call, so that writing and speaking are the same conversation.
class Chat {
public:
    enum class State { Sent, Sending, Failed };
    struct Message {
        std::string key, text;     // empty and done: Muse took it back, and it is not shown. key: Muse's id, or one of here ("local-…") until Muse gives its own
        bool mine = false, done = true, voice = false;
        State state = State::Sent;
        double at = 0;             // Unix time
    };
    struct Talk {
        std::string id, title;     // id: empty for the main chat
        double at = 0;
        std::deque<Message> messages;
    };
    static constexpr size_t kMostText = 64 * 1024, kMostLine = 256 * 1024, kMostMessages = 200, kMostTalks = 24;

    // For the screen. version() changes when anything that shows does.
    uint64_t version() const;
    std::vector<Talk> talks() const;           // the main one first; without their messages
    Talk current() const;
    std::string currentId() const;
    bool say(const std::string& text);         // false: empty or too long
    void retry(const std::string& key);        // one that failed. Nothing is ever sent twice by itself
    void start();                              // a new side chat, which Muse makes with its first message
    void choose(const std::string& id);
    void forget(const std::string& id);        // from here: Muse keeps its own
    void clear();
    bool busy() const;                         // Muse works on something
    std::string doing() const;                 // what it says of it, if anything
    bool following() const;                    // Muse's events are coming
    int lastHttp() const;
    // What was heard in a call. If Muse's row of the same words comes too, they become one.
    void heard(const std::string& text, const std::string& thread);

    // For the link. One subscription, to the current chat: when it is another, `follow` says so.
    bool wantsFollow(std::string& id, int& serial) const;
    void followed(int status);                 // the answer to the subscription
    void unfollowed();
    void event(const std::string& line);       // of the subscription
    void history(const std::string& json);
    struct Out {
        std::string key, id, text;
    };
    bool next(Out& out);                       // something to send
    void answered(const Out& out, int status, const std::string& json);  // status 0: the link closed, and it is not known

    std::string save() const;                  // JSON, to be kept encrypted
    void load(const std::string& json);

private:
    struct Row {  // one event, or one of the history
        std::string name, key, text, role;
        bool hasText = false, ready = true, own = false;
    };
    static bool read(const cJSON* event, const cJSON* payload, Row& out);
    void apply(Talk& t, const Row& row, bool past);
    Talk& now();
    Talk* find(const std::string& id);
    Message* message(Talk& t, const std::string& key);
    void trim(Talk& t);
    void touch() { version_++; }

    mutable Mutex mutex_;
    std::vector<Talk> talks_{Talk{}};
    size_t at_ = 0;
    int serial_ = 0, http_ = 0;
    uint64_t version_ = 1;
    bool busy_ = false, following_ = false;
    std::string doing_;
    std::deque<Out> out_;
    std::deque<Row> held_;                // what its owner said, as Muse tells it, while the answer that names it is awaited
    double followedAt_ = 0;
    int serialOut_ = 0;
    std::map<std::string, double> last_;  // seq, by kind, of this subscription
};
}  // namespace mnx::muse
