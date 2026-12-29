// MuseNX2 — SPDX-License-Identifier: MIT
#include "network/websocket.h"

#include <mbedtls/sha1.h>

#include <algorithm>
#include <cctype>

#include "platform/platform.h"

namespace mnx::net {
bool WebSocket::open(const Trust& trust, const std::string& text, const Headers& headers, double seconds,
                     const std::atomic<bool>* cancel, Response& answer, std::string& error) {
    Url url;
    uint8_t key[16];
    answer = {};
    if (!Url::parse(text, url) || !platform::randomBytes(key, sizeof key)) {
        error = "url";
        return false;
    }
    const double end = monotonic() + seconds;
    if (!stream_.open(url.host, url.port, trust, seconds, cancel, error)) return false;
    const std::string sent = base64(key, sizeof key);
    Headers all = headers;
    all.insert(all.end(), {{"Connection", "Upgrade"}, {"Upgrade", "websocket"}, {"Sec-WebSocket-Version", "13"}, {"Sec-WebSocket-Key", sent}});
    std::string rest;
    if (!stream_.write(buildHead("GET", url, all)) || !readHead(stream_, end - monotonic(), cancel, answer, rest)) {
        error = "no answer to the upgrade";
        answer = {};
        stream_.close();
        return false;
    }
    if (answer.status != 101) {
        error = "HTTP " + std::to_string(answer.status);
        stream_.close();
        return false;
    }
    uint8_t digest[20];
    const std::string joined = sent + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    mbedtls_sha1(reinterpret_cast<const unsigned char*>(joined.data()), joined.size(), digest);
    if (answer.header("sec-websocket-accept") != base64(digest, sizeof digest)) {
        error = "the upgrade is not a WebSocket's";
        stream_.close();
        return false;
    }
    in_.assign(rest.begin(), rest.end());
    message_.clear();
    assembling_ = waiting_ = false;
    heard_ = pinged_ = monotonic();
    open_ = true;
    return true;
}

bool WebSocket::frame(int opcode, const uint8_t* data, size_t size) {
    if (!open_) return false;
    std::vector<uint8_t> out{uint8_t(0x80 | opcode)};
    if (size < 126) out.push_back(uint8_t(0x80 | size));
    else if (size < 65536) out.insert(out.end(), {uint8_t(0x80 | 126), uint8_t(size >> 8), uint8_t(size)});
    else {
        out.push_back(0x80 | 127);
        for (int i = 7; i >= 0; i--) out.push_back(uint8_t(uint64_t(size) >> (8 * i)));
    }
    uint8_t mask[4];
    if (!platform::randomBytes(mask, 4)) return false;
    out.insert(out.end(), mask, mask + 4);
    const size_t at = out.size();
    out.resize(at + size);
    for (size_t i = 0; i < size; i++) out[at + i] = data[i] ^ mask[i & 3];
    if (!stream_.write(out.data(), out.size())) open_ = false;
    return open_;
}

WebSocket::Read WebSocket::read(std::vector<uint8_t>& message, int ms) {
    const double end = monotonic() + ms / 1000.0;
    while (open_) {
        // As many whole frames as there are.
        for (;;) {
            if (in_.size() < 2) break;
            const bool last = in_[0] & 0x80;
            const int opcode = in_[0] & 15;
            uint64_t size = in_[1] & 127;
            size_t head = 2;
            if (in_[0] & 0x70 || in_[1] & 0x80) goto broken;  // no extensions, and a server never masks
            if (size >= 126) {
                const size_t bytes = size == 126 ? 2 : 8;
                if (in_.size() < 2 + bytes) break;
                size = 0;
                for (size_t i = 0; i < bytes; i++) size = size << 8 | in_[2 + i];
                head += bytes;
            }
            if (size > kMostMessage || (opcode >= 8 && (size > 125 || !last))) goto broken;
            if (in_.size() < head + size) break;
            {
                const auto from = in_.begin() + long(head), to = from + long(size);
                bool done = false;
                if (opcode == 8) {
                    frame(8, &*in_.begin() + head, size_t(std::min<uint64_t>(size, 2)));
                    goto broken;
                } else if (opcode == 9) {
                    const std::vector<uint8_t> echo(from, to);
                    frame(10, echo.data(), echo.size());
                } else if (opcode == 1 || opcode == 2) {
                    if (assembling_) goto broken;
                    text_ = opcode == 1;
                    message_.assign(from, to);
                    assembling_ = !last;
                    done = last;
                } else if (opcode == 0) {
                    if (!assembling_ || message_.size() + size > kMostMessage) goto broken;
                    message_.insert(message_.end(), from, to);
                    assembling_ = !last;
                    done = last;
                } else if (opcode != 10) {
                    goto broken;
                }
                in_.erase(in_.begin(), to);
                if (done && !text_) {  // Muse only speaks in binary: a text is left out
                    message.swap(message_);
                    return Read::Message;
                }
            }
        }
        {
            const double now = monotonic();
            if (now - heard_ > kPing && !waiting_) {
                if (!frame(9, nullptr, 0)) break;
                waiting_ = true;
                pinged_ = now;
            }
            if (waiting_ && now - pinged_ > kPing) break;
            uint8_t block[8192];
            const int n = stream_.read(block, sizeof block, std::max(0, int((end - now) * 1000)));
            if (n < 0) break;
            if (n > 0) {
                in_.insert(in_.end(), block, block + n);
                heard_ = monotonic();
                waiting_ = false;
            } else if (monotonic() >= end) {
                return Read::Nothing;
            }
        }
    }
broken:
    open_ = false;
    stream_.close();
    return Read::Closed;
}

void WebSocket::close() {
    if (open_) {
        const uint8_t normal[2] = {3, 232};
        frame(8, normal, 2);
    }
    open_ = false;
    stream_.close();
}
}  // namespace mnx::net
