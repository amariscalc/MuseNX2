// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/noise_link.h"

#include <cctype>
#include <cstdio>

#include "platform/platform.h"

namespace mnx::muse {
std::string percent(const std::string& s) {
    std::string out;
    char b[4];
    for (char c : s) {
        if (std::isalnum(uint8_t(c)) || std::string("-_.!~*'()").find(c) != std::string::npos) out += c;
        else out += (std::snprintf(b, sizeof b, "%%%02X", uint8_t(c)), b);
    }
    return out;
}

std::string uuid() {
    uint8_t b[16];
    char s[37];
    platform::randomBytes(b, 16);
    b[6] = uint8_t((b[6] & 15) | 64);
    b[8] = uint8_t((b[8] & 63) | 128);
    std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3], b[4], b[5], b[6],
                  b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return s;
}

bool NoiseLink::open(const net::Trust& trust, const std::string& host, const Vm& vm, const std::string& appId,
                     const std::atomic<bool>* cancel, const Step& step, net::Response& answer, std::string& error) {
    seal_ = Cipher();
    open_ = Cipher();
    assembler_ = Assembler();
    next_ = piece_ = 1;
    step("opening the WebSocket");
    std::string url = "wss://" + host + "/v1/noise?vm_id=" + percent(vm.session());
    if (!appId.empty()) url += "&app_id=" + percent(appId);
    if (!socket_.open(trust, url, {{"Authorization", "Bearer " + vm.token}}, kHandshake, cancel, answer, error)) return false;
    step("Noise handshake");
    auto failed = [&](const char* why) {
        error = why;
        socket_.close();
        return false;
    };
    NoiseInitiator noise;
    Bytes message;
    const double end = net::monotonic() + kHandshake;
    if (!noise.message1(message) || !socket_.send(message)) return failed("the handshake could not start");
    net::WebSocket::Read got;
    while ((got = socket_.read(message, 100)) == net::WebSocket::Read::Nothing)
        if ((cancel && *cancel) || net::monotonic() > end) return failed("no answer to the handshake");
    if (got != net::WebSocket::Read::Message || !noise.readMessage2(message) || !noise.message3(message) || !socket_.send(message) ||
        !noise.split(seal_, open_))
        return failed("the handshake failed");
    return true;
}

bool NoiseLink::transmit(const Bytes& envelope) {
    for (const Bytes& piece : split(envelope, piece_++)) {
        Bytes sealed;
        if (!seal_.encrypt({}, piece, sealed) || !socket_.send(sealed)) return false;
    }
    return true;
}

int64_t NoiseLink::request(Service service, const RequestOut& r) {
    const int64_t stream = next_++;
    return transmit(encodeRequest(service, stream, r)) ? stream : 0;
}

NoiseLink::Read NoiseLink::read(Frame& frame, int ms) {
    Bytes message, piece, whole;
    switch (socket_.read(message, ms)) {
        case net::WebSocket::Read::Closed: return Read::Closed;
        case net::WebSocket::Read::Nothing: return Read::Nothing;
        case net::WebSocket::Read::Message: break;
    }
    if (!open_.decrypt({}, message.data(), message.size(), piece)) {
        why_ = "a message did not decrypt";
        return Read::Broken;
    }
    const auto r = assembler_.add(piece, net::monotonic(), whole);
    if (r == Assembler::Result::More) return Read::Nothing;
    if (r == Assembler::Result::Bad || !decodeResponse(whole, frame)) {
        why_ = "a malformed message";
        return Read::Broken;
    }
    return Read::Frame;
}
}  // namespace mnx::muse
