// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <deque>
#include <functional>

#include "muse/api.h"
#include "muse/envelope.h"
#include "muse/transport.h"
#include "network/websocket.h"

namespace mnx::muse {
struct LinkInfo {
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

private:
    void run();
    void step(const std::string& what);
    void finish(LinkError why, double retry = 0);
    bool talk(const Vm& vm, const Secrets& secrets);
    bool transmit(const Bytes& envelope);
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
    double retry_ = 0, wokeAt_ = -100;
    LinkInfo info_;
    std::deque<Bytes> in_, out_;

    net::WebSocket socket_;              // the thread's
    Cipher seal_, open_;
    std::string registerId_;
    int64_t control_ = 0, nextStream_ = 1, me_ = 0;
    int64_t pieceId_ = 1;
};
std::string uuid();
}  // namespace mnx::muse
