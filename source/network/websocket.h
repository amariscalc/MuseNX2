// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <vector>

#include "network/http.h"

namespace mnx::net {
// A WebSocket client (RFC 6455) for binary messages. Pings every 20 s and gives up 20 s after one with no answer, and
// refuses messages over 128 KiB, as Meta's Linux client does.
class WebSocket {
public:
    static constexpr size_t kMostMessage = 128 * 1024;
    static constexpr double kPing = 20;
    enum class Read { Message, Nothing, Closed };

    // When the server answers with something other than 101, `answer` has its status and headers.
    bool open(const Trust& trust, const std::string& url, const Headers& headers, double seconds,
              const std::atomic<bool>* cancel, Response& answer, std::string& error);
    Read read(std::vector<uint8_t>& message, int ms);
    bool send(const std::vector<uint8_t>& message) { return frame(2, message.data(), message.size()); }
    void close();
    const TlsInfo& info() const { return stream_.info(); }

private:
    bool frame(int opcode, const uint8_t* data, size_t size);
    TlsStream stream_;
    std::vector<uint8_t> in_, message_;
    double heard_ = 0, pinged_ = 0;
    bool open_ = false, assembling_ = false, text_ = false, waiting_ = false;
};
}  // namespace mnx::net
