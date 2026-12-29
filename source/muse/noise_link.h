// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <functional>
#include <string>

#include "muse/api.h"
#include "muse/envelope.h"
#include "network/websocket.h"

namespace mnx::muse {
// One encrypted connection to a VM (WebSocket, TLS and Noise XX) with its streams of requests, as LinkSession in the
// SDK's link_client.py. One thread uses it. The control link has one, and each voice call its own.
class NoiseLink {
public:
    static constexpr double kHandshake = 20;
    using Step = std::function<void(const std::string&)>;

    // `appId` names the application of a voice call in the upgrade; empty for the control link. When the server refuses
    // the upgrade `answer` has its status; after it, 101.
    bool open(const net::Trust& trust, const std::string& host, const Vm& vm, const std::string& appId,
              const std::atomic<bool>* cancel, const Step& step, net::Response& answer, std::string& error);
    void close() { socket_.close(); }

    int64_t request(Service service, const RequestOut& request);  // the stream, or 0 when the link has closed
    bool body(Service service, int64_t stream, const Bytes& data, bool end) { return transmit(encodeBody(service, stream, data, end)); }
    bool reset(Service service, int64_t stream) { return transmit(encodeReset(service, stream)); }

    enum class Read { Frame, Nothing, Closed, Broken };  // Broken: `why()` says what was not right
    Read read(Frame& frame, int ms);
    const char* why() const { return why_; }
    const net::TlsInfo& tls() const { return socket_.info(); }

private:
    bool transmit(const Bytes& envelope);
    net::WebSocket socket_;
    Cipher seal_, open_;
    Assembler assembler_;
    int64_t next_ = 1, piece_ = 1;
    const char* why_ = "";
};
std::string percent(const std::string& s);  // as JavaScript's encodeURIComponent
std::string uuid();
}  // namespace mnx::muse
