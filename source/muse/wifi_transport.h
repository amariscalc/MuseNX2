// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>

#include "muse/api.h"
#include "muse/chat.h"
#include "muse/noise_link.h"
#include "muse/transport.h"
#include "muse/waker.h"

namespace mnx::muse {
// How far a connection has come. What fails, fails in the phase where it was.
enum class LinkPhase { Rest, Token, Account, Edge, Secure, Register, Open };
struct LinkInfo {
    LinkPhase phase = LinkPhase::Rest;
    std::deque<std::pair<double, std::string>> journal;  // the last steps, and when (monotonic()), to look into what failed
    int links = 0;                                       // the times that it has been registered
    std::string step;      // what it is doing or did last, for the diagnostics
    std::string museName;  // once registered
    int lastHttp = 0;
    uint64_t messagesIn = 0, messagesOut = 0;
    net::TlsInfo tls;
    bool pairAgain = false;  // Muse no longer takes these credentials
};

// The Wi-Fi link of the SDK's Linux client (link_client.py and service.py): fetch_vms, a WebSocket to /v1/noise, Noise XX
// inside, a control stream and link.register. A thread does it all; the session looks at it with poll().
// receive() gives the link.invoke messages as JSON, and send() takes the link.result ones.
class WifiTransport final : public Transport {
public:
    // `describe` gives link.register's parameters except node_id.
    WifiTransport(Vault& vault, const net::Trust& trust, std::function<std::string()> describe);
    ~WifiTransport() override { stop(); }
    const char* name() const override { return "Wi-Fi (WebSocket, TLS, Noise XX)"; }
    bool start(std::string& error) override;
    void stop() override;
    Status poll() override;
    LinkError lastError() const override;
    double retryAfter() const override;
    bool send(const std::vector<uint8_t>& message) override;
    bool receive(std::vector<uint8_t>& message) override;
    LinkInfo info() const;
    static const char* phaseName(LinkPhase p);
    void setWaker(Waker* waker) { waker_ = waker ? waker : &own_; }  // before it starts

    void setChat(Chat* chat) { chat_ = chat; }           // before it starts

    // Copies a file that Muse has in its VM (GET /fs/raw/ in parts, as the SDK's muse_apps_vm.c) to `to`. One at a time:
    // false when there is another, or no link. fetched() gives its end, with an error unless it is whole.
    bool fetch(const std::string& id, const std::string& path, const std::string& to, size_t most);
    // The same for the Gadget API, which has Muse's name and its avatar: `path` as the API gave it. With `whole`, a small
    // answer in one piece; otherwise a file in parts.
    bool fetchGadget(const std::string& id, const std::string& path, const std::string& to, size_t most, bool whole, const std::string& have = "");
    // Something written to Muse, as from its owner's device (send_chat in the SDK's link_client.py). fetched() tells its end.
    bool chat(const std::string& id, const std::string& message, const std::string& to);
    struct Fetched {
        std::string id, to, error, tag;  // tag: the file's ETag
        size_t size = 0;
    };
    bool fetched(Fetched& out);
    static bool cleanPath(const std::string& path, std::string& out);  // no "..", percent-encoded

private:
    Waker own_;
    Waker* waker_ = &own_;
    void phase(LinkPhase p);
    void run();
    void step(const std::string& what);
    void finish(LinkError why, double retry = 0);
    struct Unreached {
        int status = 0;  // what the edge said: 502, 503 or 504
        double retryAfter = -1;
    };
    bool talk(const Vm& vm, Unreached& far);
    enum class Heard { Go, Removed, Refused };
    Heard hear(const std::string& json);

    Vault& vault_;
    const net::Trust& trust_;
    const std::function<std::string()> describe_;
    SDL_Thread* thread_ = nullptr;
    std::atomic<bool> stop_{false};
    mutable Mutex mutex_;
    Status status_ = Status::Down;       // under mutex_, to `out_`
    LinkError why_ = LinkError::None;
    double retry_ = 0;
    LinkInfo info_;
    std::deque<Bytes> in_, out_;

    struct Copy {
        Fetched file;
        std::string path, verb = "GET", have;  // have: the ETag of a copy that is kept
        Service service = Service::Daemon;
        Bytes body;
        bool whole = false;
        std::string tag;  // of the file: another in the middle means that it is another file
        size_t most = 0, total = 0, part = 0;
        int64_t stream = 0;
        FILE* out = nullptr;
        double heard = 0;
        bool known = false, asked = false;
    };
    std::unique_ptr<Copy> copy_;         // under mutex_ until the thread has taken it
    std::unique_ptr<Copy> taken_;        // the thread's
    std::deque<Fetched> copied_;         // under mutex_
    bool copying_ = false;               // under mutex_
    bool begin(std::unique_ptr<Copy> copy);
    void askPart();
    void copyFrame(const Frame& frame);
    void copyEnd(const std::string& error);

    // The chat: its subscription, its history once, and one message at a time.
    Chat* chat_ = nullptr;
    struct Line {
        int64_t stream = 0;
        int status = 0;
        double at = 0;
        Bytes body;
    } follow_, past_, said_;
    Chat::Out saying_;
    std::string followId_;
    int followSerial_ = -1;
    bool pastAgain_ = false;
    double followNext_ = 0, followWait_ = 2;
    void chatStep();
    bool chatFrame(const Frame& frame);  // true: it was the chat's
    void chatEnd();
    void askPast(int limit);

    NoiseLink link_;                     // the thread's
    std::string registerId_;
    int64_t control_ = 0, me_ = 0;
};
}  // namespace mnx::muse
